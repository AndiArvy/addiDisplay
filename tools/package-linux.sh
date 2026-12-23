#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 AndiArvy
# SPDX-License-Identifier: GPL-3.0-only
# See LICENSE and NOTICE for the license and attribution terms.

set -euo pipefail

tag=${1:?Pass the Linux preview tag}
binary=${2:?Pass the Release build executable}
if [[ ! $tag =~ ^v[0-9]+\.[0-9]+\.[0-9]+-(linux-)?preview(\.[0-9]+)?$ || ! -x $binary ]]; then
    printf 'Expected a combined or Linux preview tag and an executable file.\n' >&2
    exit 1
fi

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
revision=$(git -C "$root" rev-parse HEAD)
release_dir="$root/out/release/$tag"
name="addiDisplay-$tag-linux-x64"
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT

mkdir -p -- "$release_dir" "$stage/$name"
install -m 0755 -- "$binary" "$stage/$name/addiDisplay-linux"
install -m 0644 -- "$root/linux/70-addidisplay.rules" "$root/LICENSE" "$root/NOTICE" "$stage/$name/"
install -m 0644 -- "$root/linux/70-addidisplay-touch.rules" "$stage/$name/"
install -m 0644 -- "$root/linux/README.md" "$stage/$name/README.md"
install -m 0644 -- "$root/LICENSES/third-party/linux.md" "$stage/$name/THIRD-PARTY.md"
install -m 0644 -- "$root/LICENSES/GPL-3.0-only.txt" "$stage/$name/COPYING"
cat > "$stage/$name/SOURCE.txt" <<SOURCE
GNU GPL v3 only. When distributing binaries, provide corresponding source under GPL section 6.
See LICENSE for the project terms and THIRD-PARTY.md for dependencies.
Source revision $revision
SOURCE
cat >> "$stage/$name/SOURCE.txt" <<'BUILD'

Build from the extracted source directory on Ubuntu 22.04
sudo apt install build-essential cmake pkg-config qtbase5-dev qtwayland5 \
  libx11-xcb-dev libxrandr-dev libxcb1-dev libswscale-dev libavutil-dev libavcodec-dev libx265-dev \
  libglib2.0-dev libudev-dev libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev gstreamer1.0-pipewire \
  libssl-dev libqrencode-dev glib-networking
cmake -S . -B build/linux -DCMAKE_BUILD_TYPE=Release
cmake --build build/linux --parallel
BUILD

timestamp=$(git -C "$root" show -s --format=%ct "$revision")
archive="$name.tar.gz"
tar --directory "$stage" --sort=name --mtime="@$timestamp" \
    --owner=0 --group=0 --numeric-owner -czf "$release_dir/$archive" "$name"
(
    cd -- "$release_dir"
    sha256sum -- "$archive" > SHA256SUMS.txt
)
printf '%s\n' "$release_dir/$archive" "$release_dir/SHA256SUMS.txt"
