**Protocol v1 foundation**

All integers are little endian. Stream readers must accumulate the complete 40-byte header, validate it, enforce the payload bound before allocation, then read exactly the payload length. Version 0.3.0 supports WinUSB/Android Open Accessory bulk endpoints and retains an exclusive loopback TCP listener on port 27183 with ADB reverse forwarding as a separate mode. Native USB opens no TCP listener. Headers, payload bounds, session identity, and sequence/generation are checked before video input.

Video PTS are stream-relative presentation times in microseconds. The sender uses a fixed frame grid and skips missed slots after stalls; timestamp gaps are valid, while timestamps must advance. Reliable transports preserve every encoded reference frame. A new session starts with a random-access frame and parameter sets. NVENC disables periodic IDRs to avoid bitrate and quality pulses with a single-frame VBV budget. Android may discard obsolete decoded outputs, never arbitrary compressed reference packets. PC and Android monotonic clocks have unrelated epochs.

| Offset | Bytes | Field |
| --- | --- | --- |
| 0 | 4 | ASCII ADI1 |
| 4 | 2 | Version, 1 |
| 6 | 2 | Message type |
| 8 | 4 | Payload length, maximum 16 MiB |
| 12 | 4 | Reserved, must be zero |
| 16 | 8 | Session identity |
| 24 | 4 | Sequence number |
| 28 | 4 | Configuration generation |
| 32 | 8 | Monotonic timestamp in microseconds, or feature bits in the Android hello |

Types: 1 hello, 2 capabilities, 3 touch, 4 cancel, 5 heartbeat, 6 configuration, 7 video, 8 codec configuration, 9 statistics, 10 error, 11 stop.

The 0.2 hello payload is 48 bytes: a 32-character ASCII hex session token, then uint32 nativeWidth, nativeHeight, dimension divisor (1/2/4), and requested FPS (60/90/120). Native dimensions come from Android's physical display modes and must be even, 256..8192. Both endpoints derive output dimensions by division followed by rounding down to even pixels. The previous 33-byte prototype hello is not compatible; update both apps together.

Configuration: uint32 codec (1 = HEVC), width, height, FPS, codec-data length, followed by VPS/SPS/PPS bytes. Video: an Annex B HEVC access unit, with presentation timestamp in the header. Each connection creates a new session. Profile changes close the old stream and configure a new encoder/decoder. All requested combinations are allowed through capability negotiation; actual encoder/decoder initialization can still fail.

Error: up to 1024 UTF-8 bytes describing a host failure, emitted only after token authentication. Session/sequence 0 is allowed for this terminal message, including before video configuration. The device displays it and closes the connection.

The token is generated per Windows server start and passed to Android over the authorized ADB connection or the OS-permission-gated accessory descriptor; it is excluded from logs/session receipts. This is a local USB trust model, not a public network protocol.

Native USB starts with a host hello (type 1, session 0, 40-byte payload): ASCII token (32 bytes), uint32 divisor, uint32 FPS. Android replies with the usual 48-byte hello; configuration/video framing stays the same. Android's descriptor reader always reads into an owned 16 KiB buffer and preserves unused bytes for the next parser call. A generic buffered stream can bypass its buffer for large reads and is unsuitable here. WinUSB writes are limited to 16 KiB per transfer. At a new session boundary Android can discard stale framed data until the next host hello; ordinary video parsing remains strict. Android keeps one descriptor across profile reconnects. A zero-payload stop packet ends the old session; Windows drains its bounded encoder before sending stop back and announcing the next hello. Stop from the Windows controller ends the host process after cleanup. Cable detach closes the accessory descriptor.

In 0.3.1 the hello's host target is the default for that Windows host. An explicit Android selection overrides it for subsequent handshakes with the same token, including automatic retries and activity resume. A changed Windows token resets the override so a new PC-side Apply takes precedence. No token is written to connection-event logs. The selected mode is still sent through the standard Android hello; no new wire message or driver update is required.

**Native touch (0.7.2)**

Android sets bit 0 at header offset 32 in its hello to advertise support for touch input. The authenticated host appends a uint32 feature mask (bit 0 set) after the codec data in its configuration response when touch is enabled and input is available for the virtual monitor. The codec-data length excludes that mask. Legacy Android and video-only sessions receive the existing configuration layout. Android sends touch only after receiving the feature bit.

The Windows host maps contact coordinates to the virtual monitor on the interactive desktop. **Windows Touch** submits `PT_TOUCH` and refreshes stationary contacts locally. **Pointer** uses the first contact to move the mouse and press or release the left button. Both methods release input after about 500 ms without contact frames or heartbeats, on explicit cancel, and during normal session teardown.

The Linux host uses the same hello and configuration bits across USB accessory, ADB, and Wi-Fi when touch is enabled on a GNOME Wayland virtual display. Native touchscreen mode uses a `uinput` device mapped to the virtual monitor. Pointer mode maps one leading contact to the linked Mutter ScreenCast stream and injects it via Mutter RemoteDesktop. The Linux reader releases injected contacts or the pointer button after 500 ms without a contact frame or heartbeat, on explicit cancel, and during session teardown. Frames from the previous touch session can be drained during a USB profile change without exposing them to the new session.

