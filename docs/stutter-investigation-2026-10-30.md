# Native120 stutter investigation

Follow-up: [presentation pacing implementation and device results](presentation-pacing-2026-10-30.md) records the subsequent fix attempt, rejected trials, and final measurements. The findings below describe the original unpaced build.

The user reports that movement on a 90 FPS screen looks smoother than addiDisplay at 120 FPS. Read-only inspection of the active USB accessory session found uneven Android surface presentation despite approximately 120 FPS host throughput. This is evidence of a presentation-cadence problem, not proof of a single underlying cause.

## Observations

- Active profile: native120, 3200 by 2136, direct USB accessory transport, `c2.qti.hevc.decoder.low_latency`.
- Android display diagnostics report a 120.00001 Hz active mode. The app SurfaceView latency dump reports an 8,333,333 ns refresh period.
- Windows stable three-second intervals around 15:32:48–15:33:15 report approximately 119.87–120.20 sent and capture frames/s, zero repeats, and no increase beyond the 21 raw drops accumulated during startup. Average USB send duration is approximately 3.1–3.3 ms in these intervals. These averages cannot establish per-frame jitter or exclude occasional transport stalls.
- First SurfaceFlinger app-layer snapshot: 127 valid presentation records, 126 intervals over 1.283331301 seconds. Of those intervals, 98 round to 8.33 ms and 28 to 16.67 ms. This corresponds to approximately 98.18 layer presentations/s in that short window.
- Second snapshot: 126 valid records, 125 intervals over 1.299997916 seconds. Of those intervals, 94 round to 8.33 ms and 31 to 16.67 ms, approximately 96.15 layer presentations/s. One pending/unusable record is excluded.
- Android's decoder-output counter approached 118.58 outputs/s over a 117.37-second session that includes startup. That session average and the short presentation snapshots cover different windows and must not be treated as a synchronized drop-rate measurement.

The snapshots come from `dumpsys SurfaceFlinger --latency` for the app's BLAST SurfaceView. AOSP FrameTracker dumps desired presentation time, actual presentation time, and frame-ready time in that order; interval analysis uses the second column and excludes zero/INT64_MAX pending timestamps. These are compositor/fence timing observations, not optical scanout measurements or counts of distinct image content. No screen pixels were captured, no stream restart or profile change was performed, and no 90 FPS comparison was run.

## Code findings and hypotheses

`VideoClient.kt` queues Windows-relative microsecond PTS into MediaCodec and calls `releaseOutputBuffer(index, true)` as soon as each decoded output is available. It has no app-level mapping of stream timestamps onto Android's monotonic presentation clock, no explicitly scheduled rendering, and no rendered-frame callback measurement. Its FPS counter increments on output release, so it cannot establish how many frames the surface actually presents.

The strongest implementation suspect is uneven arrival/decode completion reaching the presentation boundary without a bounded scheduling buffer. At 120 Hz, one missed opportunity extends a frame from approximately 8.33 to 16.67 ms. This can make nominal 120 FPS delivery feel less even than a steady 90 FPS display. USB jitter, decoder/surface behavior, and source capture cadence may contribute; their individual shares have not been measured.

Windows also samples the latest capture frame using its own pacing clock, waits up to 2 ms for capture, and timestamps submission rather than retaining capture presentation timestamps. Sending every encoded completion immediately does not guarantee evenly spaced downstream presentation. A new capture callback also does not prove that moving content advances by equal distances every frame.

The next engineering step is to correlate input PTS, arrival/decode timing, rendered callbacks, and surface presentation intervals, then compare 90 and 120 FPS on the same moving workload. A candidate fix is a small bounded presentation buffer that maps stream PTS to the tablet clock and schedules frames near VSYNC, with explicit late-frame handling and bounded latency. This has not been implemented or validated by this investigation.

Primary references: [Android MediaCodec rendering API](https://developer.android.com/reference/android/media/MediaCodec#releaseOutputBuffer(int,%20long)) explains timestamped SurfaceView rendering and VSYNC behavior; [AOSP FrameTracker](https://android.googlesource.com/platform/frameworks/native/+/51de481/services/surfaceflinger/FrameTracker.cpp) defines the latency dump columns. Raw local timing snapshots and calculated summaries remain under ignored `out/reports/stutter-surface-*`.
