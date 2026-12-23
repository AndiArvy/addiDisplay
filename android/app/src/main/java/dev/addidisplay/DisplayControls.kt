package dev.addidisplay

import java.nio.ByteBuffer

/** Confirmed by CONFIG. Preset IDs are stable across the two apps. */
internal data class DisplayControls(
    val preset: Int, val quality: Int, val eco: Boolean, val cap: Int, val manual: Int,
    val timing: Latency, val balancedFps: Int, val gamingFps: Int, val maxFps: Int
) {
    companion object {
        const val HELLO = 1L shl 33
        const val CONFIG = 1 shl 11
        val qualities = listOf("Auto", "Low Bandwidth", "Balanced", "High", "Maximum", "Custom")
        val names = listOf("Custom", "Office", "Balanced", "Gaming", "Creative", "Max", "Power Saving")
        fun read(buffer: ByteBuffer, timing: Latency): DisplayControls {
            fun field(range: IntRange) = buffer.get().toInt().also { require(it in range) }
            fun rate() = field(60..120).also { require(it % 30 == 0) }
            return DisplayControls(field(names.indices), field(qualities.indices), field(0..1) == 1,
                field(3..120), field(3..120), timing, rate().also { require(it <= 90) }, rate(), rate())
        }
    }

    // Only explicit edits for this host token override the PC's launch settings.
    fun bitrateSettings() = (cap.toLong() shl 41) or (manual.toLong() shl 48)
    fun customRequest() = ((quality + 1L) shl 37) or (if (eco) 1L shl 40 else 0L) or bitrateSettings()
}
