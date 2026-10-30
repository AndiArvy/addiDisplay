**addiDisplay progress log**

Current acceptance (revised by user): configurable **3200 x 2136 at 60 fps** or **1600 x 1068 at 120 fps**, with native HID multi-touch. Half resolution means half of each dimension, not 1920 x 1080. Native 144 Hz remains a later objective.

**2026-10-28 - Planning**

- Inspected the PC and POCO Pad X1 over ADB; confirmed native panel modes and ten touch slots.
- Agreed on USB/ADB, personal use, and development driver testing.
- Planned IddCx virtual display and VHF touchscreen with a shared monitor identity.
- HEVC preferred; H.264 baseline/fallback; AV1 conditional on working hardware decode.
- Secure Boot enabled. No boot configuration or driver installation changes made.

**2026-10-28 - Implementation foundation**

- Added a pinned Android Gradle/Kotlin project, manifest, project-local dependency bootstrap, and build script.
- Located installed IddCx headers/libraries in versioned WDK directories; the initial planning search missed these.
- Initialized Git on main; excluded tools, caches, outputs, and signing material.
- Normal sandbox execution failed after Git initialization with `helper_unknown_error: setup refresh had errors`. Initial progress-log write and commit could not run.
- On retry, the approved execution path restored project access. Normal sandbox remains unavailable.
- Fixed bootstrap selection of duplicate Android platform metadata entries. Downloads are verified against publisher checksums.

Current checkpoint: build/deploy a tablet capability probe, inspect 3200 x 2136/144 decoder support, and establish the Windows host/protocol tests. No successful builds or deployments recorded yet.


**2026-10-28 - First successful builds**

- Windows Release build passed with MSVC 19.44 / Windows SDK 10.0.26100.0.
- Protocol suite passed **64 checks** covering malformed headers, lengths, touch sequencing, contact identity/lifecycle, maximum contacts, stale generations, and viewport transforms.
- Live NVENC session opened successfully on the RTX 4060 Laptop; H.264, HEVC, and AV1 encode GUIDs present. Report: docs/reports/windows-capabilities.json. Capability values are not throughput measurements.
- Wrote IddCx display prototype with stable shared identity, native 3200 x 2136 at 144/120/90/60 and 1600 x 1068 at 60, and swap-chain consumption/teardown. Compiled and linked AddiDisplay.dll. Current frame consumer discards frames; video bridge is not yet implemented.
- Wrote VHF touchscreen prototype with ten contacts, restricted/exclusive IOCTL interface, full-frame validation, contact maximum feature report, and a 500 ms producer watchdog. Compiled and linked AddiTouch.sys. Runtime HID behavior remains untested.
- Installed WDK files are sufficient for CMake-based binary builds. The separate Visual Studio driver vcxproj fails because WindowsUserModeDriver10.0 integration is missing. Driver package/catalog validation and signing remain outstanding.
- Android debug APK built successfully using pinned AGP 8.9.2, Kotlin 2.1.20, Gradle 8.11.1, JDK 17, API/build tools 35. Fixed Google's duplicate platform metadata selection to choose the base API 35 archive.
- APK installation initially could not execute because automatic approval review reached its usage limit, not because of a safety rejection. Retrying after the user's continue instruction.
- No Windows drivers installed, certificates trusted, or boot settings changed.


**2026-10-28 - Tablet evidence and configurable target revision**

- APK deployed successfully. Fixed an Android startup crash by requesting fullscreen controls after creating the window view.
- Runtime enumeration exposes hardware AVC/HEVC decoders, but no hardware AV1 decoder. Native-resolution advertised rate ranges are approximately 77-78 fps. Configure/start at 144 succeeds without a bitstream, which does not establish throughput.
- Initial UI timing observed a 120 Hz active panel mode despite requesting 144. This is UI scheduling evidence only.
- Reports saved in docs/reports/tablet-capabilities.json and tablet-display-timing.json.
- User revised initial target to configurable native 60 fps or half-dimensions 120 fps, explicitly correcting Full HD to 1600 x 1068. Updating app settings and monitor modes accordingly.


