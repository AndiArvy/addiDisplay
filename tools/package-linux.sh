#!/usr/bin/env bash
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
install -m 0644 -- "$root/linux/70-addidisplay.rules" "$root/LICENSE" "$stage/$name/"
install -m 0644 -- "$root/linux/70-addidisplay-touch.rules" "$stage/$name/"
install -m 0644 -- "$root/docs/linux-usb.md" "$stage/$name/README.md"
install -m 0644 -- "$root/docs/third-party/linux.md" "$stage/$name/THIRD-PARTY.md"
install -m 0644 -- "$root/LICENSES/GPL-3.0-only.txt" "$stage/$name/COPYING"
cat > "$stage/$name/SOURCE.txt" <<SOURCE
Source revision $revision
https://github.com/AndiArvy/addiDisplay/archive/$revision.tar.gz
Build and setup guide
https://github.com/AndiArvy/addiDisplay/blob/$revision/docs/linux-usb.md
SOURCE

timestamp=$(git -C "$root" show -s --format=%ct "$revision")
archive="$name.tar.gz"
tar --directory "$stage" --sort=name --mtime="@$timestamp" \
    --owner=0 --group=0 --numeric-owner -czf "$release_dir/$archive" "$name"
(
    cd -- "$release_dir"
    sha256sum -- "$archive" > SHA256SUMS.txt
)
printf '%s\n' "$release_dir/$archive" "$release_dir/SHA256SUMS.txt"
