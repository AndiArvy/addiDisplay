<!--
SPDX-FileCopyrightText: 2026 AndiArvy
SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
See LICENSE for the addiDisplay proprietary terms.
-->

# Linux license notices

The addiDisplay license in `LICENSE` covers the original code, themes and logo in this revision. It permits personal and internal builds. The Linux host links x265 and Ubuntu's GPL-enabled FFmpeg libraries. Keep this build private. Publishing a combined executable would require distribution rights compatible with all linked components.

`COPYING` contains the GPLv3 text for reference. `SOURCE.txt` identifies the revision used for a local build. The archive relies on Ubuntu system packages for shared libraries and GPU drivers.

- x265 is available under GPL version 2 or later. [x265 licensing in the FFmpeg documentation](https://ffmpeg.org/general.html#libx265)
- Ubuntu's FFmpeg build enables GPL components. [FFmpeg license notice](https://ffmpeg.org/legal.html) · [Ubuntu FFmpeg source package](https://launchpad.net/ubuntu/jammy/+source/ffmpeg)
- The executable also uses Qt 5, X.Org client libraries, GLib, and GStreamer from Ubuntu. Their package notices are installed under `/usr/share/doc`.
- Wi-Fi support uses OpenSSL 3 (Apache License 2.0), libqrencode (LGPL 2.1 or later), and the GLib TLS backend from the Ubuntu packages. [Apache and GPL compatibility](https://apache.org/licenses/GPL-compatibility.html)

## Corresponding source

For a Linux package distributed under the GPL, the license and attribution notices supplied with that package apply. To request its corresponding source, contact [AndiArvy](https://github.com/AndiArvy/addiDisplay) with the package name or the revision from `SOURCE.txt`.
