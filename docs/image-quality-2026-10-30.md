# Configurable image quality

Windows Dashboard > Display settings now has an Image quality selector. It is independent of resolution and target FPS. Quality-only edits show Apply changes, which briefly restarts the stream; reverting the edit hides Apply again. The selection is saved and restored. Existing settings files retain Balanced, the previous bitrate behavior, and unknown saved values fall back to Balanced.

| Preset | Encoded width above 2000 pixels | Encoded width up to 2000 pixels |
| --- | ---: | ---: |
| Balanced | 40 Mbps | 24 Mbps |
| High | 80 Mbps | 48 Mbps |
| Maximum | 120 Mbps | 72 Mbps |

These are encoder bitrate targets, not guaranteed measured traffic rates. CBR can undershoot on simple or static content. The UI shows the requested target once dimensions are known; Performance details shows the encoder-confirmed quality and target. Width refers to the selected encoded resolution, so changing native/half/quarter on either app recalculates bitrate when the session starts.

The host accepts `--quality balanced|high|maximum` in both USB and ADB modes. Image quality is controlled on Windows, where encoding happens; Android receives the resulting HEVC stream without a new negotiation format or APK update. Android resolution/FPS controls still work. The selection applies to subsequent reconnects in the same Windows host.

Higher presets increase the available bits while preserving the existing encoder tuning and presentation pacing: P1 single-pass at 120 FPS, previous settings at 60/90 FPS, no B frames or lookahead, and the one-frame VBV sizing rule. This avoids silently replacing the throughput-oriented encoder with a slower preset. It does not add lossless encoding, sharpening, frame blending, temporal filtering, a chroma-format change, or a hardware display-response control.

## Smearing versus compression

The user describes a smear or trail behind moving text/objects. Extra bitrate can help when the encoded image loses detail in motion, but the symptom alone does not establish compression as the cause. Pixel response, hold-type display behavior, source rendering, and image scaling can also contribute. No physical-panel or pixel-level image comparison was performed, so this change does not claim to eliminate the observed trail. Keep Native for sharp text, compare High with Balanced on the same movement, and use Maximum only if its bandwidth/performance cost is acceptable.

Primary references: [NVIDIA's encoder guide](https://docs.nvidia.com/video-technologies/video-codec-sdk/13.1/nvenc-video-encoder-api-prog-guide/index.html) describes rate control and preset tradeoffs; [EIZO's display motion-blur explanation](https://www.eizoglobal.com/support/db/files/technical_information/foris/WP13-001.pdf) describes response-time and hold-type contributions. They do not diagnose this particular tablet.

## Validation

- Native host, encoder probe, and protocol suite build; CTest passes with 88 protocol/contact/mode/quality checks, including bitrate mapping, width threshold, and unknown-quality rejection. The host rejects an invalid quality before opening streaming resources.
- Windows UI smoke checks pass, including old-settings compatibility, safe fallback, quality-only Apply/revert behavior, matching bitrate hints, and encoder-confirmed details. Existing compact/wide and 100/125/150/200% offscreen fixture rendering still passes. Native caption/runtime DPI behavior was not newly measured.
- Headless P1 pipeline probes accept Balanced, High, and Maximum at native size. The generated flat-color workload encodes to the same small payload at all targets and is not an image-quality or worst-case bandwidth comparison.
- Live native120 USB checks confirm High requests 80 Mbps and Maximum requests 120 Mbps, while retaining the pacing fix. The app is left at Native / 120 FPS / High for user comparison. See [the measured report](reports/image-quality-2026-10-30.json) for baseline, both presets, final-state timing, and selected host statistics.
- All three higher-quality phase medians were approximately 120 compositor presentations/s. The first High callback sample had no long intervals; Maximum had two and the final High sample had six, including one 84.32 ms interval and one clock reset. Those observations include startup and differing workloads and cannot be reduced to a guarantee of uninterrupted 120 FPS. Host send time and traffic increase with bitrate; measured traffic can remain below the target.
- The Android APK and display/USB drivers are unchanged. The new host argument is shared by both transports; ADB video and the full resolution/FPS matrix were not rerun. Tests do not establish optical scanout, subjective motion clarity, physical pixel response, or input-to-photon latency.

The packaged Windows UI and native host are refreshed together. Documentation, integrity hashes, and the ZIP are rebuilt from a staging copy while streaming continues. The last source checkpoint remains available in Git; local previous package executables were retained under ignored out/experiments/quality-before.
