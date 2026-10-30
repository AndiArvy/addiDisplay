package dev.addidisplay

import org.json.JSONObject

/** Callback timestamps, rather than callback delivery times (which may be batched). */
internal class RenderTiming(private val periodNs:Long) {
    private var count=0L
    private var first=0L
    private var last=0L
    private var longIntervals=0L
    private var maxInterval=0L
    @Synchronized fun record(nanoTime:Long) {
        if(nanoTime<=last)return
        if(first==0L)first=nanoTime
        if(last!=0L){
            val interval=nanoTime-last
            if(interval>periodNs*3/2)longIntervals++
            maxInterval=maxOf(maxInterval,interval)
        }
        last=nanoTime;count++
    }
    @Synchronized fun snapshot()=JSONObject()
        .put("renderedCallbackFrames",count)
        .put("renderedCallbackFps",if(last>first)(count-1)*1e9/(last-first) else 0.0)
        .put("renderedIntervalsOver1_5x",longIntervals)
        .put("maxRenderedIntervalMs",maxInterval/1e6)
}
