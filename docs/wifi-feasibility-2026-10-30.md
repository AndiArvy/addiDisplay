# Wi-Fi connection feasibility

Implemented in [version 0.7.0](wifi-0.7.0.md). The remainder of this page records the earlier feasibility review; current code, setup instructions, automated results, and pending hardware tests are in the new document.

Wi-Fi is feasible without replacing the capture, HEVC encoder, Android hardware decoder, or presentation scheduler. This is a feasibility review, not an implemented or measured Wi-Fi feature.

## Existing path

The native host's non-accessory transport uses TCP bound to Windows loopback at port 27183. Android also connects to loopback; the Windows controller establishes `adb reverse` before launching Android with a session token. Device discovery accepts non-whitespace serial strings, and ADB commands target the selected serial, so a paired network ADB device is a plausible first test path through the existing ADB connection mode.

Android 11 and newer support wireless ADB pairing and connection. A network-paired ADB device could therefore carry the existing reversed stream over Wi-Fi, subject to a real pairing/reverse/stream test. This was not attempted here, and no wireless debugging settings or ADB server configuration were changed. [Official ADB wireless connection documentation](https://developer.android.com/tools/adb#connect-to-a-device-over-wi-fi)

## Native Wi-Fi option

A normal user-facing Wi-Fi mode should connect Android directly to the PC's local-network address and provide device discovery or manual address entry, explicit pairing, authenticated encryption, reconnect behavior, and a bounded buffering/quality policy. The existing loopback-only token handshake should not simply be exposed on all LAN interfaces as a finished product. [Android's TLS guidance](https://developer.android.com/privacy-and-security/security-ssl) describes encrypted client/server communication.

The PC and tablet would need a reachable local-network path; internet access is not intrinsically needed for a local stream. Initial performance checks should use a conservative bitrate/FPS setting and then compare 90/120 FPS with host capture/send intervals, network delays, decoder callbacks, and compositor presentation cadence. Native resolution and Maximum quality can demand substantial sustained bandwidth; negotiated Wi-Fi speed alone cannot establish that the application will maintain its target.

Implementation direction: retain USB accessory and ADB, add Wi-Fi as a separate connection choice, reuse the encoder quality presets and Android pacing, and measure actual wireless behavior before claiming parity with the verified USB 3 path. No wireless throughput, optical smoothness, latency, firewall behavior, or pairing test is claimed by this review.
