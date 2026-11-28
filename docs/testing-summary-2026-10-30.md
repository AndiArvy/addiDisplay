# Testing and findings — 2026-10-30

This is the historical record before Windows app 0.2.2. The later [120 FPS optimization report](120-fps-optimization-2026-10-30.md) records the encoder changes and successful approximately 120 FPS stream checks that supersede the throughput limits below. Version 0.3.0 adds [native USB accessory transport](usb-accessory-2026-10-30.md), packet-reader fixes, and a tested server OFF/file-transfer restoration path.

## Current result

The Windows controller and Android viewer have the supplied logo and banner. Both app versions are 0.2.1; Android versionCode is 3. The capture fix was applied to the development package without another version increment. The display driver remains v0.2.0 and the wire protocol remains v1.

The investigation confirmed that the app sends repeated images when Windows capture supplies fewer frames than the requested stream rate. Removing the additional Windows Graphics Capture (WGC) minimum interval improved the controlled moving-pattern test: the updated native120 stream consumed about 103–106 capture frames/s. Full native120 throughput has **not** been achieved.

After the test pattern closed, ordinary-content logs again showed roughly 52–58 capture frames/s while sending about 106 frames/s. The source application's render rate was not measured. Therefore, the controlled result demonstrates that this capture path can exceed 60 FPS, but does not establish that every source or configuration now delivers more than 60 distinct images/s. The user's original real-content complaint needs another check with a source whose render cadence is known.

## Evidence and scope

- [Progress history](../PROGRESS.md): earlier setup, driver debugging, app milestones, and this session's changes.
- [Structured capture measurements](reports/capture-fps-2026-10-30.json): passive probes, moving-pattern comparison, and fixed-stream sample.
- [Selected host log lines](reports/capture-host-samples-2026-10-30.log): before the fix, during generated motion, and after the pattern closed.
- [Earlier nine-mode checks](reports/app-modes-0.2.0.json): startup/decoder measurements from October 29, before this capture fix.
- Development-only raw probe outputs: `out/reports/capture-interval-investigation.json`, `capture-animation-investigation.json`, and `capture-fixed-stream-investigation.json`.
- Full rotating Windows session log: `%LOCALAPPDATA%\addiDisplay\server.log`. Only selected frame-statistics lines are copied into the persistent report; session tokens are not included.

This report consolidates existing testing. No additional performance benchmark was run solely to write it. Historical results below are identified separately from this session's measurements.

## Branding implementation and checks

The artwork came from `image/logo.png` (626 × 626) and `image/banner.png` (2508 × 627). The original files were preserved.

| Check | Result |
| --- | --- |
| Windows Release publish | Passed after branding changes and again after capture/UI changes |
| Windows icon decoding | Nine frames decoded: 16, 20, 24, 32, 40, 48, 64, 128, and 256 pixels square |
| Executable icon extraction | Embedded executable icon decoded successfully at 32 × 32 |
| WPF embedded resources | Logo, banner, icon, and compiled application/window markup present |
| Windows option self-test | Passed: device-derived resolutions, even rounding, and unlocked native120 |
| Android debug build | Passed; final APK metadata reports 0.2.1 / versionCode 3 |
| Android launcher metadata | Adaptive launcher icon referenced by the built manifest |
| APK image resources | Both PNG assets decoded from the APK at their original dimensions |
| Upgrade handling | Windows checks for Android 0.2.1, allowing an older installed APK to be upgraded |
| Package integrity | File hashes checked; ZIP checked for both apps and the capture evidence |

Windows uses the logo for the executable/window and sidebar, with the banner above connection controls. Android uses a padded adaptive icon and a proportional banner in the connection/Settings panel. The banner disappears with that panel during streaming.

The agent inspected the supplied artwork, but did not inspect screenshots or the apps' displayed output. User review of appearance remains separate from build/resource checks.

## FPS investigation

### Initial observation

The user reported motion near 60 FPS even when the app's FPS counter was higher, and confirmed that Windows' **Capture (before repeats)** also stayed near 60. Native120 host logs showed about 106 streamed frames/s and roughly 50–55 capture frames/s. At a different point before the fix, captured throughput had been approximately 58 FPS.

