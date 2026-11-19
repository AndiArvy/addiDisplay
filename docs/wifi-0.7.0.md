# Wi-Fi streaming 0.7.0

The [November 19 reachability and connection-loop repair](wifi-repair-2026-11-19.md) corrects Public-network firewall setup, VPN-first address selection, and the native control channel's five-second idle timeout. It records the subsequent real-device Wi-Fi test. The earlier build-only verification below is retained as the initial release record.

Both apps now support native local-network streaming alongside USB accessory and ADB. The Windows app terminates TLS and forwards authenticated sessions to a private loopback encoder socket. Android connects directly with a pinned PC certificate and saved pairing credential. Wi-Fi streaming does not invoke ADB and does not need USB debugging.

This is a built and automatically tested preview. A real Vivo Wi-Fi stream and Public-network firewall reachability are verified in the [repair report](wifi-repair-2026-11-19.md), including pairing reuse after an in-place APK update. Camera scanning, other network setups, full performance/thermal testing and optical measurements remain separate checks. The automated native encoder check uses a generated pattern and does not capture a screen.

## First test

1. Use the 0.7.0 Windows package and install its `addiDisplay.apk` on Android. Both apps must be updated. The newly assembled test bundle is `out/app/addiDisplay-0.7.0`; its archive is `out/app/addiDisplay-0.7.0-win-x64.zip`.
2. Put both devices on the same local network. The PC may use Ethernet while Android uses Wi-Fi. Guest-network isolation or VPN routing can prevent access. Use the PC's Wi-Fi, Ethernet, or hotspot address; VPN addresses are listed last.
3. Close any older Windows controller, open the 0.7.0 Windows app, choose **Settings > Connection method > Wi-Fi · local network**, then return to **Dashboard**. Choose the PC's reachable network address. If Windows labels the Wi-Fi or hotspot network **Public**, explicitly select **Allow this app on Public networks (local subnet only)**. Use **Allow Wi-Fi through Firewall** and approve Windows elevation to apply the selected policy. The network's Windows security category is not changed.
4. Click **Start Wi-Fi server**, then **Show pairing QR**. On Android select **Wi-Fi · local network** and **Scan pairing QR**. Allow the camera when requested. Alternatively, use **Copy pairing code** in Windows and **Paste pairing code** on Android. The camera is optional.
5. Start with **60 FPS** and the **Wi-Fi** quality option. It targets 12 Mbps above 2000 encoded pixels wide, or 8 Mbps at smaller widths. Resolution is still native/half/quarter, derived from Android. Higher FPS and the existing Balanced/High/Maximum quality options remain available; their bandwidth demands can exceed the network.
6. Check that the tablet shows the extended desktop and the Windows badge becomes Streaming. Try Stop/Start and one resolution/FPS change. If it fails, the connection status and session logs should identify the stage. No optical smoothness or sustained FPS result is claimed before this test.

## Pairing and recovery

The QR contains the PC address, port, public identity, SHA-256 certificate pin, and a random 256-bit credential. It grants access to the app's display stream, so keep it private. It is shown only on request, hidden after a connection, and excluded from app logs. Windows stores its private identity with CurrentUser DPAPI; Android encrypts the pairing record using a key in Android Keystore. Resetting Windows pairing changes the certificate/credential and revokes all saved devices. Forget on Android removes that PC's local pairing record.

Only one authenticated tablet can stream at a time. Other authenticated clients receive a busy response. A client with the wrong credential is rejected before the native encoder socket is opened. Android pins the exact paired certificate, including for future reconnects; discovered metadata never replaces the saved pin or credential.

Android retries while Wi-Fi mode is selected, the activity is visible, and its display surface is available, with 1/2/4/8 second backoff. Every third failed attempt tries discovery to update a changed PC endpoint for the same saved PC identity. In **Find nearby PCs**, tap **Connect to [PC name]** to fill its IP/port and connect immediately using saved pairing. Selecting **Pair and connect to [PC name]** fills its address and opens Scan QR/Paste code; completing this one-time pairing connects to the selected endpoint automatically. An older connection attempt is canceled before switching, and discovered IP/port changes retain the paired certificate pin and key. The saved address can still be edited manually. Discovery failure does not prevent a direct connection to a known address. Changing transports or quitting/backgrounding the Android activity cancels the current stream; returning to the activity can reconnect. **Disconnect** disables automatic retries until Start is tapped again. PC Stop closes the listener and active session. Restarting the PC server preserves pairing while generating a new native session token, allowing PC-side profile changes to take precedence.

