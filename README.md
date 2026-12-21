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
  <a href="linux/README.md">Linux setup</a> &middot;
  <a href="#quick-start">Windows quick start</a> ·
  <a href="#troubleshooting">Troubleshooting</a> ·
  <a href="#support-addidisplay">Support addiDisplay</a>
</p>

> **[0.7.6 Preview 3](https://github.com/AndiArvy/addiDisplay/releases/tag/v0.7.6-preview.3)** includes the Windows host, Ubuntu host and Android receiver. Use the Windows host on a test PC that accepts the development-signed display driver. The Android APK is debug-signed.

## Requirements

| | What you need |
| --- | --- |
| **Windows** | Windows 11 x64, hardware HEVC encoding (NVIDIA NVENC or Intel/AMD hardware through Media Foundation), [.NET 8 Desktop Runtime (x64)](https://dotnet.microsoft.com/en-us/download/dotnet/8.0), and [Microsoft Visual C++ Redistributable (x64)](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist/). Display driver setup requires administrator approval. |
| **Linux** | Ubuntu 22.04 x86-64 and a compatible Android device. GNOME Wayland and PipeWire enable the virtual display. The [Linux guide](linux/README.md#install-the-linux-preview) lists the runtime packages. |
| **Android** | Android 12 or later with hardware HEVC decoding. |
| **Connection** | A USB data cable for wired use or a reachable local network for Wi-Fi. USB accessory support varies by device. Wi-Fi works without USB debugging. |

## Download and install

Install one host for your PC and the Android receiver for your phone or tablet.

| Platform | Download |
| --- | --- |
| Windows 11 x64 | [Windows host, drivers and receiver APK](https://github.com/AndiArvy/addiDisplay/releases/download/v0.7.6-preview.3/addiDisplay-v0.7.6-preview.3-win-x64.zip) |
| Ubuntu 22.04 x86-64 | [Linux host and setup guide](https://github.com/AndiArvy/addiDisplay/releases/download/v0.7.6-preview.3/addiDisplay-v0.7.6-preview.3-linux-x64.tar.gz) |
| Android 12+ | [Receiver APK](https://github.com/AndiArvy/addiDisplay/releases/download/v0.7.6-preview.3/addiDisplay-v0.7.6-preview.3-android.apk) |

[SHA-256 checksums](https://github.com/AndiArvy/addiDisplay/releases/download/v0.7.6-preview.3/SHA256SUMS.txt) · [Release notes](https://github.com/AndiArvy/addiDisplay/releases/tag/v0.7.6-preview.3)

### Install on Linux

Follow the [Ubuntu installation instructions](linux/README.md#install-the-linux-preview). Sign in to **GNOME Wayland** to extend your desktop. On Xorg, you can stream an existing display.

### Install on Windows

1. Install the x64 runtimes listed under [Requirements](#requirements).
2. Extract the entire Windows ZIP and open `addiDisplay.exe` from the extracted folder.
3. Go to **Settings > Windows display driver**. Select **Install driver** for a new setup or **Repair driver** for an existing installation. Approve the administrator prompt on your test PC. Setup installs the virtual display driver and trusts the bundled development certificate. If Windows blocks the driver, use a compatible test PC.

If you have the 0.8.0 Windows build, quit any running copy from the tray first. Run Setup for a per-user installation or extract the Portable ZIP to a writable folder. Both require the display driver.

![Windows Settings with USB accessory, Wi-Fi pairing, and Windows display driver setup](image/windows-display-driver.png)

### Install on Android

1. Download the Android APK or copy `addiDisplay.apk` from the Windows bundle to your Android device.
2. Open the APK from **Downloads** and tap **Install**. Android may ask you to allow installation from the browser or file manager you used.
3. Open addiDisplay and choose **USB** or **Wi-Fi** to match your PC. Leave USB debugging off for either method.

## Quick start

For Linux, follow [Extend on GNOME Wayland](linux/README.md#extend-on-gnome-wayland). The steps below describe the Windows host.

### 1. Connect Android

Choose one method on the Windows **Dashboard** and follow the matching instructions.

#### USB accessory

1. Open addiDisplay on Android. Select **USB** on Android and **USB accessory** on Windows.
2. Select **Enable USB accessory** on the Windows Dashboard if it appears, then approve setup. Unlock Android and connect a USB data cable. If Android asks for a USB mode, choose **File transfer**.
3. Approve the USB accessory prompt on Android. Streaming starts when both sides are ready.

USB file transfer is unavailable while the **USB accessory service** is enabled. To restore it, open **Settings**, turn off the service under **USB connection**, approve the change, and reconnect the cable.

#### Wi-Fi

1. Connect both devices to the same local network. Select **Wi-Fi** on the Windows Dashboard and wait for **Listening**.
2. Click **Pair an Android device** on Windows. On Android, select **Wi-Fi > Scan pairing QR** and scan the PC’s QR. Android saves the pairing for later connections.
3. You can also use **Find nearby PCs** on Android. To pair by text, select **Copy pairing code** on Windows and **Wi-Fi options > Paste pairing code** on Android.

If pairing stalls, open **Network and firewall** and choose the PC address on the same network as Android. Guest networks and VPNs can prevent the devices from reaching each other. Keep the pairing code private. Reset Wi-Fi pairing in Settings to revoke access for all paired devices.

#### ADB (optional)

If you already use [Android Platform Tools](https://developer.android.com/tools/releases/platform-tools), enable **USB debugging**, connect a data cable and authorize your PC on Android. Choose **ADB** on the Windows Dashboard to launch the installed receiver.

### 2. Use the second display

1. Wait for **Streaming**. Select **Arrange displays** to position the second screen, then drag a window onto it.
2. Start at **60 FPS**. In the public preview, adjust **Image quality** and **Max bandwidth** to suit your connection. If the picture stutters, lower the resolution or frame rate.
3. Select **Disconnect** to pause automatic connections or switch methods. Select **Connect** to resume.

In 0.8.0, choose a **Quick Preset** and **Streaming Quality**, then select **Apply changes**. This briefly restarts streaming. To get a recommendation, set Android latency to **Follow PC** and run **Benchmark** on Windows. A test pattern temporarily replaces the desktop on Android.

![Windows Dashboard in Light mode showing resolution and quality controls and performance charts](image/windows-streaming-light.png)

### 3. Control the display

- On Android, tap the floating monitor icon or press **Back** for **Display controls**. From there you can change display settings, toggle the FPS overlay or disconnect.
- On Windows, open **Settings > Touch input**. Choose **Windows Touch** for multitouch or **Pointer** to tap and drag with one finger. Lift your finger before switching modes.
- To keep streaming in the background, choose **Minimize to tray**. Select **Open addiDisplay** from the tray menu to return.

## Troubleshooting

On Windows, open **Diagnostics**, select your connection method, and click **Run checks**. Expand a result to see its details and corrective actions. You can copy a diagnostic summary or export its JSON under **Troubleshooting data**. The shareable report excludes raw logs, device IDs, private addresses, and pairing details by default.

![Windows Diagnostics showing connection health and ADB check results from a test fixture](image/windows-diagnostics.png)

| Symptom | What to check |
| --- | --- |
| Linux shows only the built-in display | Choose **Ubuntu on Wayland** at login and wait for **Streaming**. Use **Arrange displays** to position the virtual monitor. [Linux display setup](linux/README.md#extend-on-gnome-wayland) |
| Windows is waiting for a USB device | Unlock Android, use a data cable, choose **File transfer** if prompted and approve accessory access. Try **Settings > Repair USB accessory service**. If your device is unsupported, use Wi-Fi. |
| Android cannot find the PC over Wi-Fi | Select Wi-Fi in both apps and scan the PC's QR. On a trusted network, check **Network and firewall > Allow Wi-Fi through Firewall**. |
| A display mode fails to start | Lower the resolution or frame rate. Run **Diagnostics > Run checks** on Windows or **Need help?** on Android to check HEVC support. |
| The tablet goes blank when switching fullscreen apps | Wait for the display to recover. If it stays blank, leave fullscreen and select **Disconnect**, then **Connect**. |
| An extra display remains after a crash | Reconnect and select **Disconnect**. If needed, disconnect the addiDisplay monitor in Windows Display Settings. |
| Touch or pointer input stops | Return to the Windows desktop and reconnect the stream. |

When [reporting an issue](https://github.com/AndiArvy/addiDisplay/issues), include the app versions, Android model, connection method, and steps to reproduce. Review raw session logs for private data before sharing them.

## Uninstall on Windows

To restore USB file transfer, disable the USB accessory service in Settings and reconnect the cable before removing the app. Disable startup and quit addiDisplay from the tray. Remove an installed copy from **Windows Settings > Apps > Installed apps**. For a portable copy, delete the extracted folder. App settings, drivers, trusted certificates, firewall rules and the Android app can remain after removal.

## Support addiDisplay

addiDisplay is developed by [AndiArvy](https://github.com/AndiArvy). Open **About** on Windows or **Settings > About** on Android for the developer and support links. You can also [support addiDisplay on GitHub](https://github.com/sponsors/AndiArvy).

## License

The Linux host is available under GPL-3.0-only. Its shared protocol, build inputs, themes and logo are available under either GPL-3.0-only or the addiDisplay proprietary terms. The Windows host, drivers, Android receiver and remaining project-owned material use the proprietary terms. Personal and workplace use are free. Redistribution, resale and reuse of proprietary code require written permission. The Windows, Linux and Android apps display “addiDisplay by AndiArvy” in About. Preserve this credit in distributed applications as specified for each component. See the [component and path list](LICENSE), [GPLv3 text](LICENSES/GPL-3.0-only.txt) and [third-party notices](LICENSES/third-party/README.md).
