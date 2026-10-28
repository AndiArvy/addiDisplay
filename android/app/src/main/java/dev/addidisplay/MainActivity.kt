package dev.addidisplay

import android.app.Activity
import android.os.Bundle
import android.view.Choreographer
import android.view.Surface
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import android.view.ViewGroup
import android.view.WindowInsets
import android.view.WindowManager
import android.widget.AdapterView
import android.widget.ArrayAdapter
import android.widget.Button
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.Spinner
import android.widget.TextView
import org.json.JSONObject
import java.io.File
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicInteger

class MainActivity : Activity(), SurfaceHolder.Callback {
    private lateinit var surfaceView: SurfaceView
    private lateinit var status: TextView
    private lateinit var selector: Spinner
    private var profile = StreamProfile.presets.first()
    private val worker = Executors.newSingleThreadExecutor()
    private val generation = AtomicInteger(0)
    private var resumed = false
    private var surfaceReady = false
    private var previousFrame = 0L
    private val intervals = ArrayList<Double>()
    private val frameCallback = object : Choreographer.FrameCallback {
        override fun doFrame(frameTimeNanos: Long) {
            if (!resumed) return
            if (previousFrame != 0L) intervals.add((frameTimeNanos - previousFrame) / 1_000_000.0)
            previousFrame = frameTimeNanos
            if (intervals.size < 300) Choreographer.getInstance().postFrameCallback(this)
            else {
                val sorted = intervals.sorted()
                val timing = JSONObject().put("profile", profile.id).put("samples", sorted.size)
                    .put("medianIntervalMs", sorted[sorted.size / 2])
                    .put("p95IntervalMs", sorted[(sorted.size * 0.95).toInt()])
                    .put("averageCallbackHz", 1000.0 / intervals.average())
                    .put("activeRefreshHz", display?.mode?.refreshRate)
                    .put("note", "UI scheduling only; not measured video decode or scanout.")
                File(filesDir, "display-timing.json").writeText(timing.toString(2))
                File(filesDir, "display-timing-${profile.id}.json").writeText(timing.toString(2))
                android.util.Log.i("addiDisplay", "Display timing: $timing")
            }
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val preferences = getSharedPreferences("settings", MODE_PRIVATE)
        profile = StreamProfile.find(intent.getStringExtra("profile") ?: preferences.getString("profile", null))
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        surfaceView = SurfaceView(this)
        surfaceView.holder.addCallback(this)
        status = TextView(this).apply {
            text = "Checking selected profile..."
            textSize = 18f
            setTextColor(0xffeeeeee.toInt())
            setPadding(24, 16, 24, 16)
        }
        selector = Spinner(this).apply {
            adapter = ArrayAdapter(this@MainActivity, android.R.layout.simple_spinner_dropdown_item, StreamProfile.presets)
            setSelection(StreamProfile.presets.indexOf(profile))
        }
        selector.onItemSelectedListener = object : AdapterView.OnItemSelectedListener {
            override fun onItemSelected(parent: AdapterView<*>?, view: View?, position: Int, id: Long) {
                val next = StreamProfile.presets[position]
                if (next == profile) return
                profile = next
                preferences.edit().putString("profile", next.id).apply()
                applyProfile()
                probe()
            }
            override fun onNothingSelected(parent: AdapterView<*>?) {}
        }
        val check = Button(this).apply { text = "Check selected mode"; setOnClickListener { probe() } }
        val controls = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(0xe6111827.toInt())
            addView(selector); addView(check); addView(status)
        }
        val layout = FrameLayout(this)
        layout.addView(surfaceView, FrameLayout.LayoutParams(-1, -1))
        layout.addView(controls, FrameLayout.LayoutParams(-1, ViewGroup.LayoutParams.WRAP_CONTENT))
        setContentView(layout)
        layout.post { window.insetsController?.hide(WindowInsets.Type.systemBars()); applyProfile() }
    }

    private fun applyProfile() {
        val mode = display?.supportedModes?.filter {
            maxOf(it.physicalWidth, it.physicalHeight) == CapabilityProbe.WIDTH &&
                minOf(it.physicalWidth, it.physicalHeight) == CapabilityProbe.HEIGHT
        }?.minByOrNull { kotlin.math.abs(it.refreshRate - profile.fps) }
        if (mode != null) window.attributes = window.attributes.apply { preferredDisplayModeId = mode.modeId }
        if (surfaceReady) {
            surfaceView.holder.setFixedSize(profile.width, profile.height)
            surfaceView.holder.surface.setFrameRate(profile.fps.toFloat(), Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE,
                Surface.CHANGE_FRAME_RATE_ALWAYS)
        }
        restartTiming()
    }
    private fun restartTiming() {
        Choreographer.getInstance().removeFrameCallback(frameCallback)
        previousFrame = 0
        intervals.clear()
        if (resumed) Choreographer.getInstance().postFrameCallback(frameCallback)
    }
    private fun probe() {
        if (!surfaceReady) return
        val selected = profile
        val request = generation.incrementAndGet()
        val surface = surfaceView.holder.surface
        status.text = "Checking ${selected.label}..."
        worker.execute {
            try {
                if (!surface.isValid) return@execute
                val report = CapabilityProbe.collect(this, surface, selected)
                File(filesDir, "capabilities-${selected.id}.json").writeText(report.toString(2))
                if (generation.get() != request) return@execute
                File(filesDir, "capabilities.json").writeText(report.toString(2))
                val decoders = report.getJSONArray("decoders")
                val lines = ArrayList<String>()
                for (i in 0 until decoders.length()) {
                    val decoder = decoders.getJSONObject(i)
                    if (!decoder.optBoolean("hardwareAccelerated") || decoder.optBoolean("secureRequired")) continue
                    val supported = decoder.optJSONArray("profiles")
                    var available = false
                    if (supported != null) for (j in 0 until supported.length()) {
                        val entry = supported.getJSONObject(j)
                        if (entry.getString("id") == selected.id) available = entry.getBoolean("supported")
                    }
                    lines.add("${decoder.getString("name")}: ${if (available) "supported" else "outside advertised limits"}")
                }
                runOnUiThread {
                    if (!isDestroyed && generation.get() == request) {
                        status.text = "${selected.label}\n\n${lines.joinToString("\n")}\n\n" +
                            "Report saved. Live video and Windows touch are not connected yet."
                        restartTiming()
                    }
                }
                android.util.Log.i("addiDisplay", "Capability report saved: ${selected.id}")
            } catch (e: Exception) {
                File(filesDir, "probe-error.txt").writeText(e.stackTraceToString())
                runOnUiThread { if (!isDestroyed && generation.get() == request) status.text = "Probe failed: $e" }
            }
        }
    }
    override fun onResume() { super.onResume(); resumed = true; restartTiming() }
    override fun onPause() {
        resumed = false
        Choreographer.getInstance().removeFrameCallback(frameCallback)
        super.onPause()
    }
    override fun surfaceCreated(holder: SurfaceHolder) { surfaceReady = true; applyProfile(); probe() }
    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {}
    override fun surfaceDestroyed(holder: SurfaceHolder) { surfaceReady = false; generation.incrementAndGet() }
    override fun onDestroy() { generation.incrementAndGet(); worker.shutdown(); super.onDestroy() }
}
