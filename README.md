<p align="center">
  <img src="image/banner.png" alt="addiDisplay" width="760">
</p>

<p align="center">
  <strong>Extend your Windows desktop to an Android phone or tablet.</strong><br>
  Connect over USB accessory, ADB, or encrypted local Wi-Fi.
</p>

<p align="center">
  <a href="https://github.com/AndiArvy/addiDisplay/releases/tag/v0.7.5-preview"><img src="https://img.shields.io/badge/Release-Development%20Preview-1260BC?style=for-the-badge&amp;logo=github" alt="GitHub development preview release"></a>
  <a href="#requirements"><img src="https://img.shields.io/badge/Windows-11%20x64-1768C2?style=for-the-badge" alt="Windows 11 x64"></a>
  <a href="#requirements"><img src="https://img.shields.io/badge/Android-12%2B-2A7CBB?style=for-the-badge&amp;logo=android&amp;logoColor=white" alt="Android 12 or later"></a>
  <a href="LICENSE">License</a>
  <a href="https://github.com/sponsors/AndiArvy"><img src="https://img.shields.io/badge/Sponsor-AndiArvy-C93E82?style=for-the-badge&amp;logo=githubsponsors&amp;logoColor=white" alt="Sponsor AndiArvy on GitHub"></a>
</p>

<p align="center">
  <a href="#download-and-install">Download &amp; install</a> ·
  <a href="#quick-start">Quick start</a> ·
  <a href="#build-from-source">Build from source</a> ·
  <a href="#troubleshooting">Troubleshooting</a> ·
  <a href="#support-addidisplay">Support addiDisplay</a>
</p>

> **Development preview.** The downloadable package pairs Windows 0.7.5 with Android 0.7.4. Use it on a Windows test system that accepts its development-signed display driver. The Android APK is debug-signed.

## Requirements