The host repeats its latest encoder input when no new capture frame is available. Consequently, a high stream/decoder count can coexist with lower-rate motion. Android counts decoder output buffers released for rendering; it does not count unique images or measure physical panel scanout.

Read-only Android state during a native90 session showed an active 90 Hz panel mode and approximately 88.6 decoder outputs/s. That observation did not support a universal 60 Hz panel limit in that session. It does not prove panel behavior for every mode.

### Passive capture probes at a configured 90 Hz

The probe captured only the already-active addiDisplay monitor. It did not reconfigure displays, encode frames, save screenshots, or inspect user pixels.

| Requested minimum interval | Duration | Capture frames | Capture FPS | Median timestamp gap |
| --- | ---: | ---: | ---: | ---: |
| Target period: 11,111.1 µs | 5.013 s | 276 | 55.057 | 18.182 ms |
| 0 µs | 5.012 s | 277 | 55.265 | 18.182 ms |
| 1,000 µs | 5.011 s | 277 | 55.281 | 18.182 ms |
| Target period, repeated | 5.015 s | 275 | 54.832 | 18.182 ms |

Removing the interval alone did not raise capture throughput for this uncontrolled source. That experiment could not distinguish a low source render rate from other capture/compositor constraints. Global DWM composition timing was approximately 165 Hz; this is not a device-panel measurement.

### Generated moving-pattern probes at a configured 120 Hz

A temporary GPU-rendered rectangle was displayed only on the non-primary virtual monitor. The test closed its window automatically. It recorded timing and counters, without reading or saving image pixels. The animated tests and app restart were approved through the execution tool.

| Minimum interval | Duration | Capture frames | Capture FPS | Animation presents/s | Median / p95 timestamp gap |
| --- | ---: | ---: | ---: | ---: | ---: |
| Former target period: 8,333.3 µs | 6.005 s | 419 | 69.779 | 103.587 | 12.121 / 24.243 ms |
| 0 µs | 6.002 s | 981 | 163.435 | 164.102 | 6.061 / 6.061 ms |
| Fixed-path verification: 0 µs | 12.001 s | 1894 | 157.818 | 158.068 | 6.061 / 6.061 ms |

The animation's own presentation rate changed between runs, so these are not comparisons at an identical independently controlled source cadence. They demonstrate higher achievable capture delivery after removing the interval; they do not quantify its isolated effect on every source. Probe rates above the configured 120 Hz must not be interpreted as physical device refresh or 163 distinct displayed frames/s.

### Updated live native120 stream

The packaged host and Windows UI were replaced after a graceful shutdown, then restarted with the user's saved native-resolution / 120 FPS settings. Android 0.2.1 was already installed. No driver reinstall or Android rebuild was required for this capture change.

During stable generated-motion intervals, the host reported about 103–106 capture frames/s. One recorded three-second interval was:

| Measurement | Value |
| --- | ---: |
| Streamed frames/s | 106.136 |
| Capture frames consumed/s | 103.474 |
| Host-repeated frames/s | 2.66172 |
| Average synchronous copy/encode time | 9.25327 ms/frame |
| Average send time | 0.163793 ms/frame |
| Android decoder output rate, session average | 106.0023 buffers/s |

The Android value is a session average, not a measurement over exactly the same three-second interval. Copy/encode timing includes the synchronous `Encoder::encode` path; GPU copy, conversion, driver waiting, and encoding have not been timed separately. Send timing measures the host's socket-send path, not physical USB latency or end-to-end latency.

Following the animation, local logs from 08:43:45 through 08:45:13 showed ordinary-content capture around 52–58 FPS, about 106 streamed FPS, and roughly 48–55 host repeats/s. Source rendering was uncontrolled. This limitation remains recorded rather than treating the generated-motion improvement as a universal fix.

## Changes made

- WGC `MinUpdateInterval` now defaults to zero. The host's encoder loop still paces output to the requested target.
- Startup logs record the effective minimum interval and whether the OS supports interval control.
- Host logs record recent stream, capture, and repeat rates, plus average copy/encode and send durations.
- Windows counters prefer the latest approximately three-second interval instead of a cumulative session average; older host log formats remain supported.
- Added `addi-capture-probe` to the native build for repeatable timing diagnostics on this project's active virtual monitor.
- Preserved the existing display driver, Android decoder, resolution choices, and native-touch status.

