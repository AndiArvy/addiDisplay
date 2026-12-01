**addiDisplay implementation plan — 2026-10-28**

Build a personal Windows-to-Android USB second monitor with a Windows-recognized multi-touch digitizer. Implementation is authorized and in progress. See PROGRESS.md for executed work and validation.

For the current preview’s features and setup, see the [README](README.md) and [0.7.6 preview notes](docs/releases/v0.7.6-preview.md). The plan below records the original project milestones.

Version 0.7.2 wires native HID touch into the three existing transports and packages a development-signed driver with a Windows `PT_TOUCH` diagnostic. See the [native touch test guide](docs/native-touch-testing.md) for the first on-device validation matrix.

Windows 0.7.3 adds a driver-free Windows touch mode. Live USB testing verified `PT_TOUCH` tap and simultaneous contact lifecycles on the virtual monitor with Secure Boot enabled. The HID enumeration milestone still needs verification on a system which can load the driver.

**Decisions agreed with the user**

- First release: USB connection and native multi-touch on this PC and device.
- Personal use; development driver testing and a reboot are acceptable.
- Build our own host, Android app, protocol, and driver integration using documented platform APIs. Use Microsoft driver samples as references, retaining any required notices if code is reused.
- Interpret native touch as an enumerated HID touchscreen associated with the virtual display. Apps must receive touch contacts, including simultaneous contacts, rather than our software translating gestures into mouse events.
- Wi-Fi, pen pressure/tilt, audio, clipboard, multiple devices, HDR, and public distribution are later work.
- USB debugging/ADB was the initial USB transport. At the user's request, version 0.3.0 adds Android Open Accessory/WinUSB alongside ADB; the scoped startup driver and live results are documented in [the native USB report](docs/usb-accessory-2026-10-30.md). File transfer requires disabling that server and reconnecting the cable.

**Current app milestone - 2026-10-29**

October 30 checkpoint: Windows app 0.2.2 uses a bounded asynchronous encoder pipeline and a speed-oriented 120 FPS profile. Native120 measured approximately 120 sent/capture/decoder FPS in the recorded active-content checks; the final stable observation spans 250 seconds. All nine modes and two receiver-process recovery checks passed. Full methodology, quality tradeoff, limitations, and failed experiments are in [the 120 FPS optimization report](docs/120-fps-optimization-2026-10-30.md). Physical scanout and cursor latency are not established by these counters; native HID multi-touch remains unfinished.

The user prioritized usable Windows and Android video apps before the native-touch milestone. Resolution choices are Native/Half/Quarter, derived from Android physical dimensions, with independent 60/90/120 FPS choices. All targets remain unlocked, including native120 when hardware support is unadvertised. Android has a persisted FPS-overlay setting. Use HEVC for this milestone; no screen capture or agent visual inspection during verification. The user judges UI and display output. Native HID multi-touch remains required for the eventual complete tool.

**Observed environment**

| Item | Read-only finding |
| --- | --- |
| Workspace | The project started in an empty workspace. |
| Windows | Registry reports build 26200.9711 and version 25H2; the legacy ProductName string says Windows 10 Home Single Language, so use build/version for compatibility decisions |
| CPU | AMD Ryzen 7 8845HS |
| GPUs | AMD Radeon Graphics and NVIDIA RTX 4060 Laptop GPU |
| Toolchain | Visual Studio Community 2022 17.14.26, MSVC 14.44, several Windows SDK/WDF versions, JDK 17, Git, CMake |
| WDK readiness | Driver build targets and VHF headers exist. IddCx headers were not found in the inspected Windows Kits Include tree; full WDK/IddCx build readiness remains unverified |
| Android build tools | Android SDK location not confirmed; default user-profile SDK path was inaccessible in this session |
| ADB | Existing running ADB 33.0.1 in OBS DroidCam plugin directory; one authorized attached device |
| Device | Xiaomi POCO Pad X1, model 25099RP08G, SoC SM7675, ARM64, Android 16/API 36 |
| Display | Physical 2136 x 3200; landscape 3200 x 2136; reported refresh modes include 60, 90, 120, and 144 Hz |
| Touch | NVT touchscreen reports slots 0–9, supporting a target of 10 contacts; Android multi-touch features present |
| Decode hints | Vendor codec XML includes AVC/HEVC and low-latency entries. Generic media_codecs.xml also lists Qualcomm AV1/low-latency decoders, but inspected cliffs_v0/v1 chipset files do not list AV1. Actual codec availability, hardware acceleration, and throughput require runtime probing |
| Boot configuration | Secure Boot enabled according to registry; HVCI scenario Enabled value is 0, which is not a complete runtime security-state check |

