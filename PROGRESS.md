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
