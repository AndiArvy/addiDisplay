# Android frame pacing at maximum image quality

Tested a POCO Pad X1 running Android 16 with the Linux host at `f439da4`. All measured comparisons used Native 3200 × 2136, 100% image quality, a 120 Mbps target, NVIDIA NVENC P3, and USB Accessory. The 120 Mbps setting is the encoder target. The live 60 FPS animation used about 41–44 Mbps on the wire. The 90 and 120 FPS replay clips used about 58 and 77 Mbps respectively.

The Android receiver now uses 27 ms at 60 FPS, 22.22 ms at 90 FPS, and 20.83 ms at 120 FPS for USB Accessory. ADB and Wi-Fi use the standard lead of 33.33 ms, 22.22 ms, and 25 ms respectively. The receiver selects the lead locally from the connection and negotiated FPS.

## Results

| Target | Presentation lead | Measured time | Compositor FPS | Long intervals | Worst run p99 frame time | Typical decode-to-render time | Late drops |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 60 | 33.33 ms (default) | 64.3 s | 58.71 | 75 / 3,736 (2.01%) | 33.33 ms | 47.50 ms | 0 |
| 60 | 27.00 ms | 104.5 s | 58.95 | 93 / 6,117 (1.52%) | 33.33 ms | 40.75 ms | 2 |
| 60 | 22.00 ms | 32.1 s | 58.18 | 54 / 1,849 (2.92%) | 33.33 ms | 35.63 ms | 1 |
| 90 | 22.22 ms (default) | 56.5 s | 89.85 | 6 / 5,019 (0.12%) | 11.12 ms | 31.13 ms | 0 |
| 90 | 19.00 ms | 100.5 s | 89.75 | 21 / 8,962 (0.23%) | 11.12 ms | 27.63 ms | 0 |
| 90 | 16.67 ms | 28.1 s | 88.26 | 100 / 2,452 (4.08%) | 22.23 ms | 25.38 ms | 0 |
| 120 | 25.00 ms (default) | 56.5 s | 120.00 | 0 / 6,693 | 8.33 ms | 31.25 ms | 0 |
| 120 | 22.00 ms | 28.3 s | 120.00 | 0 / 3,358 | 8.33 ms | 28.63 ms | 0 |
| 120 | 20.83 ms | 100.2 s | 120.00 | 0 / 11,939 | 8.33 ms | 27.38 ms | 0 |

At **60 FPS**, 27 ms reduced the typical decode-to-render time by 6.75 ms. The rate of long intervals was within or below the two default runs. The 72-second repeat detected two late outputs, and the live host still missed some presentation slots. The 22 ms setting had a higher long-interval rate and a larger maximum interval.

At **90 FPS**, 19 ms reduced the typical decode-to-render time by 3.50 ms with the same p99 frame time. It produced slightly more missed refreshes than the default in the observed samples. At 16.67 ms, the rate of long intervals reached 4.08%. The default 22.22 ms remains the safer choice when frame-time consistency comes first.

At **120 FPS**, 20.83 ms reduced the typical decode-to-render time by 3.88 ms. Both repeats had zero long intervals or late drops across 11,939 compositor intervals. The same short playback test at 22 ms also had zero long intervals. These results apply to the stable replay input.

## Method and limitations

- At 60 FPS, the Linux host captured a full-screen GTK animation on a GNOME Wayland virtual monitor. It sent about 58–59 FPS, including repeated images. Fresh capture was about 36–37 FPS. The measured frame-time gaps include the live pipeline.
- On the same moving workload, the live host in P3 sent roughly 49–52 FPS at the 90 FPS target and roughly 58 FPS at the 120 FPS target. The 120 FPS capture failed the minimum sample criterion. Tests at those two targets replayed a seven-second, native HEVC animation encoded with NVENC P3 at a 120 Mbps CBR target. Each pass for a given FPS used the same encoded clip and a paced sender. This isolates Android playback from live capture and encoding stalls.
- SurfaceFlinger timestamps were deduplicated across successive snapshots. A long interval exceeded 1.5 times the target frame period. For multiple runs, the table pools compositor counts, reports the highest per-run p99 interval, and gives the median of per-run decode-to-render medians. Decode-to-render timing pairs the time a decoded output became available with its MediaCodec render callback timestamp. Physical input-to-screen latency was outside the measurement.
- The final comparisons included two default runs per FPS and a roughly 72-second confirmation for each selected shorter lead. ADB was used for test control and readback. The ADB reverse pilot with live maximum-quality animation could not sustain the target, so the measured streams used USB Accessory.
- The pacing overrides and callback instrumentation ran in a separate benchmark APK. The default rows refer to the receiver settings before this change.

[Per-run metrics and interval histograms](reports/android-pacing-2026-12-10.json)