**2026-10-28 - Configurable presets verified on the tablet**

- Added a persistent app selector for Native (3200 x 2136 / 60 fps) and Half resolution (1600 x 1068 / 120 fps).
- Both profiles are advertised as supported by every exposed non-secure hardware AVC/HEVC decoder. Configure/start passed for both profiles; full bitstream throughput has not been measured.
- Deployed the revised APK, exercised both profiles, and saved separate reports in docs/reports/tablet-native60.json and tablet-half120.json.
- Changed the selector through the actual Android UI, force-stopped/relaunched the app, and verified the native60 selection persisted in settings and in the visible selector.
- Updated IddCx mode enumeration and rebuilt Windows binaries. All 64 protocol/contact checks still pass.
- Panel/UI timing remains affected by Android's dynamic refresh behavior and idle scheduling. Timing reports must not be treated as achieved video frame rates.

Next engineering checkpoint: bounded GPU frame bridge and host/Android video transport, real HEVC streaming measurements for both presets, and validated/test-signed driver packages for controlled native-touch installation. No functioning second-monitor stream is claimed at this checkpoint.

**2026-10-28 - Secondary-display implementation and startup investigation (ongoing)**

- Implemented WGC virtual-monitor capture, NVENC HEVC, bounded USB/ADB transport, Android hardware decoding, profile switching, and start/stop scripts.
- Native60 synthetic stream: host ~60 fps; tablet hardware decoder ~60 output buffers/s. Actual extended desktop still blocked; half120 throughput untested.
- Located WDK packaging tools; INF validation/catalog generation passed. Signed DLL/catalog and installed only Root\ADDI_DISPLAY. Added our development certificate to machine Root/TrustedPublisher; boot settings unchanged; touch driver not installed.
- Install v0.1.0: Code 31. Fixed monitor-mode sync divider, initialized adapter attributes, added startup events/ClassVer, rebuilt v0.1.1; tests and packaging passed, but Code 31 persisted.
- Normal event logs lacked detail. Temporary UMDF operational logging revealed loader error 0xD000000D. Multi-provider ETW command produced no trace file; operational events were sufficient. Restored channel setting.
- Scoped CDB attachment confirmed DLL load succeeds, then WDF VersionBind returns 0xC000000D before DriverEntry; signing is not the observed failing stage. Corrected debugger breakpoint handling after first attempt paused. Temporary per-driver debug settings restored after runs.
- Next: resolve UMDF binding mismatch, verify Windows extended desktop on tablet, exercise both profiles. Detailed local evidence: out/reports/ (ignored by Git); this log records compact decisions/results.

- Root cause found in WDK wdffuncenum.h: missing UMDF_VERSION_MINOR made WdfMinimumVersionRequired = UINT_MAX. Added explicit UMDF 2.25 and corresponding KMDF 1.33 build definitions; validating rebuilt package next.
- v0.1.2 loads and initializes its adapter successfully; monitor arrival exposed a second invalid-parameter error. Added the missing custom video-standard value (255) from the reference timing contract; testing v0.1.3.
- v0.1.3: driver healthy (problem code 0), monitor arrival succeeds. Legacy ChangeDisplaySettingsEx activation fails (-1); switching host activation/detach to explicit CCD paths while preserving other active displays.
- Found initial GPU clone routing: source adapter/name differs from the virtual adapter. Match the target by shared container ID, allocate an independent source, and re-query after applying. Real native-resolution Windows desktop reached the tablet (visually verified); ~47 decoder outputs/s during animated wallpaper. Adding rate pacing and separate captured-frame counts, plus readable host error packets for the reported EOFException.

**2026-10-29 - Usable apps requested**

