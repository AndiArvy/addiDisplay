#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 AndiArvy
# SPDX-License-Identifier: GPL-3.0-only

# Run only in a disposable Ubuntu test container with the checkout mounted read-only.
set -euo pipefail
[[ -f /.dockerenv && $PWD == /src && -n ${GITHUB_SHA:-} ]]
source /etc/os-release
version=$(cat linux/VERSION)
release="$PWD/out/release/v$version/ubuntu-$VERSION_ID"
name="addiDisplay-v$version-ubuntu-$VERSION_ID-x64"
read -r android_version android_build digest < linux/android-release.txt
read -r av_version av_digest < linux/ffmpeg-release.txt
cd "$release"
sha256sum -c SHA256SUMS.txt
export DEBIAN_FRONTEND=noninteractive
apt-get -o Acquire::Retries=3 update
apt-get -o Acquire::Retries=3 install -y --no-install-recommends xvfb xauth python3 fonts-dejavu-core desktop-file-utils
test_home='/tmp/Linux test'
install -d -o nobody -g nogroup "$test_home"
check_runtime() {
    runuser -u nobody -- env HOME="$test_home" QT_QPA_PLATFORM=offscreen "$1" --version | grep -Fx "addiDisplay $version"
    runuser -u nobody -- env HOME="$test_home" QT_QPA_PLATFORM=offscreen "$1" --check-runtime
    runuser -u nobody -- env HOME="$test_home" xvfb-run -a python3 /src/tests/linux_connections.py "$1"
}
check_docs() {
    cmp /src/LICENSE "$1/LICENSE"
    cmp /src/NOTICE "$1/NOTICE"
    cmp /src/LICENSES/GPL-3.0-only.txt "$1/COPYING"
    cmp /src/linux/README.md "$1/README.md"
    cmp /src/LICENSES/third-party/linux.md "$1/THIRD-PARTY.md"
    cmp /src/linux/70-addidisplay-touch.rules "$1/70-addidisplay-touch.rules"
    for notice in FFMPEG.txt FFMPEG-LICENSE.md LGPL-2.1.txt NV-CODEC-HEADERS.txt; do
        cmp "/src/build/linux-ffmpeg/notices/$notice" "$1/$notice"
    done
    grep -Fx "FFmpeg $av_version ($av_digest)" "$1/FFMPEG.txt"
    grep -Fx "Source revision $GITHUB_SHA" "$1/SOURCE.txt"
}
runuser -u nobody -- tar -xzf "$name-portable.tar.gz" -C "$test_home"
portable="$test_home/$name-portable"
check_docs "$portable"
printf '%s  %s\n' "$digest" "$portable/addiDisplay.apk" | sha256sum -c -
grep -Fx "Android receiver $android_version (build $android_build)" "$portable/SOURCE.txt"
cmp /src/linux/70-addidisplay.rules "$portable/70-addidisplay.rules"
test -s "$portable/PACKAGES.tsv"
if grep -Eq '^(libzvbi|libavcodec|libswscale|libavutil|libx264)' "$portable/PACKAGES.tsv"; then
    echo 'Unexpected codec runtime in the portable package' >&2
    exit 1
fi
test -f "$portable/plugins/platforms/libqwayland-generic.so"
check_runtime "$portable/addiDisplay-linux"

installer="./$name-setup.deb"
dpkg-deb --info "$installer"
dpkg-deb -x "$installer" /tmp/contents
cmp "$portable/bin/addiDisplay-linux" /tmp/contents/usr/bin/addidisplay
# Minimal Ubuntu images exclude most of /usr/share/doc at install time.
check_docs /tmp/contents/usr/share/doc/addidisplay
apt-get -o Acquire::Retries=3 install -y --no-install-recommends "$installer"
desktop=/usr/share/applications/dev.addidisplay.Host.desktop
desktop-file-validate "$desktop"
test -s /usr/share/pixmaps/dev.addidisplay.Host.png
cmp /src/linux/70-addidisplay.rules /lib/udev/rules.d/70-addidisplay.rules
test ! -e /lib/udev/rules.d/70-addidisplay-touch.rules
cmp /tmp/contents/usr/share/doc/addidisplay/copyright /usr/share/doc/addidisplay/copyright
cmp /src/linux/70-addidisplay-touch.rules /usr/share/addidisplay/70-addidisplay-touch.rules
cmp "$portable/addiDisplay.apk" /usr/share/addidisplay/addiDisplay.apk
check_runtime /usr/bin/addidisplay
apt-get install -y --no-install-recommends --reinstall "$installer"
cd /src
timeout 160 bash tests/linux_wayland.sh "$portable/addiDisplay-linux"
apt-get purge -y addidisplay
test ! -e /usr/bin/addidisplay
test ! -e "$desktop"
test ! -e /usr/share/addidisplay/addiDisplay.apk
test ! -e /lib/udev/rules.d/70-addidisplay.rules
echo "Portable, install, reinstall and removal checks passed on Ubuntu $VERSION_ID"
