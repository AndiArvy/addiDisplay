<p align="center">
  <img src="image/banner.svg" width="100%" alt="addiDisplay — drag a window from a Windows laptop to an Android tablet">
</p>

<h1 align="center">Use Android as a second monitor</h1>

<p align="center">
  Extend your Windows 11 x64 desktop to an Android 12+ tablet or phone.
</p>

<p align="center">
  <strong><a href="https://github.com/AndiArvy/addiDisplay/releases/latest">Latest release</a></strong> ·
  <a href="https://github.com/AndiArvy/addiDisplay/releases">All releases</a>
</p>

<h2 align="center">Downloads</h2>

<p align="center">
  <a href="https://github.com/AndiArvy/addiDisplay/releases/tag/v0.8.1">v0.8.1 release notes</a> · Android build 24
</p>

<p align="center">
  <a href="https://github.com/AndiArvy/addiDisplay/releases/download/v0.8.1/addiDisplay-v0.8.1-win-x64-Setup.exe"><img src="image/badges/windows-setup.svg" alt="Download Windows Setup (EXE, x64)"></a>
  <a href="https://github.com/AndiArvy/addiDisplay/releases/download/v0.8.1/addiDisplay-v0.8.1-android.apk"><img src="image/badges/android-apk.svg" alt="Download the Android APK (build 24)"></a>
  <br>
  <a href="https://github.com/AndiArvy/addiDisplay/releases/download/v0.8.1/addiDisplay-v0.8.1-win-x64-Portable.zip"><img src="image/badges/windows-portable.svg" alt="Download Windows Portable (ZIP, x64)"></a>
  <a href="https://github.com/AndiArvy/addiDisplay/releases/download/v0.8.1/SHA256SUMS.txt"><img src="image/badges/checksums.svg" alt="Download SHA-256 checksums for all three packages"></a>
</p>