The touch payload has uint16 count, uint16 zero, followed by count 8-byte records. Each record is uint8 slot (0-9), uint8 phase (1 down, 2 move, 3 up), uint16 normalized X, uint16 normalized Y, uint16 pressure reserved for future use. Every previously active contact appears, including stationary fingers and contacts going up. Duplicate slots, implicit disappearance, move-before-down, and repeated down are rejected. Input mutations are transactional.

Touch, cancel, and heartbeat travel on the transport's return direction on a dedicated Android writer and host reader. They use the video session ID and configuration generation and share a strictly increasing **client** sequence starting at 1. Cancel and heartbeat have empty payloads. Android keeps only the newest queued consecutive move and sends heartbeats about every 120 ms while contacts are held. Queue exhaustion cancels the gesture. The zero-payload stop message retains its existing behavior for backward compatibility.

Sequence numbers must strictly increase inside a session/generation. Restart the session before wraparound. Cancel outstanding contacts before resetting session/generation. A producer heartbeat preserves stationary contacts; producer failure must release them. Cross-device latency cannot be obtained by subtracting unrelated clocks without estimating their offset.

The UI exposes all nine combinations of native/half/quarter resolution and 60/90/120 FPS. The driver and transport derive the same even dimensions. Capability reports are advisory. Reconfiguration ends the previous touch session before switching video mode.

**Wi-Fi envelope (0.7.0)**

Wi-Fi retains ADI1 video framing inside a pinned TLS 1.2/1.3 session on TCP 27184. It does not expose the native loopback listener to LAN clients. The Windows TLS relay authenticates before connecting to a dynamic native loopback port. The pairing URI `addidisplay://pair` carries version 1, IPv4 host, port, PC id (32 hex), certificate SHA-256 pin (64 hex), and random credential (64 hex). These credentials must not appear in app logs or discovery.

After TLS certificate pin validation, Android sends `ADW1` (four ASCII bytes), the decoded 32-byte credential, a little-endian uint16 model-name byte length (1..128), then the UTF-8 model name. Windows bounds the name length and compares credentials in constant time. Its single response status byte is 0 accepted, 1 busy, or 2 rejected. On status 0 it appends a 40-byte session prelude: the 32-character native session token, uint32 divisor, uint32 FPS. Android then sends the existing 88-byte ADI1 hello (40-byte header plus 48-byte payload). All later config/video/error/stop packets use the unchanged native protocol. Status/target/native traffic remain inside TLS.

For Wi-Fi, the native host's `--control` option starts a post-hello control reader. A zero-payload stop packet or socket closure ends that session; the native listener survives for the next authenticated connection. PC Stop closes the TLS service, then signals native host shutdown. Profile selection follows the USB host-token policy: Android-local changes persist within a native host, while a new PC host token applies the new PC default.

The native hello keeps its five-second receive deadline. After an authenticated, validated hello, controlled TCP sessions clear the receive timeout before starting the control reader: silence on this channel during video playback is normal. Socket closure ends the reader, and native cleanup uses `shutdown(SD_RECEIVE)` to unblock it. The relay retains its bounded TLS authentication and write deadlines. A seven-second synthetic video regression covers the former five-second idle disconnect.

UDP 27185 accepts exactly ASCII `ADDI_WIFI_DISCOVER_V1` and replies with bounded UTF-8 JSON containing `service: addiDisplay`, `version: 1`, `id`, `name`, and TCP `port`. Android uses the source IPv4 address. For an already paired PC, discovery can update its address only; it cannot change the trusted pin, key, or id. See [Wi-Fi behavior and verification](wifi-0.7.0.md).

**Wi-Fi render feedback and automatic bitrate**

Android 0.7.4 or later sets bit 1 of the hello feature field on encrypted Wi-Fi. Windows 0.7.5 or later enables it in the optional configuration feature mask. Bit 0 independently controls touch. The feature mask is omitted when neither feature is enabled. Earlier apps continue to receive the existing stream format.

After negotiation Android can send type 9 roughly once per second. Use the active session ID and generation, zero timestamp, and a strictly increasing sequence independent of touch. The 12-byte payload contains three uint32 values. They are the rate of Android codec render callbacks in thousandths of an FPS, peak arrival delay above the session's best arrival in milliseconds, and largest render gap in milliseconds. The host limits the values to 240000, 10000, and 10000 respectively, and takes at most one report per 750 ms. The render metric measures codec callbacks. Relative arrival lag uses Android's clock and stream PTS.

Wi-Fi Auto starts at 8 or 12 Mbps according to the selected width. Two congested samples lower the target toward a 3 or 4 Mbps floor. Six healthy samples raise it by 1 Mbps up to the starting rate. A low render rate alone does not trigger a decrease. Bitrate changes keep the same HEVC mode and session. Older Android clients and graphics drivers that reject bitrate changes stream at a fixed target.

The Linux host accepts the same Android render feedback on encrypted Wi-Fi and shows the render rate in Advanced statistics. The Linux encoder keeps the selected target bitrate for the session. Linux ADB keeps TCP 27183 bound to IPv4 loopback and authenticates the Android hello with the token provided in the ADB launch intent.
