package dev.addidisplay

import android.content.Context
import android.hardware.display.DisplayManager

data class StreamProfile(val nativeWidth:Int,val nativeHeight:Int,val divisor:Int,val fps:Int) {
    val width:Int get()=(nativeWidth/divisor) and -2
    val height:Int get()=(nativeHeight/divisor) and -2
    val resolution:String get()=when(divisor){2->"half";4->"quarter";else->"native"}
    val id:String get()="$resolution$fps"
    val label:String get()="${resolution.replaceFirstChar { it.uppercase() }} · $width × $height · $fps fps"
    override fun toString()=label
    companion object {
        val rates=listOf(60,90,120)
        val divisors=listOf(1,2,4)
        fun nativeSize(context:Context):Pair<Int,Int> {
            val display=context.getSystemService(DisplayManager::class.java).getDisplay(0)
            val mode=display.supportedModes.maxBy { it.physicalWidth.toLong()*it.physicalHeight }
            return maxOf(mode.physicalWidth,mode.physicalHeight) to minOf(mode.physicalWidth,mode.physicalHeight)
        }
        fun create(context:Context,resolution:String?,fps:Int):StreamProfile {
            val (w,h)=nativeSize(context)
            return StreamProfile(w,h,when(resolution){"half"->2;"quarter"->4;else->1},fps.takeIf { it in rates } ?: 60)
        }
        fun presets(context:Context)=divisors.flatMap { scale -> rates.map { rate ->
            val(w,h)=nativeSize(context);StreamProfile(w,h,scale,rate)
        } }
    }
}
