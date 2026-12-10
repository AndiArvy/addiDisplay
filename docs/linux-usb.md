# addiDisplay on Linux

The Linux host sends HEVC to the existing addiDisplay Android app. The host supports USB Accessory, ADB and encrypted Wi-Fi. USB multitouch was tested on a POCO Pad X1. The Linux Wi-Fi and ADB integration tests used loopback and a simulated ADB device. Physical-device coverage on these two transports is still limited.

## Install the Linux preview

Download the [Ubuntu 22.04 x86-64 archive](https://github.com/AndiArvy/addiDisplay/releases/download/v0.7.6-preview.3/addiDisplay-v0.7.6-preview.3-linux-x64.tar.gz). In the directory containing the download, run the following commands.

```sh
sudo apt install libqt5network5 libssl3 libqrencode4 glib-networking libqt5widgets5 qtwayland5 libx11-xcb1 libxrandr2 libxcb1 \
  libswscale5 libavutil56 libavcodec58 libx265-199 libglib2.0-0 libudev1 \
  libgstreamer1.0-0 libgstreamer-plugins-base1.0-0 gstreamer1.0-pipewire
tar -xzf addiDisplay-v0.7.6-preview.3-linux-x64.tar.gz
cd addiDisplay-v0.7.6-preview.3-linux-x64
./addiDisplay-linux
```

To compile locally, follow [Build on Ubuntu 22.04](#build-on-ubuntu-2204).

If USB access is denied, install the [udev rule](#usb-access) from the extracted folder.

## Theme and system tray

Choose **System** in the theme menu at the bottom of the sidebar to follow the desktop's light or dark preference. **Light** and **Dark** set the app's theme independently.

When a stream is active, closing the window offers **Close and stop streaming**, **Minimize to tray**, and **Cancel**. The title bar's minimize button also sends addiDisplay to the tray. Use **Open addiDisplay** in the tray menu to restore the window. If the desktop has no tray, the dialog offers **Minimize** and the app stays in the usual window list.

On GNOME, AppIndicator support supplies the system tray icon. [Ubuntu AppIndicator extension](https://github.com/ubuntu/gnome-shell-extension-appindicator)

## Build on Ubuntu 22.04

```sh
sudo apt install build-essential cmake pkg-config qtbase5-dev qtwayland5 \
  libx11-xcb-dev libxrandr-dev libxcb1-dev libswscale-dev libavutil-dev libavcodec-dev libx265-dev \
  libglib2.0-dev libudev-dev libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev gstreamer1.0-pipewire \
  libssl-dev libqrencode-dev glib-networking
cmake -S . -B build/linux -DCMAKE_BUILD_TYPE=Release
cmake --build build/linux --parallel
ctest --test-dir build/linux --output-on-failure
```

Run the Linux loopback integration test with `xvfb-run -a python3 tests/linux_connections.py build/linux/linux/addiDisplay-linux`. It requires `python3`, `xvfb`, and `xauth`, plus free ports 27183–27185.

## USB access

Install the udev rule for the active local desktop user if addiDisplay reports a permission error. Run this from the extracted release folder. From a source checkout, use `linux/70-addidisplay.rules` as the rule's source path. Replug the data cable after reloading the rules.

```sh
sudo install -m 0644 70-addidisplay.rules /etc/udev/rules.d/70-addidisplay.rules
sudo udevadm control --reload-rules
```

The startup USB IDs cover the POCO/Xiaomi and Vivo models already recognized by the Windows package. Use **File transfer** on Android if the device does not appear. The direct USB connection itself uses the accessory bulk interface and works independently of USB debugging. To return to File transfer, pause auto-connect and reconnect the cable.

## Connect over Wi-Fi

1. Join the same local network on Linux and Android. In the Linux Dashboard, select **Wi-Fi** and resume the host with **Connect** if needed.
2. Select **Pair Android** and choose the PC's IPv4 address on that network.
3. Open addiDisplay on Android, select **Wi-Fi**, then scan the QR code. You can also copy the private pairing code from Linux and paste it in the Android pairing screen.

Paired devices can reconnect to the saved PC or use **Find PCs** on Android to discover its new address. If the host has a firewall, allow inbound TCP 27184 and UDP 27185 on the local subnet. When discovery is unavailable, use the QR or enter the PC's address for the saved pairing. **Settings → Wi-Fi pairing → Reset pairing** revokes the saved credential and ends the Wi-Fi session. Pair Android again afterward.

Wi-Fi defaults to a fixed target of 8 or 12 Mbps according to the negotiated width. Use **Image quality** and **Max bandwidth** to change it. When the Android app sends render feedback, the Linux Dashboard shows Android rendered FPS in **Advanced statistics**. Linux uses a fixed target during each connection.

## Connect over ADB

1. Install Android Platform Tools so `adb` is on `PATH`. On Ubuntu, `sudo apt install adb android-sdk-platform-tools-common` installs ADB and the Android USB rules.
2. Install the addiDisplay APK on Android. Enable **USB debugging** in Developer options, connect a USB data cable, unlock Android and approve the debugging prompt.
3. Select **ADB** in the Linux Dashboard. If more than one authorized device appears, choose one under **Device details**. Select **Connect** if paused. The host forwards Android's loopback port 27183 and opens the installed app using the current ADB profile.

If switching from USB accessory mode, pause the USB connection and reconnect the cable before selecting ADB. If ADB reports the device as offline, reconnect it and check the authorization prompt. If port 27183 is already forwarded on the Android device, stop the host using that mapping before retrying.

## Check a connection

Open **Diagnostics → Connection checks** and select **Run checks**. Each result expands to show the detected state or a setup step. The HEVC encoder and video checks show the active stream details once the Dashboard shows **Streaming**. Use **Copy diagnostic summary** or **Export diagnostic report** to save the last check results.

## Extend on GNOME Wayland

1. Sign in to a GNOME Wayland session. At the Ubuntu login screen, select your user and use the gear menu to choose the explicit **Ubuntu on Wayland** entry if it is offered. On systems that prefer Xorg, the plain **Ubuntu** entry can start Xorg. Verify that `echo "$XDG_SESSION_TYPE"` reports `wayland`.
2. Run `./addiDisplay-linux` from the extracted release or `./build/linux/linux/addiDisplay-linux` from the checkout as your desktop user. In **Settings → Linux display**, select **Extend desktop (virtual display)**.
3. Connect using **USB accessory**, **ADB**, or **Wi-Fi** and wait for the Linux Dashboard to show **Streaming**.
4. Select **Arrange displays** on the Linux Dashboard to open the system display settings. Look for **Virtual remote monitor**, choose **Join Displays** if needed, then arrange the extra monitor and move a window onto it. Disconnecting or closing addiDisplay removes the virtual monitor.

The Android resolution and FPS profile sets the virtual monitor size and requests its refresh rate from GNOME. The compositor and encoder determine how many frames reach the tablet.

If the Dashboard still shows **Connecting** after the device enters accessory mode, keep the Android app open and check its USB permission prompt. The virtual monitor is created after the Android app replies with its display profile. Launching the host again after reboot starts a new connection.

On Xorg, select an active output under **Settings → Linux display**. With one output the app mirrors that screen. For an extended desktop on Xorg, enable a second physical or dummy HDMI output in the system display settings, select **Join Displays**, then choose that output in addiDisplay. GNOME 42's Xorg backend cannot create the software virtual monitor.

## Choose an encoder

On the Dashboard, expand **Display settings → Advanced display settings** and choose a **HEVC encoder**. Select **Apply changes** to restart the stream with the new encoder.

| Encoder | Use |
| --- | --- |
| **Auto** | Tries NVIDIA NVENC P1 at 90/120 FPS or P3 at 60 FPS. Falls back to VA-API and then x265 if initialization fails. |
| **NVIDIA NVENC (P1)** | Fast hardware preset for higher frame rates on NVIDIA GPUs with HEVC encode support. |
| **NVIDIA NVENC (P3)** | Higher quality NVIDIA preset, with more encode time per frame. |
| **VA-API** | Hardware encoding through a compatible Linux driver, such as AMD or Intel. |
| **Software (x265)** | CPU encoding. Use a smaller resolution when CPU throughput limits the stream. |

The active encoder appears below the selector. NVENC requires FFmpeg with HEVC NVENC support and a working NVIDIA driver. VA-API requires FFmpeg with HEVC VA-API support and access to a compatible DRM render node.

**Sent FPS** includes frames encoded from the last captured image when the desktop supplies no new image in time. **Captured FPS** in **Advanced statistics** measures new capture samples used by the host. Android's FPS overlay measures decoder render callbacks.

## Enable touch input

With the GNOME Wayland virtual display selected, turn on **Settings → Touch input → Enable touch input**. The same control is available under **Dashboard → Display settings → Advanced display settings**. Changing the setting restarts the stream.

Choose **Pointer (tap and drag)** for mouse-like control with one finger or **Native touchscreen (multitouch)** for up to ten contacts. Both methods target the addiDisplay virtual monitor. Touch is off by default and requires an Android app that advertises native touch support. Xorg capture provides video.

Native touch uses Linux's `uinput` device. If addiDisplay reports that it needs write access to `/dev/uinput`, install the optional rule. The commands below assume a source checkout. When installing from the extracted archive, use `70-addidisplay-touch.rules` in place of `linux/70-addidisplay-touch.rules`.

```sh
sudo groupadd -f addidisplay-touch
sudo usermod -aG addidisplay-touch "$USER"
sudo install -m 0644 linux/70-addidisplay-touch.rules /etc/udev/rules.d/70-addidisplay-touch.rules
echo uinput | sudo tee /etc/modules-load.d/addidisplay-touch.conf
sudo modprobe uinput
sudo udevadm control --reload-rules
sudo udevadm trigger --action=change --subsystem-match=misc --sysname-match=uinput
```

Sign out and back in so the group applies, then start addiDisplay as your desktop user. Membership in `addidisplay-touch` allows programs run by that user to create virtual input devices. Select **Native touchscreen (multitouch)** and check for **Native touchscreen active on the addiDisplay monitor**. A setup failure leaves video streaming and reports the cause under **Touch input**. For an application that handles multitouch, open its window on the virtual monitor and try tapping, dragging and pinching with two fingers.

Virtual display creation and touch input use GNOME Wayland. Xorg streams an existing display output.
