package dev.addidisplay

import android.media.MediaCodec
import android.media.MediaCodecInfo
import android.media.MediaFormat
import android.os.Handler
import android.os.HandlerThread
import android.os.Process
import android.view.Surface
import android.view.MotionEvent
import org.json.JSONObject
import java.io.DataInputStream
import java.io.File
import java.net.InetSocketAddress
import java.net.Socket
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.concurrent.atomic.AtomicLong
import java.util.concurrent.ScheduledThreadPoolExecutor
import java.util.concurrent.Semaphore
import java.util.concurrent.TimeUnit
import java.util.concurrent.locks.LockSupport

internal enum class Latency(val label:String) { BALANCED("Balanced"), FAST("Ultra Low Latency"), SMOOTH("Smooth"), ADAPTIVE("Adaptive") }
internal data class DisplaySample(val timing:RenderTiming.Sample,val preset:Latency,val leadMs:Double,
                                  val drops:Long,val host:HostSample?,val temporary:Boolean=false)
internal data class HostSample(val sent:Double,val captured:Double,val encodeMs:Double,val sendMs:Double,
                               val mbps:Double,val dropped:Int,val encoder:String) {
    companion object {
        fun parse(data:ByteArray):HostSample {
            require(data.size==28) { "Invalid host statistics" }
            val b=ByteBuffer.wrap(data).order(ByteOrder.LITTLE_ENDIAN)
            fun metric()=b.int.also { require(it>=0) }/1000.0
            return HostSample(metric(),metric(),metric(),metric(),metric(),b.int.also { require(it>=0) },
                when(b.int){1->"NVENC P1";2->"NVENC P3";3->"Intel";4->"AMD";else->"HEVC"})
        }
    }
}