- Video checkpoint: real extended desktop verified in native60 (~60 output buffers/s) and half120 (~109/s); fresh capture rates are logged separately. Windows/Android builds and protocol checks pass.
- User requests Windows server UI and modern Android UI, tablet-derived native/half/quarter resolutions, independent 60/90/120 FPS dropdowns, optional FPS overlay, and unlocked unsupported targets (including native120).
- From this point, no screen capture or visual inspection by the agent. User will judge appearance and display output; validation uses builds, device state, and logs.
- Next: dynamic mode negotiation/driver modes, both app UIs, packaging, automated checks, then user visual review.
- Added runtime IddCx control interface with bounded native dimensions and nine derived modes. Android now reads maximum physical display mode, offers independent resolution/FPS dropdowns, saves overlay settings, and attempts unsupported decode rates. Windows WPF server UI implemented; initial build caught source encoding, corrected to UTF-8. Packaging and device tests next.
- Windows app package assembled with driver setup, tablet discovery, dynamic dropdowns, start/stop, per-user settings, bounded logs, and automatic APK installation. Native/mode tests pass; WPF option self-test passes without showing a window. New Android APK deployed. Runtime mode tests await the native Windows UAC approval for the driver update; no screen output inspected.
- Windows UAC returned "operation was canceled by the user" for the v0.2.0 driver install. No new driver was installed; existing v0.1.3 remains. App artifacts are ready for nonvisual startup validation; new mode streaming requires the user to complete Set up display driver.
- User could not see the first UAC prompt; relaunched once and received approval. v0.2.0 installed as oem278.inf, problem code 0. Dynamic control/real extended desktop now work; native90 measured ~88, forced native120 ~107, half120 ~112 decoder outputs/s in short checks. No screen output inspected.
- Fixed Windows connection-status overwrite and wake the tablet at startup; added unlock guidance. Latest package builds, UI option self-test, and 78 protocol/mode/contact checks pass. Installation receipt copied into app logs for packaged uninstall.
- Completed all nine native/half/quarter x 60/90/120 app stream checks and clean reconnects; saved compact measurements in docs/reports/app-modes-0.2.0.json. The crash buffer contained only earlier Oct 28 failures. User visual/overlay review remains pending; native HID touch remains unfinished.

**2026-10-30 - Resume and package checkpoint**

- Final read-only check on Oct 29 was interrupted by automatic approval review usage limits. Resumed successfully; tablet is connected and v0.2.0 driver remains healthy. Existing apps had closed after the USB disconnect; restart for user review. Preserve the unrelated untracked image/ folder without opening its contents.
- Release folder and ZIP include both apps, signed display driver, setup/removal scripts, documentation, and file hashes. Windows app reopened for user review; Git checkpoint records the completed video-app milestone.
- User reports image does not look like 120 FPS. Live native120 counters confirm ~106 sent/decoded versus ~58 captured frames/s; repeated frames inflate video counts. Clarified Windows sent/capture labels and Android decoded-FPS label/settings text. Full-rate fresh capture remains unresolved; no claim of 120 distinct images/s.
- Per user preference, Android overlay now shows rounded whole-number FPS (for example, 106 FPS), replacing the decoded-FPS label and decimal. Android build passed and updated APK installed; refreshed release APK/ZIP.
- Release ZIP refresh initially hit the running Windows DLL file lock; close the app before rebuilding the archive. Added persisted Android Minimize Settings button option, keeping a small gear shortcut to reopen the panel.
- Android build passed and updated APK installed with integer FPS and compact Settings shortcut. Refreshed complete package after closing Windows app to release its DLL; restarted using saved stream settings.

**2026-10-30 - App branding (0.2.1)**

- User authorized using `image/logo.png` and `image/banner.png` for both apps. Read project documentation and capability/measurement reports; inspected the supplied artwork.
- Windows embeds the original logo/banner, generates a nine-size executable/window icon during the build, and displays the logo in its sidebar and banner above connection controls. Android uses a padded adaptive launcher icon and a banner in the Settings/connection panel. Original artwork is preserved, with proportional scaling.
- Raised both app versions to 0.2.1 and Android versionCode to 3 so the Windows launcher updates existing tablet installations. Display driver and protocol remain at their existing versions.
- Windows Release publish, existing option self-test, icon-frame decoding, embedded-resource checks, and Android debug build passed. Android's Kotlin daemon could not write its user-profile marker in the sandbox; Gradle successfully compiled with its built-in fallback. No screen capture or app-output visual inspection performed.

