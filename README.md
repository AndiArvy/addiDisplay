# addiDisplay

![addiDisplay banner](image/banner.png)

addiDisplay turns an Android device into an extended display for a Windows PC. It streams HEVC video over direct USB accessory, ADB, or encrypted local Wi-Fi. Windows 0.7.3 pairs with the Android 0.7.2 app.

**Project status.** addiDisplay is a source preview. You can build the Windows and Android apps locally to test with development-signed drivers. The default branch includes the blue light and dark themes and the Android settings updates. The `v0.7.3` tag is the earlier source snapshot.

[Blue UI preview notes](docs/releases/blue-ui-preview.md) · [v0.7.3 release notes](docs/releases/v0.7.3.md) · [Build and release guide](docs/releasing.md) · [project license](LICENSE)

## Requirements

- Windows 11 x64, an NVIDIA GPU with NVENC HEVC encoding, the .NET 8 Desktop Runtime (x64), and the Microsoft Visual C++ Redistributable (x64).
- Android 12 or later with hardware HEVC decoding.
- Administrator access for Windows display driver setup. USB accessory mode also requires a supported Android USB identity and a one-time WinUSB setup. ADB mode requires Android Platform Tools and authorized USB debugging.

## Connect a device

1. Build the [local development package](#build-from-source) and extract the ZIP. Open `addiDisplay.exe` and select **Settings > Install or repair driver** to set up the virtual display. The current installer uses a development certificate. Use the package on a Windows test system that accepts the development driver.
2. Choose a connection on the Windows Dashboard. The selected method starts automatically.
   - **USB accessory.** Install the bundled `addiDisplay.apk`, connect in Android **File transfer** mode, and choose **Enable USB accessory** in Windows if prompted. Approve the accessory prompt on Android. Confirm your device against the [USB compatibility guide](docs/usb-vivo-2026-11-19.md).
   - **ADB.** Connect the device with authorized USB debugging. The Windows app uses the existing ADB installation and installs and opens the bundled Android app when needed.
   - **Wi-Fi.** Install the bundled APK and connect both devices to the same reachable local network. In addiDisplay on Android, choose **Wi-Fi > Scan QR**. On Windows, choose **Pair an Android device**. Follow the [Wi-Fi setup guide](docs/wifi-0.7.0.md).
3. Move a window onto the extended display. Use **Display settings** to pick a resolution and frame rate, then select **Apply changes**. Use **Pause connection** and **Resume connection** to stop and restart the selected method.

To use Android as a touchscreen, enable touch in Windows Settings and select **Windows touch (driver-free)**. This option uses Windows synthetic pointer input for up to ten contacts. The virtual monitor still needs the display driver. The separate HID option is documented in the [touch testing guide](docs/native-touch-testing.md).

To restore normal Windows file transfer after using USB accessory mode, choose **Settings > Disable USB accessory**, approve the administrator prompt, and reconnect with **File transfer** selected on Android.

## Appearance

Choose **Light** or **Dark** in **Settings > Appearance** on either app. During an Android stream, tap the gear to open Settings. **Minimize Settings button** makes the gear smaller and enables the opacity slider. Android Back opens or closes Settings while streaming and asks for confirmation before exiting when disconnected.

## Troubleshooting

| Symptom | What to check |
| --- | --- |
| Windows is waiting for a USB device | In USB accessory mode, unlock Android, choose **File transfer**, and check the [supported USB models](docs/usb-vivo-2026-11-19.md). In ADB mode, accept the USB debugging prompt on Android. |
| Android cannot find or pair with the PC over Wi-Fi | Select **Wi-Fi** on both devices, check that Android can reach the PC on the local network, and use a fresh pairing QR. See [Wi-Fi setup and firewall options](docs/wifi-0.7.0.md#first-test). |
| The HID touchscreen reports Code 52 | Use **Windows touch (driver-free)** for touch on the interactive desktop, or see the [native touch test guide](docs/native-touch-testing.md) for driver diagnostics. |

To report a problem, include your Windows and Android app versions, Android model, connection method, and steps to reproduce it. Use **Diagnostics > Open session logs** on Windows for the relevant error. Remove pairing codes, private addresses, and device identifiers before sharing a log publicly.

## Build from source

Install Visual Studio 2022 with Desktop development with C++, Windows SDK and WDK 10.0.26100.0, the .NET 8 SDK, JDK 17, Python 3.9 or later, and CMake 3.24 or later. Put `dotnet`, `python`, `cmake`, and `ctest` on `PATH` and set `JAVA_HOME` to the JDK 17 installation. The optional regression script also uses `rg` (ripgrep).

```powershell
python tools/bootstrap.py
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build-apps.ps1
```

Bootstrap downloads Android SDK components, Gradle, and the pinned NVENC header into `.tools/`. The build restores .NET and Android dependencies, runs the native CTest suites, and assembles the development package under `out/app/addiDisplay/`. The ZIP is `out/app/addiDisplay-0.7.3-win-x64.zip`. Use `-DestinationDirectory` and `-ArchivePath` if a running app or an existing ZIP needs its own path.

For additional TLS, QR, Android Java, and Windows UI regression checks, run `tools/test-wireless.ps1` after building. Application logs are under `%LOCALAPPDATA%\addiDisplay`. Use **Open session logs** in the Windows app.

## Project documentation

- [Protocol](docs/protocol.md), [driver status](docs/driver-status.md), and [architecture](PLAN.md).
- [Testing summary](docs/testing-summary-2026-10-30.md), [Wi-Fi performance](docs/wifi-performance-2026-11-19.md), and [development history](PROGRESS.md).

addiDisplay code and documentation are available under the [project license](LICENSE). The [third-party notices](docs/third-party/README.md) cover bundled dependencies. The logo and banner in `image/` are project branding and are excluded from the project license.
