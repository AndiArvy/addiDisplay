package dev.addidisplay

import android.content.Context
import android.graphics.ImageFormat
import android.media.ImageReader
import android.os.Handler
import android.os.Looper
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicReference

/** Exercise receiver timestamps and all four negotiated feedback layouts. */
object RenderFeedbackTest {
    // Exercise the production transport and hardware decoder with no activity,
    // preference changes or screen capture. This sink cannot measure scanout.
    @JvmStatic fun offscreen(context: Context, token: String, fps: Int): String {
        verify()
        val profile = StreamProfile.create(context, "half", fps)
        val samples = LinkedBlockingQueue<DisplaySample>(8)
        val status = AtomicReference("No decoder sample")
        ImageReader.newInstance(profile.width, profile.height, ImageFormat.PRIVATE, 3).use { sink ->
            sink.setOnImageAvailableListener({ it.acquireLatestImage()?.close() }, Handler(Looper.getMainLooper()))
            val client = VideoClient(sink.surface, profile, token, context.cacheDir,
                { message, _ -> status.set(message) }, { samples.offer(it) }, null,
                onDecoderPreparing = {}, onModeFailure = { message, _ -> status.set(message) })
            client.start()
            try {
                var valid = 0
                repeat(7) {
                    val frame = samples.poll(8, TimeUnit.SECONDS) ?: error(status.get())
                    check(frame.preset == Latency.ADAPTIVE)
                    if (frame.host != null && frame.timing.decodeToRenderMs != null) valid++
                }
                check(valid >= 2) { "Missing host or callback samples ($valid)" }
                return "$valid paired samples at $fps FPS"
            } finally {
                client.stop()
                client.awaitStop()
            }
        }
    }

    @JvmStatic fun verify() {
        val clock = PresentationClock(60, false, 3)
        val timing = RenderTiming(clock.periodNs)
        val now = System.nanoTime()
        // Wrap the ring and simulate callbacks announced before their timestamps.
        for (i in 0L..70L) {
            val pts = i * 1_000_000 / 60
            val at = now + (i - 68) * clock.periodNs - 2_000_000
            timing.ready(pts, at - 20_000_000)
            timing.record(pts, at)
        }
        val sample = timing.sample(now)
        check(sample.renderedPtsUs == 68_000_000L / 60)
        check(sample.decodeToRenderMs == 20.0)
        check(timing.sample(now + 1).renderedPtsUs == -1L)
        check(timing.sample(now + 3 * clock.periodNs).renderedPtsUs == 70_000_000L / 60)

        fun report(detailed: Boolean, render: Boolean, frame: RenderTiming.Sample = sample): ByteBuffer {
            val packet = StreamWire.feedback(42, 1, 1, frame, 0, detailed, render, clock, Latency.ADAPTIVE)
            return ByteBuffer.wrap(packet).order(ByteOrder.LITTLE_ENDIAN)
        }
        check(report(false, false).capacity() == 52)
        val legacy = report(true, false)
        check(legacy.capacity() == 72 && legacy.getInt(68) == 0)
        val ack = report(true, true)
        check(ack.capacity() == 84 && ack.getInt(8) == 44 && ack.getInt(68) == 3)
        check(ack.getLong(72) == sample.renderedPtsUs && ack.getInt(80) in 1..1_000_000)
        val stale = report(true, true, sample.copy(renderedAtNs = now - 2_000_000_000))
        check(stale.getLong(72) == 0L && stale.getInt(80) == 0)
        val stages = StreamWire.Pipeline(now - 2_000_000_000, now - 1_900_000_000, 50_000_000,
            now - 1_800_000_000, 4, 33_333, 500_000, 1, -300_000)
        val usb = ByteBuffer.wrap(StreamWire.feedback(42,1,1,sample,0,true,true,clock,Latency.ADAPTIVE,stages))
            .order(ByteOrder.LITTLE_ENDIAN)
        check(usb.capacity()==144 && usb.getInt(8)==104)
        check(usb.getInt(84)==100_000 && usb.getInt(88)==50_000 && usb.getInt(92)==200_000)
        check(usb.getInt(96)==((sample.firstNs-stages.helloNs)/1000).toInt())
        check(usb.getInt(104)==20_000 && usb.getInt(108)==4 && usb.getInt(112)==33_333)
        check(usb.getInt(128)==500 && usb.getInt(136)==1 && usb.getInt(140)==-300_000)
    }
}
