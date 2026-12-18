package dev.addidisplay

import android.content.res.Configuration

internal enum class AppTheme(val value: String, val label: String) {
    SYSTEM("system", "System"), LIGHT("light", "Light"), DARK("dark", "Dark");

    fun resolve(uiMode: Int) = when (this) {
        LIGHT -> AppPalette.LIGHT
        DARK -> AppPalette.DARK
        SYSTEM -> if (uiMode and Configuration.UI_MODE_NIGHT_MASK == Configuration.UI_MODE_NIGHT_YES)
            AppPalette.DARK else AppPalette.LIGHT
    }

    companion object {
        fun fromPreference(value: String?) = entries.firstOrNull { it.value == value } ?: SYSTEM
    }
}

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
        0xFFF3F6FB.toInt(), 0xFFFFFFFF.toInt(), 0xFFF8FAFE.toInt(), 0xFFEDF2FA.toInt(),
        0xFFCCD9EC.toInt(), 0xFFDCE4F0.toInt(), 0xFF142039.toInt(), 0xFF465974.toInt(),
        0xFF194FA1.toInt(), 0xFFFFFFFF.toInt(), 0xFFDAEAFF.toInt(), 0xFF086344.toInt(),
        0xFF805016.toInt(), 0xFF95283B.toInt(), 0xFFFAE9EC.toInt(), R.style.AddiDialogLight,
    ),
    DARK(
        0xFF0F1521.toInt(), 0xFF151F30.toInt(), 0xFF192437.toInt(), 0xFF223249.toInt(),
        0xFF32435C.toInt(), 0xFF2C3B54.toInt(), 0xFFF1F6FF.toInt(), 0xFFB3C3DB.toInt(),
        0xFFA4CBFF.toInt(), 0xFF0F1521.toInt(), 0xFF213F66.toInt(), 0xFF75E5BB.toInt(),
        0xFFFFD28A.toInt(), 0xFFFFADB7.toInt(), 0xFF482E3D.toInt(), R.style.AddiDialogDark,
    );
}
