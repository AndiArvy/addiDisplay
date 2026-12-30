#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 AndiArvy
# SPDX-License-Identifier: GPL-3.0-only
# See LICENSE and NOTICE for the license and attribution terms.

set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
cd "$root"
version=$(cat linux/VERSION)
tag=${1:-v$version}
binary=${2:-build/linux-release/linux/addiDisplay-linux}
if [[ $tag != "v$version" || ! $tag =~ ^v[0-9]+\.[0-9]+\.[0-9]+-linux-preview\.[0-9]+$ || ! -x $binary ]]; then
    echo "Expected the Linux preview tag v$version and a Release build." >&2
    exit 1
fi
source /etc/os-release
arch=$(dpkg --print-architecture)
[[ "$ID" == ubuntu && "$arch" == amd64 ]] || { echo 'Build on x86-64 Ubuntu.' >&2; exit 1; }
[[ $(QT_QPA_PLATFORM=offscreen "$binary" --version) == "addiDisplay $version" ]]
read -r av_version av_digest < linux/ffmpeg-release.txt
av_docs="build/linux-ffmpeg/notices"
if [[ ! -f "$av_docs/FFMPEG.txt" ]] || ! grep -Fxq "FFmpeg $av_version ($av_digest)" "$av_docs/FFMPEG.txt"; then
    echo "Prepare the pinned FFmpeg build with bash tools/linux-ffmpeg.sh before packaging." >&2
    exit 1
fi
linked=$(ldd "$binary")
if grep -Eq 'lib(avcodec|swscale|avutil|zvbi)\.so|not found' <<<"$linked"; then
    echo "Release packages require the dedicated static FFmpeg build and resolved runtime libraries." >&2
    exit 1
fi
QT_QPA_PLATFORM=offscreen "$binary" --check-runtime
revision=$(git rev-parse HEAD)
read -r android_version android_build android_digest < linux/android-release.txt
apk=$(bash tools/linux-android.sh)
export SOURCE_DATE_EPOCH=$(git show -s --format=%ct "$revision")
release_dir="$root/out/release/$tag/ubuntu-$VERSION_ID"
name="addiDisplay-$tag-ubuntu-$VERSION_ID-x64"
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
portable="$stage/$name-portable"
deb="$stage/installer"
docs="$deb/usr/share/doc/addidisplay"
mkdir -p "$release_dir" "$portable/bin" "$deb/DEBIAN" "$docs"
install -m 0755 "$binary" "$portable/bin/addiDisplay-linux"
strip --strip-unneeded "$portable/bin/addiDisplay-linux"
install -m 0644 LICENSE NOTICE linux/README.md linux/70-addidisplay-touch.rules "$docs/"
install -m 0644 LICENSES/third-party/linux.md "$docs/THIRD-PARTY.md"
install -m 0644 LICENSES/GPL-3.0-only.txt "$docs/COPYING"
install -m 0644 "$av_docs"/{FFMPEG.txt,FFMPEG-LICENSE.md,LGPL-2.1.txt,NV-CODEC-HEADERS.txt} "$docs/"
cat > "$docs/SOURCE.txt" <<SOURCE
addiDisplay by AndiArvy
Linux preview $version for Ubuntu $VERSION_ID ($arch)
Source revision $revision
https://github.com/AndiArvy/addiDisplay/tree/$revision
Android receiver $android_version (build $android_build)
https://github.com/AndiArvy/addiDisplay/releases/tag/v$android_version
Android APK SHA-256 $android_digest
FFmpeg source https://ffmpeg.org/releases/ffmpeg-$av_version.tar.xz
FFmpeg SHA-256 $av_digest
See FFMPEG.txt for the build configuration and NVENC header version.
Ubuntu library sources https://github.com/AndiArvy/addiDisplay/releases/download/$tag/UBUNTU-SOURCES.txt
See README.md for the build commands and THIRD-PARTY.md for library notices.
SOURCE
cp -a "$docs/." "$portable/"
install -m 0644 "$apk" "$portable/addiDisplay.apk"
install -Dm0644 "$apk" "$deb/usr/share/addidisplay/addiDisplay.apk"
install -m 0644 linux/70-addidisplay.rules "$portable/"
install -m 0755 linux/portable.sh "$portable/addiDisplay-linux"
python3 tools/linux-portable.py "$portable"
patchelf --set-rpath '$ORIGIN/../lib' --force-rpath "$portable/bin/gst-plugin-scanner"
archive="$name-portable.tar.gz"
tar --directory "$stage" --sort=name --mtime="@$SOURCE_DATE_EPOCH" --owner=0 --group=0 \
    --numeric-owner -czf "$release_dir/$archive" "$name-portable"

# Let the target distribution select the correct Qt, VA-API and t64 package names.
install -Dm0755 "$portable/bin/addiDisplay-linux" "$deb/usr/bin/addidisplay"
install -Dm0644 linux/dev.addidisplay.Host.desktop "$deb/usr/share/applications/dev.addidisplay.Host.desktop"
install -Dm0644 image/logo.png "$deb/usr/share/pixmaps/dev.addidisplay.Host.png"
install -Dm0644 linux/70-addidisplay.rules "$deb/lib/udev/rules.d/70-addidisplay.rules"
install -Dm0644 linux/70-addidisplay-touch.rules "$deb/usr/share/addidisplay/70-addidisplay-touch.rules"
cat NOTICE LICENSE "$docs/FFMPEG.txt" "$docs/FFMPEG-LICENSE.md" "$docs/LGPL-2.1.txt" \
    "$docs/NV-CODEC-HEADERS.txt" > "$docs/copyright"
mkdir "$stage/debian"
printf 'Source: addidisplay\n\nPackage: addidisplay\nArchitecture: amd64\n' > "$stage/debian/control"
depends=$(cd "$stage" && dpkg-shlibdeps -O -e"$deb/usr/bin/addidisplay")
[[ $depends == shlibs:Depends=* ]]
cat > "$deb/DEBIAN/control" <<CONTROL
Package: addidisplay
Version: ${version/-linux-preview./~linux.preview.}+ubuntu$VERSION_ID
Architecture: $arch
Section: utils
Priority: optional
Installed-Size: $(du -sk "$deb/usr" "$deb/lib" | awk '{total += $1} END {print total}')
Maintainer: AndiArvy <AndiArvy@users.noreply.github.com>
Homepage: https://github.com/AndiArvy/addiDisplay
Depends: ${depends#shlibs:Depends=}, qtwayland5, glib-networking, gstreamer1.0-pipewire, gstreamer1.0-plugins-base, gsettings-desktop-schemas
Suggests: adb, android-sdk-platform-tools-common
Description: Extend or mirror a Linux desktop on Android
 Stream a GNOME Wayland virtual monitor or an X11 output over USB,
 Wi-Fi or ADB. Native multitouch requires optional user configuration.
CONTROL
cat > "$deb/DEBIAN/postinst" <<'SCRIPT'
#!/bin/sh
set -e
if [ -d /run/udev ] && command -v udevadm >/dev/null; then
    udevadm control --reload-rules || echo "Reconnect after reboot to load USB rules." >&2
fi
SCRIPT
cp "$deb/DEBIAN/postinst" "$deb/DEBIAN/postrm"
chmod 0755 "$deb/DEBIAN/postinst" "$deb/DEBIAN/postrm"
installer="$name-setup.deb"
dpkg-deb --root-owner-group --build "$deb" "$release_dir/$installer"
(cd "$release_dir" && sha256sum "$archive" "$installer" > SHA256SUMS.txt && sha256sum -c SHA256SUMS.txt)