## Build and validation results

`tools/build-windows.ps1` passed after the capture change. CTest passed, and the protocol executable reported **78 checks passed**, covering protocol bounds, mode derivation, contact lifecycle, and coordinate transforms. These tests do not validate visual smoothness or sustained hardware throughput.

The updated Windows app's existing `--self-test` passed. The diagnostic probe compiled successfully after its final argument-validation change. Package hashes and ZIP contents were checked after refreshing the binaries and documentation.

### Non-product failures and observations

- Android's Kotlin daemon could not create a marker under the sandbox-restricted user profile. Gradle's fallback compiler completed the build. Android metrics initialization also logged a profile-access warning.
- An APK resource check initially gave WPF a non-seekable ZIP-entry stream and failed to decode it. Copying the entry to a seekable memory stream made both image checks pass. This was a verification-script issue.
- An initial ZIP-content check assumed `/` entry separators; PowerShell's archive used `\`. Normalizing separators made the contents check pass. No missing application file was found.
- Git's repository-ownership warning was handled per command with `-c safe.directory=D:/Project/addiDisplay`, without changing global Git configuration.
- Existing session logs contained an earlier driver-setup failure and an APK install rejection (`INSTALL_FAILED_VERIFICATION_FAILURE`). These were observed while diagnosing, not operations performed as part of the capture fix. Later read-only package metadata confirmed Android 0.2.1 was installed, and streaming resumed.
- No boot settings, machine certificate stores, driver installation, or shared ADB-server lifecycle were changed by this investigation.

## Historical mode checks, before this fix

The October 29 v0.2.0 startup samples covered all nine combinations. These values count decoder outputs, including repeats:

| Resolution | 60 FPS target | 90 FPS target | 120 FPS target |
| --- | ---: | ---: | ---: |
| Native: 3200 × 2136 | 60.32 | 88.30 | 107.47 |
| Half: 1600 × 1068 | 60.45 | 89.30 | 111.90 |
| Quarter: 800 × 534 | 60.04 | 88.51 | 106.93 |

The full nine-mode matrix was **not rerun after the capture fix**. Earlier reports establish successful startup and short decoder throughput samples, not 120 distinct desktop updates/s. Earlier driver-signing, startup, and capability work remains documented in [driver status](driver-status.md), [the progress log](../PROGRESS.md), and the other files under `docs/reports/`.

## Remaining work and recommended next experiments

1. Measure a known source's render/present cadence independently while comparing capture settings, then ask the user to judge motion in their actual workload. A source that renders at 60 FPS cannot supply 120 distinct images/s.
2. Split the synchronous copy/encode timing into GPU copy/conversion, submission, and output wait. The measured approximately 9.3 ms serial path exceeds the 8.33 ms budget for 120 FPS; it is not proof of a hardware encoder ceiling. A bounded asynchronous encode pipeline is a candidate to investigate, not an implemented or measured improvement.
3. Repeat the nine-mode matrix after performance changes, recording recent capture/repeat rates as well as decoder outputs. Then run sustained-use, reconnect, sleep/wake, thermal, and latency checks.
4. Measure physical presentation/end-to-end latency separately if required. No physical scanout, pixel-uniqueness, or end-to-end latency claim follows from these software counters.
5. Native HID multi-touch remains an unfinished milestone; its compiled prototype has not been installed or validated end to end.

## Reproducing the capture probe

Start the virtual display first. The probe refuses to activate monitors or capture an unrelated physical display.

```powershell
out/build/Release/addi-capture-probe.exe --seconds 6
out/build/Release/addi-capture-probe.exe --seconds 6 --animate
out/build/Release/addi-capture-probe.exe --seconds 6 --animate --interval-us 8333
```

`--animate` opens a temporary moving-pattern window on the non-primary virtual display. Compare runs at the same resolution/rate and record the animation presentation rate too. Durations are bounded to 1–60 seconds and intervals to 0–1,000,000 microseconds. The command-line approximation of the former native120 interval is 8333 µs; the original code used 8333.3 µs.
