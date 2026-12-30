<!--
SPDX-FileCopyrightText: 2026 AndiArvy
SPDX-License-Identifier: GPL-3.0-only
See LICENSE and NOTICE for the license and attribution terms.
-->

# Linux license notices

The Linux host is licensed under GPLv3 only. See `LICENSE` and `NOTICE`. It links x265 and Ubuntu's GPL-enabled FFmpeg libraries. Before distributing binaries, check the actual library builds and plugins for compatibility and provide corresponding source under GPLv3 section 6.

`COPYING` contains the GPLv3 text for reference. `SOURCE.txt` identifies the source revision. The Debian installer uses Ubuntu packages for its shared libraries. The portable archive includes a private runtime from Ubuntu. Its `PACKAGES.tsv` records binary and source package versions. The `licenses` directory contains their notices and the common license texts referenced by those notices. Both editions use the system GPU drivers and desktop services.

- x265 is available under GPL version 2 or later. [x265 licensing in the FFmpeg documentation](https://ffmpeg.org/general.html#libx265)
- Ubuntu's FFmpeg build enables GPL components. [FFmpeg license notice](https://ffmpeg.org/legal.html) · [Ubuntu FFmpeg source package](https://launchpad.net/ubuntu/jammy/+source/ffmpeg)
- The executable also uses Qt 5, X.Org client libraries, GLib, and GStreamer from Ubuntu. Their package notices are installed under `/usr/share/doc`.
- Wi-Fi support uses OpenSSL 3 (Apache License 2.0), libqrencode (LGPL 2.1 or later), and the GLib TLS backend from the Ubuntu packages. [Apache and GPL compatibility](https://apache.org/licenses/GPL-compatibility.html)

## Corresponding source

For a Linux package distributed under the GPL, the license and attribution notices supplied with that package apply. To request its corresponding source, contact [AndiArvy](https://github.com/AndiArvy/addiDisplay) with the package name or the revision from `SOURCE.txt`.
