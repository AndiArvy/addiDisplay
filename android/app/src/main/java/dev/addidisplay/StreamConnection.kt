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
                        val length:Int=payload.size)
object StreamWire {
    const val NATIVE_TOUCH = 1
    const val WIFI_FEEDBACK = 2
    const val METRICS = 4
    const val FAST = 8
    const val SMOOTH = 16
    const val RENDER_FEEDBACK = 32
    const val ADAPTIVE = 64
    fun encode(type:Int,session:Long,sequence:Int,generation:Int,payload:ByteArray,helloFeatures:Long=0) =
        ByteBuffer.allocate(40+payload.size).order(ByteOrder.LITTLE_ENDIAN).apply {
            putInt(0x31494441);putShort(1);putShort(type.toShort());putInt(payload.size);putInt(0)
            putLong(session);putInt(sequence);putInt(generation);putLong(helloFeatures);put(payload)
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
    internal fun feedback(session:Long,sequence:Int,generation:Int,sample:RenderTiming.Sample,arrivalDelayNs:Long,
                          detailed:Boolean,renderFeedback:Boolean,clock:PresentationClock,preset:Latency):ByteArray {
        val data=ByteBuffer.allocate(if(renderFeedback)44 else if(detailed)32 else 12).order(ByteOrder.LITTLE_ENDIAN)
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
                require(divisor in StreamProfile.divisors&&fps in StreamProfile.rates){"Invalid USB stream target"}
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
