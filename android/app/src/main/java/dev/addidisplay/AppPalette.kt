package dev.addidisplay

internal enum class AppPalette(
    val canvas: Int,
    val card: Int,
    val elevated: Int,
    val control: Int,
    val line: Int,
    val divider: Int,
    val ink: Int,
    val muted: Int,
    val accent: Int,
    val onAccent: Int,
    val selected: Int,
    val success: Int,
    val warning: Int,
    val error: Int,
    val danger: Int,
    val dialogTheme: Int,
) {
    LIGHT(
        0xFFF4F7FB.toInt(), 0xFFFFFFFF.toInt(), 0xFFF8FAFC.toInt(), 0xFFEDF2F7.toInt(),
        0xFFD5DEE9.toInt(), 0xFFE2E8F0.toInt(), 0xFF0F172A.toInt(), 0xFF475569.toInt(),
        0xFF1D4ED8.toInt(), 0xFFFFFFFF.toInt(), 0xFFDBEAFE.toInt(), 0xFF166534.toInt(),
        0xFF92400E.toInt(), 0xFFB91C1C.toInt(), 0xFFFEE2E2.toInt(), R.style.AddiDialogLight,
    ),
    DARK(
        0xFF0B1220.toInt(), 0xFF111C2E.toInt(), 0xFF172438.toInt(), 0xFF1B2B41.toInt(),
        0xFF293950.toInt(), 0xFF233247.toInt(), 0xFFF1F5F9.toInt(), 0xFFA8B5C8.toInt(),
        0xFF60A5FA.toInt(), 0xFF081421.toInt(), 0xFF172F4D.toInt(), 0xFF4ADE80.toInt(),
        0xFFFBBF24.toInt(), 0xFFFCA5A5.toInt(), 0xFF48252D.toInt(), R.style.AddiDialogDark,
    );
}
