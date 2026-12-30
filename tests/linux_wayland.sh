#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 AndiArvy
# SPDX-License-Identifier: GPL-3.0-only
# Run from the source root, inside the disposable CI image.

set -euo pipefail
if [[ $EUID == 0 ]]; then
    [[ -f /.dockerenv && $PWD == /src ]]
    export DEBIAN_FRONTEND=noninteractive
    source /etc/os-release
    session=wireplumber
    if [[ "$VERSION_ID" == 22.04 ]]; then session=pipewire-media-session; fi
    apt-get -o Acquire::Retries=3 install -y --no-install-recommends \
        dbus-x11 mutter libgl1-mesa-dri libglib2.0-bin "$session"
    home=$(mktemp -d)
    chown nobody:nogroup "$home"
    exec runuser -u nobody -- env HOME="$home" XDG_RUNTIME_DIR="$home/run" \
        LIBGL_ALWAYS_SOFTWARE=1 XDG_SESSION_TYPE=wayland XDG_CURRENT_DESKTOP=GNOME \
        GSETTINGS_BACKEND=memory dbus-run-session -- bash "$0" "$session" "$1"
fi

install -dm0700 "$XDG_RUNTIME_DIR"
cd "$HOME"
finish() {
    if [[ $? != 0 ]]; then tail -n 50 ./*.log; fi
    jobs -p | xargs -r kill 2>/dev/null || true
    wait || true
}
trap finish EXIT
pipewire >pipewire.log 2>&1 &
"$1" >session.log 2>&1 &
mutter --headless --wayland --no-x11 --virtual-monitor 1024x768 --wayland-display addi-test >mutter.log 2>&1 &
export WAYLAND_DISPLAY=addi-test
gdbus wait --session --timeout 30 org.gnome.Mutter.ScreenCast
gdbus wait --session --timeout 30 org.gnome.Mutter.DisplayConfig
state() {
    gdbus call --session --dest org.gnome.Mutter.DisplayConfig --object-path /org/gnome/Mutter/DisplayConfig \
        --method org.gnome.Mutter.DisplayConfig.GetCurrentState
}
state >before.log
python3 /src/tests/linux_connections.py /usr/bin/addidisplay --wayland
python3 /src/tests/linux_connections.py "$2" --wayland
/src/build/linux-release/linux/linux-layout-tests
state >after.log
# Only the headless desktop's original virtual monitor should remain.
grep -q '1024x768' after.log
if grep -q '320x240\|480x360' after.log; then echo "Leaked virtual display"; exit 1; fi
echo "Headless Mutter and PipeWire stream and teardown passed"
