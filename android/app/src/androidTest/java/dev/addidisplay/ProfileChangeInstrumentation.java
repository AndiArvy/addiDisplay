package dev.addidisplay;

import android.app.Instrumentation;
import android.content.Intent;
import android.os.Bundle;
import android.os.SystemClock;
import android.view.KeyEvent;
import android.view.View;
import android.widget.Button;
import android.widget.ImageButton;
import android.widget.SeekBar;
import android.widget.Spinner;
import android.widget.Switch;
import android.widget.TextView;
import org.json.JSONArray;
import org.json.JSONObject;
import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/** Drives the real selectors and Apply button; records counters, never pixels. */
public final class ProfileChangeInstrumentation extends Instrumentation {
    private MainActivity activity;
    private final JSONArray results = new JSONArray();

    @Override public void onCreate(Bundle arguments) { super.onCreate(arguments); start(); }
    @Override public void onStart() {
        Bundle result = new Bundle();
        try {
            Intent launch = new Intent(getTargetContext(), MainActivity.class)
                .setAction("android.hardware.usb.action.USB_ACCESSORY_ATTACHED")
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            activity = (MainActivity) startActivitySync(launch);
            waitConnected();
            verifyAppearanceAndBack();
            apply(1, 1, "half90");
            // Exercise a real background/resume with the unchanged Windows host.
            runOnMainSync(() -> activity.moveTaskToBack(true));
            SystemClock.sleep(1200);
            File stats = new File(getTargetContext().getFilesDir(), "stream-stats.json");
            Files.deleteIfExists(stats.toPath());
            Intent resume = new Intent(getTargetContext(), MainActivity.class)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_REORDER_TO_FRONT);
            getTargetContext().startActivity(resume);
            record("half90", "background-resume");
            apply(1, 0, "half60"); // FPS-only change.
            apply(2, 0, "quarter60");
            apply(0, 2, "native120");
            result.putString("result", "passed");
            finish(0, result);
        } catch (Throwable error) {
            result.putString("error", error.toString());
            try { results.put(new JSONObject().put("error", error.toString())); save(); } catch (Exception ignored) { }
            finish(1, result);
        }
    }

    private View control(String tag) { return activity.getWindow().getDecorView().findViewWithTag(tag); }

    private void verifyAppearanceAndBack() {
        int[] previousTheme = {-1};
        sendKeyDownUpSync(KeyEvent.KEYCODE_BACK);
        waitForIdleSync();
        runOnMainSync(() -> {
            if (!control("displaySettingsPanel").isShown() || activity.isFinishing())
                throw new AssertionError("Back must open settings during a stream");
            ImageButton gear = (ImageButton) control("displaySettingsShortcut");
            Switch compact = (Switch) control("minimizeSettingsShortcut");
            SeekBar opacity = (SeekBar) control("settingsOpacitySlider");
            Spinner theme = (Spinner) control("displayTheme");
            int initialOpacity = opacity.getProgress();
            boolean initialCompact = compact.isChecked();
            try {
                compact.setChecked(false);
                int normalWidth = gear.getLayoutParams().width;
                if (gear.getDrawable() == null || gear.getAlpha() != 1f || control("compactSettingsOpacity").isShown())
                    throw new AssertionError("Regular settings shortcut must be an opaque gear without opacity controls");
                compact.setChecked(true);
                opacity.setProgress(45);
                if (!control("compactSettingsOpacity").isShown() || gear.getLayoutParams().width >= normalWidth ||
                    Math.abs(gear.getAlpha() - 0.45f) > 0.001f)
                    throw new AssertionError("Compact gear must be smaller and respond to the opacity slider");
            } finally {
                opacity.setProgress(initialOpacity);
                compact.setChecked(initialCompact);
            }
            previousTheme[0] = theme.getSelectedItemPosition();
            theme.setSelection(1 - previousTheme[0]);
        });
        waitForIdleSync();
        runOnMainSync(() -> {
            Spinner theme = (Spinner) control("displayTheme");
            String saved = activity.getSharedPreferences("settings", MainActivity.MODE_PRIVATE).getString("theme", "dark");
            theme.setSelection(previousTheme[0]);
            if (!(previousTheme[0] == 0 ? "dark" : "light").equals(saved))
                throw new AssertionError("Theme choice must be persisted");
        });
        waitForIdleSync();
        sendKeyDownUpSync(KeyEvent.KEYCODE_BACK);
        waitForIdleSync();
        runOnMainSync(() -> {
            if (activity.isFinishing() || control("displaySettingsPanel").isShown() ||
                !control("displaySettingsShortcut").isShown())
                throw new AssertionError("Back must return from settings to the active stream");
        });
    }

    private void waitConnected() throws Exception {
        long deadline = SystemClock.elapsedRealtime() + 30000;
        while (SystemClock.elapsedRealtime() < deadline) {
            boolean[] connected = {false};
            runOnMainSync(() -> connected[0] = control("displaySettingsShortcut").getVisibility() == View.VISIBLE);
            if (connected[0]) return;
            SystemClock.sleep(200);
        }
        throw new AssertionError("Initial accessory connection did not start");
    }

    private void apply(int scale, int rate, String expected) throws Exception {
        Files.deleteIfExists(new File(getTargetContext().getFilesDir(), "stream-stats.json").toPath());
        runOnMainSync(() -> {
            ((Spinner)control("streamResolution")).setSelection(scale);
            ((Spinner)control("streamFps")).setSelection(rate);
        });
        waitForIdleSync();
        runOnMainSync(() -> ((Button)control("connectDisplay")).performClick());
        record(expected, "Android selectors and Apply button");
    }

    private void record(String expected, String trigger) throws Exception {
        long deadline = SystemClock.elapsedRealtime() + 35000;
        File stats = new File(getTargetContext().getFilesDir(), "stream-stats.json");
        JSONObject first = null, latest = null;
        while (SystemClock.elapsedRealtime() < deadline) {
            try {
                latest = new JSONObject(new String(Files.readAllBytes(stats.toPath()), StandardCharsets.UTF_8));
                if (expected.equals(latest.optString("profile")) && "usb-accessory".equals(latest.optString("transport"))) {
                    if (first == null) first = latest;
                    if (latest.optDouble("elapsedSeconds") - first.optDouble("elapsedSeconds") >= 5) {
                        String[] status = {""}; int[] selected = {-1,-1};
                        runOnMainSync(() -> {
                            status[0] = ((TextView)control("connectionStatus")).getText().toString();
                            selected[0] = ((Spinner)control("streamResolution")).getSelectedItemPosition();
                            selected[1] = ((Spinner)control("streamFps")).getSelectedItemPosition();
                        });
                        int wantScale = expected.startsWith("half")?1:expected.startsWith("quarter")?2:0;
                        int wantRate = expected.endsWith("120")?2:expected.endsWith("90")?1:0;
                        if (selected[0]!=wantScale || selected[1]!=wantRate) throw new AssertionError("Android selectors reverted");
                        double fps=(latest.getLong("outputBuffersReleased")-first.getLong("outputBuffersReleased")) /
                            (latest.getDouble("elapsedSeconds")-first.getDouble("elapsedSeconds"));
                        results.put(new JSONObject().put("expected",expected).put("trigger",trigger)
                            .put("first",first).put("last",latest).put("intervalDecoderFps",fps).put("status",status[0]));
                        save(); Bundle progress=new Bundle();progress.putString("profile",expected);progress.putDouble("decoderFps",fps);sendStatus(0,progress);return;
                    }
                } else first = null;
            } catch (java.io.IOException | org.json.JSONException ignored) { }
            SystemClock.sleep(250);
        }
        throw new AssertionError("Did not maintain " + expected + "; last counters=" + latest);
    }

    private void save() throws Exception {
        Files.write(new File(getTargetContext().getFilesDir(), "profile-change-test.json").toPath(),
            results.toString(2).getBytes(StandardCharsets.UTF_8));
    }
}
