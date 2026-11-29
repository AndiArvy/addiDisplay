# Android presentation pacing

## Change

The Android receiver now maps stream-relative PTS onto Android's monotonic clock and rounds small host timestamp variations onto the requested frame grid. It releases decoded outputs with explicit local render timestamps instead of rendering every completion immediately. No change is made to encoded packet ordering or reference-frame delivery.

The scheduler bounds future presentation lead to three frame periods at 120 FPS (25 ms) and two periods at 90/60 FPS (22.22/33.33 ms). The output thread waits only to enforce that bound; no UI-thread wait or unbounded app-level frame queue is introduced. This is measured scheduling lead after decoding, not measured end-to-end input latency. It deliberately trades some responsiveness for steadier presentation.

Obsolete startup or already-late decoded outputs can be discarded. An output whose presentation time is still in the future is not dropped merely because MediaCodec has several newer inputs queued. The clock recovers after sustained delay or discontinuities. Decode output runs at Android's display thread priority. A separate callback thread records MediaCodec rendered timestamps, which may be delivered in batches; statistics use the supplied render times rather than callback arrival times.

`stream-stats.json` adds rendered callback counts/rates, long render intervals, scheduled lead, discarded outputs, and clock resets. The existing overlay still counts decoder outputs released for rendering; compositor measurements remain separate. These counters do not establish optical panel scanout or distinct moving images.

## Experiments and failures

- A fresh unpaced native120 baseline had a median approximately 102.04 SurfaceView presentations/s, with a median 17.6% of intervals spanning more than 1.5 refresh periods. Eleven overlapping rolling snapshots were collected over a requested 12-second run.
- The first valid timestamped run, with a three-frame release cap, reached approximately 120 presentations/s with no long intervals in its rolling samples. Its mean scheduled lead was about 24.79 ms.
- A tighter two-frame cap reduced mean lead to approximately 16.47 ms, but occasional missed intervals remained. Its median rolling sample was 120 presentations/s, which alone would hide the startup and intermittent misses. The three-frame native120 budget was selected for steadier output.
- Mode-switch testing exposed an overly aggressive backlog rule. Dropping solely on decoder input depth could discard an output that was still on time. One native90 trial fell to approximately 60.94 presentations/s and one native120 trial to approximately 116.25 presentations/s. These trials were rejected. Backlog dropping now requires startup backlog or an expired presentation deadline; an explicit regression check covers deep input queues with on-time outputs.
- The first APK replacement left the old native USB host session transmitting while the new app searched for a fresh handshake. No valid scheduler measurements were obtained in that attempt. Subsequent installs stopped the controller gracefully before replacement. Sandbox attempts to close the interactive controller could not find its window; a project-scoped helper on the interactive desktop successfully requested normal WM_CLOSE shutdown. No process was forcibly terminated, shared ADB server restarted, driver reinstalled, or system refresh setting changed.
- An initial unit-test pause fixture advanced source PTS and wall time equally and incorrectly expected a reset. Corrected the fixture to represent an actual discontinuity. The final suite passes 3,615 checks across 60/90/120 FPS: jitter, bounded lead, discontinuities, stale startup backlog, duplicate slots, sustained lateness recovery, and deep-input/on-time-output behavior.

## Verification

| Final native target | Median compositor presentations/s | Long-interval fraction in every collected snapshot | Mean scheduled lead |
| --- | ---: | ---: | ---: |
| 60 FPS | 60.000 | 0% | 33.15 ms |
| 90 FPS | 89.961 | 0% | 21.94 ms |
| 120 FPS | 120.000 | 0% | 24.73 ms |

The final native120 run collected 35 rolling snapshots over a requested 40 seconds; its callback report contained 5,137 rendered frames, zero intervals over 1.5 frame periods, no clock resets or late drops, and 18 initial backlog drops. The longest callback interval was 8.333333 ms. The installed APK SHA-256 was checked against the final build and matched. This is evidence of improved software presentation cadence on this device, with the limitations below.

A later 279.0-second native120 observation reported 33,454 rendered callbacks at 119.989/s, 3 long intervals, a 16.667 ms maximum callback interval, and no clock resets. Thus occasional isolated misses remain possible even though the shorter compositor samples were clean.

The production and instrumentation APKs build successfully. Only the production APK is installed for the live checks. The existing Android test runner was not executed. Corrected native60 and native90 checks restore their expected presentation cadences; the selected native120 build is checked separately over a longer run and left streaming. Detailed numeric results and all selected trial snapshots are in [the report](reports/presentation-pacing-2026-10-30.json).

The measurement tool reads `dumpsys SurfaceFlinger --latency` for the app's BLAST SurfaceView and the app's JSON counters without reading pixels. Its short rolling snapshots can overlap; a median of those snapshots is not a continuous, independent-sample frame-loss statistic. Mode switches and startup can produce outliers. A small compositor rate difference at 90 FPS can reflect the device's reported refresh interval. No controlled identical-animation, optical scanout, input-to-photon latency, thermal endurance, or ADB-video comparison has been completed for this patch; subjective smoothness still needs user review.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build-android.ps1 -BuildTests
python tools/measure-presentation.py --seconds 30 --output out/reports/presentation-check.json
```

Clock tests compile with JDK 17 using `PresentationClock.java` and `tests/PresentationClockTest.java`, then run `PresentationClockTest` from the generated class directory.

Primary references: [MediaCodec timestamped SurfaceView rendering](https://developer.android.com/reference/android/media/MediaCodec#releaseOutputBuffer(int,%20long)), [rendered callback timing and batching](https://developer.android.com/reference/android/media/MediaCodec.OnFrameRenderedListener), and [AOSP latency dump column order](https://android.googlesource.com/platform/frameworks/native/+/51de481/services/surfaceflinger/FrameTracker.cpp).