| | What you need |
| --- | --- |
| **Windows** | Windows 11 x64, hardware HEVC encoding through NVIDIA NVENC or an AMD/Intel driver with a Media Foundation HEVC encoder, [.NET 8 Desktop Runtime (x64)](https://dotnet.microsoft.com/en-us/download/dotnet/8.0), and [Microsoft Visual C++ Redistributable (x64)](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist/). Windows display driver setup requires administrator approval. |
| **Android** | Android 12 or later with hardware HEVC decoding. |
| **Connection** | A USB data cable for wired use or a reachable local network for Wi-Fi. USB accessory needs a supported USB identity. ADB needs Android Platform Tools and authorized USB debugging. |

## Download and install

Open [addiDisplay 0.7.5 Preview](https://github.com/AndiArvy/addiDisplay/releases/tag/v0.7.5-preview) and use the files under **Assets**.

| Download | Contents |
| --- | --- |
| [**Windows x64 bundle**](https://github.com/AndiArvy/addiDisplay/releases/download/v0.7.5-preview/addiDisplay-v0.7.5-preview-win-x64.zip) | Windows app, native host, development drivers, and the Android APK |
| [**Android APK**](https://github.com/AndiArvy/addiDisplay/releases/download/v0.7.5-preview/addiDisplay-v0.7.5-preview-android.apk) | The same Android app as a separate download for your phone or tablet |
| [**SHA-256 checksums**](https://github.com/AndiArvy/addiDisplay/releases/download/v0.7.5-preview/SHA256SUMS.txt) | Hashes for both downloads |

### Install on Windows

1. Install the x64 runtimes listed under [Requirements](#requirements).
2. Right-click the Windows ZIP and choose **Extract All**. Open `addiDisplay.exe` from the extracted folder.
3. Open **Settings**, scroll to **Windows display driver**, and select **Install or repair driver**. Approve the administrator prompt on your test PC. This installs the virtual display driver and trusts the bundled development certificate.

![Windows Settings with the Install or repair driver button and Touch input options](docs/images/windows-display-driver.png)

### Install on Android

1. Download the Android APK on the phone or tablet, or transfer `addiDisplay.apk` from the extracted Windows bundle to the device.
2. Open the APK from **Downloads** and tap **Install**. If prompted, allow **Install unknown apps** for the browser or file manager you used.
3. Open **addiDisplay**. If developer verification blocks manual installation on your test device, connect it with authorized USB debugging and run `adb install -r .\addiDisplay.apk` from the extracted Windows bundle. See [ADB setup](#adb) and the [Android developer verification FAQ](https://developer.android.com/developer-verification/guides/faq).

## Quick start

### 1. Connect Android

Choose one connection method on the Windows **Dashboard**.

#### USB accessory

1. Open addiDisplay on Android.
2. Select **USB accessory** in both apps. Unlock Android, plug in the data cable, and choose **File transfer** if Android asks for a USB mode.
3. Select **Enable USB accessory** on Windows if it appears. Approve the Windows setup prompt, then approve the USB accessory prompt on Android. Streaming starts automatically once both sides are ready.

![Windows Dashboard with USB accessory selected and the Enable USB accessory button visible](docs/images/windows-usb-setup.png)

Direct USB uses a scoped WinUSB binding. To restore normal file transfer, select **Settings > Disable USB accessory** on Windows, approve the prompt, and reconnect the cable. See the [USB compatibility guide](docs/usb-vivo-2026-11-19.md) for supported devices.

#### Wi-Fi

1. Connect both devices to the same local network.
2. On Windows, select **Wi-Fi**, wait for **Listening**, and click **Pair an Android device** to show your pairing QR.
3. On Android, open addiDisplay, then choose **Wi-Fi > Scan QR**. Allow camera access if prompted and scan the QR on your PC. The pairing is saved for later connections.

![Windows Dashboard with Wi-Fi selected, a Listening badge, and the Pair an Android device button](docs/images/windows-wifi-pairing.png)

To pair by text, choose **Copy pairing code** on Windows and **Wi-Fi options > Paste pairing code** on Android. Keep your QR and pairing code private. See the [Wi-Fi setup guide](docs/wifi-0.7.0.md#first-test) for firewall and network options.

#### ADB

1. Install [Android Platform Tools](https://developer.android.com/tools/releases/platform-tools) on Windows and make `adb` available on `PATH`.
2. Enable **USB debugging** in Android Developer options, connect the data cable, and accept the debugging prompt on Android.
3. Select **ADB** in the Windows **Dashboard**. addiDisplay installs or opens its bundled Android app automatically when the device is authorized.

### 2. Use the second display

1. Wait for **Streaming** in the Dashboard's device panel. Choose **Connect** to start manually or resume after **Disconnect**. Select **Arrange displays** in the device panel to change the virtual monitor position in Windows.
2. Drag a window from your PC onto the Android display.
3. In **Display settings**, set the resolution and frame rate, then use **Image quality** (1–100%) and **Max bandwidth** (3–120 Mbps). Higher quality raises the video bitrate target up to the bandwidth limit. Windows shows the resulting target and saves the controls separately for USB, ADB, and Wi-Fi. Click **Apply changes** in that panel to restart an active connection with the new settings.
4. **Performance** shows the last 60 seconds of sent FPS, Windows encoder latency, and recent video bandwidth on fixed scales. A dashed line marks the negotiated target FPS. A triangle marks a sample above the visible scale. **Advanced statistics** shows unique capture FPS and Android render FPS on Wi-Fi. Encoder details are under **Advanced display settings**.

![Windows Dashboard in Light mode with Streaming, Arrange displays, and resolution, frame rate, and quality controls](docs/images/windows-streaming-light.png)

The screenshots show example connection states from an earlier Windows build.

### 3. Customize appearance and touch

- On Windows, open the theme menu at the bottom of the sidebar and choose **Light**, **Dark**, or **System**. System follows the Windows app color mode. On Android, choose **Settings > Appearance > Theme**.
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

If you downloaded the source ZIP, run the last two commands from the extracted source folder. Bootstrap downloads the pinned build dependencies into `.tools/`. The build runs the native CTest suites and assembles the development files under `out/app/addiDisplay/` and the ZIP at `out/app/addiDisplay-0.7.5-win-x64.zip`.

On Windows, open **Connection guide** to check the virtual display driver, hardware HEVC encoder, and the selected connection method. **Save diagnostic report** exports the check results without raw logs, device IDs, network addresses, or pairing details.

The new Windows build tries NVIDIA NVENC first, then a hardware Media Foundation HEVC encoder registered by an Intel or AMD driver. In the extracted folder, run `.\addi-host.exe --encoder-check` to test 720p at 60 FPS, or add `--encoder intel` or `--encoder amd` to test a particular adapter. Choose a lower resolution or frame rate if the requested mode fails to start. [Hardware encoder requirements](https://learn.microsoft.com/en-us/windows/win32/medfound/hardware-mfts)

On Wi-Fi, **Adjust bitrate automatically on Wi-Fi** uses render feedback from Android 0.7.4 to lower the bitrate under congestion and restore it up to the target shown. Turn it off to use a fixed encoder target. The bandwidth slider limits the encoder target. Actual link traffic varies with frame sizes and transport overhead. Windows shows **Android rendered FPS** on the Dashboard, and Android offers **Show rendered FPS** in its stream settings. The values come from the Android decoder's render callbacks.

For the TLS, QR, Android Java, and Windows UI regression checks, install ripgrep and run `tools/test-wireless.ps1` after building. See the [build and release guide](docs/releasing.md).
Use `tools/test-wireless.ps1 -Encoder amd` or `-Encoder intel` to target an installed hardware encoder for the native Wi-Fi checks.

## Troubleshooting

| Symptom | What to check |
| --- | --- |
| Windows is waiting for a USB device | Unlock Android. Select **File transfer** for USB accessory, or accept the debugging prompt for ADB. Check [USB compatibility](docs/usb-vivo-2026-11-19.md) if USB accessory cannot detect your device. |
| Android cannot find the PC over Wi-Fi | Select **Wi-Fi** in both apps, check local reachability, and scan a fresh pairing QR. Check [network and firewall setup](docs/wifi-0.7.0.md#first-test) if the connection stalls. |
| The HID touchscreen reports Code 52 | Select **Windows touch (driver-free)** for interactive desktop input, or follow the [HID troubleshooting steps](docs/native-touch-testing.md). |

When [reporting an issue](https://github.com/AndiArvy/addiDisplay/issues), include the Windows and Android app versions, your Android model, the connection method, and steps to reproduce the problem. On Windows, use **Diagnostics > Save diagnostic report** to share check results. Remove pairing codes, private addresses, and device identifiers before sharing any raw session logs.

## Project documentation

- [v0.7.5 preview notes](docs/releases/v0.7.5-preview.md) · [Developer and support preview notes](docs/releases/developer-links-preview.md) · [Blue UI preview notes](docs/releases/blue-ui-preview.md) · [v0.7.3 development notes](docs/releases/v0.7.3.md)
- [Architecture](PLAN.md) · [Protocol](docs/protocol.md) · [Driver status](docs/driver-status.md)
- [Testing summary](docs/testing-summary-2026-10-30.md) · [Wi-Fi performance](docs/wifi-performance-2026-11-19.md) · [Development history](PROGRESS.md)

## Support addiDisplay

addiDisplay is developed by [AndiArvy](https://github.com/AndiArvy). To open the developer profile or sponsor the project from the app, use **About** on Windows or **Settings > About addiDisplay** on Android. You can also [support addiDisplay on GitHub](https://github.com/sponsors/AndiArvy).

![Windows About page with AndiArvy on GitHub and Support on GitHub buttons](docs/images/windows-about-support.png)

## License

The project code and documentation are available under the [project license](LICENSE). The [third-party notices](docs/third-party/README.md) cover bundled dependencies. The logo and banner in `image/` are project branding and are excluded from the project license.
