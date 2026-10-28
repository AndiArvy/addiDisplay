package dev.addidisplay

data class StreamProfile(val id: String, val label: String, val width: Int, val height: Int, val fps: Int) {
    override fun toString() = label
    companion object {
        val presets = listOf(
            StreamProfile("native60", "Native - 3200 x 2136 / 60 fps", 3200, 2136, 60),
            StreamProfile("half120", "Half resolution - 1600 x 1068 / 120 fps", 1600, 1068, 120)
        )
        fun find(id: String?) = presets.firstOrNull { it.id == id } ?: presets.first()
    }
}