**2026-10-30 - Investigation of approximately 60 FPS motion**

- User confirmed high stream/decoder counts but approximately 60 FPS motion and Capture (before repeats). Existing logs showed about 106 streamed frames/s with only 50â€“55 captured frames/s at native120. Android's requested panel mode was active; a 90 FPS session had a 90 Hz active panel.
- Added a nonvisual `addi-capture-probe` for only the already-active project monitor, with capture timestamps, configured interval, and optional temporary GPU animation. It does not save screenshots or inspect user image pixels; animated tests and app restart were approved through the execution tool.
- Passive source capture measured about 55 FPS at 90 Hz regardless of interval, demonstrating that low-rate source content alone is insufficient for this comparison. With generated motion at native120, the old 8.333 ms minimum interval delivered 69.8 capture frames/s; zero interval delivered 163.4. Global compositor timing was about 165 Hz. The animation's own present rate also changed between these samples; these are throughput observations, not physical panel or visual measurements.
- Removed the additional WGC throttle (MinUpdateInterval = 0); output remains paced by the encoder loop. The updated native120 stream consumed about 103â€“106 capture frames/s during generated motion, with roughly 0â€“3 repeated frames/s in stable intervals. The separate probe observed 157.8 capture frames/s during the 12-second verification.
- Instrumented recent send/capture/repeat rates and average copy/encode/send duration. Windows counters now prefer recent three-second rates over session averages. The remaining synchronous copy/encode step measured about 9.3 ms/frame versus an 8.33 ms budget for 120 FPS; USB sends measured about 0.16 ms/frame. Full native120 throughput remains unresolved and is not claimed.
- Rebuilt native host and Windows UI; all 78 protocol/contact/mode checks and existing Windows self-test passed. Updated the packaged apps and restarted with the user's saved native120 settings. No driver reinstall or Android rebuild was needed for this fix. Compact evidence: `docs/reports/capture-fps-2026-10-30.json`.

**2026-10-30 - Consolidated testing record**

- Added [the testing summary](docs/testing-summary-2026-10-30.md), covering branding/resource checks, all capture-probe runs, live-stream timing, build/self-test results, verification-script failures, historical nine-mode results, remaining uncertainty, and reproduction commands.
- Preserved selected sanitized host statistics in `docs/reports/capture-host-samples-2026-10-30.log` and expanded the structured capture report with the passive probes. Corrected the comparison field to a plain JSON array.
- Recorded an important limit on the earlier conclusion: after the generated pattern closed, ordinary-content capture returned to roughly 52â€“58 FPS. The source render rate was not measured. Exceeding 100 capture FPS under generated motion disproves a universal 60 FPS capture ceiling, but does not prove the user's real-content complaint is fully resolved. The full nine-mode matrix was not repeated after this fix.
- Updated the packaging script to include the detailed summary and selected log evidence. Refreshed packaged documentation and integrity hashes without restarting the running apps. No new performance measurements were run just to prepare this summary.

**2026-10-30 - 120 FPS encoder optimization (Windows 0.2.2)**

