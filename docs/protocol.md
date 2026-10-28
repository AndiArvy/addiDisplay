**Protocol v1 foundation**

All integers are little endian. Stream readers must accumulate the complete 40-byte header, validate it, enforce the payload bound before allocation, then read exactly the payload length. The current library implements header parsing and touch lifecycle validation; a live transport is not implemented yet.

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

Types: 1 hello, 2 capabilities, 3 touch, 4 cancel, 5 heartbeat, 6 configuration, 7 video, 8 codec configuration, 9 statistics. Authentication/hello and video payload layouts must be finalized with the transport; a valid header alone does not authenticate a client.

Touch payload: uint16 count, uint16 zero, followed by count 8-byte records. Each record is uint8 slot (0-9), uint8 phase (1 down, 2 move, 3 up), uint16 normalized X, uint16 normalized Y, uint16 pressure. The first VHF version ignores pressure. Every previously active contact must appear, including stationary fingers and contacts going up. No duplicate slots, implicit disappearance, move-before-down, or repeated down is accepted. Input mutations are transactional: invalid frames leave the previous contact state intact.

Sequence numbers must strictly increase inside a session/generation. Restart the session before wraparound. Cancel outstanding contacts before resetting session/generation. A producer heartbeat preserves stationary contacts; producer failure must release them. Cross-device latency cannot be obtained by subtracting unrelated clocks without estimating their offset.

Profiles currently exposed by the UI: `native60` = 3200 x 2136 at 60 fps, `half120` = 1600 x 1068 at 120 fps. Both have the same aspect ratio. Future configuration messages must carry dimensions and rational refresh rate explicitly; mode changes cancel contacts, invalidate old generations, and reconfigure encoder/decoder before input resumes.