- **Windows** — Choose **Windows Setup** for a guided install or **Portable ZIP** to run from a folder. Both require the same drivers.
- **Android** — Download the **Android APK** directly or [copy it from either Windows package](#install-on-android).
- **Linux preview** — Choose the [portable archive or Debian installer](linux/README.md#choose-a-package) for Ubuntu 22.04 or 24.04 x86-64.

**First time?** Check the [requirements and driver certificate](#requirements), then [install both apps](#installation) and [connect over USB](#quick-start).

<details>
<summary>Find the files on GitHub Releases</summary>

Open the [v0.8.1 release](https://github.com/AndiArvy/addiDisplay/releases/tag/v0.8.1) and expand **Assets** below the release notes. Choose the file for your device.

| Package | File |
| --- | --- |
| Windows installer | [addiDisplay-v0.8.1-win-x64-Setup.exe][setup] |
| Windows portable | [addiDisplay-v0.8.1-win-x64-Portable.zip][portable] |
| Android receiver | [addiDisplay-v0.8.1-android.apk][apk] |
| Checksums | [SHA256SUMS.txt](https://github.com/AndiArvy/addiDisplay/releases/download/v0.8.1/SHA256SUMS.txt) |

The **Source code** archives are for building the apps yourself. For a different version, choose it from [all releases](https://github.com/AndiArvy/addiDisplay/releases) and use the Windows and Android packages from the same release.

</details>

<details>
<summary>Upgrading from 0.8.0 or a preview</summary>

Quit addiDisplay from the Windows tray. Run Setup or extract Portable into a new folder. Install Android build 24 over the previous release. For a preview or debug APK, check the [Android signing instructions](#install-on-android) first.

Check the display driver in **Settings** before choosing a new refresh rate. If a new mode fails to connect, select **Try Native at 60 FPS** on the Dashboard. This retry leaves your saved Windows profile unchanged.

</details>

## Two screens in use

Keep your editor on the laptop, drag the guide onto the tablet and [scroll it by touch](#control-windows-from-android).

<table>
  <tr>
    <th width="50%">Laptop · Code</th>
    <th width="50%">Tablet · Guide</th>
  </tr>
  <tr>
    <td align="center"><a href="image/windows-editor.png"><img src="image/windows-editor.png" width="100%" alt="VS Code showing the monitorRate function in modes.hpp with the 72 FPS case returning 144 Hz"></a></td>
    <td align="center"><a href="image/android-reference.png"><img src="image/android-reference.png" width="100%" alt="Android displaying a Windows browser with the matching refresh rate table and the floating addiDisplay control"></a></td>
  </tr>
</table>

<p align="center">
  <em>One <a href="#adb-for-developers">ADB</a> session at 1600 × 1068 with a 60 FPS target. Select either image to enlarge it.</em>
</p>

<p align="center">
  <a href="#quick-start">USB</a> ·
  <a href="#wi-fi">Wi-Fi</a> ·
  <a href="#adb-for-developers">ADB</a><br>
  <a href="#use-the-second-screen">Display controls</a> ·
  <a href="#troubleshooting">Troubleshooting</a>
</p>

## Requirements

For the first connection, use **USB accessory**. You need a data cable and an unlocked Android device. USB debugging can stay off.

| Component | What you need |
| --- | --- |
| PC | Windows 11 x64 with hardware HEVC encoding through NVIDIA NVENC or Intel/AMD Media Foundation |
| Windows runtimes | [.NET 8 Desktop Runtime (x64)](https://dotnet.microsoft.com/en-us/download/dotnet/8.0) and [Visual C++ Redistributable (x64)](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist/) |
| Phone or tablet | Android 12 or later, hardware HEVC decoding and USB accessory support for wired use |
| Driver setup | Administrator access on a compatible test PC you control |

**Before installing drivers**, review the trust prompt. The Windows app, Setup and drivers use a self-signed development certificate. Installing the display driver adds it to the machine's Root and Trusted Publishers stores. Windows may show an unknown publisher or block the driver. If blocked, keep security settings enabled and use a compatible PC.

## Installation

Start with Windows, install the Android app, then set up the drivers. If you use USB file transfer, **copy the APK before enabling the USB accessory service**.

*The Windows setup and control screens below use the 0.8.1 interface with example devices and readings. Android screenshots were captured on a tablet running build 24.*

### Install on Windows

Install [both runtimes](#requirements) and quit any running copy of addiDisplay from the tray. Choose one package.

- **[Download Windows Setup (EXE)][setup]** and run the installer. Leave **Open Settings to check compatibility and set up drivers** selected. Click **Install**. The app opens **Settings** with auto-connect paused.
- **[Download Windows Portable (ZIP)][portable]** and extract it to a writable folder. Open `addiDisplay.exe`. A fresh copy checks compatibility automatically. Open **Settings** from the sidebar.

Setup installs the app for the current user. [Driver installation](#set-up-the-windows-display-driver) is a separate step for both packages.

<p align="center">
  <img src="image/windows-setup.png" width="542" alt="Setup with the option to open Settings selected and optional desktop shortcut and sign-in startup unchecked">
</p>

### Install on Android

> **Moving from a preview or debug APK?** Android blocks updates signed with a different key. Record your preferences before removing the old receiver. **Uninstalling deletes its local settings and saved Wi-Fi pairings.** Install the new APK and pair again if you use Wi-Fi. Updates signed with the same release key can install in place.

1. [Download the APK on Android][apk] or use the identical copy on Windows. For the bundled copy, choose **Settings → Install on Android → Show Android APK** and copy `addiDisplay.apk` to the Android **Downloads** folder.
2. On Android, open the APK in your file manager. If prompted, allow that app to install the APK, then tap **Install**.
3. Open addiDisplay and select **USB**. If you copied the file by cable, unplug it for now.

![Android receiver with USB selected, waiting for the PC, with Wi-Fi and ADB beside it](image/android-home.png)

<details>
<summary>Find the bundled APK in Windows Settings</summary>

![Windows Settings showing Show Android APK, Recheck compatibility and the disabled USB accessory service](image/windows-android-install.png)

</details>

### Set up the Windows display driver

1. Scroll down in **Settings** to **Windows display driver**. This driver creates the extra monitor in Windows.
2. If the status is **Not installed**, select **Install driver**. Review the certificate prompt and approve the administrator request if you accept the change.
3. Wait for **Installed**. If it already says **Installed**, continue to [Quick start](#quick-start). Use **Update driver** when offered or **Repair driver** if the installed driver stops working.

<details>
<summary>Show the driver controls in Settings</summary>

![Windows display driver showing Not installed and the Install driver button above Touch input](image/windows-display-driver.png)

</details>

## Quick start

Once [both apps and the display driver](#installation) are installed, connect with a USB data cable. USB debugging can stay off.

1. On the Windows **Dashboard**, select **USB accessory**. If you see **Enable USB accessory**, select it and approve the service setup. If auto-connect is paused, select **Connect**.
2. Unlock Android, keep addiDisplay on **USB** and connect the data cable. Choose **File transfer** if Android asks for a USB mode.
3. Approve the Android accessory prompt and open addiDisplay when asked. If several devices are connected, choose yours from the device list on the Windows Dashboard.
4. Wait for **Streaming** and **First frame displayed**. Drag a window past the right edge of your desktop onto Android. You can [change the screen position](#position-the-display) to match your desk.

![Dashboard with USB accessory selected, the Enable USB accessory button and the three connection steps](image/windows-usb-setup.png)

**To restore USB file transfer**, disconnect the stream and turn off **Settings → USB connection → USB accessory service**. Approve the change and reconnect the cable. File transfer stays unavailable while this service is enabled, even if you close the app.

## Use the second screen

The Dashboard replaces the connection steps with **Performance** once the stream starts. **Fresh** counts new desktop frames, **Sent** includes repeated frames, and **Rendered** shows Android's display feedback. A still document can have a low Fresh rate while the display stays connected.

**Latency** shows the render round trip in milliseconds. It includes the time for Android's confirmation to reach Windows. It does not measure when pixels light up. A dash means there is no current render confirmation. Open **Advanced statistics** for **Encode latency** and other timing details.

![Streaming over USB with Native resolution, 60 FPS, Auto quality and separate Fresh, Sent and Rendered counters](image/windows-streaming-light.png)

### Position the display

Open **Dashboard → Display management → Extend desktop**. Choose **Right**, **Left**, **Above** or **Below**, then select **Apply changes**. The stream briefly restarts. Choose **Keep changes** within **15 seconds** or the previous position returns.

Use **Arrange displays** to open Windows Display Settings for finer alignment. Changing scaling, rotation or duplication can interrupt video or touch mapping.

<details>
<summary>Show how to move the Android display to the left</summary>

![Display management expanded with Left selected and Apply changes in the pending changes bar](image/windows-layout.png)

</details>

### Control Windows from Android

Tap the floating monitor icon on Android to open **Display controls**. Press **Back** to open them even when the icon is hidden.

![Android Display controls over the reference guide, with touch forwarding, orientation, brightness and disconnect controls](image/android-controls.png)

- Turn on **Forward touch to Windows**, or enable **Touch input** on the Windows Dashboard. Select **Windows Touch** for multitouch or **Pointer** for single-finger clicks and drags. Lift your finger before switching methods.
- Use **Display settings** to adjust resolution, frame rate and quality. **Show FPS** toggles the counter. For more detail, choose **Settings → Overlay → Details**.
- The receiver switches to landscape when connected, even with system auto-rotate off. **Lock current orientation** keeps the current landscape direction. Set **App brightness** to **0** to follow the system.

<details>
<summary>Show where to choose the touch method in Windows</summary>

![Windows Settings with Enable touch input on and Windows Touch selected under Touch method](image/windows-touch.png)

</details>

### Choose a preset

Start with **Native**, **60 FPS** and **Auto** quality. To change several settings at once, choose **Quick Preset** on either device. On Windows, select **Apply changes**. Choosing a preset on Android briefly restarts the stream.

| Preset | Target | Best for |
| --- | --- | --- |
| Power Saving | Half · 30 FPS | Static dashboards and lower power use with Eco mode |
| Office | Native · 60 FPS | Reading and writing with Eco mode |
| Balanced | 85% · Auto FPS | Everyday scrolling and window movement |
| Gaming | 75% · Up to 120 FPS | Lower processing load and Ultra Low Latency |
| Creative | Native · 60 FPS | Fine detail with High quality |
| Max | Native · Up to 120 FPS | Maximum quality on capable hardware |

### Choose a resolution and frame rate

Open **Display settings** on Android or use the Windows Dashboard. Update both apps to 0.8.1 for the full set of modes. Available rates depend on the panel, decoder and PC.

<details>
<summary>See resolution, frame rate and latency controls on Android</summary>

![Android Display settings with 75% resolution, a 144 FPS target and Follow PC for latency](image/android-display.png)

The screenshot shows the settings saved on this tablet. For a first connection, start with **Native** and **60 FPS**.

</details>

- **Native**, **85%**, **75%**, **67%**, **Half** and **Quarter** scale both dimensions of the panel, rounded down to even pixels.
- **720p**, **1080p**, **1440p** and **4K UHD** use a 16:9 desktop. Other screen shapes show black bars so the full desktop remains visible. Above-native sizes are downscaled and can increase encoding cost. Android filters standard modes using reported HEVC support.
- **Auto FPS** chooses a target at connection time using the native panel modes and the decoder's reported capabilities, up to 120 FPS. It does not continuously measure throughput. The display and decoder may deliver fewer frames. Compare the target with **Rendered** or run a benchmark.
- **Manual FPS** options include 30, 40, 45, 60, 72, 90, 120, 144 and 165 where supported. The host learns panel rates at connection. Windows desktop streaming at 72, 144 or 165 FPS requires display driver 0.2.1 or newer. At 30, 40, 45 and 72 FPS the virtual display runs at a multiple of the video rate.

Higher targets can fall back to a supported rate. If motion stutters, try **Half** resolution at **60 FPS**. Manual edits switch the preset to **Custom**. To reuse a configuration, open **Device profiles**, enter a name and select **Save profile**.

For a recommendation, set **Settings → Display → Latency preset → Follow PC** on Android. On Windows, choose **Benchmark → Run benchmark**. A test pattern temporarily replaces the desktop on Android. Review **Compare results** before choosing **Apply recommendation**. Use **Revert settings** to undo it.

### Choose streaming quality on Windows

Leave **Streaming Quality** on **Auto** to match the video bitrate to the resolution and frame rate. During motion, USB Auto reduces the target after sustained output congestion and raises it gradually when delivery stays healthy. The encoder must support bitrate changes. The USB link speed describes the negotiated connection. Check **Video throughput** to see the actual stream rate. New Wi-Fi profiles also adjust bitrate as the connection changes. Saved profiles keep their previous settings.

If the connection struggles during motion, try **Low Bandwidth**. To set a ceiling for the presets, open **Advanced display settings → Limit bitrate** and choose a value. Turning it off restores the full preset range. **Custom** uses its own target instead. The app supports targets from 3 to 120 Mbps. **Video throughput** shows actual usage, which can fall on a still desktop or briefly exceed the target.

### Pause or finish

- Choose **Minimize to tray** to keep streaming. Use **Open addiDisplay** in the tray to return.
- Select **Disconnect** on Windows to stop streaming and pause automatic reconnection. Select **Connect** to resume. If you paused on Android, tap **Resume connection** there.
- To close the Windows app completely, choose **Quit** from the tray.

## Other connections

Disconnect the current stream before changing connection methods.

### Wi-Fi

Wi-Fi is experimental. Start at **60 FPS** or lower.

1. Join the same trusted local network on both devices. Select **Wi-Fi** on the Windows Dashboard and choose **Connect** if paused.
2. When Windows shows **Listening**, click **Pair an Android device**. On Android, select **Wi-Fi → Scan pairing QR** and scan the private code.
3. Android tries the address in the QR code. If that fails, it looks for the paired PC on the local network on the first retry. You can also select **Find nearby PCs** and choose your PC. If the camera is unavailable, use **Copy pairing code** on Windows and **Wi-Fi options → Paste pairing code** on Android.

If the laptop is also a mobile hotspot, the PC can have two addresses. In **Network and firewall → PC network address**, choose the hotspot adapter's address for a tablet on the hotspot, or the Wi-Fi adapter's address for a tablet on the same router. Reopen **Pair an Android device** to generate a new QR code after changing the address.

Keep the QR and pairing code private. **Settings → Reset pairing** on Windows revokes access for all paired devices.

<details>
<summary>Show pairing and network controls before displaying a private QR code</summary>

![Wi-Fi Dashboard listening for Android with Pair an Android device and Network and firewall](image/windows-wifi.png)

</details>

### ADB for developers

Install [Android Platform Tools](https://developer.android.com/tools/releases/platform-tools), enable **USB debugging** and authorize the PC on Android. Choose **ADB** on the Windows Dashboard and select **Connect**. For an authorized device, **Settings → Install on Android → Developer options → Install via ADB** is an alternative to copying the APK manually.

## Troubleshooting

On Windows, open **Diagnostics**, choose the connection method and select **Run checks**. Expand the first failed or waiting result. **Settings → Recheck compatibility** also runs these checks. On Android, open **Connection guide** for instructions specific to the selected method.

![USB diagnostics with the driver, encoder and accessory service passing and Android device waiting for a cable](image/windows-diagnostics.png)

| Symptom | Try this |
| --- | --- |
| **Waiting for device** | Unlock Android, check the data cable and accept the accessory prompt. If needed, choose **Settings → USB connection → Repair USB accessory service → Repair**, then reconnect. |
| **Hardware HEVC** fails | Check the GPU driver and set **Advanced display settings → HEVC encoder** to **Auto**. Verify that Android supports hardware HEVC decoding. |
| Wi-Fi cannot find the PC | Check the selected address under **Network and firewall**. Guest networks and VPNs can isolate devices. On a trusted network, review **Allow Wi-Fi through Firewall**. |
| The picture goes blank after switching apps or changing modes | Leave fullscreen, wait for recovery, then disconnect and reconnect if needed. Retry at **Half** and **60 FPS**. |
| Touch stops responding | Return to the Windows desktop, check touch forwarding and try **Pointer**. Reconnect if the problem persists. |
| An extra monitor remains after a crash | Reconnect and choose **Disconnect**. If necessary, disconnect the addiDisplay monitor in Windows Display Settings. |
| Linux shows only the built-in screen | Follow [Extend on GNOME Wayland](linux/README.md#extend-on-gnome-wayland). |

Check [existing issues](https://github.com/AndiArvy/addiDisplay/issues) before [reporting a new issue](https://github.com/AndiArvy/addiDisplay/issues/new). Include the app versions, Android model, connection method and steps to reproduce. In **Diagnostics → Troubleshooting data**, choose **Copy diagnostic summary** or **Export diagnostic report**. Review the report before sharing and keep private codes and raw logs out of public issues.

## Uninstall on Windows

Restore USB file transfer first if needed. Disable **Start addiDisplay when I sign in** and quit from the tray. Remove Setup installations through **Windows Settings → Apps → Installed apps**. For Portable, delete the extracted folder. Settings, drivers, trusted certificates, firewall rules and the Android app can remain after removal.

## Support addiDisplay

<p align="center">
  If addiDisplay helps you work, you can support <a href="https://github.com/AndiArvy">AndiArvy</a> on either platform.
</p>

<p align="center">
  <a href="https://github.com/sponsors/AndiArvy"><img src="image/badges/github-sponsors.svg" alt="Sponsor AndiArvy on GitHub"></a>
  <a href="https://ko-fi.com/andiarvy"><img src="image/badges/ko-fi.svg" alt="Support AndiArvy on Ko-fi"></a>
</p>

## License

Copyright © 2026 AndiArvy. This revision of addiDisplay is licensed under the [GNU General Public License, version 3 only](LICENSE). Official downloads are free. Forks may accept donations or charge for copies. Anyone distributing binaries must provide corresponding source as described in section 6.

Preserve copyright and license notices, credit **addiDisplay by AndiArvy** and mark modified versions clearly. See [NOTICE](NOTICE) for attribution, branding and operating risks. [Third-party components](LICENSES/third-party/README.md) and earlier releases retain their respective terms.

By submitting an original contribution for inclusion, you agree to license it under GPL-3.0-only. You keep your copyright. Submit only material you have permission to contribute and identify third-party sources and their terms.

[setup]: https://github.com/AndiArvy/addiDisplay/releases/download/v0.8.1/addiDisplay-v0.8.1-win-x64-Setup.exe
[portable]: https://github.com/AndiArvy/addiDisplay/releases/download/v0.8.1/addiDisplay-v0.8.1-win-x64-Portable.zip
[apk]: https://github.com/AndiArvy/addiDisplay/releases/download/v0.8.1/addiDisplay-v0.8.1-android.apk
