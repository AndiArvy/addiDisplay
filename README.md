<p align="center">
  <img src="image/banner.png" alt="addiDisplay" width="760">
</p>

<p align="center">
  <strong>Extend your Windows or Linux desktop to an Android phone or tablet.</strong><br>
  Connect over USB Accessory, ADB, or encrypted local Wi-Fi.
</p>

<p align="center">
  <a href="#requirements"><img src="https://img.shields.io/badge/Windows-11%20x64-1768C2?style=for-the-badge" alt="Windows 11 x64"></a>
  <a href="#requirements"><img src="https://img.shields.io/badge/Android-12%2B-2A7CBB?style=for-the-badge&amp;logo=android&amp;logoColor=white" alt="Android 12 or later"></a>
  <a href="LICENSE">Component licenses</a>
  <a href="https://github.com/sponsors/AndiArvy"><img src="https://img.shields.io/badge/Sponsor-AndiArvy-C93E82?style=for-the-badge&amp;logo=githubsponsors&amp;logoColor=white" alt="Sponsor AndiArvy on GitHub"></a>
</p>

<p align="center">
  <a href="#download-and-install">Download &amp; install</a> ·
  <a href="#linux-preview">Linux preview</a> ·
  <a href="#quick-start">Windows quick start</a> ·
  <a href="#build-from-source">Build from source</a> ·
  <a href="#troubleshooting">Troubleshooting</a> ·
  <a href="#support-addidisplay">Support addiDisplay</a>
</p>

