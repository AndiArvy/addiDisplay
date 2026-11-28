# 120 FPS optimization and validation — 2026-10-30

## Result

Windows app **0.2.2** now delivers approximately **120 streamed and capture frames/s** at native 3200 × 2136 in the measured active-content intervals. The Android viewer remains **0.2.1**, using the existing compatible protocol. Its decoder counters also reach approximately 120 outputs/s. The device reports a 120 Hz active display mode.

The final native run recorded 84 stable reporting intervals spanning **250 seconds**, averaging **119.998 streamed FPS**, **119.978 capture FPS**, and **119.993 Android decoder outputs/s** in its session snapshot, with zero raw drops. All nine native/half/quarter × 60/90/120 configurations passed short generated-motion checks after the final change. Two corrected receiver-termination/reconnect checks passed without restarting the Windows host. Software counters do not prove physical scanout, unique image pixels, visual smoothness, or end-to-end input latency. The user judges cursor and browser-animation appearance.

The earlier [testing summary](testing-summary-2026-10-30.md) and [capture investigation](reports/capture-fps-2026-10-30.json) describe the state before this encoder optimization. Their approximately 106 FPS limit is historical, not the current measured result.

## What changed

1. **Bounded asynchronous NVENC pipeline.** Four independent GPU inputs, output buffers, and completion events allow capture/submission and output retrieval to overlap. One output thread retrieves and sends compressed frames in submission order. No dependent compressed frame is discarded. If the bounded pipeline is full, an obsolete raw input is discarded before encoding; the tests recorded zero such drops.
2. **Earlier capture-buffer release.** The host copies a WGC frame into owned GPU storage, confirms copy completion, and releases the capture-pool frame before waiting for encoding. Previously, the small capture pool could retain a frame throughout the synchronous encode call. This is a plausible contributor to the earlier low capture rate; its isolated effect was not measured separately from the other changes.
3. **Speed-oriented 120 FPS encoding.** The 120 FPS targets use HEVC preset P1 with single-pass rate control, no B frames, and no lookahead. The nominal bitrate remains 40 Mb/s at native dimensions and 24 Mb/s at the smaller sizes. The 60/90 FPS targets retain preset P3, whose reported multipass mode is 1. P1 can change compression quality at the same bitrate; this tradeoff needs user visual review.
4. **Accurate output pacing.** A process-local high-resolution waitable timer schedules output at the selected frame interval. No global timer-resolution or system display settings are changed beyond the app's existing virtual-monitor configuration.
5. **Brief capture jitter allowance.** Before repeating an image, the host allows up to 2 ms for a pending capture callback. At 120 FPS the full frame period is about 8.33 ms. This improved the measured capture/repeat balance while the output thread maintained the requested stream rate.
6. **More useful telemetry.** Logs retain recent stream/capture/repeat rates and add submission, GPU-copy, output-latency, send, and raw-drop counters. In this pipeline, `encode_ms` is elapsed time from starting a frame's copy/submission to retrieving its output, including queue/wait time. It is not CPU submission time or an isolated hardware-encode measurement.

The display driver, Android decoder, USB/ADB transport protocol, and existing resolution choices did not need replacement. Native HID multi-touch remains unfinished.

## Experiments and unsuccessful approaches

### Encoder phase timing

The new headless `addi-encode-probe` uses generated GPU input and no desktop capture or USB. It warms up for 60 frames, then measures the selected output count. These simple-color workloads are diagnostic comparisons, not desktop performance or quality claims.

An initial benchmark ran alongside the existing live encoder and measured about 57.4 FPS at native resolution. That result was affected by concurrent encoder use. The current stream was then stopped gracefully for isolated comparisons.

| Isolated native experiment | Measured throughput | Finding |
| --- | ---: | --- |
| Original serial output retrieval | 109.73 FPS | About 8.81 ms in the blocking output lock; about 0.20 ms submitting encode work |
| Completion event, still one frame at a time | 109.83 FPS | Moving the wait to an event alone did not improve throughput |
| Four-buffer pipeline, P3 | 113.45 FPS | Overlap alone remained below the 120 FPS target on this generated input |
| Four-buffer pipeline, P3 with multipass explicitly disabled | 128.54 FPS | Small margin on this workload; not selected as the 120 FPS profile |
| Four-buffer pipeline, P1, single pass | 304.44 FPS | Substantial generated-input headroom; selected for 120 FPS targets |

