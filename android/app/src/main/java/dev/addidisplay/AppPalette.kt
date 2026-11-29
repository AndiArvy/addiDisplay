package dev.addidisplay

internal enum class AppPalette(
    val canvas: Int,
    val card: Int,
    val control: Int,
    val line: Int,
    val ink: Int,
    val muted: Int,
    val accent: Int,
    val onAccent: Int,
    val selected: Int,
    val dialogTheme: Int,
) {
    LIGHT(
        0xFFF3F7FD.toInt(), 0xFFFFFFFF.toInt(), 0xFFF0F5FC.toInt(), 0xFFCCD9EA.toInt(),
        0xFF0B1628.toInt(), 0xFF455C78.toInt(), 0xFF1260BC.toInt(), 0xFFFFFFFF.toInt(),
        0xFFDCEBFF.toInt(), R.style.AddiDialogLight,
    ),
    DARK(
        0xFF0A1423.toInt(), 0xFF101F33.toInt(), 0xFF172A44.toInt(), 0xFF2B415E.toInt(),
        0xFFF1F6FE.toInt(), 0xFFA7BDD8.toInt(), 0xFF76B9FF.toInt(), 0xFF08182C.toInt(),
        0xFF193A63.toInt(), R.style.AddiDialogDark,
    );

    val key get() = name.lowercase()
}