- User requested implementation toward 120 FPS and a log of all experiments; clarified that browser FPS tests and cursor smoothness are the real workload. Complete findings: [120 FPS optimization report](docs/120-fps-optimization-2026-10-30.md).
- Added headless encoder phase/throughput probes. Initial concurrent-session results were affected by the running stream; isolated serial native throughput was 109.73 FPS. Replacing the output wait with a completion event alone yielded 109.83 FPS, so that approach did not solve the limit.
- Implemented four bounded asynchronous GPU input/output slots with ordered output retrieval on a separate thread. Confirmed GPU-copy completion before returning WGC pool frames. Initial asynchronous EOS flush failed with NVENC status 8; a dedicated registered flush event fixed cleanup. Pipelined P3 measured 113.45 FPS on generated native input, P3 single-pass 128.54, and P1 single-pass 304.44; these are encoder microbenchmarks, not desktop/scanout claims.
- 120 FPS targets now select P1 single-pass at the existing nominal bitrate; 60/90 FPS retain P3. Logged the possible compression-quality tradeoff for user review. Added process-local high-resolution pacing and a 2 ms capture-callback jitter allowance. No global timer or normal browser settings changed.
- A roughly 9.5-minute initial pipeline record averaged 120 streamed FPS with zero raw drops; all source changes and idle intervals were retained (mean capture 114.62 FPS, including zero-update intervals). After the final jitter allowance, the native120 moving-pattern sample measured about 120 capture FPS with zero repeats in its last interval.
- Retested all nine combinations with generated motion; all last stream intervals were within 5% of target and no raw drops were recorded. The userâ€™s saved native120 configuration was restored. Two corrected abrupt Android-viewer stop/reconnect checks passed with the same Windows host; first new-session statistics appeared after about 4.32 and 3.99 seconds, including the reporting interval.
- Isolated Chrome diagnostic attempts initially had no rAF samples because the page was hidden. Fixed empty-sample reporting and used active-page emulation/native-occlusion disabling only in the diagnostic process; stable rAF timing averaged 165 FPS. This is not a default-browser or physical-panel result. The first recovery-polling timings were rejected for accepting old-session statistics; sanitized evidence and corrected checks are preserved.
- Native Release/CTest (78 checks), Windows 0.2.2 Release publish, and existing Windows option self-test passed. Android stays at compatible 0.2.1 and the display driver at 0.2.0; neither was reinstalled for this change. No app-output visual inspection or physical scanout measurement performed. Structured evidence: `docs/reports/fps120-optimization-2026-10-30.json`.
- Final post-recovery native120 observation: 84 stable intervals spanning 250 seconds averaged 119.998 sent FPS and 119.978 capture FPS, with 0.0198 host repeats/s and zero raw drops. Mean submission was 0.541 ms, GPU copy 0.380 ms, copy-to-output latency 6.043 ms, and socket send 0.0961 ms. Android reported 119.9929 decoder outputs/s and a 120 Hz active mode. App left streaming at saved native120; updated package/ZIP contain the full report and selected logs.

**2026-10-30 - Native USB accessory transport and file-transfer toggle (0.3.0)**

