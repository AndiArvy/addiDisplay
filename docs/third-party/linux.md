# Linux preview license notices

Archives built from the source with Wi-Fi support distribute the linked Ubuntu executable under the GNU General Public License version 3. See `COPYING` for the GPL text and `SOURCE.txt` for the exact source revision and build instructions.

The archive uses Ubuntu system packages for shared libraries and does not include those libraries or GPU drivers.

- x265 is available under GPL version 2 or later. [x265 licensing in the FFmpeg documentation](https://ffmpeg.org/general.html#libx265)
- Ubuntu's FFmpeg build enables GPL components. [FFmpeg license notice](https://ffmpeg.org/legal.html) · [Ubuntu FFmpeg source package](https://launchpad.net/ubuntu/jammy/+source/ffmpeg)
- The executable also uses Qt 5, X.Org client libraries, GLib, and GStreamer from Ubuntu. Their package notices are installed under `/usr/share/doc`.
- Wi-Fi support uses OpenSSL 3 (Apache License 2.0), libqrencode (LGPL 2.1 or later), and the GLib TLS backend from the Ubuntu packages. [Apache and GPL compatibility](https://apache.org/licenses/GPL-compatibility.html)

addiDisplay branding is identified in the project license notice.
