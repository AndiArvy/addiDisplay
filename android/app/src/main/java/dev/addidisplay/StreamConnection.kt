package dev.addidisplay

import android.hardware.usb.UsbAccessory
import android.hardware.usb.UsbManager
import android.os.ParcelFileDescriptor
import java.io.Closeable
import java.io.DataInputStream
import java.io.FileInputStream
import java.io.FileOutputStream
import java.io.OutputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.concurrent.atomic.AtomicBoolean

data class StreamPacket(val type:Int,val session:Long,val sequence:Long,val generation:Int,val pts:Long,val payload:ByteArray,
                        val length:Int=payload.size) {
    // Windows ends a completed USB session before opening the next one.
    // A truncated stream or a different control packet must keep retry backoff.
    fun isHostStop() = type == 11 && length == 0 && session == 0L && sequence == 0L && generation == 1 && pts == 0L
}
object StreamWire {
    const val NATIVE_TOUCH = 1
    const val WIFI_FEEDBACK = 2
    const val METRICS = 4
    const val FAST = 8
    const val SMOOTH = 16
    const val RENDER_FEEDBACK = 32
    const val ADAPTIVE = 64
    const val PIPELINE = 128
    const val TEMPORARY_MODE = 256
    const val QUICK_PRESETS = 512
    const val LIVE_TOUCH_CONFIG = 1024
    const val LIVE_TOUCH_HELLO = 1L shl 32
    const val TOUCH_ACK_HELLO = 1L shl 55
    const val TOUCH_ACK_CONFIG = 1 shl 12
    fun encode(type:Int,session:Long,sequence:Int,generation:Int,payload:ByteArray,headerValue:Long=0) =
        ByteBuffer.allocate(40+payload.size).order(ByteOrder.LITTLE_ENDIAN).apply {
            putInt(0x31494441);putShort(1);putShort(type.toShort());putInt(payload.size);putInt(0)
            putLong(session);putInt(sequence);putInt(generation);putLong(headerValue);put(payload)
        }.array()
    // Only video borrows storage. Its bytes are copied into MediaCodec before the next read.
    class Reader(private val input:DataInputStream) {
        private val header=ByteArray(40)
        private val video=VideoBuffer()
        fun read():StreamPacket {
            input.readFully(header)
            return parse(input,header,video)
        }
    }
    private fun parse(input:DataInputStream,header:ByteArray,video:VideoBuffer?=null):StreamPacket {
        val b=ByteBuffer.wrap(header).order(ByteOrder.LITTLE_ENDIAN)
        require(b.int==0x31494441&&b.short.toInt()==1){"Invalid stream header"}
        val type=b.short.toInt();val size=b.int;val reserved=b.int
        val session=b.long;val sequence=b.int.toLong() and 0xffffffffL;val generation=b.int;val pts=b.long
        require(type in 1..11&&size in 0..(16*1024*1024)&&reserved==0){"Invalid stream length/type"}
        val payload=if(type==7 && video!=null)video.read(input,size) else ByteArray(size).also { input.readFully(it) }
        return StreamPacket(type,session,sequence,generation,pts,payload,size)
    }
    fun readUsbBoundary(input:DataInputStream):StreamPacket {
        var marker=0
        repeat(2*1024*1024){
            marker=(marker shl 8) or input.readUnsignedByte()
            if(marker==0x41444931){
                val header=ByteArray(40);header[0]=65;header[1]=68;header[2]=73;header[3]=49
                input.readFully(header,4,36)
                try{return parse(input,header)}catch(_:IllegalArgumentException){marker=0}
            }
        }
        error("USB session boundary not found. Reconnect the cable.")
    }
    fun stop()=encode(11,0,2,1,byteArrayOf())
    internal data class Pipeline(val helloNs:Long,val configNs:Long,val decoderStartNs:Long,val firstVideoNs:Long,
                                 val queueFrames:Long,val queueAgeUs:Long,val inputWaitNs:Long,
                                 val thermal:Int=-1,val batteryUa:Int=Int.MIN_VALUE)
    internal fun feedback(session:Long,sequence:Int,generation:Int,sample:RenderTiming.Sample,arrivalDelayNs:Long,
                          detailed:Boolean,renderFeedback:Boolean,clock:PresentationClock,preset:Latency,
                          pipeline:Pipeline?=null):ByteArray {
        require(pipeline==null || (renderFeedback && detailed))
        val data=ByteBuffer.allocate(if(pipeline!=null)104 else if(renderFeedback)44 else if(detailed)32 else 12).order(ByteOrder.LITTLE_ENDIAN)
            .putInt((sample.fps*1000).toInt().coerceIn(0,240000))
            .putInt((arrivalDelayNs/1_000_000L).coerceIn(0L,10000L).toInt())
            .putInt((sample.gapNs/1_000_000L).coerceIn(0L,10000L).toInt())
        if(detailed)data.putInt(sample.p95Us).putInt(sample.p99Us)
            .putInt((clock.lateDrops+clock.backlogDrops+clock.duplicateDrops).coerceAtMost(Int.MAX_VALUE.toLong()).toInt())
            .putInt((clock.leadNs/1000).toInt())
            // Preview 1 rejects unknown preset IDs. Keep the actual lead in its report.
            .putInt(if(!renderFeedback && preset==Latency.ADAPTIVE) Latency.BALANCED.ordinal else preset.ordinal)
        if(renderFeedback){
            val ageUs=(System.nanoTime()-sample.renderedAtNs)/1000
            if(sample.renderedPtsUs>=0 && ageUs in 1L..1_000_000L)
                data.putLong(sample.renderedPtsUs).putInt(ageUs.toInt())
            else data.putLong(0).putInt(0)
        }
        if(pipeline!=null){
            fun field(value:Long){data.putInt(value.coerceIn(0,Int.MAX_VALUE.toLong()).toInt())}
            fun sinceHello(at:Long)=field(if(at==0L)0L else (at-pipeline.helloNs)/1000)
            sinceHello(pipeline.configNs)
            field(pipeline.decoderStartNs/1000)
            sinceHello(pipeline.firstVideoNs)
            sinceHello(sample.firstNs)
            field(sample.gapNs/1000)
            field(((sample.decodeToRenderMs?:0.0)*1000).toLong())
            field(pipeline.queueFrames)
            field(pipeline.queueAgeUs)
            field(clock.resets)
            field(sample.missed)
            field(maxOf(1,sample.windowNs/1000))
            field(pipeline.inputWaitNs/1000)
            // The output thread can discard another frame after the total at offset 20 was sampled.
            field(minOf(clock.startupCatchupDrops,data.getInt(20).toLong()))
            data.putInt(pipeline.thermal).putInt(pipeline.batteryUa)
        }
        return encode(9,session,sequence,generation,data.array())
    }
}
class StreamConnection(val input:DataInputStream,private val output:OutputStream,val name:String,private val closeAction:()->Unit):Closeable {
    private val closed=AtomicBoolean(false)
    fun write(packet:ByteArray)=synchronized(output){
        check(!closed.get()){"Stream is closed"}
        output.write(packet)
        output.flush()
    }
    internal var abort:()->Unit={}
    override fun close(){if(closed.compareAndSet(false,true))closeAction()}
}
class UsbAccessoryLink(manager:UsbManager,val accessory:UsbAccessory):Closeable {
    private val descriptor:ParcelFileDescriptor=manager.openAccessory(accessory) ?: error("Could not open the USB accessory")
    // Each underlying read is exactly 16 KiB. Partial reads of a USB transfer
    // directly from the accessory descriptor would discard its remaining bytes.
    private val input=DataInputStream(UsbPacketInputStream(FileInputStream(descriptor.fileDescriptor)))
    private val output=FileOutputStream(descriptor.fileDescriptor)
    private val closed=AtomicBoolean(false)
    val isOpen get()=!closed.get()
    data class Session(val connection:StreamConnection,val token:String,val profile:StreamProfile)
    fun begin(profile:StreamProfile,selection:UsbProfileSelection):Session {
        check(!closed.get()){ "USB accessory was disconnected" }
        // Preserve the buffered descriptor across reconnects and drain whole old
        // packets until the Windows host announces a new authenticated session.
        repeat(64){
            val packet=StreamWire.readUsbBoundary(input)
            if(packet.type==1&&packet.session==0L&&packet.payload.size==40){
                val b=ByteBuffer.wrap(packet.payload).order(ByteOrder.LITTLE_ENDIAN)
                val tokenBytes=ByteArray(32);b.get(tokenBytes);val token=tokenBytes.toString(Charsets.US_ASCII)
                val divisor=b.int;val fps=b.int
                require(token.length==32&&token.all {it in "0123456789abcdefABCDEF"}){"Invalid USB session token"}
                require(divisor in StreamProfile.divisors&&fps in StreamProfile.targets){"Invalid USB stream target"}
                val target=selection.negotiate(token,divisor,fps)
                val selected=profile.copy(divisor=target[0],fps=target[1])
                val connection=StreamConnection(input,output,"usb-accessory"){
                    if(!closed.get())synchronized(output){try{output.write(StreamWire.stop());output.flush()}catch(_:Exception){}}
                }.also {it.abort={close()}}
                return Session(connection,token,selected)
            }
        }
        error("USB stream did not return to a session boundary. Reconnect the cable.")
    }
    override fun close(){
        if(!closed.compareAndSet(false,true))return
        try{descriptor.close()}catch(_:Exception){}
        try{input.close()}catch(_:Exception){}
        try{output.close()}catch(_:Exception){}
    }
    companion object {
        fun matches(accessory:UsbAccessory)=accessory.manufacturer=="addiDisplay"&&accessory.model=="USB Display"
    }
}