- At the user's request, added Android Open Accessory/WinUSB as a separate connection mode with ADB retained. Read the AOA, Android accessory/UsbManager, WinUSB, SuperDisplay help, and spacedesk USB documentation. Scoped startup binding targets the connected POCO/Xiaomi IDs; standard accessory IDs bind inbox WinUSB. The existing ADB server was left running throughout.
- Installed the signed USB package using existing project trust; AOA protocol 2 negotiation succeeded and the tablet re-enumerated into accessory mode. Initial verification incorrectly expected a changed friendly name; fixed verification to use hardware IDs and OEM INF identity and reconstructed the receipt from recorded evidence.
- First native video failed with Android Invalid argument and zero frames. Large BufferedInputStream reads bypassed its buffer and exceeded the accessory descriptor limit. Added an owned 16 KiB transfer reader that preserves partial data, plus six passing regression checks. Added explicit stop framing, persistent descriptor reuse, bounded reconnect boundary scanning, and permission denial handling to address the user's Invalid stream header report. Strict checks remain in normal video parsing.
- Native120 receiver sample: 13,798 outputs / 114.97 s = 120.014/s. Profile changes native120 -> half60 -> native120 succeeded; half60 averaged 60.049 outputs/s. Startup raw drops and two recovered capture-start errors are recorded, without claiming physical scanout or universal visual smoothness. ADB fallback quarter60 passed at 60.107 outputs/s. Native data does not use TCP/ADB; development deployment and log collection still used ADB. Debugging-disabled runtime has not been tested.
- Added Accessory server ON/OFF button. OFF stops streaming, removes only the identified project USB package, refreshes actual driver-store state, and tells the user to reconnect/select File transfer. Invoked the real OFF button: oem280.inf uninstalled/deleted successfully. The user confirmed file transfer works after reconnect; PnP independently showed POCO Pad X1 OK with wpdmtp.inf. Server left OFF. Final ON button was not separately exercised after restoration; it uses the initially tested signed installer.
- Windows Release publish, Android debug build, 79 native protocol/contact/mode checks, six Java packet-reader checks, INF/catalog validation, and signature validation passed. A standalone test command first used the wrong executable name and was corrected. Kotlin daemon marker failure fell back to a successful build. Full test details, failed attempts, primary references, limits and sanitized counters: docs/usb-accessory-2026-10-30.md and docs/reports/usb-accessory-2026-10-30.json. Packaging includes both drivers, toggle helpers and reports in the 0.3.0 bundle.
- Follow-up after file-transfer confirmation: the server was subsequently enabled again through the app (installer receipt 14:31:28), and native120 resumed. Final read-only inspection found Accessory server ON and a live host; preserved that later streaming state. Thus both toggle directions are verified. Another capture-start error at 14:35:37 recovered at 14:35:38. Installed APK SHA-256 matches the packaged fix; final Windows option self-test passed and all 36 packaged file hashes verified. Both driver catalogs have valid signatures. The earlier note that the server was left OFF describes the rollback-test checkpoint, not this later state.
- Final ZIP refresh initially failed because Compress-Archive could not read the running DLL. Resolved by copying the package into a separate workspace staging folder and archiving that copy; the active stream was not stopped.

**2026-10-30 - Android-side resolution/FPS fix (0.3.1)**

- User reproduced Could not capture the given monitor followed by reverting to PC settings. Graphics Capture startup raced monitor reconfiguration; the automatic Android retry then discarded the explicit tablet mode by following the host startup target.
- Added bounded host startup retry using fresh HMONITOR handles and confirmed requested dimensions/rate. Live 0x80070057 startup failures recovered inside the same request. Android now keeps local mode choices across retries for the same host token; a new Windows host resets the override. Kept a stable output surface, joined the previous client, reset lifecycle connection state, saved actual negotiated preferences, and reflected the Android mode in the PC selectors.
- Both 0.3.1 apps deployed. Logs show Android native60 -> native120 -> half90 -> native120, including a 1600x1068 @90 successful handshake. User confirmed the fix works. Nine profile-policy, six packet-reader, and 79 native protocol/contact/mode checks passed; native CTest/Release, Windows Release, Android production and optional instrumentation APK builds passed.
- Separate device-runner installation was declined by Android, so its automated selector/background-resume scenarios were not run. Used actual app controls, event/counter logs, and user confirmation instead. Temporarily hid FPS overlay to inspect control hierarchy without screenshots; a cleanup Back action backgrounded the viewer, which was reopened and verified streaming with overlay restored true. No USB/display driver changes or shared ADB server restart.
- Build failures: PowerShell Stop converted daemon-marker stderr into termination; command-line compiler property was parsed incorrectly. Project-local in-process compilation resolved these. Detailed evidence and limitations: docs/android-profile-fix-2026-10-30.md and docs/reports/android-profile-fix-2026-10-30.json. 0.3.1 package assembled from an isolated copy to preserve the running session.

**2026-10-30 - Windows and Android UI refresh (0.3.1)**

