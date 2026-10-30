package dev.addidisplay

import android.media.MediaCodec
import android.media.MediaCodecInfo
import android.media.MediaCodecList
import android.media.MediaFormat
import android.view.Surface
import org.json.JSONObject
import java.io.DataInputStream
import java.io.File
import java.net.InetSocketAddress
import java.net.Socket
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.concurrent.atomic.AtomicLong

class VideoClient(private val surface: Surface, private val profile: StreamProfile, private val token: String,
                  private val files: File, private val status: (String, Boolean) -> Unit, private val onFps: (Double) -> Unit) {
    @Volatile private var running = true
    @Volatile private var socket: Socket? = null
    private val thread = Thread({ receive() }, "addi-video-receive")
    fun start() = thread.start()
    fun stop() { running = false; try { socket?.close() } catch (_: Exception) {} }
    fun awaitStop() { if(thread.isAlive) thread.join(3000) }
    private data class Packet(val type: Int, val session: Long, val sequence: Long, val generation: Int, val pts: Long, val payload: ByteArray)
    private fun read(input: DataInputStream): Packet {
        val header = ByteArray(40); input.readFully(header)
        val b = ByteBuffer.wrap(header).order(ByteOrder.LITTLE_ENDIAN)
        require(b.int == 0x31494441 && b.short.toInt() == 1) { "Invalid stream header" }
        val type = b.short.toInt(); val size = b.int; val flags = b.int
        val session = b.long; val sequence = b.int.toLong() and 0xffffffffL; val generation = b.int; val pts = b.long
        require(type in 1..10 && size in 0..(16*1024*1024) && flags == 0) { "Invalid stream length/type" }
        val payload = ByteArray(size); input.readFully(payload)
        return Packet(type, session, sequence, generation, pts, payload)
    }
    private fun hello(): ByteArray {
        require(token.length == 32 && token.all { it in "0123456789abcdefABCDEF" }) { "Start the connection from Windows first" }
        val b = ByteBuffer.allocate(88).order(ByteOrder.LITTLE_ENDIAN)
        b.putInt(0x31494441).putShort(1).putShort(1).putInt(48).putInt(0).putLong(0).putInt(1).putInt(1).putLong(0)
        b.put(token.toByteArray(Charsets.US_ASCII)).putInt(profile.nativeWidth).putInt(profile.nativeHeight).putInt(profile.divisor).putInt(profile.fps)
        return b.array()
    }
    private fun receive() {
        var codec: MediaCodec? = null
        var drain: Thread? = null
        val decoded = AtomicLong(0)
        var received = 0L
        var start = System.nanoTime()
        var codecName = ""
        var failureMessage = ""
        val drainFailure = java.util.concurrent.atomic.AtomicReference<Throwable?>(null)
        try {
            File(files,"stream-stats.json").delete()
            val connection = Socket(); socket = connection
            connection.tcpNoDelay = true; connection.soTimeout = 10000
            connection.connect(InetSocketAddress("127.0.0.1", 27183), 5000)
            connection.getOutputStream().write(hello())
            val input = DataInputStream(connection.getInputStream())
            val config = read(input)
            if(config.type == 10) error("Windows: " + config.payload.toString(Charsets.UTF_8).take(1024))
            require(config.type == 6 && config.session != 0L && config.payload.size >= 20) { "Missing video configuration" }
            val b = ByteBuffer.wrap(config.payload).order(ByteOrder.LITTLE_ENDIAN)
            require(b.int == 1) { "Unsupported codec" }
            val width = b.int; val height = b.int; val fps = b.int; val csdSize = b.int
            require(width == profile.width && height == profile.height && fps == profile.fps && csdSize > 0 && csdSize == b.remaining()) { "Unexpected stream mode" }
            val csd = ByteArray(csdSize); b.get(csd)
            val candidates = MediaCodecList(MediaCodecList.ALL_CODECS).codecInfos.filter { info ->
                !info.isEncoder && !info.isAlias && info.isHardwareAccelerated && info.supportedTypes.contains("video/hevc") &&
                    info.getCapabilitiesForType("video/hevc").let { caps ->
                        !caps.isFeatureRequired(MediaCodecInfo.CodecCapabilities.FEATURE_SecurePlayback) &&
                        !caps.isFeatureRequired(MediaCodecInfo.CodecCapabilities.FEATURE_TunneledPlayback)
                    }
            }.sortedByDescending { it.getCapabilitiesForType("video/hevc").isFeatureSupported(MediaCodecInfo.CodecCapabilities.FEATURE_LowLatency) }
            require(candidates.isNotEmpty()) { "No hardware HEVC decoder found" }
            var selectedDecoder:MediaCodec?=null
            val failures=mutableListOf<String>()
            // Advertised size/rate support is advisory. Always attempt the requested target.
            for(chosen in candidates){
                for(includeRateHint in listOf(true,false)){
                    var attempt:MediaCodec?=null
                    try {
                        val format=MediaFormat.createVideoFormat("video/hevc",width,height)
                        if(includeRateHint)format.setInteger(MediaFormat.KEY_FRAME_RATE,fps)
                        format.setInteger(MediaFormat.KEY_MAX_INPUT_SIZE,4*1024*1024)
                        format.setInteger(MediaFormat.KEY_PRIORITY,0)
                        if(chosen.getCapabilitiesForType("video/hevc").isFeatureSupported(MediaCodecInfo.CodecCapabilities.FEATURE_LowLatency))
                            format.setInteger(MediaFormat.KEY_LOW_LATENCY,1)
                        format.setByteBuffer("csd-0",ByteBuffer.wrap(csd))
                        attempt=MediaCodec.createByCodecName(chosen.name)
                        attempt.configure(format,surface,null,0);attempt.start()
                        selectedDecoder=attempt;codecName=chosen.name;break
                    }catch(e:Exception){failures.add("${chosen.name}: ${e.message}");try{attempt?.release()}catch(_:Exception){}}
                }
                if(selectedDecoder!=null)break
            }
            val decoder=selectedDecoder ?: error("Decoder could not start this target. Try a lower setting. " + failures.lastOrNull())
            codec=decoder
            start = System.nanoTime()
            drain = Thread({
                try {
                    val info = MediaCodec.BufferInfo()
                    while (running) {
                        val index = decoder.dequeueOutputBuffer(info,10000)
                        if (index >= 0) { decoder.releaseOutputBuffer(index,true); decoded.incrementAndGet() }
                    }
                } catch (e: Exception) { if (running) { drainFailure.set(e); try { socket?.close() } catch (_: Exception) {} } }
            },"addi-video-output").also { it.start() }
            status("Connected: ${profile.label}",true)
            var sequence = config.sequence
            var lastStats=System.nanoTime();var lastDecoded=0L
            while (running) {
                val packet = read(input)
                if(packet.type == 10) error("Windows: " + packet.payload.toString(Charsets.UTF_8).take(1024))
                require(packet.session == config.session && packet.generation == config.generation && packet.sequence > sequence) { "Stale stream packet" }
                sequence = packet.sequence
                if (packet.type == 5) continue
                require(packet.type == 7 && packet.payload.isNotEmpty()) { "Unexpected video message" }
                var index = -1
                while (running && index < 0) { drainFailure.get()?.let { throw IllegalStateException("Decoder stopped",it) }; index = decoder.dequeueInputBuffer(10000) }
                if (!running) break
                val buffer = decoder.getInputBuffer(index) ?: error("No decoder input buffer")
                require(buffer.capacity() >= packet.payload.size) { "Frame larger than decoder input buffer" }
                buffer.clear(); buffer.put(packet.payload)
                decoder.queueInputBuffer(index,0,packet.payload.size,packet.pts,0)
                received++
                val now=System.nanoTime()
                if(now-lastStats>=1_000_000_000L){
                    val count=decoded.get();onFps((count-lastDecoded)/((now-lastStats)/1e9));lastDecoded=count;lastStats=now
                }
                if (received % 120L == 0L) {
                    val elapsed = (System.nanoTime()-start)/1e9
                    val report = JSONObject().put("profile",profile.id).put("codec",codecName).put("received",received)
                        .put("outputBuffersReleased",decoded.get()).put("elapsedSeconds",elapsed).put("averageOutputFps",decoded.get()/elapsed)
                        .put("note","Decoder output released for rendering; not a physical scanout measurement.")
                    File(files,"stream-stats.json").writeText(report.toString(2))
                }
            }
        } catch (e: Exception) { if (running) { failureMessage = if(e is java.io.EOFException) "Windows closed the connection. Reconnect or restart the Windows host." else (e.message ?: e.toString()); status("Connection stopped: $failureMessage",false) } }
        finally {
            running = false
            try { socket?.close() } catch (_: Exception) {}
            drain?.join(2000)
            try { codec?.stop() } catch (_: Exception) {}
            try { codec?.release() } catch (_: Exception) {}
            val elapsed=(System.nanoTime()-start)/1e9
            File(files,"stream-result.json").writeText(JSONObject().put("profile",profile.id).put("codec",codecName)
                .put("received",received).put("outputBuffersReleased",decoded.get()).put("elapsedSeconds",elapsed)
                .put("averageOutputFps",if(elapsed>0)decoded.get()/elapsed else 0).put("error",failureMessage).toString(2))
        }
    }
}
