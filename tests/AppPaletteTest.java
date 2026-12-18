package dev.addidisplay;

/** Run against the compiled debug Kotlin classes, generated R.jar and Kotlin standard library. */
public final class AppPaletteTest {
    private static int checks;

    private static void check(boolean passed, String message) {
        if (!passed) throw new AssertionError(message);
        ++checks;
    }

    private static double channel(int value) {
        double x = (value & 255) / 255.0;
        return x <= 0.04045 ? x / 12.92 : Math.pow((x + 0.055) / 1.055, 2.4);
    }

    private static double luminance(int rgb) {
        return 0.2126 * channel(rgb >> 16) + 0.7152 * channel(rgb >> 8) + 0.0722 * channel(rgb);
    }

    private static void contrast(int foreground, int background) {
        double a = luminance(foreground), b = luminance(background);
        double ratio = (Math.max(a, b) + 0.05) / (Math.min(a, b) + 0.05);
        check(ratio >= 4.5, String.format("Low contrast %.2f for %08x on %08x", ratio, foreground, background));
    }

    public static void main(String[] args) {
        // Android UI_MODE_NIGHT_NO and YES combined with UI_MODE_TYPE_NORMAL.
        for (int mode : new int[]{0x11, 0x21}) {
            AppPalette expected = mode == 0x11 ? AppPalette.LIGHT : AppPalette.DARK;
            for (String value : new String[]{null, "unknown", "system"})
                check(AppTheme.Companion.fromPreference(value).resolve(mode) == expected, "System theme");
            check(AppTheme.Companion.fromPreference("light").resolve(mode) == AppPalette.LIGHT, "Light override");
            check(AppTheme.Companion.fromPreference("dark").resolve(mode) == AppPalette.DARK, "Dark override");
        }
        for (AppPalette p : AppPalette.values()) {
            for (int background : new int[]{p.getCard(), p.getElevated(), p.getControl()}) {
                contrast(p.getInk(), background);
                contrast(p.getMuted(), background);
                contrast(p.getAccent(), background);
            }
            contrast(p.getAccent(), p.getSelected());
            contrast(p.getOnAccent(), p.getAccent());
            contrast(p.getError(), p.getDanger());
            contrast(p.getSuccess(), p.getElevated());
            contrast(p.getWarning(), p.getElevated());
            contrast(p.getError(), p.getElevated());
        }
        System.out.println("PASS: " + checks + " Android theme selection and contrast checks.");
    }
}