- Implemented the requested navy/mint design tokens, readable Segoe UI typography, compact branding, consistent cards and controls, dark expanders/scrollbars, keyboard focus, and associated input labels. Replaced the large dashboard banner with a compact header and operational connection badge.
- Split Windows into Dashboard, Settings, Diagnostics, and About. The dashboard centers on the tablet card, proportional resolution/FPS controls, streaming actions, and separate target/sent/unique-capture metrics. Connection method, accessory service management, and display driver repair now live in Settings; technical identifiers and performance explanations are expandable.
- Added disconnected, detected, ready, connecting, streaming, reconnecting, and error states. Streaming requires host confirmation. Apply changes appears only for pending settings and disappears when selections are reverted. Stop remains available while waiting for tablet permission. Errors clear stale metrics and offer Diagnostics; failed discovery clears stale device selections. USB service state must be known and enabled before direct streaming can start.
- Added compact navigation below 900 logical pixels, 1240-pixel maximum content width, a 640 by 520 minimum window, initial sizing within the Windows work area, saved window bounds, a supported dark native title bar, and an Arrange displays shortcut. Closing stops the stream; minimizing keeps it running. No tray or update service was added.
- Android follows the shared palette, compact branding, clearer resolution/target FPS labels, secondary preferences under More settings, and change-aware Apply controls. Preserved USB negotiation and profile selection behavior. Updated the existing profile-change instrumentation's connection detection for the new Apply label.
- Windows Release build/publish, published option self-test, Android debug build, and Android instrumentation APK build passed. Added hardware-independent WPF checks for empty/ready/unauthorized states, multiple devices, USB service gating, transitions, pending/reverted settings, independent FPS parsing, error recovery, and navigation. Rendered fixture layouts cover minimum/compact/wide windows and 100%, 125%, 150%, and 200% scaling. Reviewed generated fixture images only; no live desktop/tablet screen capture was used for this UI work. Physical streaming and real monitor DPI transitions have not been revalidated after the redesign.
- A preview package was initially staged while the Windows app was running. After the user closed it, published the final build into `out/app/addiDisplay`, copied the new Android APK, refreshed documentation and integrity hashes, and rebuilt `out/app/addiDisplay-0.3.1-win-x64.zip`. See docs/ui-refresh-2026-10-30.md for reproduction commands and limits.
- At the user's request, installed the packaged APK on the connected Android tablet using `adb install -r`; ADB returned Success. Package inspection confirmed version 0.3.1 and last update 2026-10-30 15:18:52. Installation alone does not establish visual or streaming validation.

**2026-10-30 - Project ownership and ongoing Git checkpoints**

- Git refused the repository because `.git` belonged to the sandbox account. The user requested ownership of the whole project. An initial non-administrator ownership attempt failed; the following permission pass was incomplete. Used the project-scoped elevated helper `tools/transfer-project-ownership.ps1` through a Windows administrator prompt to complete the transfer.
- Final ownership pass processed 39,619 entries and final permission pass processed 39,620 entries, both with zero failures. Verified that the project root and `.git` belong to `ARVY\andia`, that the account has FullControl, and that ordinary `git status` succeeds without a safe-directory override. Receipts remain in ignored `out/ownership-transfer/`.
- User explicitly requested that logs and commits always track progress. Added AGENTS.md to persist this workflow, updated this log, and added ignore rules for generated UI-test bin/obj folders. This checkpoint includes all accumulated source, tooling, branding, tests, and documented evidence, including the earlier uncommitted streaming work. Generated packages, caches, and local ownership receipts remain ignored. Whitespace checks passed before committing; build and runtime evidence is recorded in the entries above.

**2026-10-30 - Read-only investigation of native120 stutter**

