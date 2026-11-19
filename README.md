# addiDisplay

**0.7.0 adds encrypted local Wi-Fi streaming, QR pairing, nearby-PC discovery, and saved reconnects.** The prepared wireless preview is `out/app/addiDisplay-0.7.0/addiDisplay.exe`, with `addiDisplay.apk` beside it. Install both updated apps, choose Wi-Fi in Windows Settings and on Android, start the PC server, and scan its pairing QR. See the [Wi-Fi setup notes](docs/wifi-0.7.0.md) and [reachability/reconnect repair with live Vivo results](docs/wifi-repair-2026-11-19.md). Public-network access is an explicit local-subnet opt-in; LAN/hotspot addresses take precedence over VPNs. A real encrypted Wi-Fi stream now passes a 176-second same-session observation after fixing the five-second control timeout. The Wi-Fi quality option targets 12/8 Mbps.

USB and local Wi-Fi extended-desktop app for this Windows PC and Android. The default build is `out/app/addiDisplay/addiDisplay.exe`; the Android APK is beside it as `addiDisplay.apk`.

The current app is a **video preview**. Native HID multi-touch is still a separate, unfinished milestone. It does not emulate touch as mouse input.

Windows and Android apps 0.7.0 support encrypted Wi-Fi, direct Android Open Accessory/WinUSB, and ADB connections. Both apps use compact branding and a shared navy/mint palette. See the [UI refresh](docs/ui-refresh-2026-10-30.md) for layout and state handling. The bounded encoder pipeline, speed-oriented 120 FPS profile, and [Android profile persistence fix](docs/android-profile-fix-2026-10-30.md) remain enabled.

## Use

**Image quality** in the Windows dashboard now offers **Balanced**, **High**, and **Maximum**. At native widths above 2000 pixels these target 40, 80, and 120 Mbps; smaller encoded widths use 24, 48, and 72 Mbps. Select **High** for more compression headroom during motion, then **Apply changes**. More bitrate uses more USB bandwidth and cannot guarantee removal of display-related smearing. See the [image quality options and checks](docs/image-quality-2026-10-30.md).

The Android receiver now schedules frames on the tablet clock to reduce uneven presentation. Final native120 compositor samples reached approximately 120 updates/s with no long intervals in the collected snapshots, compared with approximately 102 updates/s before the change. Scheduling adds about 25 ms of lead after decoding at 120 FPS; end-to-end input latency and optical scanout were not measured. See the [presentation pacing results](docs/presentation-pacing-2026-10-30.md), including failed trials and 60/90 FPS checks.

1. In **Settings**, choose a connection method. **Wi-Fi · local network** uses the [QR pairing flow](docs/wifi-0.7.0.md). **USB accessory · direct** uses the accessory server described below. **ADB · developer connection** requires USB debugging and authorization of this PC on Android.
2. Open `addiDisplay.exe`. On first setup or after a driver update, choose **Settings > Install or repair driver** and approve Windows' administrator prompt.
3. Select your tablet. Choose **Native**, **Half**, or **Quarter** resolution and **60**, **90**, or **120 fps**, then click **Start streaming**. In ADB mode the Windows app installs the bundled Android APK if needed and opens it automatically. In direct mode install the APK once, then allow Android's accessory prompt.
4. Drag a Windows window onto the extended desktop. Use **Stop streaming** or close the Windows app to stop the server and detach its monitor.
5. On Android, open **Settings** to change resolution/rate, reconnect, disconnect, or toggle **Show FPS counter**. Enable **Minimize Settings button** to use a small gear shortcut; this preference is saved. The **Apply changes** button appears after changing a stream setting; applying briefly restarts the stream. Secondary preferences are under **More settings**.

Android resolution/FPS changes stay selected across automatic reconnects and activity resume for the current Windows host. A new **Apply changes** from the PC starts a new host and takes precedence. The PC selectors update to the actual Android-requested mode. The host retries transient capture-start failures during a Windows monitor mode switch before failing the stream.

Resolution choices come from Android. Half and quarter divide each native dimension by two or four; dimensions are rounded down to even pixels for video encoding. Nothing assumes 3200 x 2136. FPS targets remain selectable even when hardware capability reports do not advertise them, including native resolution at 120 fps. Decoder startup tries the target; it reports an error if the hardware cannot initialize. Actual throughput can be below the request.

### Direct USB and file transfer

Install the bundled `addiDisplay.apk` on Android. Connect with **File transfer** selected, click **Enable USB accessory service** in **Settings** in Windows to enable the server, and approve the administrator prompt. Select **USB accessory · direct**, refresh, and start the display. Approve the accessory permission on the tablet. This mode uses WinUSB bulk transfers and Android's accessory descriptor; it does not use ADB forwarding or a TCP listener. ADB was used for development APK deployment and reading counters, but carries no video in direct mode. A live test with debugging disabled has not yet been performed.

Settings shows the service as **Enabled** while the project USB driver is installed. Choose **Disable USB accessory service** to disable it: the app stops its host, removes only this project's USB binding, and restores the normal Windows driver selection. **Unplug and reconnect the tablet, then choose File transfer on Android** to leave accessory mode. Stop alone only stops video and keeps the accessory driver ready for another session. Enabling/disabling requires Windows administrator approval; it does not change certificate trust or boot settings.

