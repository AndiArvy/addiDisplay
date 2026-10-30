# addiDisplay

USB extended-desktop app for this Windows PC and an Android tablet. Launch `out/app/addiDisplay/addiDisplay.exe`; the Android APK is beside it as `addiDisplay.apk`.

The current app is a **video preview**. Native HID multi-touch is still a separate, unfinished milestone. It does not emulate touch as mouse input.

## Use

1. Connect the tablet by USB, enable USB debugging, and allow this PC on Android.
2. Open `addiDisplay.exe`. On first setup or after a driver update, choose **Set up display driver** and approve Windows' administrator prompt.
3. Select your tablet. Choose **Native**, **Half**, or **Quarter** resolution and **60**, **90**, or **120 fps**, then click **Start display**. The Windows app installs the bundled Android APK if needed and opens it automatically.
4. Drag a Windows window onto the extended desktop. Use **Stop** or close the Windows app to stop the server and detach its monitor.
5. On Android, open **Settings** to change resolution/rate, reconnect, disconnect, or toggle **Show FPS counter**. Enable **Minimize Settings button** to use a small gear shortcut; this preference is saved. Press **Apply & reconnect** after changing a stream setting.

Resolution choices come from Android. Half and quarter divide each native dimension by two or four; dimensions are rounded down to even pixels for video encoding. Nothing assumes 3200 x 2136. FPS targets remain selectable even when hardware capability reports do not advertise them, including native resolution at 120 fps. Decoder startup tries the target; it reports an error if the hardware cannot initialize. Actual throughput can be below the request.

The FPS overlay counts decoder output buffers released for rendering. Windows logs separately report streamed and freshly captured frames; repeated frames do not establish new desktop updates or physical panel scanout. Earlier prototype measurements: native60 around 60 outputs/s; half120 around 109 outputs/s. All nine v0.2.0 targets started successfully in short [nonvisual stream checks](docs/reports/app-modes-0.2.0.json), including native120 (~107 decoder outputs/s in its startup sample). Current UI and output appearance are to be judged by the user.

## Files and logs

- Windows app: `out/app/addiDisplay/addiDisplay.exe` (.NET 8 Desktop Runtime is installed on this PC).
- Android app: `out/app/addiDisplay/addiDisplay.apk` (personal debug-signed build).
- Windows settings and bounded session log: `%LOCALAPPDATA%\addiDisplay`. Use **Open session logs** in the app.
- Compact development history and experiments: [PROGRESS.md](PROGRESS.md).
- Local build/driver diagnostics: `out/reports/`; generated files and signing material are excluded from Git.
- Technical architecture: [PLAN.md](PLAN.md), [protocol](docs/protocol.md), [driver status](docs/driver-status.md).

Driver setup installs only `Root\ADDI_DISPLAY` and its development certificate. It does not change boot settings. The display driver was loaded with Secure Boot enabled on this PC. The touch driver is not installed. To remove this app's display device, run the packaged `tools/uninstall-display.ps1` in Administrator PowerShell; `-RemoveCertificate` also removes this project's machine trust entries. The certificate/private key are for personal development, not public distribution.

The app reuses the existing ADB installation/server. It never kills the shared ADB server. A native ADB installation is required if moving this folder to a different PC. This release targets an NVIDIA NVENC-capable Windows PC and an Android hardware HEVC decoder.

## Build

Requires Visual Studio 2022 C++, Windows SDK/WDK 10.0.26100.0 (UMDF 2.25, KMDF 1.33, IddCx 1.4), .NET 8 SDK, JDK 17, Python 3.9+, and CMake 3.24+. Downloaded dependencies live in `.tools`.

```powershell
python tools/bootstrap.py
powershell -ExecutionPolicy Bypass -File tools/build-apps.ps1
```

The package is assembled under `out/app/addiDisplay`. `build-windows.ps1` runs protocol/mode/contact validation. `addiDisplay.exe --self-test` checks device-derived Windows option models without opening a window. No screen captures or visual inspection are part of the current validation workflow.

For command-line development sessions:

```powershell
powershell -ExecutionPolicy Bypass -File tools/start-display.ps1 -Resolution native -Fps 120 -InstallApk
powershell -ExecutionPolicy Bypass -File tools/stop-display.ps1
```

Git is local on `main`; no remote is configured. The sandbox-account ownership mismatch can be handled per command with `git -c safe.directory=D:/Project/addiDisplay ...`.