WMI/CIM hardware queries were denied, so hardware details above came from readable registry data. USB negotiated speed could not be established. Neither the device's maximum panel refresh rate nor GPU specifications prove achievable streaming performance.

**Architecture**

```mermaid
flowchart LR
    Desktop[Windows extended desktop] --> IDD[UMDF IddCx display driver]
    IDD --> Frames[Bounded D3D11 frame bridge]
    Frames --> Host[Windows host service and encoder]
    Host -->|Negotiated video codec over ADB USB| App[Android MediaCodec and SurfaceView]
    App -->|Multi-touch contact frames| Host
    Host --> HID[KMDF VHF touchscreen driver]
    HID --> Input[Windows touch input stack]
    UI[Windows tray controller] --> Host
```

1. **Display driver: C++ / UMDF / IddCx.** Create one virtual monitor with a persistent identity, EDID/modes, arrival/departure handling, and D3D11 frame acquisition. It must appear in Windows Display Settings and support Extend. Microsoft documents IddCx for virtual and remote displays and supplies the composed desktop as a DirectX surface. [Indirect display driver overview](https://learn.microsoft.com/en-us/windows-hardware/drivers/display/indirect-display-driver-model-overview)

2. **Touch driver: C++ / KMDF / VHF.** Expose a touchscreen HID collection, digitizer page 0x0D / touchscreen usage 0x04, with ten contacts. Implement required input/feature reports, stable contact IDs, coordinate ranges, tip state, contact count, and scan time. Keep this driver limited to validated reports and device lifecycle; all USB parsing and video work stay in user mode. VHF is the documented basis for a software HID source; the established kernel implementation is the baseline here. [Virtual HID Framework](https://learn.microsoft.com/en-us/windows-hardware/drivers/hid/virtual-hid-framework--vhf-), [touchscreen collections](https://learn.microsoft.com/en-us/windows-hardware/design/component-guidelines/touchscreen-required-hid-top-level-collections)

3. **Display/touch association.** Persist a per-device GUID and give it to both `IDDCX_MONITOR_INFO.MonitorContainerId` and `VHF_CONFIG.ContainerID`. Verify actual Windows association before optimizing video. Matching Container IDs are documented for external digitizer/display association; Windows' digitizer setup is a diagnostic/manual recovery path if needed. Do not rely on a transient display number or registry mapping hacks. [IddCx monitor information](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/iddcx/ns-iddcx-iddcx_monitor_info), [VHF configuration](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/vhf/ns-vhf-_vhf_config), [digitizer display mapping](https://learn.microsoft.com/en-us/windows-hardware/design/component-guidelines/digitizer-display-mapping)

4. **Windows host: C++20.** A service handles device lifecycle, video encoding, transport, and the restricted touch-driver interface. An interactive tray controller handles Start/Stop, chosen device, resolution, orientation, diagnostics, and actionable connection errors. Service startup configuration should be finalized after interactive prototypes work. The initial console controller can be replaced by a small Win32 tray UI without changing the core.

5. **Android app: Kotlin.** A fullscreen `SurfaceView` receives hardware-decoded video through `MediaCodec`; the view forwards `MotionEvent` contact data. Negotiate HEVC, AVC, or conditionally AV1 using verified runtime capabilities. Separate decoding/networking from the UI thread. Capture pointer IDs rather than pointer indexes, handle historical samples deliberately, and release all contacts on cancellation, pause, or surface loss. No Android root is expected. [MotionEvent](https://developer.android.com/reference/android/view/MotionEvent)

6. **USB transport: ADB reverse forwarding.** Use two app-owned localhost TCP channels, one for video and one for control/touch, through a specifically selected USB ADB device. Keep touch writes independent of video queues. The host's interactive helper owns ADB access and reverses; keep the existing ADB server running because other software uses it. Recreate only our own forwards after reconnect and remove only our own mappings on stop. [ADB command reference](https://android.googlesource.com/platform/packages/modules/adb/+/refs/heads/main/docs/user/adb.1.md)

**Native touch contract**

- Windows enumerates a HID-compliant touchscreen and associates it with addiDisplay's monitor.
- A Windows diagnostic app observes `WM_POINTER` contacts with `PT_TOUCH`, separate pointer IDs, and a valid down/move/up lifecycle. A browser test also records `pointerType === "touch"`.
- Two-finger gestures are interpreted by Windows/applications from contacts. We do not synthesize mouse-wheel or keyboard shortcuts for gestures.
- Windows may still generate compatibility mouse events for legacy applications. Their presence alone does not mean the input path is mouse emulation.
- `InjectTouchInput` can generate genuine synthetic touch and is useful for an isolated diagnostic prototype, but does not establish the HID device/monitor contract. It is not the final acceptance path. [Touch injection APIs](https://learn.microsoft.com/en-us/windows/win32/input_touchinjection/functions)
- A stationary finger remains present while another moves. Contact IDs are not reused until their old contact has ended.
- Disconnect, host crash, app backgrounding, and rotation cancel active contacts. A driver-side watchdog must also release contacts if the user-mode producer disappears.
- Letterboxing, Android insets, and rotation are handled through one documented transform into display-local normalized coordinates. Windows performs final HID-to-monitor mapping; do not add the global desktop offset to HID reports.
- Each mode/orientation change advances a configuration generation. Pause input, release contacts, reconfigure, and reject old-generation packets before resuming. Avoid applying rotation twice.

**Video and protocol design**

- First working mode: landscape 1600 x 1068 at 60 Hz, exactly half the device's native dimensions. Final quality target: 3200 x 2136 at 60 Hz if measured encoder, USB, and decoder capacity permit. Portrait equivalents follow after landscape works. 90–144 Hz is an optimization milestone, not an initial promise.
- Codec decision revised after user review: HEVC/H.265 is the preferred candidate for normal use, H.264 is the bring-up/comparison baseline and fallback, and AV1 is a conditional candidate after hardware decoding is proven. NVIDIA lists hardware encoding for all three on the RTX 4060 Laptop. [NVIDIA codec support matrix](https://developer.nvidia.com/video-encode-decode-support-matrix)
- Start with SDR, 8-bit 4:2:0 and negotiated bitrate. An initial H.264 comparison point is 15–30 Mb/s at the reduced resolution; tune each codec separately. Benchmark both equal bitrate and approximately matched visual quality using desktop text, scrolling, and motion. Select on measured end-to-end latency, quality, stability, and device power/temperature. Do not assume H.264 has the lowest latency or AV1 is automatically the best choice. All these 4:2:0 paths can affect colored text; a newer codec does not remove chroma subsampling.
- Use an encoder interface that supports explicit codec/profile selection. Probe direct NVIDIA NVENC with D3D11 as the preferred backend on this PC; it exposes H.264/HEVC/AV1 and low-latency tuning without assuming Media Foundation publishes each encoder. Keep Media Foundation as an alternative for adapter comparisons/fallback. Prefer keeping composition/copy/encode on the same adapter; explicitly measure any AMD-to-NVIDIA transfer. Disable lookahead and frame reordering for initial low-latency tests and keep buffers bounded. [NVENC programming guide](https://docs.nvidia.com/video-technologies/video-codec-sdk/13.0/nvenc-video-encoder-api-prog-guide/index.html), [Media Foundation low latency](https://learn.microsoft.com/en-us/windows/win32/medfound/codecapi-avlowlatencymode)
- Query Android codec capabilities in the app, including actual enumerated implementations, `isHardwareAccelerated`, `isSoftwareOnly`, profiles/levels, size/rate support, and `FEATURE_LowLatency`. Test configure/start/decode with a real stream for each candidate. Request low-latency mode only when supported. Vendor XML is preliminary evidence, not a runtime guarantee; do not enable AV1 based on generic XML entries alone or silently fall back to software decoding for the interactive monitor. [Android low-latency decoding](https://source.android.com/docs/core/media/low-latency-media)
- The preferred frame bridge copies each acquired IddCx surface into an owned, bounded GPU texture pool before releasing the IddCx buffer. Pass authenticated shared-resource handles/metadata to the service. Never retain an acquired IddCx surface beyond its documented lifetime or wait for USB inside its processing loop.
- Prove cross-process GPU sharing and synchronization in an early spike. If platform restrictions make this unsuitable, choose driver-local encoding with a bounded encoded-byte bridge; a CPU frame bridge is acceptable only for bring-up/measurement. Record the selected approach before building the full host around it.
- Keep queues small. Drop obsolete raw frames before encoding. Never drop arbitrary dependent compressed packets; recover by flushing/resetting as required and requesting a codec-appropriate independent recovery frame plus configuration (AVC/HEVC IDR or AV1 key frame/sequence header). Negotiate codec, profile, bit depth, dimensions, and configuration payload format; treat codec changes as a new configuration generation and rebuild the decoder.
- Define a versioned binary protocol with explicit byte order, type, bounded payload length, session ID, sequence number, configuration generation, and timestamp. Message types: hello/capabilities, configuration/ack, codec configuration, video frame, touch frame, cancel-all, keyframe request, heartbeat, statistics, stop/error.
- A complete touch frame contains the current contact set plus explicit transitions; preserve down/up/cancel even if moves are coalesced. Define ID recycling, clipping, duplicate packets, malformed packets, and stale session behavior.
- Bind host listeners to loopback, use a per-session pairing token delivered through the local setup flow, and authenticate local service IPC. Restrict HID control access to the intended service/admin boundary and validate every buffer in the kernel driver.
- Separate channel queues reduce software blocking but still share the physical USB link. Measure input latency under maximum video load.

**Implementation sequence and completion gates**

| Phase | Deliverable | Gate before proceeding |
| --- | --- | --- |
| 0. Reproducible setup | Toolchain inventory, pinned dependencies, build scripts, diagnostic Android APK, safe install/uninstall design | Build a desktop executable, Android APK, and minimal driver packages; enumerate real decoder/encoder capabilities |
| 1. Monitor proof | Minimal IddCx driver with one stable monitor, two modes, arrival/departure and frame counters | Windows Extend works and a window can move onto the extra desktop; frame acquisition survives mode changes |
| 2. Native touch proof | VHF touchscreen, shared monitor identity, touch diagnostic window, Android contact sender | Real device touches produce simultaneous PT_TOUCH contacts on the intended virtual monitor, including when the monitor is left/above the primary |
| 3. Video proof | Bounded frame bridge, hardware encode, USB framing, Android decode/render | Live extended desktop visible at 1600 x 1068/60; bounded queues and measurable frame timestamps; cursor visible |
| 4. Integrated monitor | Video + touch + mode negotiation + rotation handling | Tap, drag, scroll, pinch, and ten-contact diagnostic work with correct mapping at different Windows DPI settings |
| 5. Recovery and performance | Disconnect watchdog, reattach, sleep/wake, crash recovery, native-resolution/native-refresh validation | Reconnect repeatedly without stuck contacts or orphan monitors; sustained use without growing queues/resources |
| 6. Personal-use release | Tray controls, APK, reproducible packages, diagnostics bundle, setup/rollback documentation | Clean install, daily use, stop/start, and uninstall are repeatable on this hardware |

Prove Phase 2 before spending substantial effort on codecs or UI. A static coordinate grid displayed by a diagnostic app on the virtual monitor is enough to establish input identity/mapping, with an initial still-frame path to the device if needed. An independent video test pattern can establish codec behavior without waiting for full desktop integration.

**Build and repository organization**

```text
PLAN.md
docs/                 architecture, protocol, setup, troubleshooting, test results
windows/display/      UMDF IddCx driver and INF/package project
windows/touch/        KMDF VHF driver and INF/package project
windows/host/         host core, service, encoder, transport
windows/controller/   interactive launcher and eventual tray UI
android/              Kotlin app with pinned Gradle wrapper/build settings
protocol/             specification and cross-language golden packet fixtures
tools/                build, device diagnostics, install/uninstall helpers
tests/                protocol/transform tests and Windows touch diagnostic
```

Use WDK/MSBuild for drivers, CMake/MSVC for host code, and Gradle/Kotlin for Android. Pin compatible SDK/WDK/IddCx versions after a successful toolchain probe. Confirm Gradle/JDK compatibility rather than assuming the installed JDK is sufficient. The working directory must contain build outputs/cache locations where needed for this session's write permissions.

**Verification and measurable targets**

- Unit tests: binary packet bounds, malformed/oversized packets, contact lifecycle/recycling, config generations, and coordinate transforms including all rotations and letterboxed rectangles. Share golden vectors between C++ and Kotlin.
- Driver checks: package/INF validation, static analysis, correct PnP teardown, and controlled targeted Driver Verifier work when recovery is prepared. Exercise malformed IOCTLs and host termination because the input component runs in kernel mode.
- Touch matrix: 1/2/5/10 contacts; one finger stationary; pinch/scroll/drag; app cancellation; disconnect while pressed; service kill; reconnect while fingers remain on glass; fresh touches after recovery.
- Mapping matrix: virtual display left/right/above/below primary, mixed DPI 100/150/200%, portrait/landscape, monitor rearrangement, resolution changes, and another physical monitor where available. Physical hardware tests are required; synthetic Android touches alone cannot prove real multi-touch behavior.
- App matrix: Windows pointer diagnostic, browser scroll/pinch, Windows UI, and a drawing app. Confirm elevated-app behavior separately. Secure desktop/UAC and lock-screen interaction are not promised for v1; suspend streaming/input on lock or session transitions until deliberate support is implemented.
- Display matrix: moving windows, small/colored text, scrolling pages, animation/video, mouse cursor shape/position, full-screen apps, and primary display continuity. DRM/protected-content display is not a v1 guarantee.
- Reliability targets: 30 minutes minimum continuous interaction initially, then a two-hour soak; 20 unplug/replug cycles; 10 sleep/wake cycles; no stuck touches, accumulating monitor instances, unbounded queues, or sustained memory growth.
- Performance targets, subject to measurement: sustained approximately 60 fps under animated load at the first mode, p95 contact arrival at the Windows diagnostic under 20 ms, and p95 visible touch-to-response under 80 ms. Attempt native resolution after the first mode passes. These are engineering targets, not claims about current performance.
- Instrument capture, encode, transmit, decode, presentation, and input timestamps plus queue depth, frame age, bitrate, GPU choice, and reconnect errors. Estimate clock offset/uncertainty between devices; avoid subtracting unrelated clocks. Physical end-to-end latency needs an external high-frame-rate recording or equivalent measurement setup; software telemetry alone is insufficient.

**Driver testing and recovery**

The user accepts development driver testing and rebooting. This PC currently reports Secure Boot enabled. A locally test-signed KMDF driver will need an appropriate test configuration; Microsoft's standard path can require disabling Secure Boot in firmware, enabling TESTSIGNING, and rebooting. Prepare actual signed packages and rollback instructions before that step. Check device encryption and ensure the owner has recovery access before changing boot trust settings. Do not capture recovery keys in project logs. [Loading test-signed drivers](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/the-testsigning-boot-configuration-option)

Use separate identifiable driver packages, preserve the primary physical display, and provide uninstall/disable procedures for only our devices and packages. Unload development drivers before restoring normal signing settings. Do not disable antivirus or make broad security changes as part of this project.

This session permits workspace writes but does not allow sandbox elevation. Administrator driver installation, certificate-store changes, boot configuration, and firmware UI may require the user to execute prepared steps outside this session. That is an execution constraint, not missing user authorization. No such operations were attempted during planning.

**Risks and decisions still requiring evidence**

| Risk | Planned resolution |
| --- | --- |
| Driver signing/install access | Validate build/signature first; prepare one clear local installation and rollback sequence |
| Touch maps to primary monitor | Prove shared Container ID and Windows association in Phase 2, including non-primary layouts |
| Hybrid GPU copying dominates latency | Benchmark adapter choices and frame bridge before optimizing encoder parameters |
| Decoder buffers frames despite capability flags | Runtime codec probe and timestamped stream tests; reduce resolution/rate if necessary |
| USB bandwidth or ADB contention | Measure throughput and input under video load; adapt bitrate and isolate our queues |
| Reconnect leaves active fingers or stale video | Watchdogs, generation/session IDs, explicit contact release, decoder reset and IDR |
| Android intercepts edge/system gestures | Immersive UI, documented usable viewport, cancellation handling, and best-effort gesture exclusion |
| App lifecycle/thermal throttling | Foreground rendering lifecycle, keep-screen-on while active, long soak and thermal measurements |

No further product decisions are required to start Phase 0 after the user moves from planning to implementation. Default orientation is landscape; first mode is 1600 x 1068/60 with selectable native 60 fps and half-dimensions 120 fps as the first-release targets. Time planning should reserve several weeks for a usable prototype and additional weeks for driver/reconnect hardening; provide a narrower estimate after the display/touch and codec feasibility gates. A full commercial superDisplay-equivalent feature set is outside this first release.