- User reports that a 90 FPS screen appears smoother than addiDisplay at 120 FPS. Inspected current host pacing/capture/encoder and Android decoder/rendering code, active display mode, live host counters, decoder statistics, and the app SurfaceView's compositor timestamps without changing the stream or capturing screen pixels.
- Host stable intervals reached approximately 119.87â€“120.20 sent/capture FPS with zero repeats and no additional raw drops after startup. Tablet mode was 120 Hz. Two short SurfaceFlinger snapshots nevertheless contained 28 of 126 and 31 of 125 presentation intervals near 16.67 ms, with the remainder near 8.33 ms: approximately 98.18 and 96.15 app-layer presentations/s in those windows. Verified latency-column interpretation against AOSP FrameTracker. These are compositor timing samples, not optical scanout or distinct-image measurements.
- Android renders decoder outputs with the boolean release API, without an explicit stream-to-tablet presentation clock mapping or scheduled presentation buffer. Its overlay counts released outputs, not actual surface presentations. Uneven arrival/decode/presentation timing is the strongest suspect; exact attribution and a same-workload 90/120 comparison remain outstanding. USB-send averages cannot rule out transport jitter. No performance fix is claimed.
- Saved findings, caveats, sources, and the proposed next measurement/fix approach in docs/stutter-investigation-2026-10-30.md. Raw timing snapshots and summaries remain in ignored out/reports/. This change is documentation only; no new build or deployment was needed. Whitespace verification precedes the diagnostic checkpoint commit.

**2026-10-30 - Android presentation pacing implemented and measured**

- User requested an attempt to resolve stutter. Added a testable PresentationClock that maps stream-relative PTS onto Android monotonic deadlines, rounds small timestamp jitter to the target frame grid, bounds future scheduling lead, and recovers after sustained lateness/discontinuities. VideoClient now uses timestamped output release, a display-priority output thread, and rendered-timestamp callback statistics. Encoded frame ordering and USB transport remain intact.
- Recorded a fresh native120 baseline: 11 rolling compositor samples, median 102.041 presentations/s and median 17.6% long intervals. The first valid three-frame-cap run reached 120 presentations/s without long sampled intervals. A two-frame cap reduced lead to approximately 16.47 ms but retained occasional misses, so the selected native120 budget is three periods (25 ms); 90/60 retain two periods (22.22/33.33 ms). These are scheduling leads, not measured end-to-end latency.
- An initial APK replacement did not reconnect to the existing USB host boundary; no valid scheduler result was obtained. Gracefully stopped the controller before subsequent installs. Sandbox window-close attempts could not find the interactive window; a scoped helper on the interactive desktop requested normal WM_CLOSE and restarted the stream. No forced process termination, driver change, or shared ADB-server restart was used.
- Mode-switch checks caught an overly aggressive backlog rule that dropped on-time outputs based only on decoder input depth. Rejected native90 (~60.94 presentations/s) and native120 (~116.25) trials. Corrected dropping to require startup backlog or an already-late presentation target, with a regression test for deep decoder input queues. Also corrected one initial unit-test pause fixture that advanced source and local clocks equally and incorrectly expected a reset.
- Final clock tests pass 3,615 checks; production and instrumentation APK builds pass. Installed the corrected production APK over ADB and verified its SHA-256 matches the build. Instrumentation runner was built but not executed. Live corrected native60/90/120 medians were 60.000/89.961/120.000 compositor presentations/s; every collected corrected snapshot had zero intervals over 1.5 refresh periods. The final native120 run collected 35 rolling snapshots over a requested 40 seconds; the 5,137-frame rendered callback report had no long intervals, late drops, or clock resets, and mean scheduled lead was 24.73 ms. Initial backlog drops were 18. Stream is restored to native120.
- Added tools/measure-presentation.py, docs/presentation-pacing-2026-10-30.md, and the structured report preserving baseline, rejected trials, final snapshots, and measurement caveats. No screen pixels were captured. Rolling snapshots can overlap; identical-workload A/B, optical scanout, long thermal endurance, user visual judgment, and input-to-photon latency remain unverified. Updated package APK, documentation, hashes, and ZIP using a staging copy so the live stream can continue. Logged and committed the completed change per the standing workflow.

- Extended native120 observation: A later 279.0-second native120 observation reported 33,454 rendered callbacks at 119.989/s, 3 long intervals, a 16.667 ms maximum callback interval, and no clock resets. Thus occasional isolated misses remain possible even though the shorter compositor samples were clean.