internal class VideoClient(private val surface: Surface, private val profile: StreamProfile, private val token: String,
                  private val files: File, private val status: (String, Boolean) -> Unit, private val onSample: (DisplaySample) -> Unit, private val overrideLatency:Latency?,
                  private val usbConnection:StreamConnection?=null,
                  private val onDecoderPreparing: () -> Unit, private val onModeFailure:(String,Boolean)->Unit,
                  private val appContext:android.content.Context?=null,
                  private val quickPreset:Int=0, private val supportedRate:Int=60, private val rateMask:Int=0,
                  private val displayRequest:Long=0,
                  private val onDisplay:(DisplayControls?)->Unit={},
                  private val onControls:(Int,Boolean,Boolean,Long)->Unit={_,_,_,_->},
                  private val onUsbStop:()->Unit={status("PC stopped the display.",false)}) {
    @Volatile private var running = true
    @Volatile private var firstRenderNs = Long.MAX_VALUE
    @Volatile private var socket: Socket? = null
    @Volatile private var activeConnection:StreamConnection?=null
    @Volatile private var touchSender:TouchSender?=null
    @Volatile private var hostTouch=false
    private val thread = Thread({ receive() }, "addi-video-receive")
    private var usbCloseThread:Thread?=null
    fun start() = thread.start()
    fun stop() { running = false; touchSender?.finish(); closeTransport() }
    fun touch(event:MotionEvent,width:Int,height:Int)=hostTouch && touchSender?.touch(event,width,height)==true
    fun cancelTouch(){touchSender?.cancel()}
    fun confirmTouch(revision:Long){touchSender?.confirmMode(revision)}
    fun requestTouch(mode:Int) = touchSender?.requestMode(mode) == true
    fun awaitStop() { if(thread.isAlive) thread.join(5000);check(!thread.isAlive){"Previous stream is still stopping. Try reconnecting."} }
    private fun closeTransport():Thread? {
        if(usbConnection?.name=="usb-accessory"){
            // The USB STOP follows any in-flight touch write. Keep this off the UI
            // thread and drop the descriptor if a stalled write prevents STOP.
            return synchronized(this){
                usbCloseThread ?: Thread({
                    val deadline=usbCloseDeadline.schedule({ usbConnection.abort() },1500,TimeUnit.MILLISECONDS)
                    try {usbConnection.close()} finally {deadline.cancel(false)}
                },"addi-usb-stop").also {usbCloseThread=it;it.start()}
            }
        }
        try { (activeConnection?:usbConnection)?.close() } catch (_: Exception) {}
        try { socket?.close() } catch (_: Exception) {}
        return null
    }
    private fun hello(): ByteArray {
        require(token.length == 32 && token.all { it in "0123456789abcdefABCDEF" }) { "Start the connection from PC first" }
        val b = ByteBuffer.allocate(48).order(ByteOrder.LITTLE_ENDIAN)
        b.put(token.toByteArray(Charsets.US_ASCII)).putInt(profile.nativeWidth).putInt(profile.nativeHeight).putInt(profile.divisor).putInt(profile.fps)
        val features=StreamWire.NATIVE_TOUCH or StreamWire.METRICS or StreamWire.RENDER_FEEDBACK or
            StreamWire.PIPELINE or StreamWire.TEMPORARY_MODE or
            StreamWire.QUICK_PRESETS or (quickPreset shl 10) or
            ((if (profile.automatic) 7 else supportedRate / 30) shl 13) or (BuildConfig.VERSION_CODE shl 16) or
            (if(usbConnection?.name=="wifi-tls") StreamWire.WIFI_FEEDBACK else 0)
        return StreamWire.encode(1,0,1,1,b.array(),(features.toLong() and 0xffffffffL) or StreamWire.LIVE_TOUCH_HELLO or
            StreamWire.TOUCH_ACK_HELLO or DisplayControls.HELLO or displayRequest or (rateMask.toLong() shl 56))
    }
    private fun writeDiagnostic(name:String,data:JSONObject) {
        try { File(files,name).writeText(data.toString(2)) }
        catch(e:java.io.IOException) { android.util.Log.w("addiDisplay","Could not save stream diagnostics",e) }
    }
    private fun receive() {
        var codec: MediaCodec? = null
        var drain: Thread? = null
        var renderCallbacks:HandlerThread? = null
        var feedbackWorker:ScheduledThreadPoolExecutor? = null
        val decoded = AtomicLong(0)
        val latestQueuedPts=AtomicLong(0)
        val scheduleLeadTotal=AtomicLong(0)
        val scheduleLeadMax=AtomicLong(0)
        val host=java.util.concurrent.atomic.AtomicReference<HostSample?>(null)
        val readyDelayTotal=AtomicLong(0)
        val readyDelayMax=AtomicLong(0)
        val decoderQueueMax=AtomicLong(0)
        // Bound compressed input accepted by the codec, rather than dropping
        // reference packets or merely moving a large queue into the decoder.
        val decoderCredits=if(usbConnection?.name=="wifi-tls")Semaphore(4) else null
        val decoderInputMax=AtomicLong(0)
        val inFlight=AtomicLong()
        val recentQueue=AtomicLong()
        val recentAge=AtomicLong()
        val recentInputWait=AtomicLong()
        val firstVideo=AtomicLong()
        val arrivalDelayTotal=AtomicLong()
        val arrivalDelayMax=AtomicLong()
        val recentArrivalDelay=AtomicLong(0)
        val received = AtomicLong()
        var start = System.nanoTime()
        var codecName = ""
        var failureMessage = ""
        val drainFailure = java.util.concurrent.atomic.AtomicReference<Throwable?>(null)
        try {
            if(!running)return
            File(files,"stream-stats.json").delete()
            val connection=usbConnection ?: Socket().let { tcp->
                socket=tcp;tcp.tcpNoDelay=true;tcp.soTimeout=10000;tcp.connect(InetSocketAddress("127.0.0.1",27183),5000)
                StreamConnection(DataInputStream(tcp.getInputStream()),tcp.getOutputStream(),"adb"){tcp.close()}
            }
            activeConnection=connection
            val helloNs=System.nanoTime()
            connection.write(hello())
            val input=connection.input
            val reader=StreamWire.Reader(input)
            var config = reader.read()
            // The PC may repeat the same USB prelude while Android is waiting
            // for permission. Only skip retries for this exact handshake.
            var repeats = 0
            while (connection.name == "usb-accessory" && config.type == 1 && config.session == 0L &&
                config.length == 40 && repeats < 12 &&
                String(config.payload, 0, 32, Charsets.US_ASCII) == token) {
                config = reader.read()
                repeats++
            }
            val configNs=System.nanoTime()
            if(config.type == 10) error("PC: " + config.payload.toString(Charsets.UTF_8).take(1024))
            require(config.type == 6 && config.session != 0L && config.generation > 0 && config.payload.size >= 20) { "Missing video configuration" }
            val b = ByteBuffer.wrap(config.payload).order(ByteOrder.LITTLE_ENDIAN)
            require(b.int == 1) { "Unsupported codec" }
            val width = b.int; val height = b.int; val fps = b.int; val csdSize = b.int
            val extensionSize=b.remaining().toLong()-csdSize
            require(width == profile.width && height == profile.height && fps == profile.fps && csdSize > 0 &&
                (extensionSize==0L||extensionSize==4L||extensionSize==12L)) { "Unexpected stream mode" }
            val csd = ByteArray(csdSize); b.get(csd)
            val features=if(b.remaining()>=4) b.int else 0
            val shared=features and DisplayControls.CONFIG != 0
            require(b.remaining()==(if(shared) 8 else 0)) { "Invalid display controls" }
            val touchEnabled=features and StreamWire.NATIVE_TOUCH != 0
            val temporaryMode=features and StreamWire.TEMPORARY_MODE != 0
            val liveTouch=touchEnabled && features and StreamWire.LIVE_TOUCH_CONFIG != 0
            val touchAck=liveTouch && features and StreamWire.TOUCH_ACK_CONFIG != 0
            val quickControls=!temporaryMode && features and StreamWire.QUICK_PRESETS != 0
            hostTouch=touchEnabled && !liveTouch
            val detailed=features and StreamWire.METRICS != 0
            val renderFeedback=detailed && features and StreamWire.RENDER_FEEDBACK != 0
            val usb=connection.name=="usb-accessory"
            val pipeline=renderFeedback && features and StreamWire.PIPELINE != 0
            val feedbackEnabled=detailed || (connection.name=="wifi-tls" && features and StreamWire.WIFI_FEEDBACK != 0)
            val preset=overrideLatency?.takeUnless { shared } ?: when {
                renderFeedback && features and StreamWire.ADAPTIVE != 0 -> Latency.ADAPTIVE
                detailed && features and StreamWire.FAST != 0 -> Latency.FAST
                detailed && features and StreamWire.SMOOTH != 0 -> Latency.SMOOTH
                else -> Latency.BALANCED
            }
            onDisplay(if (shared) DisplayControls.read(b, preset) else null)
            onControls(if (hostTouch) 1 else 0, false, quickControls, 0)
            val presentation=PresentationClock(profile.fps, connection.name=="usb-accessory",preset.ordinal)
            val rendered=RenderTiming(presentation.periodNs)
            if (running) onDecoderPreparing()
            val preparing=System.nanoTime()
            val candidates = CapabilityProbe.hevcDecoders
            if(candidates.isEmpty()) {
                failureMessage="No hardware HEVC decoder found"
                if(running)onModeFailure(failureMessage,false)
                return
            }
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
            val decoder=selectedDecoder
            if(decoder==null) {
                failureMessage="Decoder could not start this target. " + failures.lastOrNull()
                if(running)onModeFailure(failureMessage,true)
                return
            }
            codec=decoder
            val decoderStartNs=System.nanoTime()-preparing
            renderCallbacks=HandlerThread("addi-render-timing",Process.THREAD_PRIORITY_DISPLAY).also { it.start() }
            decoder.setOnFrameRenderedListener({_,pts,nanoTime->
                rendered.record(pts,nanoTime)
                if(firstRenderNs==Long.MAX_VALUE && nanoTime>0)firstRenderNs=nanoTime
            },Handler(renderCallbacks.looper))
            start = System.nanoTime()
            drain = Thread({
                try {
                    Process.setThreadPriority(Process.THREAD_PRIORITY_DISPLAY)
                    val info = MediaCodec.BufferInfo()
                    while (running) {
                        val index = decoder.dequeueOutputBuffer(info,10000)
                        if (index >= 0) {
                            try {
                                val ready=System.nanoTime()
                                val age=maxOf(0L,latestQueuedPts.get()-info.presentationTimeUs)
                                decoderQueueMax.accumulateAndGet(age,::maxOf)
                                if(usb || pipeline){
                                    inFlight.decrementAndGet()
                                    recentAge.accumulateAndGet(age,::maxOf)
                                }
                                val target=presentation.schedule(info.presentationTimeUs,ready,latestQueuedPts.get())
                                if(target==PresentationClock.DROP){decoder.releaseOutputBuffer(index,false);continue}
                                val readyDelay=presentation.relativeDelayNs(info.presentationTimeUs,ready)
                                readyDelayTotal.addAndGet(readyDelay);readyDelayMax.accumulateAndGet(readyDelay,::maxOf)
                                // Bound scheduled lead to the clock's presentation budget. Never wait on
                                // the UI thread or retain an unbounded queue of decoded images.
                                while(running){
                                    val wait=target-System.nanoTime()-presentation.leadNs
                                    if(wait<=0)break
                                    LockSupport.parkNanos(minOf(wait,2_000_000L))
                                }
                                if(!running){decoder.releaseOutputBuffer(index,false);break}
                                val lead=maxOf(0L,target-System.nanoTime())
                                scheduleLeadTotal.addAndGet(lead);scheduleLeadMax.accumulateAndGet(lead,::maxOf)
                                rendered.ready(info.presentationTimeUs,ready)
                                decoder.releaseOutputBuffer(index,target)
                                decoded.incrementAndGet()
                            } finally { decoderCredits?.release() }
                        }
                    }
                } catch (e: Exception) { if (running) { drainFailure.set(e); touchSender?.finish(); closeTransport() } }
            },"addi-video-output").also { it.start() }
            if(pipeline && running)connection.write(StreamWire.encode(2,config.session,1,config.generation,byteArrayOf()))
            if(running && touchEnabled)touchSender=TouchSender(connection,config.session,config.generation)
            status("Connected via ${when(connection.name){"usb-accessory"->"USB accessory";"wifi-tls"->"Wi-Fi (encrypted)";else->"ADB"}}: ${profile.label}",true)
            rendered.sample(System.nanoTime())
            fun writeReport(sample:RenderTiming.Sample) {
                val count=received.get()
                val elapsed = (System.nanoTime()-start)/1e9
                val report = JSONObject().put("profile",profile.id).put("codec",codecName).put("received",count)
                    .put("transport",connection.name)
                    .put("outputBuffersReleased",decoded.get()).put("elapsedSeconds",elapsed).put("averageOutputFps",decoded.get()/elapsed)
                    .put("presentation",rendered.snapshot()
                        .put("preset",preset.label).put("p95Ms",sample.p95Us/1000.0).put("p99Ms",sample.p99Us/1000.0)
                        .put("decodeToRenderMs",sample.decodeToRenderMs)
                        .put("scheduler",when {
                            preset!=Latency.ADAPTIVE -> "pts-grid-v3"
                            usb -> "adaptive-v2"
                            else -> "adaptive-v1"
                        })
                        .put("startupCatchupDrops",presentation.startupCatchupDrops)
                        .put("backlogRecoveries",presentation.backlogRecoveries)
                        .put("decoderStartMs",decoderStartNs/1e6)
                        .put("firstRenderMs",if(sample.firstNs>0)(sample.firstNs-helloNs)/1e6 else JSONObject.NULL)
                        .put("targetLeadMs",presentation.leadNs/1e6)
                        .put("meanScheduledLeadMs",scheduleLeadTotal.get()/maxOf(1L,decoded.get())/1e6)
                        .put("maxScheduledLeadMs",scheduleLeadMax.get()/1e6)
                        .put("meanReadyDelayAboveBestArrivalMs",readyDelayTotal.get()/maxOf(1L,decoded.get())/1e6)
                        .put("maxReadyDelayAboveBestArrivalMs",readyDelayMax.get()/1e6)
                        .put("meanArrivalDelayAboveBestMs",arrivalDelayTotal.get()/maxOf(1L,count)/1e6)
                        .put("maxArrivalDelayAboveBestMs",arrivalDelayMax.get()/1e6)
                        .put("maxDecoderQueuedPtsMs",decoderQueueMax.get()/1000.0)
                        .put("decoderInputLimitFrames",if(decoderCredits!=null)4 else JSONObject.NULL)
                        .put("maxDecoderInputsInFlight",decoderInputMax.get())
                        .put("lateDrops",presentation.lateDrops).put("backlogDrops",presentation.backlogDrops)
                        .put("duplicateDrops",presentation.duplicateDrops).put("clockResets",presentation.resets))
                    .put("note","Scheduled decoder outputs and rendered callbacks; compositor presentation/optical scanout are separate measurements.")
                writeDiagnostic("stream-stats.json",report)
            }
            var feedbackSequence=0
            feedbackWorker=ScheduledThreadPoolExecutor(1){work->Thread(work,"addi-stream-metrics").apply {isDaemon=true}}.also { worker->
                worker.scheduleWithFixedDelay({
                    if(running){
                        val sample=rendered.sample(System.nanoTime())
                        onSample(DisplaySample(sample,preset,presentation.leadNs/1e6,
                            presentation.lateDrops+presentation.backlogDrops+presentation.duplicateDrops,host.get(),
                            features and StreamWire.TEMPORARY_MODE != 0))
                        if(feedbackEnabled)try {
                            val stages=if(pipeline)StreamWire.Pipeline(
                                helloNs,configNs,decoderStartNs,firstVideo.get(),recentQueue.getAndSet(inFlight.get()),
                                recentAge.getAndSet(0),recentInputWait.getAndSet(0),
                                runCatching { appContext?.getSystemService(android.os.PowerManager::class.java)
                                    ?.currentThermalStatus }.getOrNull() ?: -1,
                                runCatching { appContext?.getSystemService(android.os.BatteryManager::class.java)
                                    ?.getIntProperty(android.os.BatteryManager.BATTERY_PROPERTY_CURRENT_NOW) }.getOrNull() ?: Int.MIN_VALUE
                            ) else null
                            connection.write(StreamWire.feedback(config.session,++feedbackSequence,config.generation,
                                sample,recentArrivalDelay.getAndSet(0),detailed,renderFeedback,presentation,preset,stages))
                        } catch(error:Exception){if(running) android.util.Log.w("addiDisplay","Metrics upload failed",error)}
                        if(running)writeReport(sample)
                    }
                },1,1,TimeUnit.SECONDS)
            }
            var sequence = config.sequence
            while (running) {
                val packet = reader.read()
                // A drain failure closes the transport. Keep the codec error even
                // when USB answers that shutdown with a normal STOP packet.
                drainFailure.get()?.let { throw IllegalStateException("Decoder stopped",it) }
                if(packet.type==11){
                    if(usb && packet.isHostStop()) onUsbStop()
                    else status("PC stopped the display.",false)
                    break
                }
                if(packet.type == 10) error("PC: " + packet.payload.toString(Charsets.UTF_8).take(1024))
                require(packet.session == config.session && packet.generation == config.generation && packet.sequence > sequence) { "Stale stream packet" }
                sequence = packet.sequence
                if (packet.type == 2 && liveTouch) {
                    require(packet.length == 1 && packet.payload[0].toInt() in 0..(if(shared) 3 else 1))
                    val mode = packet.payload[0].toInt()
                    hostTouch = mode and 1 != 0
                    if(touchAck) require(packet.pts in 1..(1L shl 30)) { "Invalid touch revision" }
                    onControls(mode, shared, quickControls, if(touchAck) packet.pts else 0)
                    continue
                }
                if (packet.type == 5) continue
                if (packet.type == 9 && detailed) {
                    require(packet.pts==0L) { "Invalid host statistics timestamp" }
                    host.set(HostSample.parse(packet.payload))
                    continue
                }
                require(packet.type == 7 && packet.length>0) { "Unexpected video message" }
                val arrived=System.nanoTime()
                if(pipeline)firstVideo.compareAndSet(0,arrived)
                presentation.noteArrival(packet.pts,arrived)
                val arrivalDelay=presentation.relativeDelayNs(packet.pts,arrived)
                arrivalDelayTotal.addAndGet(arrivalDelay);arrivalDelayMax.accumulateAndGet(arrivalDelay,::maxOf)
                if(feedbackEnabled)recentArrivalDelay.accumulateAndGet(arrivalDelay,::maxOf)
                if(decoderCredits!=null){
                    while(running&&!decoderCredits.tryAcquire(10,TimeUnit.MILLISECONDS)){
                        drainFailure.get()?.let {throw IllegalStateException("Decoder stopped",it)}
                    }
                    if(!running)break
                    decoderInputMax.accumulateAndGet((4-decoderCredits.availablePermits()).toLong(),::maxOf)
                }
                var queued=false
                try {
                    var index = -1
                    while (running && index < 0) { drainFailure.get()?.let { throw IllegalStateException("Decoder stopped",it) }; index = decoder.dequeueInputBuffer(10000) }
                    if (!running) break
                    val buffer = decoder.getInputBuffer(index) ?: error("No decoder input buffer")
                    require(buffer.capacity() >= packet.length) { "Frame larger than decoder input buffer" }
                    buffer.clear(); buffer.put(packet.payload,0,packet.length)
                    if(usb || pipeline){
                        val depth=inFlight.incrementAndGet()
                        decoderInputMax.accumulateAndGet(depth,::maxOf)
                        recentQueue.accumulateAndGet(depth,::maxOf)
                        recentInputWait.accumulateAndGet(System.nanoTime()-arrived,::maxOf)
                    }
                    decoder.queueInputBuffer(index,0,packet.length,packet.pts,0)
                    queued=true
                    latestQueuedPts.set(packet.pts)
                } finally { if(!queued)decoderCredits?.release() }
                received.incrementAndGet()
            }
        } catch (e: Exception) {
            if(running){
                val failure=drainFailure.get() ?: e
                failureMessage=if(failure is java.io.EOFException) "PC closed the connection. Reconnect or restart the host."
                    else failure.message ?: failure.toString()
                // Some decoders accept configure/start, then fail on the first
                // input or output. Link interruptions keep their normal retry.
                if(failure is MediaCodec.CodecException && firstRenderNs>System.nanoTime() && surface.isValid){
                    failureMessage="Decoder could not start this target. $failureMessage"
                    onModeFailure(failureMessage,true)
                } else status("Connection stopped: $failureMessage",false)
            }
        }
        finally {
            running = false
            feedbackWorker?.shutdownNow()
            val sender=touchSender
            touchSender=null
            sender?.finish()
            val closer=closeTransport()
            closer?.join(2500)
            sender?.awaitStop()
            drain?.join(2000)
            try { codec?.stop() } catch (_: Exception) {}
            try { codec?.release() } catch (_: Exception) {}
            renderCallbacks?.quitSafely()
            renderCallbacks?.join(2000)
            val elapsed=(System.nanoTime()-start)/1e9
            writeDiagnostic("stream-result.json",JSONObject().put("profile",profile.id).put("codec",codecName)
                .put("transport",usbConnection?.name ?: "adb")
                .put("received",received.get()).put("outputBuffersReleased",decoded.get()).put("elapsedSeconds",elapsed)
                .put("averageOutputFps",if(elapsed>0)decoded.get()/elapsed else 0).put("error",failureMessage))
        }
    }
    private companion object {
        val usbCloseDeadline=ScheduledThreadPoolExecutor(1){work->Thread(work,"addi-usb-stop-deadline").apply {isDaemon=true}}
            .apply {removeOnCancelPolicy=true}
    }
}