For smaller generated inputs, pipelined P3 measured about 402 FPS at half resolution and 1190 FPS at quarter resolution. P1 measured about 1147 and 3638 FPS respectively. Those rates were uncapped encoder benchmarks, not application stream rates or achievable device refresh rates.

The first asynchronous end-of-stream flush returned **NVENC status 8**. A separately registered flush completion event corrected the EOS implementation. Subsequent benchmark completion and all nine graceful app/mode restarts passed.

### Initial sustained native stream

Before the final 2 ms capture-wait change, 190 three-second intervals from local log times **09:04:45–09:14:13** showed:

| Measurement | Result |
| --- | ---: |
| Mean recent stream rate | 120.000 FPS |
| Recent stream-rate range | 119.811–120.303 FPS |
| Mean capture-consumption rate, including idle/source changes | 114.620 FPS |
| Capture-consumption range | 0–120.200 FPS |
| Mean submission time | 0.578 ms/frame |
| Mean GPU-copy time | 0.386 ms/frame |
| Mean copy-to-output latency | 5.310 ms/frame |
| Mean socket-send duration | 0.108 ms/frame |
| Dropped raw frames | 0 |

The zero-capture intervals are retained in the evidence. A source with no new updates can legitimately produce repeated video frames. This approximately 9.5-minute record demonstrates stable output pacing across the observed source changes; it does not establish 120 distinct images/s throughout the whole period.

### Browser animation checks

The user reported judging both browser FPS tests and cursor motion. A temporary Chrome window with a separate workspace profile was used to measure `requestAnimationFrame` independently of stream counters. The helper connected only to its own loopback debugging endpoint, never to the user's normal browser profile, and saved no screenshots.

Two initial diagnostic runs produced zero animation samples: the page remained `document.hidden=true`, even after the helper explicitly showed its window. The first summary calculation also divided by zero; this was changed to an explicit diagnostic error. Those failed attempts are preserved in the structured evidence, not interpreted as browser frame-rate measurements.

With Chrome's diagnostic active-page emulation enabled and native-window occlusion disabled for that isolated process, nine stable one-second samples averaged **164.9997 rAF callbacks/s**, with a range of **164.9835–165.0099**. The window reported the virtual screen and devicePixelRatio 1.5. This supplies a source cadence above 120 for a diagnostic animation. It is **not** a result for the user's default browser configuration, a physical device refresh measurement, or proof that every browser FPS test will render at that rate. Normal browser settings were not changed.

## Final nine-mode checks

Each mode started through the packaged Windows controller, waited for connection/warmup, and ran the temporary GPU moving-pattern probe for nine seconds. The table shows the last recorded host interval in each check; the JSON preserves all recorded intervals, capture-probe results, and Android decoder startup averages.

| Resolution | Target | Sent FPS | Capture FPS | Repeats/s | Dropped raw |
| --- | ---: | ---: | ---: | ---: | ---: |
| Native 3200 × 2136 | 60 | 59.994 | 59.994 | 0 | 0 |
| Native 3200 × 2136 | 90 | 89.973 | 89.973 | 0 | 0 |
| Native 3200 × 2136 | 120 | 120.030 | 120.030 | 0 | 0 |
| Half 1600 × 1068 | 60 | 60.001 | 60.001 | 0 | 0 |
| Half 1600 × 1068 | 90 | 90.324 | 90.324 | 0 | 0 |
| Half 1600 × 1068 | 120 | 119.959 | 119.625 | 0.333 | 0 |
| Quarter 800 × 534 | 60 | 59.836 | 59.836 | 0 | 0 |
| Quarter 800 × 534 | 90 | 90.214 | 89.551 | 0.663 | 0 |
| Quarter 800 × 534 | 120 | 120.333 | 120.333 | 0 | 0 |

All nine last stream-rate intervals were within 5% of their targets. Android's short startup averages can slightly exceed the target because decoding starts after some data is already queued; they must not be presented as higher sustained output capability. The tests restored the user's saved native120 setting afterward.

## Receiver recovery

Two corrected checks force-stopped only `dev.addidisplay` on Android, relaunched it using saved pairing preferences, and waited for frame statistics **after a new Connected record**. The same Windows host survived both. First new-session statistics arrived about **4.32 s** and **3.99 s** after initiating relaunch; this includes the three-second statistics interval and is not a precise connection-latency measurement.

