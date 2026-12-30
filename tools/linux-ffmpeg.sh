#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 AndiArvy
# SPDX-License-Identifier: GPL-3.0-only

# Build only the video codecs and conversion routines needed by the Linux host.
set -euo pipefail
cd "$(dirname -- "${BASH_SOURCE[0]}")/.."
{
    read -r version digest
    read -r nv_version nv_digest
} < linux/ffmpeg-release.txt
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ && $digest =~ ^[0-9a-f]{64}$ ]]
[[ $nv_version =~ ^[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+$ && $nv_digest =~ ^[0-9a-f]{64}$ ]]
name="ffmpeg-$version.tar.xz"
archive="$PWD/build/$name"
nv_name="nv-codec-headers-$nv_version.tar.gz"
nv_archive="$PWD/build/$nv_name"
nv_url="https://codeload.github.com/FFmpeg/nv-codec-headers/tar.gz/refs/tags/n$nv_version"
prefix="$PWD/build/linux-ffmpeg"
mkdir -p build
stage=$(mktemp -d "$PWD/build/ffmpeg.XXXXXXXX")
trap 'rm -rf -- "$stage"' EXIT
fetch() {
    local dest=$1 checksum=$2 url
    shift 2
    if [[ ! -f "$dest" ]]; then
        for url in "$@"; do
            if curl --proto '=https' -fsSL --retry 2 --connect-timeout 20 --max-time 180 "$url" -o "$stage/download" &&
                printf '%s  %s\n' "$checksum" "$stage/download" | sha256sum -c -; then
                mv -n -- "$stage/download" "$dest"
                break
            fi
        done
    fi
    printf '%s  %s\n' "$checksum" "$dest" | sha256sum -c -
}
fetch "$archive" "$digest" "https://deb.debian.org/debian/pool/main/f/ffmpeg/ffmpeg_${version}.orig.tar.xz" \
    "https://ffmpeg.org/releases/$name"
fetch "$nv_archive" "$nv_digest" "$nv_url"
export SOURCE_DATE_EPOCH=$(git show -s --format=%ct HEAD)
mkdir "$stage/headers" "$stage/ffmpeg"
tar -xzf "$nv_archive" -C "$stage/headers" --strip-components=1
make -s -C "$stage/headers" PREFIX="$prefix" install
export PKG_CONFIG_PATH="$prefix/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
[[ "$(pkg-config --variable=prefix ffnvcodec)" == "$prefix" ]]
[[ "$(pkg-config --modversion ffnvcodec)" == "$(sed -n 's/^Version: //p' "$stage/headers/ffnvcodec.pc.in")" ]]
tar -xJf "$archive" -C "$stage/ffmpeg" --strip-components=1
cd "$stage/ffmpeg"
flags=(
    --prefix="$prefix" --disable-shared --enable-static --enable-pic --disable-debug
    --disable-everything --disable-autodetect --disable-network --disable-programs
    --disable-doc --disable-avformat --disable-avdevice --disable-avfilter --disable-swresample
    --enable-libdrm --enable-vaapi --enable-ffnvcodec --enable-nvenc
    --enable-encoder=hevc_nvenc,hevc_vaapi --enable-decoder=hevc
)
./configure "${flags[@]}" || { tail -n 70 ffbuild/config.log; exit 1; }
for option in HEVC_NVENC_ENCODER HEVC_VAAPI_ENCODER HEVC_DECODER; do
    grep -Fxq "#define CONFIG_$option 1" config_components.h || { echo "Missing $option" >&2; exit 1; }
done
for option in NONFREE GPL; do
    grep -Fxq "#define CONFIG_$option 0" config.h || { echo "Unexpected $option" >&2; exit 1; }
done
make -s -j4
make -s install-libs install-headers

docs="$prefix/notices"
mkdir -p "$docs"
install -m 0644 LICENSE.md "$docs/FFMPEG-LICENSE.md"
install -m 0644 COPYING.LGPLv2.1 "$docs/LGPL-2.1.txt"
for header in "$stage/headers/include/ffnvcodec/"*.h; do
    echo "${header##*/}"
    sed -n '1,/^ \*\//p' "$header"
done > "$docs/NV-CODEC-HEADERS.txt"
{
    echo "FFmpeg $version ($digest)"
    echo "https://ffmpeg.org/releases/$name"
    echo "This release statically links libavcodec, libavutil and libswscale from the unmodified FFmpeg source."
    echo "The build uses the LGPL 2.1 or later subset. See FFMPEG-LICENSE.md and LGPL-2.1.txt."
    echo "Build and relink with tools/linux-ffmpeg.sh and the commands in linux/README.md at the revision in SOURCE.txt."
    printf 'Configure options'
    printf ' %s' "${flags[@]}"
    printf '\n'
    echo "NVENC headers $nv_version ($nv_digest)"
    echo "$nv_url"
} > "$docs/FFMPEG.txt"
cat "$docs/FFMPEG.txt"
