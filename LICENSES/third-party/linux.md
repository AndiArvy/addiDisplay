<!--
SPDX-FileCopyrightText: 2026 AndiArvy
SPDX-License-Identifier: GPL-3.0-only
See LICENSE and NOTICE for the license and attribution terms.
-->

# Linux license notices

The Linux host is licensed under GPLv3 only. See `LICENSE` and `NOTICE`. The release packages use Ubuntu's x265 library and a dedicated build of the HEVC components of FFmpeg. Before distributing binaries, check the actual library builds and plugins for compatibility and provide corresponding source under GPLv3 section 6.

`COPYING` contains the GPLv3 text for reference. `SOURCE.txt` identifies the source revision. The Debian installer uses Ubuntu packages for its shared libraries. The portable archive includes a private runtime from Ubuntu. Its `PACKAGES.tsv` records binary and source package versions. The `licenses` directory contains their notices and the common license texts referenced by those notices. Both editions use the system GPU drivers and desktop services.

- x265 is available under GPL version 2 or later. [x265 licensing in the FFmpeg documentation](https://ffmpeg.org/general.html#libx265)
- Both packages link a static build of FFmpeg from unmodified upstream source. See `FFMPEG.txt` for the exact source archive, SHA-256 and configure options. The included `FFMPEG-LICENSE.md`, `LGPL-2.1.txt` and `NV-CODEC-HEADERS.txt` contain the notices for that build and the NVIDIA headers. [FFmpeg license notice](https://ffmpeg.org/legal.html)
- The executable also uses Qt 5, X.Org client libraries, GLib, and GStreamer from Ubuntu. Their package notices are installed under `/usr/share/doc`.
- Wi-Fi support uses OpenSSL 3 (Apache License 2.0), libqrencode (LGPL 2.1 or later), and the GLib TLS backend from the Ubuntu packages. [Apache and GPL compatibility](https://apache.org/licenses/GPL-compatibility.html)

## Corresponding source

Follow the revision link in `SOURCE.txt` for the host, Android code, tests and build scripts. The Linux preview release includes `UBUNTU-SOURCES.txt` with versioned downloads for the Ubuntu components. To rebuild or relink the host, follow the instructions in `linux/README.md` at the same revision. The matching input archives and the changes made during packaging, including the plugin scanner's relative library path, are listed in the build scripts.

If a source download is missing, report it to [AndiArvy](https://github.com/AndiArvy/addiDisplay) with the package name and revision from `SOURCE.txt`.
