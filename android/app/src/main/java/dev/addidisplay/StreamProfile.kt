package dev.addidisplay

import android.content.Context
import android.hardware.display.DisplayManager

// Legacy wire IDs 1, 2 and 4 are retained. Other IDs encode a percentage or a 16:9 height.
data class StreamProfile(val nativeWidth:Int, val nativeHeight:Int, val divisor:Int, val fps:Int,
                         val automatic:Boolean = false) {
    private val percent get() = if (divisor <= 4) 100 / divisor else divisor
    val width get() = if (divisor >= 720) divisor * 16 / 9 else (nativeWidth * percent / 100) and -2
    val height get() = if (divisor >= 720) divisor else (nativeHeight * percent / 100) and -2
    val resolution get() = keys.getValue(divisor)
    val target get() = if (automatic) 0 else fps
    val id get() = "$resolution$fps"
    val sizeLabel get() = names.getValue(divisor) + " ($width × $height)" +
        if (width > nativeWidth || height > nativeHeight) " · Above native" else ""
    val label get() = "$sizeLabel · " + (if (automatic) "Auto · " else "") + "$fps FPS"
    override fun toString() = label
    companion object {
        val rates = listOf(30,40,45,60,72,90,120,144,165)
        val targets = rates + 0
        val keys = linkedMapOf(1 to "native",85 to "scale85",75 to "scale75",67 to "scale67",
            2 to "half",4 to "quarter",720 to "hd",1080 to "fhd",1440 to "qhd",2160 to "uhd")
        val names = mapOf(1 to "Native",85 to "85%",75 to "75%",67 to "67%",2 to "Half",4 to "Quarter",
            720 to "720p HD",1080 to "1080p Full HD",1440 to "1440p QHD",2160 to "4K UHD")
        val divisors = keys.keys.toList()
        fun nativeSize(context:Context):Pair<Int,Int> {
            val display=context.getSystemService(DisplayManager::class.java).getDisplay(0)
            val mode=display.supportedModes.maxBy { it.physicalWidth.toLong()*it.physicalHeight }
            return maxOf(mode.physicalWidth,mode.physicalHeight) to minOf(mode.physicalWidth,mode.physicalHeight)
        }
        fun create(context:Context,resolution:String?,fps:Int):StreamProfile {
            val (w,h)=nativeSize(context)
            val scale = keys.entries.firstOrNull { it.value == resolution }?.key ?: 1
            return StreamProfile(w,h,scale,fps.takeIf { it in rates } ?: 60, fps == 0)
        }
        fun presets(context:Context)=divisors.flatMap { scale -> rates.map { rate ->
            val(w,h)=nativeSize(context);StreamProfile(w,h,scale,rate)
        } }
    }
}

/** Use the panel modes at native size, even when power saving has temporarily selected 60 Hz. */
internal class DeviceModes(context: Context) {
    private val display = context.getSystemService(DisplayManager::class.java).getDisplay(0)
    private val size = StreamProfile.nativeSize(context)
    private val refresh = display.supportedModes.filter {
        maxOf(it.physicalWidth,it.physicalHeight) == size.first && minOf(it.physicalWidth,it.physicalHeight) == size.second
    }.map { Math.round(it.refreshRate) }
    val panel = StreamProfile.rates.filter { fps ->
        refresh.any { hz -> hz >= fps && (fps == 30 || fps == 60 || hz % fps == 0) }
    }.ifEmpty { listOf(30) }
    val mask = StreamProfile.rates.drop(1).foldIndexed(0) { i, bits, fps ->
        if (fps in panel) bits or (1 shl i) else bits
    }
    private val decoders = CapabilityProbe.hevcDecoders.mapNotNull {
        runCatching { it.getCapabilitiesForType("video/hevc").videoCapabilities }.getOrNull()
    }
    private val supported = StreamProfile.divisors.associateWith { scale ->
        val mode = StreamProfile(size.first, size.second, scale, 60)
        panel.filter { fps -> decoders.any { video ->
            runCatching { video.areSizeAndRateSupported(mode.width, mode.height, fps.toDouble()) }.getOrDefault(false)
        } }
    }
    // Vendor declarations are advisory for manual targets. Never remove a working native mode.
    fun rates(scale: Int) = if (scale >= 720) supported.getValue(scale) else panel
    val scales = StreamProfile.divisors.filter { rates(it).isNotEmpty() }
    fun automatic(scale: Int): Int {
        val choices = supported.getValue(scale).ifEmpty { panel.filter { it <= 60 } }
        // The common Windows driver supports up to 120 Hz. Higher modes require manual opt-in.
        return choices.lastOrNull { it in listOf(30,60,90,120) } ?: 30
    }
    fun resolve(profile: StreamProfile, scale: Int, target: Int): StreamProfile {
        val selected = if (scale in scales) scale else 1
        val rate = if (target == 0) automatic(selected) else rates(selected).lastOrNull { it <= target } ?: 30
        return profile.copy(divisor = selected, fps = rate, automatic = target == 0)
    }
}
