# Linux USB Accessory preview

The Linux host uses the existing addiDisplay Android app and sends HEVC over Android Open Accessory. The desktop app includes the Dashboard, Settings, Diagnostics, About, and Light, Dark, and System themes from the Windows design.

## Build on Ubuntu 22.04

```sh
sudo apt install build-essential cmake pkg-config qtbase5-dev qtwayland5 \
  libx11-xcb-dev libxrandr-dev libxcb1-dev libswscale-dev libavutil-dev libx265-dev \
  libglib2.0-dev libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev gstreamer1.0-pipewire
cmake -S . -B build/linux -DCMAKE_BUILD_TYPE=Release
cmake --build build/linux --parallel
ctest --test-dir build/linux --output-on-failure
```

If Linux denies USB access, install the udev rule for the active desktop user. Replug the data cable after reloading the rules.

```sh
sudo install -m 0644 linux/70-addidisplay.rules /etc/udev/rules.d/70-addidisplay.rules
sudo udevadm control --reload-rules
```

The startup USB IDs cover the POCO/Xiaomi and Vivo models already recognized by the Windows package. Use **File transfer** on Android if the device does not appear. The direct USB connection itself uses the accessory bulk interface and works independently of USB debugging. To return to File transfer, pause auto-connect and reconnect the cable.

## Extend on GNOME Wayland

1. Sign in to a GNOME Wayland session. At the Ubuntu login screen, select your user and use the gear menu to choose **Ubuntu on Wayland** if the option is offered. Verify the desktop session with `echo "$XDG_SESSION_TYPE"`.
2. Run `./build/linux/linux/addiDisplay-linux` as your desktop user. In **Settings → Linux display**, select **Extend desktop (virtual display)**.
3. Open addiDisplay on Android, select **USB Accessory**, connect the data cable, and allow accessory access when prompted. Wait for the Linux Dashboard to show **Streaming**.
4. Select **Arrange displays** on the Linux Dashboard to open the system display settings. Look for **Virtual remote monitor**, choose **Join Displays** if needed, then arrange the extra monitor and move a window onto it. Disconnecting or closing addiDisplay removes the virtual monitor.

GNOME 42 exposes the display with a generic name such as **Virtual remote monitor**. The Android resolution profile controls the encoded dimensions. The FPS selector sets a transport target. The compositor refresh rate and the throughput of the software encoder can be lower.

If the Dashboard still shows **Connecting** after the device enters accessory mode, keep the Android app open and check its USB permission prompt. The virtual monitor is created after the Android app replies with its display profile. Launching the host again after reboot starts a new connection.

On Xorg, select an active output under **Settings → Linux display**. With one output the app mirrors that screen. For an extended desktop on Xorg, enable a second physical or dummy HDMI output in the system display settings, select **Join Displays**, then choose that output in addiDisplay. GNOME 42's Xorg backend cannot create the software virtual monitor.

If the encoder cannot keep up, select **Half** or **Quarter** resolution and **60 FPS**, then select **Apply changes**. The **Sent FPS** chart measures frames sent by the host. Android's FPS overlay measures receiver render callbacks.

This preview covers USB Accessory and HEVC software encoding. Wi-Fi, ADB transport, touch input, hardware encoding, and virtual display backends for other compositors are outside the current Linux preview.
