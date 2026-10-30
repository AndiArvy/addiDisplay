**Protocol v1 foundation**

All integers are little endian. Stream readers must accumulate the complete 40-byte header, validate it, enforce the payload bound before allocation, then read exactly the payload length. The live USB transport uses an exclusive loopback TCP listener on port 27183 and ADB reverse forwarding. Headers, payload bounds, session identity, and sequence/generation are checked before video input.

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
| 32 | 8 | Monotonic timestamp in microseconds |

Types: 1 hello, 2 capabilities, 3 touch, 4 cancel, 5 heartbeat, 6 configuration, 7 video, 8 codec configuration, 9 statistics, 10 error.

The 0.2 hello payload is 48 bytes: a 32-character ASCII hex session token, then uint32 nativeWidth, nativeHeight, dimension divisor (1/2/4), and requested FPS (60/90/120). Native dimensions come from Android's physical display modes and must be even, 256..8192. Both endpoints derive output dimensions by division followed by rounding down to even pixels. The previous 33-byte prototype hello is not compatible; update both apps together.

Configuration: uint32 codec (1 = HEVC), width, height, FPS, codec-data length, followed by VPS/SPS/PPS bytes. Video: an Annex B HEVC access unit, with presentation timestamp in the header. Each connection creates a new session. Profile changes close the old stream and configure a new encoder/decoder. All requested combinations are allowed through capability negotiation; actual encoder/decoder initialization can still fail.

Error: up to 1024 UTF-8 bytes describing a host failure, emitted only after token authentication. Session/sequence 0 is allowed for this terminal message, including before video configuration. The tablet displays it and closes the connection. Heartbeats and native touch transport are reserved for the next milestone.

The token is generated per Windows server start and passed to Android over the authorized ADB connection; it is excluded from logs/session receipts. This is a local USB trust model, not a public network protocol.

Touch payload: uint16 count, uint16 zero, followed by count 8-byte records. Each record is uint8 slot (0-9), uint8 phase (1 down, 2 move, 3 up), uint16 normalized X, uint16 normalized Y, uint16 pressure. The first VHF version ignores pressure. Every previously active contact must appear, including stationary fingers and contacts going up. No duplicate slots, implicit disappearance, move-before-down, or repeated down is accepted. Input mutations are transactional: invalid frames leave the previous contact state intact.

Sequence numbers must strictly increase inside a session/generation. Restart the session before wraparound. Cancel outstanding contacts before resetting session/generation. A producer heartbeat preserves stationary contacts; producer failure must release them. Cross-device latency cannot be obtained by subtracting unrelated clocks without estimating their offset.

The UI exposes all nine combinations of native/half/quarter resolution and 60/90/120 FPS. The driver and transport derive the same even dimensions. Capability reports are advisory and must not disable native120. Future touch reconfiguration must cancel outstanding contacts before switching session/generation.