## Network and limits

- TCP **27184**: TLS 1.2/1.3 video/control relay.
- UDP **27185**: opt-in request/reply discovery with public PC identity/name and TLS port; no pairing credential or certificate pin is advertised.
- Native encoder: a dynamically assigned **IPv4 loopback-only** port for Wi-Fi sessions. ADB keeps its existing loopback port 27183. Native USB opens no TCP listener.
- Firewall setup adds two app-specific inbound rules limited to **LocalSubnet**, the exact program path, and its two ports. **Private** is the default profile. The explicit Public-network option additionally enables those same scoped rules on **Public** networks. Setup does not change the network profile or router, and it is not run during automated tests. Pairing reset does not alter firewall rules.
- Up to four pending TLS workers, an eight-second authentication deadline, one active stream, one 32 KiB copy buffer per direction, bounded socket/encoder buffers, and a five-second relay write deadline. The native encoder also retains its existing bounded asynchronous pipeline and send timeout. Slow networks may trigger reconnects rather than accumulate an unlimited video queue.

This first version uses TCP and a fixed selected bitrate, with no automatic bandwidth adaptation. It supports one remembered PC on Android and a shared PC pairing credential, not individually revocable device accounts. IPv6, internet traversal, background streaming, audio, and native touch are outside this change. Physical Wi-Fi loss/resume, DHCP changes on hardware, long-duration thermal behavior, latency, optical presentation, and the complete live mode matrix remain unmeasured.

## Automated verification

Run native builds first, then `powershell -ExecutionPolicy Bypass -File tools/test-wireless.ps1`. The TLS tests bind only loopback; the optional native test runs synthetic HEVC without attaching/capturing a monitor. `-SkipNativeEncoder` omits the NVIDIA-dependent portion.

The recorded run passed TLS 1.2 and 1.3 negotiation, wrong-key and wrong-pin rejection, oversized auth metadata rejection, protected identity reload, discovery metadata, a fragmented 1,000,003-byte video payload, reverse control traffic, second-tablet exclusion, reconnect, stalled-handshake shutdown, and synthetic native NVENC configuration/video/stop through TLS. A Windows-generated pairing QR was decoded by the exact ZXing core used on Android and accepted by the Android pairing parser. Parser checks also cover malformed/duplicate fields, invalid addresses/ports, key/pin bounds, and identity-preserving address changes. USB reader/profile and presentation-clock regressions pass. Android production and instrumentation APKs build; instrumentation was not run on a device.

An initial fragmented rejection test exposed a TCP reset when the server closed with the bounded model name unread. The server now drains that bounded field before sending the rejection; the final suite passes. Lint found the older USB receiver registration lacked a compatible export policy; AndroidX Core registration fixes it. Remaining lint warnings include intentional certificate pinning through a custom trust manager, library/version and scanner/platform API deprecations, existing branding/resource issues, and untranslated UI strings. The paired certificate is checked for validity and exact SHA-256 equality; the trust manager does not accept arbitrary certificates.

See [the selected verification report](reports/wifi-0.7.0.json). Raw diagnostics and private test identities stay in ignored `out/`. New dependencies and their license notices are in [third-party notices](third-party/README.md).

## References

- [Microsoft SslStream](https://learn.microsoft.com/en-us/dotnet/api/system.net.security.sslstream?view=net-8.0) and [ProtectedData](https://learn.microsoft.com/en-us/dotnet/api/system.security.cryptography.protecteddata?view=windowsdesktop-8.0).
- [Android TLS guidance](https://developer.android.com/privacy-and-security/security-ssl) and [Android Keystore](https://developer.android.com/privacy-and-security/keystore).
- [QRCoder](https://github.com/Shane32/QRCoder) and [ZXing Android Embedded](https://github.com/journeyapps/zxing-android-embedded).
