package dev.addidisplay;

import android.app.Instrumentation;
import android.content.Intent;
import android.graphics.Rect;
import android.os.Bundle;
import android.os.SystemClock;
import android.view.KeyEvent;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.View;
import android.widget.Button;
import android.widget.ImageButton;
import android.widget.SeekBar;
import android.widget.Spinner;
import android.widget.TextView;
import android.widget.RadioGroup;
import org.json.JSONArray;
import org.json.JSONObject;
import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/** Drives the real selectors and Apply button; records counters, never pixels. */
public final class ProfileChangeInstrumentation extends Instrumentation {
    private MainActivity activity;
    private boolean uiOnly;
    private String adbToken;
    private int adbFps;
    private boolean adaptiveHost;
    private boolean offscreen;
    private final JSONArray results = new JSONArray();

    @Override public void onCreate(Bundle arguments) {
        super.onCreate(arguments);
        uiOnly = arguments != null && "true".equals(arguments.getString("uiOnly"));
        adbToken = arguments == null ? null : arguments.getString("adbToken");
        if (adbToken != null) {
            adbFps = Integer.parseInt(arguments.getString("adbFps","60"));
            adaptiveHost = "true".equals(arguments.getString("adaptiveHost"));
            offscreen = "true".equals(arguments.getString("offscreen"));
        }
        start();
    }
    @Override public void onStart() {
        Bundle result = new Bundle();
        if (offscreen) {
            try {
                result.putString("result",RenderFeedbackTest.offscreen(getTargetContext(),adbToken,adbFps));
                finish(0,result);
            } catch(Throwable error) {
                result.putString("error",error.toString());
                finish(1,result);
            }
            return;
        }
        if (adbToken != null) {
            verifyAdbPresets(result);
            return;
        }
        try {
            Intent launch = new Intent(getTargetContext(), MainActivity.class)
                .setAction("android.hardware.usb.action.USB_ACCESSORY_ATTACHED")
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            activity = (MainActivity) startActivitySync(launch);
            waitConnected();
            verifyAppearanceAndBack();
            verifyDiscard();
            verifyFloatingDrag();
            verifyPerformanceOverlay();
            if (uiOnly) {
                result.putString("result", "settings and overlay passed");
                finish(0, result);
                return;
            }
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

    private void verifyAdbPresets(Bundle result) {
        var prefs = getTargetContext().getSharedPreferences("settings", 0);
        var original = prefs.getAll();
        boolean passed = false;
        try {
            RenderFeedbackTest.verify();
            prefs.edit().remove("latency.adb").putString("overlayMode","details").commit();
            Intent launch = new Intent(getTargetContext(), MainActivity.class)
                .putExtra("token",adbToken).putExtra("resolution","half").putExtra("fps",adbFps)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            activity = (MainActivity) startActivitySync(launch);
            waitConnected();
            String[] expected = {adaptiveHost ? "Adaptive" : "Smooth","Ultra Low Latency","Balanced","Smooth","Adaptive"};
            int[] choices = {0,2,1,3,4};
            for (int i=0; i<expected.length; i++) {
                int choice = choices[i];
                if (i>0) {
                    openSettings("quickDisplaySettings");
                    runOnMainSync(() -> ((Spinner)control("latencyPreset")).setSelection(choice));
                    waitForIdleSync();
                    runOnMainSync(() -> {
                        Button apply=(Button)control("connectDisplay");
                        if(!apply.isEnabled() || !apply.isShown()) throw new AssertionError("Apply unavailable");
                        apply.performClick();
                    });
                }
                long deadline=SystemClock.elapsedRealtime()+13000;
                String[] label={""};
                do {
                    SystemClock.sleep(250);
                    runOnMainSync(() -> {
                        TextView overlay=(TextView)control("displayFpsOverlay");
                        label[0]=overlay.isShown()?overlay.getText().toString():"";
                    });
                    if(label[0].contains(expected[i]) && label[0].contains("Frame p95 / p99") &&
                       label[0].contains("Decode to render") && label[0].contains("Capture / sent")) break;
                } while(SystemClock.elapsedRealtime()<deadline);
                if (!label[0].contains(expected[i]) || !label[0].contains("Capture / sent") ||
                    !label[0].contains("Frame p95 / p99") || !label[0].contains("Decode to render"))
                    throw new AssertionError("Missing preset or metrics for "+expected[i]+" in "+label[0]);
                result.putString("sample"+i,label[0]);
                if ("Adaptive".equals(expected[i])) {
                    SystemClock.sleep(4000);
                    runOnMainSync(() -> label[0]=((TextView)control("displayFpsOverlay")).getText().toString());
                    if(!label[0].contains("Adaptive") || !label[0].contains(adbFps+" FPS target"))
                        throw new AssertionError("Adaptive mode did not stay active at "+adbFps+" FPS");
                    result.putString("settled"+i,label[0]);
                }
            }
            passed=true;
        } catch(Throwable error) {
            result.putString("error",error.toString());
        } finally {
            if(activity!=null)runOnMainSync(() -> activity.finish());
            waitForIdleSync();
            var edit=prefs.edit();
            for(String key:new String[]{"transport","resolution","fps","token","overlayMode","latency.adb","renderedMode.adb"}){
                Object value=original.get(key);
                if(value instanceof Integer)edit.putInt(key,(Integer)value);
                else if(value instanceof String)edit.putString(key,(String)value);
                else edit.remove(key);
            }
            edit.commit();
        }
        finish(passed?0:1,result);
    }

    private void verifyDiscard() {
        openSettings("quickDisplaySettings");
        int[] original = new int[1];
        runOnMainSync(() -> {
            Spinner rate = (Spinner)control("streamFps");
            original[0] = rate.getSelectedItemPosition();
            rate.setSelection((original[0] + 1) % rate.getCount());
        });
        waitForIdleSync();
        runOnMainSync(() -> {
            View discard = control("discardDisplay");
            if (!discard.isShown() || !discard.isEnabled()) throw new AssertionError("Missing discard action");
            discard.performClick();
        });
        waitForIdleSync();
        runOnMainSync(() -> {
            if (((Spinner)control("streamFps")).getSelectedItemPosition() != original[0] ||
                control("connectDisplay").isShown() || control("discardDisplay").isShown())
                throw new AssertionError("Discard must restore the current session without applying edits");
        });
        sendKeyDownUpSync(KeyEvent.KEYCODE_BACK);
        waitForIdleSync();
        sendKeyDownUpSync(KeyEvent.KEYCODE_BACK);
        waitForIdleSync();
    }

    private View control(String tag) { return activity.getWindow().getDecorView().findViewWithTag(tag); }

    private void openSettings(String shortcut) {
        runOnMainSync(() -> {
            if (!control("displaySettingsShortcut").isShown())
                throw new AssertionError("The active stream must expose display controls");
            control("displaySettingsShortcut").performClick();
            if (!control("displayQuickControls").isShown() || control("displaySettingsPanel").isShown())
                throw new AssertionError("The floating button must open quick controls first");
            control(shortcut).performClick();
            if (!control("displaySettingsPanel").isShown())
                throw new AssertionError("Settings must open as a dedicated page");
        });
        waitForIdleSync();
    }

    private void verifyAppearanceAndBack() {
        int[] previousTheme = {-1};
        String[] selectedTheme = {""};
        sendKeyDownUpSync(KeyEvent.KEYCODE_BACK);
        waitForIdleSync();
        runOnMainSync(() -> {
            if (!control("displayQuickControls").isShown() || activity.isFinishing())
                throw new AssertionError("Back must reveal quick controls during a stream");
        });
        sendKeyDownUpSync(KeyEvent.KEYCODE_BACK);
        waitForIdleSync();
        openSettings("quickAppearanceSettings");
        runOnMainSync(() -> {
            RadioGroup categories = (RadioGroup) control("settingsCategories");
            RadioGroup rail = (RadioGroup) control("settingsCategoryRail");
            if (categories.getCheckedRadioButtonId() != 2 || rail.getCheckedRadioButtonId() != 2 ||
                !control("displayTheme").isShown())
                throw new AssertionError("The quick Settings action must select Appearance in both category layouts");
            for (int id : new int[]{1, 3, 5, 2}) {
                (categories.isShown() ? categories : rail).findViewById(id).performClick();
                if (categories.getCheckedRadioButtonId() != id || rail.getCheckedRadioButtonId() != id)
                    throw new AssertionError("Changing categories must keep both selectors synchronized");
            }
            rail.check(4); // Overlay.
            if (categories.getCheckedRadioButtonId() != 4 || !control("performanceOverlayOptions").isShown())
                throw new AssertionError("A programmatic category choice must select the matching section");
            ImageButton gear = (ImageButton) control("displaySettingsShortcut");
            SeekBar size = (SeekBar) control("settingsSizeSlider");
            SeekBar opacity = (SeekBar) control("settingsOpacitySlider");
            ImageButton preview = (ImageButton) control("floatingControlPreview");
            int initialSize = size.getProgress();
            int initialOpacity = opacity.getProgress();
            try {
                if (size.getMin() != 28 || opacity.getMin() != 10)
                    throw new AssertionError("Floating controls must offer the extended size and opacity ranges");
                size.setProgress(size.getMin());
                int smallest = gear.getLayoutParams().width;
                opacity.setProgress(opacity.getMin());
                if (smallest != preview.getLayoutParams().width ||
                    preview.getPaddingLeft() + preview.getPaddingRight() >= smallest ||
                    gear.getPaddingLeft() + gear.getPaddingRight() >= smallest ||
                    Math.abs(preview.getAlpha() - 0.10f) > 0.001f)
                    throw new AssertionError("The monitor icon must fit in the smallest control and its preview");
                size.setProgress(size.getMax());
                opacity.setProgress(45);
                if (gear.getLayoutParams().width <= smallest || gear.getLayoutParams().width != preview.getLayoutParams().width ||
                    Math.abs(preview.getAlpha() - 0.45f) > 0.001f)
                    throw new AssertionError("The size and opacity sliders must update the floating controls and preview");
            } finally {
                opacity.setProgress(initialOpacity);
                size.setProgress(initialSize);
            }
            categories.check(2); // Appearance.
            RadioGroup theme = (RadioGroup) control("displayTheme");
            previousTheme[0] = theme.getCheckedRadioButtonId();
            try {
                for (int id : new int[]{2, 3, 1}) {
                    theme.check(id);
                    AppTheme selected = AppTheme.values()[id - 1];
                    AppPalette palette = selected.resolve(activity.getResources().getConfiguration().uiMode);
                    if (((TextView)control("themePreviewStatus")).getCurrentTextColor() != palette.getAccent() ||
                        ((TextView)control("connectionStatus")).getCurrentTextColor() != palette.getMuted() ||
                        ((TextView)control("displayFpsOverlay")).getCurrentTextColor() != palette.getInk() ||
                        gear.getImageTintList().getDefaultColor() != palette.getAccent() ||
                        preview.getImageTintList().getDefaultColor() != palette.getAccent())
                        throw new AssertionError("Theme did not reach all screen layers for " + selected);
                }
            } finally {
                theme.check(previousTheme[0]);
            }
            int changed = previousTheme[0] == 3 ? 2 : 3;
            selectedTheme[0] = changed == 2 ? "light" : "dark";
            theme.check(changed);
        });
        waitForIdleSync();
        runOnMainSync(() -> {
            RadioGroup theme = (RadioGroup) control("displayTheme");
            String saved = activity.getSharedPreferences("settings", MainActivity.MODE_PRIVATE).getString("theme", "system");
            theme.check(previousTheme[0]);
            if (!selectedTheme[0].equals(saved)) throw new AssertionError("Theme choice must be persisted");
        });
        waitForIdleSync();
        sendKeyDownUpSync(KeyEvent.KEYCODE_BACK);
        waitForIdleSync();
        runOnMainSync(() -> {
            if (!control("displayQuickControls").isShown() || control("displaySettingsPanel").isShown())
                throw new AssertionError("Back must return from settings to quick controls");
        });
        sendKeyDownUpSync(KeyEvent.KEYCODE_BACK);
        waitForIdleSync();
        runOnMainSync(() -> {
            if (activity.isFinishing() || control("displayQuickControls").isShown() || !control("displaySettingsShortcut").isShown())
                throw new AssertionError("Back must return to the active stream");
        });
    }

    private void verifyFloatingDrag() {
        Rect start = new Rect();
        Rect safe = new Rect();
        runOnMainSync(() -> {
            View gear = control("displaySettingsShortcut");
            View layer = (View) gear.getParent();
            start.set(screenBounds(gear));
            safe.set(screenBounds(layer));
            safe.left += layer.getPaddingLeft();
            safe.top += layer.getPaddingTop();
            safe.right -= layer.getPaddingRight();
            safe.bottom -= layer.getPaddingBottom();
        });
        int x = safe.left + safe.width() * (start.centerX() < safe.centerX() ? 3 : 1) / 4;
        int y = safe.top + safe.height() * (start.centerY() < safe.centerY() ? 3 : 1) / 4;
        long down = SystemClock.uptimeMillis();
        sendTouch(down, MotionEvent.ACTION_DOWN, start.centerX(), start.centerY());
        sendTouch(down, MotionEvent.ACTION_MOVE, x, y);
        sendTouch(down, MotionEvent.ACTION_UP, x, y);
        waitForIdleSync();

        Rect moved = new Rect();
        runOnMainSync(() -> {
            View gear = control("displaySettingsShortcut");
            moved.set(screenBounds(gear));
            if (!gear.isShown() || moved.equals(start) || !safe.contains(moved) ||
                gear.getTranslationX() != 0 || gear.getTranslationY() != 0 ||
                control("displayQuickControls").isShown())
                throw new AssertionError("Dragging must move the laid-out button within the safe area without opening the controls");
        });
        down = SystemClock.uptimeMillis();
        sendTouch(down, MotionEvent.ACTION_DOWN, moved.centerX(), moved.centerY());
        sendTouch(down, MotionEvent.ACTION_UP, moved.centerX(), moved.centerY());
        waitForIdleSync();
        runOnMainSync(() -> {
            if (!control("displayQuickControls").isShown())
                throw new AssertionError("The moved floating control must respond to a tap at its new position");
        });
        sendKeyDownUpSync(KeyEvent.KEYCODE_BACK);
        waitForIdleSync();
    }

    private static Rect screenBounds(View view) {
        int[] location = new int[2];
        view.getLocationOnScreen(location);
        return new Rect(location[0], location[1], location[0] + view.getWidth(), location[1] + view.getHeight());
    }

    private void sendTouch(long down, int action, int x, int y) {
        MotionEvent event = MotionEvent.obtain(down, SystemClock.uptimeMillis(), action, x, y, 0);
        event.setSource(InputDevice.SOURCE_TOUCHSCREEN);
        try { sendPointerSync(event); }
        finally { event.recycle(); }
    }

    private void selectOverlayMode(int mode) {
        openSettings("quickDisplaySettings");
        runOnMainSync(() -> {
            ((RadioGroup) control("settingsCategories")).check(4);
            ((RadioGroup) control("performanceOverlayOptions")).check(mode);
        });
        for (int i = 0; i < 2; i++) {
            sendKeyDownUpSync(KeyEvent.KEYCODE_BACK);
            waitForIdleSync();
        }
    }

    private void verifyPerformanceOverlay() {
        int[] originalMode = {-1};
        runOnMainSync(() -> originalMode[0] = ((RadioGroup) control("performanceOverlayOptions")).getCheckedRadioButtonId());
        try {
            selectOverlayMode(2);
            waitForOverlay(false);
            runOnMainSync(() -> {
                control("displaySettingsShortcut").performClick();
                Button toggle = (Button) control("quickFpsOverlay");
                toggle.performClick();
                if (!"Show FPS".contentEquals(toggle.getText()))
                    throw new AssertionError("The quick action must offer the FPS overlay after hiding it");
            });
            sendKeyDownUpSync(KeyEvent.KEYCODE_BACK);
            waitForIdleSync();
            runOnMainSync(() -> {
                if (control("displayFpsOverlay").isShown()) throw new AssertionError("The FPS overlay must be hidden");
            });
            selectOverlayMode(3);
            waitForOverlay(true);
        } finally {
            boolean[] displaying = {false};
            runOnMainSync(() -> displaying[0] = control("displaySettingsShortcut").isShown());
            if (displaying[0] && originalMode[0] > 0) selectOverlayMode(originalMode[0]);
        }
    }

    private void waitForOverlay(boolean detailed) {
        long deadline = SystemClock.elapsedRealtime() + 6000;
        while (SystemClock.elapsedRealtime() < deadline) {
            String[] label = {""};
            runOnMainSync(() -> {
                TextView overlay = (TextView) control("displayFpsOverlay");
                if (overlay.isShown()) label[0] = overlay.getText().toString();
            });
            String[] lines = label[0].split("\n", 2);
            if (lines[0].matches("\\p{Nd}+ FPS") &&
                (detailed ? lines.length == 2 && lines[1].contains("FPS target") : lines.length == 1)) return;
            SystemClock.sleep(150);
        }
        throw new AssertionError("The performance overlay did not show the expected FPS label");
    }

    private void waitConnected() throws Exception {
        long deadline = SystemClock.elapsedRealtime() + 30000;
        while (SystemClock.elapsedRealtime() < deadline) {
            boolean[] connected = {false};
            runOnMainSync(() -> {
                if (control("displaySettingsShortcut").getVisibility() != View.VISIBLE) return;
                View video = control("videoSurface");
                View root = (View) video.getParent();
                // A connection can be reported before Android completes the rotation.
                connected[0] = root.getWidth() > root.getHeight() && video.getHeight() > 0
                    && video.getWidth() > video.getHeight()
                    && video.getLeft() >= 0 && video.getTop() >= 0
                    && video.getRight() <= root.getWidth() && video.getBottom() <= root.getHeight()
                    && (video.getWidth() == root.getWidth() || video.getHeight() == root.getHeight());
            });
            if (connected[0]) return;
            SystemClock.sleep(200);
        }
        throw new AssertionError("Stream did not fill the landscape viewport without clipping");
    }

    private int choice(String tag, String prefix) {
        Spinner spinner = (Spinner)control(tag);
        for (int i = 0; i < spinner.getCount(); ++i)
            if (spinner.getItemAtPosition(i).toString().startsWith(prefix)) return i;
        throw new AssertionError("Unavailable choice " + prefix);
    }

    private void apply(int scale, int rate, String expected) throws Exception {
        waitConnected();
        openSettings("quickDisplaySettings");
        Files.deleteIfExists(new File(getTargetContext().getFilesDir(), "stream-stats.json").toPath());
        runOnMainSync(() -> {
            ((Spinner)control("streamResolution")).setSelection(choice("streamResolution", new String[]{"Native","Half","Quarter"}[scale]));
            ((Spinner)control("streamFps")).setSelection(choice("streamFps", new String[]{"60 FPS","90 FPS","120 FPS"}[rate]));
        });
        waitForIdleSync();
        runOnMainSync(() -> {
            Button apply = (Button) control("connectDisplay");
            if (!apply.isShown() || !apply.isEnabled()) throw new AssertionError("Pending display changes must enable Apply");
            apply.performClick();
        });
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
                            String size = expected.startsWith("half") ? "Half" : expected.startsWith("quarter") ? "Quarter" : "Native";
                            String rate = expected.endsWith("120") ? "120 FPS" : expected.endsWith("90") ? "90 FPS" : "60 FPS";
                            selected[0] = ((Spinner)control("streamResolution")).getSelectedItemPosition() - choice("streamResolution", size);
                            selected[1] = ((Spinner)control("streamFps")).getSelectedItemPosition() - choice("streamFps", rate);
                        });
                        if (selected[0]!=0 || selected[1]!=0) throw new AssertionError("Android selectors reverted");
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
