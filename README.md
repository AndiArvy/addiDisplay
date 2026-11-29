<p align="center">
  <img src="image/banner.png" alt="addiDisplay" width="760">
</p>

<p align="center">
  <strong>Extend your Windows desktop to an Android phone or tablet.</strong><br>
  Connect over USB accessory, ADB, or encrypted local Wi-Fi.
</p>

<p align="center">
  <a href="https://github.com/AndiArvy/addiDisplay/releases"><img src="https://img.shields.io/badge/Release-Source%20Preview-1260BC?style=for-the-badge&amp;logo=github" alt="GitHub source preview releases"></a>
  <a href="#requirements"><img src="https://img.shields.io/badge/Windows-11%20x64-1768C2?style=for-the-badge" alt="Windows 11 x64"></a>
  <a href="#requirements"><img src="https://img.shields.io/badge/Android-12%2B-2A7CBB?style=for-the-badge&amp;logo=android&amp;logoColor=white" alt="Android 12 or later"></a>
  <a href="LICENSE">License</a>
  <a href="https://github.com/sponsors/AndiArvy"><img src="https://img.shields.io/badge/Sponsor-AndiArvy-C93E82?style=for-the-badge&amp;logo=githubsponsors&amp;logoColor=white" alt="Sponsor AndiArvy on GitHub"></a>
</p>

<p align="center">
  <a href="#quick-start">Quick start</a> ·
  <a href="#build-from-source">Build from source</a> ·
  <a href="#troubleshooting">Troubleshooting</a> ·
  <a href="#support-addidisplay">Support addiDisplay</a>
</p>

> **Source preview.** GitHub Releases provides the source code. Build and run the development package on a Windows test system that accepts its development-signed display driver. The package pairs Windows 0.7.3 with Android 0.7.2.

## Requirements

| | What you need |
| --- | --- |
| **Windows** | Windows 11 x64, an NVIDIA GPU with NVENC HEVC encoding, .NET 8 Desktop Runtime (x64), and the Microsoft Visual C++ Redistributable (x64). Windows display driver setup requires administrator approval. |
| **Android** | Android 12 or later with hardware HEVC decoding. |
| **Connection** | A USB data cable for wired use or a reachable local network for Wi-Fi. USB accessory needs a supported USB identity. ADB needs Android Platform Tools and authorized USB debugging. |

## Quick start

### 1. Build and extract the preview

