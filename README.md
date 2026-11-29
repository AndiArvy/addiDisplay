# addiDisplay

Choose **USB accessory**, **ADB**, or **Wi-Fi** directly in the Windows Dashboard. The selected method starts automatically, and you can switch methods while a display is active. On Android, the same choices are visible on the connection screen.

USB and local Wi-Fi extended-desktop app for this Windows PC and Android. The 0.7.3 package is `out/app/addiDisplay-0.7.3-win-x64.zip`, with Windows 0.7.3 and the compatible Android 0.7.2 APK.

Enable touch input in Windows Settings and choose **Windows touch (driver-free)** to use up to ten fingers on the virtual monitor. **HID touchscreen** remains available for testing the bundled development driver on compatible Windows systems. See the [setup and device test guide](docs/native-touch-testing.md).

Windows and Android support encrypted Wi-Fi, direct Android Open Accessory/WinUSB, and ADB connections. The bounded encoder pipeline, speed-oriented 120 FPS profile, and [Android profile persistence fix](docs/android-profile-fix-2026-10-30.md) remain enabled.

## Use

**Image quality** in the Windows dashboard now offers **Balanced**, **High**, and **Maximum**. At native widths above 2000 pixels these target 40, 80, and 120 Mbps; smaller encoded widths use 24, 48, and 72 Mbps. Select **High** for more compression headroom during motion, then **Apply changes**. More bitrate uses more USB bandwidth and cannot guarantee removal of display-related smearing. See the [image quality options and checks](docs/image-quality-2026-10-30.md).

The Android receiver now schedules frames on the device clock to reduce uneven presentation. Final native120 compositor samples reached approximately 120 updates/s with no long intervals in the collected snapshots, compared with approximately 102 updates/s before the change. Scheduling adds about 25 ms of lead after decoding at 120 FPS; end-to-end input latency and optical scanout were not measured. See the [presentation pacing results](docs/presentation-pacing-2026-10-30.md), including failed trials and 60/90 FPS checks.

1. Open `addiDisplay.exe`. For first-time Windows display setup, choose **Settings > Install or repair driver** and approve the administrator prompt.
2. Choose the connection on the Windows Dashboard.
   - **USB accessory** watches for a supported Android device. Complete the one-time setup below, plug in the cable, and accept the accessory prompt on Android if it appears.
   - **ADB** watches for a device with USB debugging authorized. Windows installs the bundled Android app if needed and opens it.
   - **Wi-Fi** starts the server and keeps it listening while the method is selected and active. Open addiDisplay on Android, choose **Wi-Fi**, and reconnect to the saved PC or pick **Pair an Android device** on Windows and **Scan QR** on Android for first-time pairing. Both devices need a reachable local network. [Wi-Fi setup](docs/wifi-0.7.0.md)
3. Drag a window onto the extended display. **Pause connection** stops the selected method, and **Resume connection** starts it again. The Windows app remembers the selected method and its display settings. Closing the app stops the server and detaches its display.
4. Use **Display settings** to choose the resolution and frame rate. **Apply changes** appears after editing an active connection. The Android **Settings** shortcut opens these controls and the FPS overlay preference during a stream.

Android resolution/FPS changes stay selected across automatic reconnects and activity resume for the current Windows host. A new **Apply changes** from the PC starts a new host and takes precedence. The PC selectors update to the actual Android-requested mode. The host retries transient capture-start failures during a Windows monitor mode switch before failing the stream.

Resolution choices come from Android. Half and quarter divide each native dimension by two or four; dimensions are rounded down to even pixels for video encoding. Nothing assumes 3200 x 2136. FPS targets remain selectable even when hardware capability reports do not advertise them, including native resolution at 120 fps. Decoder startup tries the target; it reports an error if the hardware cannot initialize. Actual throughput can be below the request.

### Direct USB and file transfer

