package dev.addidisplay

import org.json.JSONObject

/** Callback timestamps, rather than callback delivery times (which may be batched). */
internal class RenderTiming(private val periodNs:Long) {
    private var count=0L
    private var first=0L
    private var last=0L
    // A codec can report timestamps ahead of the sampling instant. Keep a
    // bounded history so the host only acknowledges an elapsed timestamp.
    private val matchedPts=LongArray(32)
    private val matchedAt=LongArray(32)
    private var matched=0
    private var acknowledgedAt=0L
    private var longIntervals=0L
    private var maxInterval=0L
    private var windowCount=0L
    private var windowStart=System.nanoTime()
    private var windowGap=0L
    private val intervals=IntArray(256)
    private var intervalCount=0
    private val readyPts=LongArray(64) { Long.MIN_VALUE }
    private val readyAt=LongArray(64)
    private var delayTotal=0L
    private var delayCount=0
    private fun slot(pts:Long)=(((pts*1000+periodNs/2)/periodNs) and 63L).toInt()
    @Synchronized fun ready(pts:Long,time:Long) {
        val i=slot(pts)
        readyPts[i]=pts
        readyAt[i]=time
    }
    @Synchronized fun record(pts:Long,nanoTime:Long) {
        if(nanoTime<=last)return
        val i=slot(pts)
        if(readyPts[i]==pts && nanoTime>=readyAt[i]){
            matchedPts[matched]=pts
            matchedAt[matched]=nanoTime
            matched=(matched+1)%matchedAt.size
            delayTotal+=nanoTime-readyAt[i]
            delayCount++
            readyPts[i]=Long.MIN_VALUE
        }
        if(first==0L)first=nanoTime
        if(last!=0L){
            val interval=nanoTime-last
            if(intervalCount<intervals.size)intervals[intervalCount++]=(interval/1000).coerceAtMost(10_000_000).toInt()
            if(interval>periodNs*3/2)longIntervals++
            maxInterval=maxOf(maxInterval,interval)
            windowGap=maxOf(windowGap,interval)
        }
        last=nanoTime;count++
    }
    data class Sample(val fps:Double,val gapNs:Long,val p95Us:Int,val p99Us:Int,val decodeToRenderMs:Double?,
                      val renderedPtsUs:Long,val renderedAtNs:Long,val firstNs:Long,val missed:Long,val windowNs:Long)
    @Synchronized fun sample(now:Long):Sample {
        val duration=maxOf(1L,now-windowStart)
        val fps=(count-windowCount)*1e9/duration
        val gap=if(last==0L) windowGap else maxOf(windowGap,now-last)
        windowCount=count
        windowStart=now
        windowGap=0L
        intervals.sort(0,intervalCount)
        fun percentile(percent:Int)=if(intervalCount==0)0 else intervals[(intervalCount*percent-1)/100]
        var pts=-1L
        for (n in 1..matchedAt.size) {
            val i=(matched+matchedAt.size-n)%matchedAt.size
            val at=matchedAt[i]
            if(at<=acknowledgedAt)break
            if(at<now){
                acknowledgedAt=at
                pts=matchedPts[i]
                break
            }
        }
        val result=Sample(fps,gap,percentile(95),percentile(99),if(delayCount>0)delayTotal/1e6/delayCount else null,
            pts,acknowledgedAt,if(first<=now)first else 0L,longIntervals,duration)
        intervalCount=0
        delayCount=0
        delayTotal=0
        return result
    }
    @Synchronized fun snapshot()=JSONObject()
        .put("renderedCallbackFrames",count)
        .put("renderedCallbackFps",if(last>first)(count-1)*1e9/(last-first) else 0.0)
        .put("renderedIntervalsOver1_5x",longIntervals)
        .put("maxRenderedIntervalMs",maxInterval/1e6)
}