The startup binding supports the reviewed POCO/Xiaomi IDs and Vivo T1 Pro 5G / V2151 (`2D95:6003`, file-transfer interface 00). If an already-enabled service does not detect a supported device, choose **Settings > Repair USB accessory service** with **File transfer** selected on Android. Other models still need a reviewed startup binding. The accessory driver uses Microsoft's existing WinUSB driver; its development signature reuses this PC's existing addiDisplay trust. See the [Vivo compatibility fix](docs/usb-vivo-2026-11-19.md) and [native USB testing and limitations](docs/usb-accessory-2026-10-30.md), including the packet-reader fix for **Invalid stream header** / **Invalid argument**.

The FPS overlay counts decoder output buffers released for rendering. Windows logs separately report streamed and freshly captured frames; repeated frames do not establish new desktop updates or physical panel scanout. Earlier prototype measurements: native60 around 60 outputs/s; half120 around 109 outputs/s. All nine v0.2.0 targets started successfully in short [nonvisual stream checks](docs/reports/app-modes-0.2.0.json), including native120 (~107 decoder outputs/s in its startup sample). Current UI and output appearance are to be judged by the user.

Windows 0.2.2 reaches approximately **120 streamed and capture frames/s** at native resolution in the recorded active-content checks. It uses four bounded asynchronous encoder buffers, releases capture buffers after their GPU copy completes, and paces output with a high-resolution timer. The 120 FPS targets use a faster HEVC preset at the same nominal bitrate, which can change compression quality; 60/90 FPS retain the earlier preset. All nine modes passed new short stream checks. See the [120 FPS optimization report](docs/120-fps-optimization-2026-10-30.md) for results, failed experiments, and limitations. Capture can fall lower for static or low-rate source content; counters do not prove 120 distinct physical panel updates/s or visual smoothness.

## Files and logs

- Windows app: `out/app/addiDisplay/addiDisplay.exe` (.NET 8 Desktop Runtime is installed on this PC).
- Android app: `out/app/addiDisplay/addiDisplay.apk` (personal debug-signed build).
- Windows settings and bounded session log: `%LOCALAPPDATA%\addiDisplay`. Use **Open session logs** in the app.
- Compact development history and experiments: [PROGRESS.md](PROGRESS.md).
- Consolidated testing, FPS findings, caveats, and next experiments: [October 30 testing summary](docs/testing-summary-2026-10-30.md).
- Latest encoder changes, nine-mode retest, and receiver recovery: [120 FPS optimization](docs/120-fps-optimization-2026-10-30.md).
- Native USB setup, file-transfer toggle, packet parsing fixes, and live tests: [USB accessory report](docs/usb-accessory-2026-10-30.md).
- Local build/driver diagnostics: `out/reports/`; generated files and signing material are excluded from Git.
- Technical architecture: [PLAN.md](PLAN.md), [protocol](docs/protocol.md), [driver status](docs/driver-status.md).

Driver setup installs only `Root\ADDI_DISPLAY` and its development certificate. It does not change boot settings. The display driver was loaded with Secure Boot enabled on this PC. The touch driver is not installed. To remove this app's display device, run the packaged `tools/uninstall-display.ps1` in Administrator PowerShell; `-RemoveCertificate` also removes this project's machine trust entries. The certificate/private key are for personal development, not public distribution.

ADB mode reuses the existing ADB installation/server. It never kills the shared ADB server. An ADB installation is required only for that connection mode or development tooling. This release targets an NVIDIA NVENC-capable Windows PC and an Android hardware HEVC decoder.

## Build

Requires Visual Studio 2022 C++, Windows SDK/WDK 10.0.26100.0 (UMDF 2.25, KMDF 1.33, IddCx 1.4), .NET 8 SDK, JDK 17, Python 3.9+, and CMake 3.24+. Downloaded dependencies live in `.tools`.

```powershell
python tools/bootstrap.py
powershell -ExecutionPolicy Bypass -File tools/build-apps.ps1
```

To prepare the wireless preview alongside an open existing app, add `-DestinationDirectory out/app/addiDisplay-0.7.0`. Run `tools/test-wireless.ps1` for the local TLS/native-encoder, Java, and Windows UI regression checks. This does not connect to Android or install firewall rules.

The package is assembled under `out/app/addiDisplay`. `build-windows.ps1` runs protocol/mode/contact validation. `addiDisplay.exe --self-test` checks device-derived Windows option models without opening a window. No screen captures or visual inspection are part of the current validation workflow.

Branding sources are `image/logo.png` and `image/banner.png`. Both builds embed these files; Windows also generates a multi-resolution `.ico` with `tools/build-icon.ps1`, and Android uses an adaptive launcher icon with padding for launcher masks. Replace the source images and rebuild to update the branding. The banner keeps its aspect ratio and appears only in the app controls on Android, so it disappears with Settings when streaming.

For nonvisual capture timing, run `out/build/Release/addi-capture-probe.exe --seconds 6` while the virtual display is active. The probe does not change monitor settings or save/read image pixels. Optional `--animate` temporarily displays a moving rectangle on the non-primary tablet monitor; `--interval-us 8333` reproduces the former native120 throttle. Host logs also include recent capture/send/repeat rates and average `encode_ms`/`send_ms` to separate capture, encoding, and transport limits.

For command-line development sessions:

```powershell
powershell -ExecutionPolicy Bypass -File tools/start-display.ps1 -Resolution native -Fps 120 -InstallApk
powershell -ExecutionPolicy Bypass -File tools/stop-display.ps1
```

Git is local on `main`; no remote is configured. The sandbox-account ownership mismatch can be handled per command with `git -c safe.directory=D:/Project/addiDisplay ...`.
