# addiDisplay Blue UI Preview

Use an Android device as a second Windows display over USB accessory, ADB, or encrypted local Wi-Fi. This preview adds the appearance and settings updates after the `v0.7.3` snapshot.

- **Windows and Android** use a blue palette and save your choice of Light or Dark in **Settings > Appearance**.
- **Windows Dashboard** uses tighter spacing and keeps the full connection status visible.
- **Android** uses a gear for both shortcut sizes. **Minimize Settings button** enables the smaller gear and a 25–100% opacity slider with a preview.
- **Android Back** opens or closes settings during a stream and asks for confirmation before exiting when disconnected.

## Downloads

- **Windows x64 bundle** contains `addiDisplay.exe`, its native host, the development drivers, and `addiDisplay.apk`. Extract the full ZIP before running the app.
- **Android APK** installs the same Android app on the phone or tablet.
- **SHA256SUMS.txt** lists the SHA-256 hashes for both downloads.

The Windows controller keeps version 0.7.3 and the Android app keeps version 0.7.2. This development prerelease uses development-signed Windows drivers and a debug-signed Android APK. See [Download and install](https://github.com/AndiArvy/addiDisplay#download-and-install) for requirements and the illustrated setup.

The Windows UI fixtures passed in both themes, Android debug and instrumentation builds passed, and Android lint reported zero errors. The Android shortcut, Back flow, and streaming with this build still need direct device verification.
