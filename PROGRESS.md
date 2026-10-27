**addiDisplay progress log**

Final acceptance: Windows extended desktop at **3200 x 2136, 144 Hz**, with native HID multi-touch. Lower modes are diagnostics only; a 144 Hz panel mode alone is not 144 distinct streamed frames per second.

**2026-10-28 - Planning**

- Inspected the PC and POCO Pad X1 over ADB; confirmed native panel modes and ten touch slots.
- Agreed on USB/ADB, personal use, and development driver testing.
- Planned IddCx virtual display and VHF touchscreen with a shared monitor identity.
- HEVC preferred; H.264 baseline/fallback; AV1 conditional on working hardware decode.
- Secure Boot enabled. No boot configuration or driver installation changes made.

**2026-10-28 - Implementation foundation**

- Added a pinned Android Gradle/Kotlin project, manifest, project-local dependency bootstrap, and build script.
- Located installed IddCx headers/libraries in versioned WDK directories; the initial planning search missed these.
- Initialized Git on main; excluded tools, caches, outputs, and signing material.
- Normal sandbox execution failed after Git initialization with `helper_unknown_error: setup refresh had errors`. Initial progress-log write and commit could not run.
- On retry, the approved execution path restored project access. Normal sandbox remains unavailable.
- Fixed bootstrap selection of duplicate Android platform metadata entries. Downloads are verified against publisher checksums.

Current checkpoint: build/deploy a tablet capability probe, inspect 3200 x 2136/144 decoder support, and establish the Windows host/protocol tests. No successful builds or deployments recorded yet.
