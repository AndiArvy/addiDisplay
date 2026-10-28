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
