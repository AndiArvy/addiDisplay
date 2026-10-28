**addiDisplay**

Personal USB second-monitor implementation for Windows and POCO Pad X1. Initial selectable modes: **3200 x 2136 at 60 fps** and **1600 x 1068 at 120 fps**, with native HID multi-touch associated with the virtual monitor. Native 144 Hz remains a later objective.

Current state: working USB extended-desktop video prototype. The test-signed display driver starts on this PC; native60 streams at about 60 decoder outputs/s. Half120 is selectable and measured about 109 outputs/s in a desktop run. Native HID touch is not connected yet. A usable Windows UI and expanded dynamic settings are being implemented.

See [PLAN.md](PLAN.md) for architecture and [PROGRESS.md](PROGRESS.md) for dated changes, validation, and blockers. Hardware reports live in [docs/reports](docs/reports).

Build prerequisites: Windows x64, Visual Studio 2022 C++ tools, Windows SDK/WDK 10.0.26100.0 including UMDF 2.25, KMDF 1.33 and IddCx 1.4, JDK 17, Python 3.9+, and CMake 3.24+. Tools download only into `.tools`; generated files are ignored by Git.

```powershell
python tools/bootstrap.py
powershell -ExecutionPolicy Bypass -File tools/build-windows.ps1
powershell -ExecutionPolicy Bypass -File tools/build-android.ps1
```

Windows artifacts are in `out/build/Release`; the Android APK is `android/app/build/outputs/apk/debug/app-debug.apk`. `addi-probe.exe` prints a JSON hardware encoder report. `protocol-tests.exe` runs the platform-independent protocol/contact checks. `AddiDisplay.dll` and `AddiTouch.sys` are build prototypes requiring package validation, test signing, and controlled runtime testing before use.

The Android app has a persistent profile selector, requests the matching panel refresh rate, enumerates AVC/HEVC/AV1 decoder capabilities, and attempts configure/start at the selected resolution/rate on hardware decoders. Half resolution is half of each native dimension, preserving the tablet aspect ratio. Its app-private `capabilities.json` is readable with `adb shell run-as dev.addidisplay cat files/capabilities.json` for this debug build. `display-timing.json` measures UI callback timing, not video throughput. A configure/start success alone does not prove that 144 frames per second can be decoded.

Use the existing ADB server and select the intended USB device explicitly. Do not kill the server: other applications on this PC use it.

For the sandbox account's Git ownership mismatch, commands can use `git -c safe.directory=D:/Project/addiDisplay ...`. This limits the exception to each invocation instead of changing global trust settings. No remote repository has been configured.

The development protocol and kernel IOCTL structures are intentionally separate. Nothing in this prototype translates finger gestures into mouse clicks. Windows' own legacy mouse promotion may still occur when a real touch device is eventually active.
