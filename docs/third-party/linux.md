# Linux preview license notices

The project-owned Linux host and the linked Ubuntu executable use GPL-3.0-only. Shared files listed in the root LICENSE can be used under GPL-3.0-only when building or modifying the host. See `COPYING` for the GPL text and `SOURCE.txt` for the exact source revision and build instructions.

The host displays “addiDisplay by AndiArvy” in **About**. Preserve this author attribution in its displayed legal notices under GPLv3 section 7(b), as specified in the root LICENSE.

The archive uses Ubuntu system packages for shared libraries and does not include those libraries or GPU drivers.

- x265 is available under GPL version 2 or later. [x265 licensing in the FFmpeg documentation](https://ffmpeg.org/general.html#libx265)
- Ubuntu's FFmpeg build enables GPL components. [FFmpeg license notice](https://ffmpeg.org/legal.html) · [Ubuntu FFmpeg source package](https://launchpad.net/ubuntu/jammy/+source/ffmpeg)
- The executable also uses Qt 5, X.Org client libraries, GLib, and GStreamer from Ubuntu. Their package notices are installed under `/usr/share/doc`.
- Wi-Fi support uses OpenSSL 3 (Apache License 2.0), libqrencode (LGPL 2.1 or later), and the GLib TLS backend from the Ubuntu packages. [Apache and GPL compatibility](https://apache.org/licenses/GPL-compatibility.html)

The shared logo is covered by the shared-file grant in LICENSE. The name and logo carry no trademark grant.

## Source for withdrawn Linux binaries

The development history retains the host source for previously distributed Linux builds. The corresponding source trees below contain the same build inputs as the earlier revisions. Recipients retain the permissions supplied with their original copies.

| Former download | Source tree |
| --- | --- |
| First Linux USB preview | [18460dfa3](https://github.com/AndiArvy/addiDisplay/tree/18460dfa359e9fc5fda5317767012ed3bbe7a818) |
| Linux Preview 2 | [f3dcf08cb](https://github.com/AndiArvy/addiDisplay/tree/f3dcf08cbc36ac67a921b2074ff69e6accb5f34c) |
| Linux Preview 3 | [ddc1cd746](https://github.com/AndiArvy/addiDisplay/tree/ddc1cd7463ee6b50fe47b23b2de8e3a0d5146a08) |
| Combined Preview 2 | [3314d51d1](https://github.com/AndiArvy/addiDisplay/tree/3314d51d17c86d10c375fc9862f385a65cee9772) |