> **[0.7.6 Preview 3](https://github.com/AndiArvy/addiDisplay/releases/tag/v0.7.6-preview.3)** includes the Windows host, Ubuntu host and Android receiver. Use the Windows host on a test PC that accepts the development-signed display driver. The Android APK is debug-signed.

The [Windows and Android 0.8.0 internal candidate](docs/releases/v0.8.0.md) adds Quick Presets, Streaming Quality, live touch switching and display placement. The public downloads below still point to 0.7.6 Preview 3. Follow the candidate guide for setup, portable installation, migration and test results.

## Linux preview

The Linux host targets Ubuntu 22.04 x86-64 and supports USB Accessory, encrypted Wi-Fi and ADB. GNOME Wayland creates a virtual monitor for desktop extension. Xorg streams an active output. [Wi-Fi setup](docs/linux-usb.md#connect-over-wi-fi) · [ADB setup](docs/linux-usb.md#connect-over-adb)

- Choose **Auto**, **NVIDIA NVENC P1/P3**, **VA-API**, or **x265** under **Dashboard → Display settings → Advanced display settings**.
- Enable **Native touchscreen (multitouch)** under **Settings → Touch input** on GNOME Wayland. It uses `/dev/uinput` and supports up to ten simultaneous contacts. Two-finger input was verified over USB on Ubuntu 22.04 with the POCO Pad X1. **Pointer** is the Linux option for one-finger tap and drag. [Native touchscreen setup](docs/linux-usb.md#enable-touch-input)
- Select **Diagnostics → Run checks** to inspect the selected connection, the desktop session, touchscreen access and streaming status. Expand each result for details. [Connection checks](docs/linux-usb.md#check-a-connection)

## Requirements

| | What you need |
| --- | --- |
| **Windows** | Windows 11 x64, hardware HEVC encoding (NVIDIA NVENC or Intel/AMD hardware through Media Foundation), [.NET 8 Desktop Runtime (x64)](https://dotnet.microsoft.com/en-us/download/dotnet/8.0), and [Microsoft Visual C++ Redistributable (x64)](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist/). Display driver setup requires administrator approval. |
| **Linux** | Ubuntu 22.04 x86-64 and a compatible Android device. GNOME Wayland and PipeWire enable the virtual display. The [Linux guide](docs/linux-usb.md#install-the-linux-preview) lists the runtime packages. |
| **Android** | Android 12 or later with hardware HEVC decoding. |
| **Connection** | A USB data cable for wired use or a reachable local network for Wi-Fi. USB accessory needs a supported device binding. ADB needs Android Platform Tools and authorized USB debugging. |

## Download and install

Install one host for your PC and the Android receiver for your phone or tablet.

| Platform | Download |
| --- | --- |
| Windows 11 x64 | [Windows host, drivers and receiver APK](https://github.com/AndiArvy/addiDisplay/releases/download/v0.7.6-preview.3/addiDisplay-v0.7.6-preview.3-win-x64.zip) |
| Ubuntu 22.04 x86-64 | [Linux host and setup guide](https://github.com/AndiArvy/addiDisplay/releases/download/v0.7.6-preview.3/addiDisplay-v0.7.6-preview.3-linux-x64.tar.gz) |
| Android 12+ | [Receiver APK](https://github.com/AndiArvy/addiDisplay/releases/download/v0.7.6-preview.3/addiDisplay-v0.7.6-preview.3-android.apk) |

[SHA-256 checksums](https://github.com/AndiArvy/addiDisplay/releases/download/v0.7.6-preview.3/SHA256SUMS.txt) · [Release notes](docs/releases/v0.7.6-preview.3.md)

### Install on Linux

Follow the [Ubuntu installation instructions](docs/linux-usb.md#install-the-linux-preview), launch the host and select the same connection method on Android.

### Install on Windows

1. Install the x64 runtimes listed under [Requirements](#requirements).
2. Extract the entire Windows ZIP and open `addiDisplay.exe` from the extracted folder.
3. Go to **Settings > Windows display driver**. Select **Install driver** for a new setup or **Repair driver** for an existing installation. Approve the administrator prompt on your test PC. Setup installs the virtual display driver and trusts the bundled development certificate.

![Windows Settings with USB accessory, Wi-Fi pairing, and Windows display driver setup](docs/images/windows-display-driver.png)

### Install on Android

1. Download the Android APK or copy `addiDisplay.apk` from the Windows bundle to your Android device.
2. Open the APK from **Downloads** and tap **Install**. Android may ask you to allow installation from the browser or file manager you used.
3. Open addiDisplay and select **USB**. Leave USB debugging off.

## Quick start

For Linux, follow [Extend on GNOME Wayland](docs/linux-usb.md#extend-on-gnome-wayland). The steps below describe the Windows host.

### 1. Connect Android

Choose one method on the Windows **Dashboard** and follow the matching instructions.

#### USB accessory

1. Open addiDisplay on Android. Select **USB** on Android and **USB accessory** on Windows.
2. Select **Enable USB accessory** on the Windows Dashboard if it appears, then approve setup. Unlock Android and connect a USB data cable. If Android asks for a USB mode, choose **File transfer**.
3. Approve the USB accessory prompt on Android. Streaming starts when both sides are ready.

USB file transfer is unavailable while the **USB accessory service** is enabled. To restore it, open **Settings**, turn off the service under **USB connection**, approve the change, and reconnect the cable. See the [USB compatibility guide](docs/usb-vivo-2026-11-19.md).

#### Wi-Fi

1. Connect both devices to the same local network. Select **Wi-Fi** on the Windows Dashboard and wait for **Listening**.
2. Click **Pair an Android device** on Windows. On Android, select **Wi-Fi > Scan pairing QR** and scan the PC’s QR. Android saves the pairing for later connections.
3. You can also use **Find nearby PCs** on Android. To pair by text, select **Copy pairing code** on Windows and **Wi-Fi options > Paste pairing code** on Android. Keep the QR and pairing code private.

Use [Network and firewall](docs/wifi-0.7.0.md#first-test) if the devices cannot reach each other.

#### ADB

Optional for developers. For normal use, install the APK manually and choose **USB accessory**.

1. Install [Android Platform Tools](https://developer.android.com/tools/releases/platform-tools) on Windows and make `adb` available on `PATH`.
2. Enable **USB debugging** in Android Developer options, connect a data cable, and accept authorization on Android.
3. In 0.8.0, use **Settings > Developer options** to install or update the APK on an authorized device. Select **ADB** on the Dashboard to launch the installed receiver.

### 2. Use the second display

1. Wait for **Streaming**. Use **Connect** to start or resume manually. Select **Arrange displays** to position the virtual monitor in Windows, then drag a PC window onto the Android display. Disconnect the stream before switching methods on the Dashboard.
2. In 0.8.0 choose **Quick Preset**, resolution, FPS and **Streaming Quality**. Advanced display settings provides a 3–120 Mbps automatic cap or a Custom target. **Apply changes** briefly restarts streaming. The published preview still uses Image quality and Max bandwidth. Windows saves profiles by transport and, with a reliable serial, by device.
3. Under **Advanced display settings > HEVC encoder**, choose **Auto**, **NVIDIA NVENC P1**, **NVIDIA NVENC P3**, **Intel Media Foundation**, or **AMD Media Foundation**. The choice is part of your display profile. Auto tries NVIDIA, Intel, then AMD. The active encoder and any fallback reason appear below the selector.
4. Select **Advanced display settings > Adjust bitrate automatically on Wi-Fi** to let the encoder adapt to feedback from Android. The bandwidth value caps the encoder target. Actual link traffic varies with frame sizes and transport overhead.

In 0.8.0, expand **Automatic benchmark and device profiles** on the Windows Dashboard. Set Android latency to **Follow PC**, apply pending changes and start the test. Windows briefly replaces your desktop with a test pattern. Use **Apply recommendation** to switch settings or **Retest** to compare again. Save a named profile for Wi-Fi or devices without a stable serial.

The Dashboard shows 60 seconds of **Sent FPS**, **Encode latency**, and **Video throughput**, with reference lines for target FPS and bandwidth. With receiver feedback, **Android rendered FPS** appears above Sent FPS. **Advanced statistics** shows **Unique capture FPS** from Windows. Encode latency measures the Windows encoder stage.

![Windows Dashboard in Light mode showing resolution and quality controls and performance charts](docs/images/windows-streaming-light.png)

Windows screenshots use synthetic device names, connection states, and performance samples from the UI fixtures.

### 3. Use the Android controls

- From Android Home, tap the gear for **Settings**. While streaming, tap the floating monitor icon or press Back to reveal **Display controls**. From there, open **Display settings**, turn the performance overlay on or off, or disconnect.
- Under Android **Settings > Display**, choose the resolution and target frame rate, then select **Apply changes**. Android fits the streamed image to the window while preserving its aspect ratio.
- Under **Settings > Overlay**, choose **Off**, **FPS only**, or **Details**. The counter shows the FPS measured by Android renderer callbacks and can include repeated images. Details also show the target FPS, resolution, codec, and connection method. Adjust the floating button’s size (28–80 dp) and opacity (10–100%) in the same section. Drag the button during streaming to move it, or use **Reset control position** to return it to the top-right corner.
- Choose **System**, **Light**, or **Dark** from **Settings > Appearance > Theme** on Android or the theme menu at the bottom of the Windows sidebar.
- Enable **Settings > Touch input** on Windows. Choose **Windows Touch** for multitouch or **Pointer** to click and drag with one finger. In 0.8.0 the floating controls and Windows share the active touch method and on/off state. Use the bundled Android app so Windows can discard delayed taps from before a switch. Lift your finger and start a new gesture after switching. [Touch testing guide](docs/native-touch-testing.md)
- Minimize addiDisplay to the system tray to keep streaming. Use **Open addiDisplay** in the tray menu to restore the window. Closing the window while streaming offers **Close and stop streaming**, **Minimize to tray**, and **Cancel**.

## Troubleshooting

On Windows, open **Diagnostics**, select your connection method, and click **Run checks**. Expand a result to see its details and corrective actions. You can copy a diagnostic summary or export its JSON under **Troubleshooting data**. The shareable report excludes raw logs, device IDs, private addresses, and pairing details by default.

![Windows Diagnostics showing connection health and ADB check results from a test fixture](docs/images/windows-diagnostics.png)

| Symptom | What to check |
| --- | --- |
| Linux shows only the built-in display | Choose **Ubuntu on Wayland** at login and wait for **Streaming**. Use **Arrange displays** to position the virtual monitor. [Linux display setup](docs/linux-usb.md#extend-on-gnome-wayland) |
| Windows is waiting for a USB device | Confirm the cable supports data. Unlock Android, approve the accessory prompt, and check [USB compatibility](docs/usb-vivo-2026-11-19.md). |
| Android cannot find the PC over Wi-Fi | Select Wi-Fi in both apps, check the local network, and scan the PC’s QR. Use the [network and firewall guide](docs/wifi-0.7.0.md#first-test) if pairing stalls. |
| A display mode fails to start | Choose a lower resolution or frame rate. Run **Diagnostics > Run checks** on Windows or **Need help?** on Android to check HEVC support. |
| The tablet goes blank when switching fullscreen apps | Wait for the extended display to recover. If recovery stops, leave fullscreen and select **Disconnect** and **Connect**. See [fullscreen applications](docs/driver-status.md#fullscreen-applications). |
| Windows touch or pointer input is interrupted | Return to the interactive Windows desktop and reconnect the stream. [Touch testing guide](docs/native-touch-testing.md) |

When [reporting an issue](https://github.com/AndiArvy/addiDisplay/issues), include the app versions, Android model, connection method, and steps to reproduce. Review raw session logs for private data before sharing them.

## Build from source

For Linux, follow the [USB Accessory build instructions](docs/linux-usb.md#build-on-ubuntu-2204).

Install Visual Studio 2022 with Desktop development with C++, Windows SDK and WDK 10.0.26100.0, the .NET 8 SDK, JDK 17, Python 3.9 or later, and CMake 3.24 or later. Put `dotnet`, `python`, `cmake`, and `ctest` on `PATH` and set `JAVA_HOME` to JDK 17.

```powershell
git clone https://github.com/AndiArvy/addiDisplay.git
Set-Location addiDisplay
python tools/bootstrap.py
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build-apps.ps1
```

Bootstrap saves pinned dependencies in `.tools/`. The build runs the native CTest suites and creates `out/app/addiDisplay/` and `out/app/addiDisplay-0.8.0-win-x64.zip`. Run `tools/package-windows.ps1` for the [candidate packages and verification steps](docs/releasing.md). See [USB Accessory performance checks](docs/usb-performance.md) for repeatable startup, reconnect and endurance measurements.

Install ripgrep and run `tools/test-wireless.ps1` for the TLS, QR, Java, and Windows UI regression suites. Use `-SkipNativeEncoder` to omit the hardware encode test or choose a backend with `-Encoder nvenc-p1`, `-Encoder nvenc-p3`, `-Encoder intel`, or `-Encoder amd`. From the Windows bundle, `.\addi-host.exe --encoder-check` tests hardware HEVC at 720p/60 FPS. Add `--encoder` with the same option to test a specific preset or backend. See the [release and verification guide](docs/releasing.md).

## Project documentation

The preview notes below are historical. Use the source build instructions above for installation.

- [Combined Windows, Linux and Android preview](docs/releases/v0.7.6-preview.2.md) · [0.7.6 Linux preview 3](docs/releases/v0.7.6-linux-preview.3.md) · [0.7.6 Linux preview 2](docs/releases/v0.7.6-linux-preview.2.md) · [0.7.6 Linux preview](docs/releases/v0.7.6-linux-preview.md) · [0.7.6 Windows and Android preview](docs/releases/v0.7.6-preview.md) · [0.7.5 preview](docs/releases/v0.7.5-preview.md) · [Earlier release notes](docs/releases/v0.7.3.md)
- [Protocol](docs/protocol.md) · [Driver status](docs/driver-status.md)
- [Testing summary](docs/testing-summary-2026-10-30.md) · [Wi-Fi performance](docs/wifi-performance-2026-11-19.md)

## Support addiDisplay

addiDisplay is developed by [AndiArvy](https://github.com/AndiArvy). Open **About** on Windows or **Settings > About** on Android for the developer and support links. You can also [support addiDisplay on GitHub](https://github.com/sponsors/AndiArvy).

![Windows About page with developer and support links](docs/images/windows-about-support.png)

## License

The Linux host is available under GPL-3.0-only. Its shared protocol, build inputs, themes and logo are available under either GPL-3.0-only or the addiDisplay proprietary terms. The Windows host, drivers, Android receiver and remaining project-owned material use the proprietary terms. Personal and workplace use are free. Redistribution, resale and reuse of proprietary code require written permission. The Windows, Linux and Android apps display “addiDisplay by AndiArvy” in About. Preserve this credit in distributed applications as specified for each component. See the [component and path list](LICENSE), [GPLv3 text](LICENSES/GPL-3.0-only.txt) and [third-party notices](docs/third-party/README.md).