1. Get the source from [GitHub Releases](https://github.com/AndiArvy/addiDisplay/releases) or clone the repository.
2. Follow [Build from source](#build-from-source) to create the development ZIP.
3. Extract the entire ZIP. Open `addiDisplay.exe` on Windows. The same folder contains `addiDisplay.apk` for Android.

### 2. Set up the Windows display driver

1. In the Windows app, open **Settings** and scroll to **Windows display driver**.
2. Select **Install or repair driver** and approve the Windows administrator prompt.

![Windows Settings with the Install or repair driver button and Touch input options](docs/images/windows-display-driver.png)

### 3. Connect Android

Choose one connection method on the Windows **Dashboard**.

#### USB accessory

1. Install `addiDisplay.apk` on Android and open addiDisplay.
2. Select **USB accessory** in both apps. Unlock Android, plug in the data cable, and choose **File transfer** if Android asks for a USB mode.
3. Select **Enable USB accessory** on Windows if it appears. Approve the Windows setup prompt, then approve the USB accessory prompt on Android. Streaming starts automatically once both sides are ready.

![Windows Dashboard with USB accessory selected and the Enable USB accessory button visible](docs/images/windows-usb-setup.png)

Direct USB uses a scoped WinUSB binding. To restore normal file transfer, select **Settings > Disable USB accessory** on Windows, approve the prompt, and reconnect the cable. See the [USB compatibility guide](docs/usb-vivo-2026-11-19.md) for supported devices.

#### Wi-Fi

1. Install `addiDisplay.apk` on Android and connect both devices to the same local network.
2. On Windows, select **Wi-Fi**, wait for **Listening**, and click **Pair an Android device** to show your pairing QR.
3. On Android, open addiDisplay, then choose **Wi-Fi > Scan QR**. Allow camera access if prompted and scan the QR on your PC. The pairing is saved for later connections.

![Windows Dashboard with Wi-Fi selected, a Listening badge, and the Pair an Android device button](docs/images/windows-wifi-pairing.png)

To pair by text, choose **Copy pairing code** on Windows and **Wi-Fi options > Paste pairing code** on Android. Keep your QR and pairing code private. See the [Wi-Fi setup guide](docs/wifi-0.7.0.md#first-test) for firewall and network options.

#### ADB

1. Install Android Platform Tools on Windows and make `adb` available on `PATH`.
2. Enable **USB debugging** in Android Developer options, connect the data cable, and accept the debugging prompt on Android.
3. Select **ADB** in the Windows **Dashboard**. addiDisplay installs or opens its bundled Android app automatically when the device is authorized.

### 4. Use the second display

1. Wait for **Streaming** in the Dashboard. Select **Arrange displays** if you want to change the virtual monitor position in Windows Display settings.
2. Drag a window from your PC onto the Android display.
3. To adjust the stream, choose the resolution, frame rate, or image quality in **Display settings** and click **Apply changes**. Use **Pause connection** and **Resume connection** to control the session.

![Windows Dashboard in Light mode with Streaming, Arrange displays, and resolution, frame rate, and quality controls](docs/images/windows-streaming-light.png)

The screenshots show the Windows app in example connection states.

### 5. Customize appearance and touch

- In either app, choose **Settings > Appearance > Theme** to switch between Light and Dark.
- While streaming on Android, tap the gear to open Settings. Enable **Minimize Settings button** for a smaller gear and a **Settings button opacity** slider. Back opens or closes Settings during a stream and confirms exit when disconnected.
- For touch input, open Windows **Settings > Touch input**, enable touch, and select **Windows touch (driver-free)**. It uses Windows synthetic pointer input on the interactive desktop. The virtual display still needs its display driver. See the [touch testing guide](docs/native-touch-testing.md) for the HID option.

## Build from source

Install Visual Studio 2022 with Desktop development with C++, Windows SDK and WDK 10.0.26100.0, the .NET 8 SDK, JDK 17, Python 3.9 or later, and CMake 3.24 or later. Put `dotnet`, `python`, `cmake`, and `ctest` on `PATH` and set `JAVA_HOME` to your JDK 17 installation.

```powershell
git clone https://github.com/AndiArvy/addiDisplay.git
Set-Location addiDisplay
python tools/bootstrap.py
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build-apps.ps1
```

If you downloaded the source ZIP, run the last two commands from the extracted source folder. Bootstrap downloads the pinned build dependencies into `.tools/`. The build runs the native CTest suites and assembles the development files under `out/app/addiDisplay/` and the ZIP at `out/app/addiDisplay-0.7.3-win-x64.zip`.

For the TLS, QR, Android Java, and Windows UI regression checks, install ripgrep and run `tools/test-wireless.ps1` after building. See the [build and release guide](docs/releasing.md).

## Troubleshooting

| Symptom | What to check |
| --- | --- |
| Windows is waiting for a USB device | Unlock Android. Select **File transfer** for USB accessory, or accept the debugging prompt for ADB. Check [USB compatibility](docs/usb-vivo-2026-11-19.md) if USB accessory cannot detect your device. |
| Android cannot find the PC over Wi-Fi | Select **Wi-Fi** in both apps, check local reachability, and scan a fresh pairing QR. Check [network and firewall setup](docs/wifi-0.7.0.md#first-test) if the connection stalls. |
| The HID touchscreen reports Code 52 | Select **Windows touch (driver-free)** for interactive desktop input, or follow the [HID troubleshooting steps](docs/native-touch-testing.md). |

When [reporting an issue](https://github.com/AndiArvy/addiDisplay/issues), include the Windows and Android app versions, your Android model, the connection method, and steps to reproduce the problem. On Windows, use **Diagnostics > Open session logs** for the relevant error. Remove pairing codes, private addresses, and device identifiers before posting logs.

## Project documentation

- [Blue UI preview notes](docs/releases/blue-ui-preview.md) · [v0.7.3 development notes](docs/releases/v0.7.3.md)
- [Architecture](PLAN.md) · [Protocol](docs/protocol.md) · [Driver status](docs/driver-status.md)
- [Testing summary](docs/testing-summary-2026-10-30.md) · [Wi-Fi performance](docs/wifi-performance-2026-11-19.md) · [Development history](PROGRESS.md)

## Support addiDisplay

If addiDisplay is useful to you, you can support its development by [sponsoring AndiArvy on GitHub](https://github.com/sponsors/AndiArvy).

## License

The project code and documentation are available under the [project license](LICENSE). The [third-party notices](docs/third-party/README.md) cover bundled dependencies. The logo and banner in `image/` are project branding and are excluded from the project license.
