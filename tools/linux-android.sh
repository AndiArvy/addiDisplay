#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 AndiArvy
# SPDX-License-Identifier: GPL-3.0-only

# Use the same signed receiver as Windows. Never replace an existing release file.
set -euo pipefail
cd "$(dirname -- "${BASH_SOURCE[0]}")/.."
read -r version build digest < linux/android-release.txt
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ && $build =~ ^[0-9]+$ && $digest =~ ^[a-f0-9]{64}$ ]]
name="addiDisplay-v$version-android.apk"
folder="out/release/v$version"
apk="$folder/$name"
verify() {
    printf '%s  %s\n' "$digest" "$1" | sha256sum -c - >&2
}
if [[ ! -f "$apk" ]]; then
    mkdir -p "$folder"
    tmp=$(mktemp "$folder/.apk.XXXXXXXX")
    trap 'rm -f -- "$tmp"' EXIT
    curl --proto '=https' -fsSL --retry 3 --connect-timeout 15 --max-time 120 \
        "https://github.com/AndiArvy/addiDisplay/releases/download/v$version/$name" -o "$tmp"
    verify "$tmp"
    mv -n -- "$tmp" "$apk"
fi
verify "$apk"
printf '%s\n' "$PWD/$apk"