An earlier polling version could accept a final old-session statistics line. Its timings were rejected. Its PowerShell output also initially serialized provider metadata attached to strings; the corrected helper writes plain log strings, and only sanitized evidence is retained for that attempt.

The expected session log error on client termination was `USB video send stalled/disconnected`. The host returned to listening and accepted the next viewer connection. These are receiver-process termination tests, not physical cable-disconnect, sleep/wake, or long-term driver recovery tests.

## Final native120 observation after recovery

The final connection began at local log time 09:19:56. Excluding its first two reporting intervals, 84 samples from **09:20:05–09:24:15** yielded:

| Measurement | Mean | Range |
| --- | ---: | ---: |
| Streamed FPS | 119.998 | 119.663–120.318 |
| Capture frames consumed/s | 119.978 | 119.531–120.318 |
| Host repeats/s | 0.0198 | 0–0.3333 |
| Submission time | 0.541 ms | 0.505–0.558 ms |
| GPU-copy time | 0.380 ms | 0.343–0.393 ms |
| Copy-to-output latency | 6.043 ms | 4.972–6.155 ms |
| Socket-send duration | 0.0961 ms | 0.0911–0.0994 ms |
| Dropped raw frames | 0 | 0 |

The corresponding Android snapshot reported **119.9929 output buffers/s**. Display diagnostics showed `peakRefreshRate=120.00001` and `vsyncRate=120.00001` for the active mode. Host intervals and the Android session average cover different windows; they establish consistent approximately 120 FPS software delivery, not a synchronized physical-presentation measurement. The app was left streaming with the saved native120 settings.

## Validation and evidence

- Native Release build and CTest passed; the protocol executable contains 78 protocol, mode, contact, and transform checks.
- Windows 0.2.2 Release publish and the existing no-window option self-test passed.
- All nine real stream checks and both corrected receiver recovery checks passed.
- The Android app reports the existing hardware HEVC low-latency decoder. Android was not rebuilt or reinstalled for this change.
- No app-output screenshots or visual inspection were performed by the agent. Temporary generated animations were approved and recorded only as timing/counter evidence.
- No driver reinstall, certificate-store change, boot-setting change, shared ADB-server restart, or normal-browser configuration change was performed.

The consolidated [machine-readable report](reports/fps120-optimization-2026-10-30.json) includes all encoder comparisons, initial and final native stream samples, browser attempts, nine-mode checks, receiver recovery, and limitations. Selected final host statistics are preserved in [the host log excerpt](reports/fps120-host-samples-2026-10-30.log). Full development diagnostics remain under `out/reports/`; the rotating runtime log remains under `%LOCALAPPDATA%\addiDisplay`.

## Reproduction

Run these from the source checkout; generated probe executables are in `out/build/Release`:

```powershell
# Generated-input encoder comparisons; stop the live stream for an isolated result.
out/build/Release/addi-encode-probe.exe --frames 480
out/build/Release/addi-encode-probe.exe --frames 480 --async
out/build/Release/addi-encode-probe.exe --frames 480 --pipeline
out/build/Release/addi-encode-probe.exe --frames 480 --pipeline --single-pass
out/build/Release/addi-encode-probe.exe --frames 480 --pipeline --fast

# Real stream checks; the mode helper restores saved settings.
powershell -ExecutionPolicy Bypass -File tools/test-stream-modes.ps1
powershell -ExecutionPolicy Bypass -File tools/test-stream-recovery.ps1

# Optional isolated Chrome diagnostic; requires the installed websocket-client module.
python tools/browser-fps-probe.py --seconds 24
```

The helpers that open temporary windows affect only this project's virtual display and isolated diagnostic browser. Monitor placement, frame timing, and rendering behavior can vary on another PC. Longer interaction, thermal, physical presentation, cursor/input latency, and visual-quality checks remain separate work.

Implementation references consulted: [NVIDIA's NVENC programming guide](https://docs.nvidia.com/video-technologies/video-codec-sdk/13.0/nvenc-video-encoder-api-prog-guide/index.html#asynchronous-mode) and its installed `nvEncodeAPI.h`, especially asynchronous output handling, ordered completion, buffer counts, and cleanup.
