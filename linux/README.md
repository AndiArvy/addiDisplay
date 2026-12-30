<!--
SPDX-FileCopyrightText: 2026 AndiArvy
SPDX-License-Identifier: GPL-3.0-only
See LICENSE and NOTICE for the license and attribution terms.
-->

# addiDisplay on Linux

Use the Linux preview with the [Android 0.8.1 receiver](https://github.com/AndiArvy/addiDisplay/releases/tag/v0.8.1). For an extended desktop, sign in to [GNOME Wayland](#extend-on-gnome-wayland). On Xorg, you can stream an existing display.

## Choose a package

Use the x86-64 folder matching your Ubuntu release. Run `lsb_release -rs` to check the release and `uname -m` to check the architecture. These are test builds. The installer and portable app share your desktop user's preferences and pairing information. Run only one copy at a time.

| Ubuntu | Folder | GitHub Actions artifact |
| --- | --- | --- |
| 22.04 | `ubuntu-22.04` | `addiDisplay-ubuntu-22.04-x64` |
| 24.04 | `ubuntu-24.04` | `addiDisplay-ubuntu-24.04-x64` |

If you are using a [Linux preview workflow](https://github.com/AndiArvy/addiDisplay/actions/workflows/linux-preview-release.yml) artifact, extract the outer ZIP first. In the folder containing the two packages and their checksum file, run `sha256sum -c SHA256SUMS.txt`. Both files should report `OK`. Choose one of the following ways to run the app.

**Installer** · Install the local Debian package with APT so it can resolve dependencies. Open **addiDisplay** from the application menu, or run `addidisplay` as your desktop user. Reconnect the USB cable after installation.

```sh
sudo apt install ./addiDisplay-*-setup.deb
```

The installer provides the USB rule. It leaves native touchscreen access disabled. The guide is in `/usr/share/doc/addidisplay/` and the optional rule is in `/usr/share/addidisplay/`. To uninstall, run `sudo apt remove addidisplay`. This keeps user settings.

**Portable** · Extract the archive on a Linux filesystem and keep its contents together. You can move the folder or remove it after closing the app. The launcher uses bundled libraries. It does not install a menu entry or change device permissions.

```sh
tar -xzf addiDisplay-*-portable.tar.gz
cd addiDisplay-*-portable
./addiDisplay-linux
```

[Install the Android app](#install-on-android) on the receiver. Select **USB accessory** on Linux and **USB** on Android, then select **Connect** on Linux, connect a data cable and approve the Android prompt. You can also [pair over Wi-Fi](#connect-over-wi-fi) or [use ADB](#connect-over-adb). The app remembers whether auto-connect was enabled. Use **Disconnect** or **Pause auto-connect** to stop automatic connections.

If USB access is denied with the portable app, install the [udev rule](#usb-access) from the extracted folder. The running desktop session, PipeWire service, GPU drivers and optional ADB tool come from the operating system. Never run the host with sudo.

## Install on Android

Both packages include the signed Android 0.8.1 APK (build 24). Use an Android 12 or later device with a hardware HEVC decoder. Skip installation if this version is already installed.

1. Before switching to accessory mode, open **Settings → Install on Android → Show Android APK**. Copy `addiDisplay.apk` to the Android Downloads folder and open it there. The portable copy is next to the launcher. The installed copy is in `/usr/share/addidisplay/`.
2. If you already use [ADB](#connect-over-adb), you can install from Linux instead. Disconnect or pause auto-connect, then choose **Settings → Install on Android → Install via ADB**. Select the authorized device, check its serial number, confirm the installation and approve any prompt on Android.
3. Check **Settings → About** on Android. If an older preview uses a different signing key, back up settings first. Removing the old app erases local preferences and Wi-Fi pairings.

## Theme and system tray

Choose **System** in the theme menu at the bottom of the sidebar to follow the desktop's light or dark preference. **Light** and **Dark** set the app's theme independently.

When a stream is active, closing the window offers **Close and stop streaming**, **Minimize to tray**, and **Cancel**. The title bar's minimize button also sends addiDisplay to the tray. Use **Open addiDisplay** in the tray menu to restore the window. If the desktop has no tray, the dialog offers **Minimize** and the app stays in the usual window list.

On GNOME, AppIndicator support supplies the system tray icon. [Ubuntu AppIndicator extension](https://github.com/ubuntu/gnome-shell-extension-appindicator)

## USB access

Install the udev rule for the active local desktop user if addiDisplay reports a permission error. Run this from the extracted package folder. Replug the data cable after reloading the rules.

```sh
sudo install -m 0644 70-addidisplay.rules /etc/udev/rules.d/70-addidisplay.rules
sudo udevadm control --reload-rules
```

Choose **File transfer** on Android if the device does not appear. Leave USB debugging off for USB accessory mode. To return to file transfer, pause auto-connect and reconnect the cable.

## Connect over Wi-Fi

1. Join the same local network on Linux and Android. In the Linux Dashboard, select **Wi-Fi** and resume the host with **Connect** if needed.
2. Select **Pair Android** and choose the PC's IPv4 address on that network.
3. Open addiDisplay on Android, select **Wi-Fi**, then scan the QR code. You can also copy the private pairing code from Linux and paste it in the Android pairing screen.

Paired devices can reconnect to the saved PC or use **Find PCs** on Android to discover its new address. If the host has a firewall, allow inbound TCP 27184 and UDP 27185 on the local subnet. When discovery is unavailable, use the QR or enter the PC's address for the saved pairing. **Settings → Wi-Fi pairing → Reset pairing** revokes the saved credential and ends the Wi-Fi session. Pair Android again afterward.

Wi-Fi is experimental. Start at 60 FPS with **Streaming Quality → Auto**. Try **Low Bandwidth** if motion stutters.

## Connect over ADB

1. Install Android Platform Tools so `adb` is on `PATH`. On Ubuntu, `sudo apt install adb android-sdk-platform-tools-common` installs ADB and the Android USB rules.
2. Install the addiDisplay APK on Android. Enable **USB debugging** in Developer options, connect a USB data cable, unlock Android and approve the debugging prompt.
3. Select **ADB** in the Linux Dashboard. If more than one authorized device appears, choose one under **Device details**. Select **Connect** if paused.

If switching from USB accessory mode, pause the USB connection and reconnect the cable before selecting ADB. If ADB reports the device as offline, reconnect it and check the authorization prompt. If port 27183 is already forwarded on the Android device, stop the host using that mapping before retrying.

## Check a connection

Open **Diagnostics → Connection checks** and select **Run checks**. Each result expands to show the detected state or a setup step. The HEVC encoder and video checks show the active stream details once the Dashboard shows **Streaming**. Use **Copy diagnostic summary** or **Export diagnostic report** to save the last check results.

## Extend on GNOME Wayland

1. Sign in to a GNOME Wayland session. At the Ubuntu login screen, select your user and use the gear menu to choose the explicit **Ubuntu on Wayland** entry if it is offered. On systems that prefer Xorg, the plain **Ubuntu** entry can start Xorg. Verify that `echo "$XDG_SESSION_TYPE"` reports `wayland`.
2. Open the installed app or run `./addiDisplay-linux` from the extracted folder. In **Settings → Linux display**, select **Extend desktop (virtual display)**.
3. Connect using **USB accessory**, **ADB**, or **Wi-Fi** and wait for the Linux Dashboard to show **Streaming**.
4. Under **Dashboard → Display management**, choose **Right**, **Left**, **Above** or **Below**. Select **Apply position** and **Keep changes** within 15 seconds. This applies to the current session. Use **Arrange displays** for finer control or if the quick position is unavailable. In GNOME Displays, look for **Virtual remote monitor** and choose **Join Displays** if needed.
5. Move a window onto Android. Disconnecting or quitting addiDisplay removes the virtual monitor.

Choose Native, a percentage of the panel, or a standard 16:9 desktop from 720p to 4K UHD. The receiver checks the selected mode against its display and decoder capabilities. Auto selects a target up to 120 FPS when connecting. A manual target may exceed the actual capture or encoding rate.

The Android resolution and FPS profile sets the virtual monitor size and requests its refresh rate from GNOME. The compositor and encoder determine how many frames reach the tablet.

If the Dashboard still shows **Connecting** after the device enters accessory mode, keep the Android app open and check its USB permission prompt. The virtual monitor is created after the Android app replies with its display profile. Launching the host again after reboot starts a new connection.

On Xorg, select an active output under **Settings → Linux display**. With one output the app mirrors that screen. For an extended desktop on Xorg, enable a second physical or dummy HDMI output in the system display settings, select **Join Displays**, then choose that output in addiDisplay. GNOME 42's Xorg backend cannot create the software virtual monitor.

## Choose a display profile

Start with **Native**, **60 FPS** and **Auto** quality. Change several settings together with **Quick Preset**. Select **Apply changes** to restart streaming or **Discard** to cancel your edits. When paused, edits are saved immediately. **Device profiles** lets you save, load and remove named configurations for each connection method.

| Quick Preset | Requested resolution and rate | Other changes |
| --- | --- | --- |
| Office | Native, 60 FPS | Eco mode |
| Balanced | 85%, Auto | Automatic bitrate |
| Gaming | 75%, up to 120 FPS | Ultra Low Latency |
| Creative | Native, 60 FPS | High quality |
| Max | Native, up to 120 FPS | Maximum quality |
| Power Saving | Half, 30 FPS | Eco mode |

**Streaming Quality** sets the bitrate according to the negotiated dimensions and rate. **Auto** can adjust it during USB or Wi-Fi streaming when receiver feedback and the encoder support the change. Enable **Advanced display settings → Limit bitrate** for a ceiling between 3 and 120 Mbps. **Custom** uses its own target instead. **Eco mode** reduces repeated frames on a still desktop.

Start with **Auto** under **Dashboard > Display settings > Advanced display settings > HEVC encoder**. If the picture stutters, try a lower resolution or frame rate and select **Apply changes**.

## Test a stream

1. Move a window or scroll on the Android display. Check **Fresh**, **Sent** and **Rendered** in **Performance**. A static virtual display can produce few fresh frames. **Latency** shows Android's render round trip. A dash means no current acknowledgement. **Advanced statistics** separates encoding time from capture and transmission.
2. On a compatible receiver, open **Performance → Benchmark** and select **Run benchmark**. Keep motion on the display. Allow up to one minute for temporary mode changes. The host restores the previous settings when finished or cancelled. **Use recommendation** loads a candidate for review before you select **Apply changes**.
3. Disconnect and reconnect. Check that the display disappears after disconnecting. If a problem occurs, run the [connection checks](#check-a-connection) before quitting. Review diagnostic reports before sharing them because device names, serial numbers or local addresses may be present.

## Enable touch input

With the GNOME Wayland virtual display selected, turn on **Settings → Touch input → Enable touch input** or **Dashboard → Display settings → Touch input**. Changing this permission restarts the stream. Android 0.8.1 can then pause and resume input or switch methods during streaming. To revoke permission, turn it off in Linux Settings.

Choose **Pointer (tap and drag)** for mouse-like control with one finger or **Native touchscreen (multitouch)** for up to ten contacts. Both methods target the addiDisplay virtual monitor. Touch is off by default and requires an Android app that advertises native touch support. Xorg capture provides video.

Native touch uses Linux's `uinput` device. If addiDisplay reports that it needs write access to `/dev/uinput`, install the optional rule. Run these commands from the extracted folder or `/usr/share/addidisplay/` for the installed app.

```sh
sudo groupadd -f addidisplay-touch
sudo usermod -aG addidisplay-touch "$USER"
sudo install -m 0644 70-addidisplay-touch.rules /etc/udev/rules.d/70-addidisplay-touch.rules
echo uinput | sudo tee /etc/modules-load.d/addidisplay-touch.conf
sudo modprobe uinput
sudo udevadm control --reload-rules
sudo udevadm trigger --action=change --subsystem-match=misc --sysname-match=uinput
```

Sign out and back in so the group applies, then start addiDisplay as your desktop user. Membership in `addidisplay-touch` allows programs run by that user to create virtual input devices. Select **Native touchscreen (multitouch)** and check for **Native touchscreen active on the addiDisplay monitor**. A setup failure leaves video streaming and reports the cause under **Touch input**. For an application that handles multitouch, open its window on the virtual monitor and try tapping, dragging and pinching with two fingers.

Virtual display creation and touch input use GNOME Wayland. Xorg streams an existing display output.

## Build from source

Check out the revision in `SOURCE.txt` on Ubuntu 22.04 or 24.04 x86-64. From the repository root run the following commands.

```sh
sudo apt install git curl ca-certificates build-essential cmake pkg-config qtbase5-dev qtwayland5 libx11-xcb-dev libxrandr-dev libxcb1-dev \
  libva-dev libdrm-dev nasm xz-utils libx265-dev libglib2.0-dev libudev-dev libgstreamer1.0-dev \
  libgstreamer-plugins-base1.0-dev libssl-dev libqrencode-dev glib-networking gstreamer1.0-pipewire \
  gstreamer1.0-plugins-base python3 xvfb xauth patchelf
bash tools/linux-ffmpeg.sh
cmake -S . -B build/linux-release -DCMAKE_BUILD_TYPE=Release -DADDI_FFMPEG_ROOT="$PWD/build/linux-ffmpeg"
cmake --build build/linux-release --parallel 4
ctest --test-dir build/linux-release --output-on-failure
python3 tests/linux_android.py build/linux-release/linux/linux-ui-tests "$(bash tools/linux-android.sh)"
xvfb-run -a python3 tests/linux_connections.py build/linux-release/linux/addiDisplay-linux --adaptive
xvfb-run -a python3 tests/linux_connections.py build/linux-release/linux/linux-usb-tests --usb
xvfb-run -a python3 tests/linux_connections.py build/linux-release/linux/linux-ui-tests --benchmark
bash tools/package-linux.sh
```

The FFmpeg script verifies the source tarballs against `linux/ffmpeg-release.txt` and builds the HEVC encoders, decoder and conversion libraries. For an offline build, put `ffmpeg-7.1.6.tar.xz` and `nv-codec-headers-11.1.5.4.tar.gz` in `build/` first. For development you can also install `libavcodec-dev libavutil-dev libswscale-dev` and omit the FFmpeg script and CMake prefix. The release packaging step requires the dedicated build.

The packaging script uses the release APK under `out/release/v0.8.1/` or downloads it from GitHub if missing. It checks the pinned SHA-256 in `linux/android-release.txt` in either case. Find both packages and their checksums in `out/release/v<VERSION>/ubuntu-<release>/`. The Linux host is licensed under GPLv3 only. See `NOTICE`, `COPYING` and `THIRD-PARTY.md` in the package.