Install the bundled `addiDisplay.apk` on Android. Connect with **File transfer** selected and select **USB accessory** on the Windows Dashboard. If Windows shows **Enable USB accessory**, click it once and approve the administrator prompt. With the driver installed, a supported device is detected automatically. Approve the accessory permission on Android when prompted. The direct mode uses WinUSB bulk transfers and Android's accessory descriptor.

To restore normal Windows file transfer, choose **Settings > Disable USB accessory**, approve the administrator prompt, and reconnect the cable with **File transfer** selected on Android. **Pause connection** leaves the accessory driver installed for the next session.

The startup binding supports reviewed POCO/Xiaomi IDs and the Vivo T1 Pro 5G / V2151 File transfer identities `2D95:6002` (without ADB) and `2D95:6003&MI_00` (File transfer interface alongside ADB). USB accessory itself works independently of USB debugging. If an already-enabled service does not detect a supported device, choose **Settings > Repair USB accessory service** from the updated package with **File transfer** selected on Android. Other models need a matching startup binding to give WinUSB access before the switch to accessory mode. [Vivo compatibility](docs/usb-vivo-2026-11-19.md) · [Native USB testing and limitations](docs/usb-accessory-2026-10-30.md)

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

Display driver setup installs `Root\ADDI_DISPLAY` and its development certificate. Touch driver setup is separate and targets `Root\ADDI_TOUCH`. To remove the display device, run the packaged `tools/uninstall-display.ps1` in Administrator PowerShell. Use `-RemoveCertificate` to also remove the shared project certificate from the machine trust stores after removing the development drivers.

ADB mode reuses the existing ADB installation/server. It never kills the shared ADB server. An ADB installation is required only for that connection mode or development tooling. This release targets an NVIDIA NVENC-capable Windows PC and an Android hardware HEVC decoder.

## Build

Requires Visual Studio 2022 C++, Windows SDK/WDK 10.0.26100.0 (UMDF 2.25, KMDF 1.33, IddCx 1.4), .NET 8 SDK, JDK 17, Python 3.9+, and CMake 3.24+. Downloaded dependencies live in `.tools`.

```powershell
python tools/bootstrap.py
powershell -ExecutionPolicy Bypass -File tools/build-apps.ps1
```

To prepare this build alongside an open existing app, add `-DestinationDirectory out/app/addiDisplay-0.7.3`. Run `tools/test-wireless.ps1` for the local TLS/native-encoder, Java, and Windows UI regression checks.

The package is assembled under `out/app/addiDisplay`. `build-windows.ps1` runs protocol/mode/contact validation. `addiDisplay.exe --self-test` checks device-derived Windows option models without opening a window. No screen captures or visual inspection are part of the current validation workflow.

Branding sources are `image/logo.png` and `image/banner.png`. Both builds embed these files; Windows also generates a multi-resolution `.ico` with `tools/build-icon.ps1`, and Android uses an adaptive launcher icon with padding for launcher masks. Replace the source images and rebuild to update the branding. The banner keeps its aspect ratio and appears only in the app controls on Android, so it disappears with Settings when streaming.

For nonvisual capture timing, run `out/build/Release/addi-capture-probe.exe --seconds 6` while the virtual display is active. The probe does not change monitor settings or save/read image pixels. Optional `--animate` temporarily displays a moving rectangle on the non-primary device monitor; `--interval-us 8333` reproduces the former native120 throttle. Host logs also include recent capture/send/repeat rates and average `encode_ms`/`send_ms` to separate capture, encoding, and transport limits.

For command-line development sessions:

```powershell
powershell -ExecutionPolicy Bypass -File tools/start-display.ps1 -Resolution native -Fps 120 -InstallApk
powershell -ExecutionPolicy Bypass -File tools/stop-display.ps1
```

Git is local on `main`; no remote is configured. The sandbox-account ownership mismatch can be handled per command with `git -c safe.directory=D:/Project/addiDisplay ...`.
