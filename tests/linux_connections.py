# SPDX-FileCopyrightText: 2026 AndiArvy
# SPDX-License-Identifier: GPL-3.0-only
# See LICENSE and NOTICE for the license and attribution terms.

"""Exercise the Linux host with an X11 display and simulated Android peers."""

import contextlib
import hashlib
import json
import os
from pathlib import Path
import socket
import ssl
import stat
import struct
import subprocess
import sys
import tempfile
import time


HOST = Path(sys.argv[1]).resolve()
WAYLAND = "--wayland" in sys.argv[2:]
LOOPBACK = "127.0.0.1"
HEADER = struct.Struct("<4sHHIIQIIQ")
MODEL = b"Test Android"


def eventually(action, description):
    deadline = time.monotonic() + 12
    while time.monotonic() < deadline:
        try:
            result = action()
            if result:
                return result
        except (ConnectionRefusedError, FileNotFoundError):
            pass
        time.sleep(0.05)
    raise AssertionError(description)


@contextlib.contextmanager
def host(work, transport, **env):
    config = work / "addiDisplay"
    config.mkdir(exist_ok=True)
    text = f"[General]\ntransport={transport}\nusbAutoConnect=true\n\n[{transport}]\nencoder=x265\ndivisor=2\n"
    if transport == "usb":
        text = "[General]\ntransport=usb\nusbAutoConnect=true\nencoder=x265\ndivisor=2\n"
    if WAYLAND:
        text = text.replace("[General]\n", "[General]\ntouch=true\ntouchMethod=pointer\n")
    if transport == "adb":
        text += "port=chosen\n"
    (config / "addiDisplay.conf").write_text(text)
    with (work / "host.log").open("w+") as log:
        fds = (int(env["ADDI_FAKE_USB_SOCKET"]),) if transport == "usb" else ()
        process = subprocess.Popen([HOST], stdout=log, stderr=log, pass_fds=fds, env={**os.environ, **env,
            "XDG_CONFIG_HOME": str(work), "XDG_SESSION_TYPE": "wayland" if WAYLAND else "x11",
            "QT_QPA_PLATFORM": "wayland" if WAYLAND else "xcb"})
        try:
            yield process
        finally:
            process.terminate()
            try:
                assert process.wait(timeout=12) == 0
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
                raise
            finally:
                if sys.exc_info()[0]:
                    log.seek(0)
                    print(log.read(), file=sys.stderr)


def connect(port):
    return socket.create_connection((LOOPBACK, port), timeout=4)


def read(sock, count):
    data = bytearray()
    while len(data) < count:
        block = sock.recv(count - len(data))
        if not block:
            raise EOFError("Host closed the stream")
        data.extend(block)
    return bytes(data)


def send(sock, kind, body=b"", session=0, sequence=1, pts=0):
    sock.sendall(HEADER.pack(b"ADI1", 1, kind, len(body), 0, session, sequence, 1, pts) + body)


def receive(sock):
    magic, version, kind, size, reserved, session, sequence, generation, pts = HEADER.unpack(read(sock, HEADER.size))
    assert (magic, version, reserved, generation) == (b"ADI1", 1, 0, 1)
    assert size <= 16 * 1024 * 1024
    return kind, session, sequence, pts, read(sock, size)


def video(sock, token, wifi):
    send(sock, 1, token + struct.pack("<IIII", 640, 480, 2, 60), pts=3)
    kind, session, sequence, _, config = receive(sock)
    assert kind == 6, (kind, config[:1024])
    assert session and sequence == 1
    codec, width, height, fps, csd_size = struct.unpack("<IIIII", config[:20])
    assert (codec, width, height, fps) == (1, 320, 240, 60)
    assert csd_size > 0 and config[20:23] == b"\x00\x00\x00"
    if wifi:
        assert config[20 + csd_size:] == struct.pack("<I", 2)
        send(sock, 9, struct.pack("<III", 59000, 10, 17), session)
    elif WAYLAND:
        assert config[20 + csd_size:] == struct.pack("<I", 1), config[-16:]
    else:
        assert len(config) == 20 + csd_size
    last_pts = -1
    for expected in range(2, 8):
        kind, frame_session, sequence, pts, frame = receive(sock)
        assert (kind, frame_session, sequence) == (7, session, expected)
        assert pts > last_pts and frame.startswith((b"\x00\x00\x01", b"\x00\x00\x00\x01"))
        last_pts = pts
    return session


def current_receiver(sock, token, wifi):
    # Android build 24 requests 75%, an Adaptive presentation clock and Custom quality.
    hello = (1 | 4 | 32 | 128 | 256 | 512 | (24 << 16) | (1 << 32) | (1 << 33) |
             (4 << 34) | (6 << 37) | (1 << 40) | (15 << 41) | (21 << 48) | (1 << 55) | (255 << 56))
    if wifi:
        hello |= 2
    send(sock, 1, token + struct.pack("<IIII", 640, 480, 75, 60), pts=hello)
    kind, session, sequence, _, config = receive(sock)
    assert (kind, sequence) == (6, 1), config[:80]
    codec, width, height, fps, csd_size = struct.unpack("<IIIII", config[:20])
    assert (codec, width, height, fps) == (1, 480, 360, 60)
    flags, *controls = struct.unpack("<I8B", config[20 + csd_size:])
    touch_flags = (1 | 1024 | 4096) if WAYLAND else 0
    assert flags == (4 | 32 | 64 | 128 | 512 | 2048 | touch_flags | (2 if wifi else 0)), flags
    assert controls == [0, 5, 1, 15, 21, 90, 120, 120], controls
    # Pipeline-aware peers should not receive video until the decoder is ready.
    sock.settimeout(0.08)
    try:
        assert not sock.recv(1), "premature HEVC data"
        raise AssertionError("connection closed during decoder setup")
    except TimeoutError:
        pass
    finally:
        sock.settimeout(4)
    send(sock, 2, session=session)
    touch_replies = []
    frames = 0
    start = time.monotonic()
    while time.monotonic() - start < 6:
        kind, owner, next_sequence, pts, payload = receive(sock)
        assert owner == session and next_sequence == sequence + 1
        sequence = next_sequence
        if kind == 2 and WAYLAND:
            touch_replies.append((pts, payload))
            assert len(touch_replies) <= 3 and pts == len(touch_replies)
            send(sock, 4, session=session, sequence=pts * 2, pts=pts)
            if pts <= 2:
                send(sock, 2, bytes([2 if pts == 1 else 3]), session, sequence=pts * 2 + 1)
            continue
        if kind == 9:
            if WAYLAND:
                assert touch_replies == [(1, b"\x03"), (2, b"\x02"), (3, b"\x03")], touch_replies
                print("GNOME pointer pause, resume and revision acknowledgements passed")
            sent, captured, encode, transmit, throughput, dropped, encoder = struct.unpack("<7I", payload)
            assert frames and sent and captured and throughput and not pts and encoder == 0
            return
        assert kind == 7 and payload
        frames += 1
        if frames == 4:
            data = struct.pack("<8IQ16I", 60000, 2, 17, 16667, 17000, 0, 5000, 3, pts, 10,
                               2000, 3000, 6000, 10000, 17000, 4000, 1, 5000, 0, 0, 1000000, 100, 0, 0, 0)
            send(sock, 9, data, session)
    raise AssertionError("Android overlay did not receive host statistics")


def wait_for_stop(sock):
    send(sock, 11, sequence=2)
    while True:
        if receive(sock)[0] == 11:
            return


def wifi_client(key, certificate, version):
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    context.check_hostname = False
    context.verify_mode = ssl.CERT_NONE
    context.minimum_version = context.maximum_version = version
    peer = context.wrap_socket(connect(27184), server_hostname="addiDisplay")
    assert hashlib.sha256(peer.getpeercert(True)).digest() == certificate
    request = b"ADW1" + key + struct.pack("<H", len(MODEL))
    peer.sendall(request + MODEL[:1])
    peer.sendall(MODEL[1:])
    return peer


def check_adaptive(peer, session, work):
    # At 320x240 and 60 FPS Auto starts at 9 Mbps. Keep receiving a single
    # session while the receiver reports a congested link and then recovers.
    def drain(seconds):
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            kind, owner, _, _, payload = receive(peer)
            assert kind == 7 and owner == session and payload

    def target(mbps):
        marker = f"Mbps, target {mbps} Mbps"
        for _ in range(15):
            if marker in (work / "host.log").read_text():
                return
            drain(0.1)
        raise AssertionError(f"Missing adaptive encoder target of {mbps} Mbps")

    drain(1.1)
    target(9)
    for seq in range(2, 10):
        report = (35000, 140, 160) if seq < 4 else (60000, 10, 17)
        send(peer, 9, struct.pack("<III", *report), session, sequence=seq)
        drain(1)
        if seq == 3:
            target(6)
    target(7)
    print("Wi-Fi Auto reduced the bitrate under congestion and recovered in the same session")


def check_wifi(work):
    with host(work, "wifi"):
        address = (LOOPBACK, 27185)
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as discovery:
            discovery.settimeout(0.2)

            def discover():
                discovery.sendto(b"ADDI_WIFI_DISCOVER_V1", address)
                try:
                    return json.loads(discovery.recv(2048))
                except TimeoutError:
                    return None

            identity = eventually(discover, "Wi-Fi discovery did not respond")
            assert identity["service"] == "addiDisplay" and identity["version"] == 1 and identity["port"] == 27184
            path = next(work.rglob("wifi-identity.json"))
            assert stat.S_IMODE(path.stat().st_mode) == 0o600
            saved = json.loads(path.read_text())
            assert identity["id"] == saved["id"] and len(saved["id"]) == 32
            certificate = saved["certificate"].split("-----END CERTIFICATE-----")[0] + "-----END CERTIFICATE-----"
            pin = hashlib.sha256(ssl.PEM_cert_to_DER_cert(certificate)).digest()
            key = bytes.fromhex(saved["key"])
            assert len(key) == 32
            discovery.sendto(b"ADDI_WIFI_DISCOVER_V1 trailing text", address)
            try:
                discovery.recv(2048)
            except TimeoutError:
                pass
            else:
                raise AssertionError("Discovery accepted an invalid request")

        with wifi_client(bytes(32), pin, ssl.TLSVersion.TLSv1_2) as rejected:
            assert read(rejected, 1) == b"\x02"
        with wifi_client(key, pin, ssl.TLSVersion.TLSv1_2) as peer:
            ready, token, divisor, fps = struct.unpack("<B32sII", read(peer, 41))
            assert ready == 0 and (divisor, fps) == (2, 60)
            session = video(peer, token, wifi=True)
            with wifi_client(key, pin, ssl.TLSVersion.TLSv1_3) as busy:
                assert read(busy, 1) == b"\x01"
            if "--adaptive" in sys.argv[2:]:
                check_adaptive(peer, session, work)
            wait_for_stop(peer)

        def reconnect():
            with wifi_client(key, pin, ssl.TLSVersion.TLSv1_3) as peer:
                if read(peer, 1) == b"\x01":
                    return False
                assert read(peer, 40) == token + struct.pack("<II", 2, 60)
                current_receiver(peer, token, wifi=True)
                wait_for_stop(peer)
                return True

        eventually(reconnect, "Wi-Fi did not accept a reconnect")
    with host(work, "wifi"):
        eventually(lambda: json.loads(path.read_text()) == saved and try_connect(27184), "Wi-Fi identity was not reused")
        with wifi_client(key, pin, ssl.TLSVersion.TLSv1_3) as peer:
            assert read(peer, 1) == b"\x00" and read(peer, 40)[:32] != token
    print("Wi-Fi discovery, TLS 1.2/1.3, credential persistence, auth, busy, HEVC, feedback and reconnect passed")


def try_connect(port):
    with connect(port):
        return True


def check_usb(work):
    peer, device = socket.socketpair()
    with peer, device:
        peer.settimeout(8)
        with host(work, "usb", ADDI_FAKE_USB_SOCKET=str(device.fileno())):
            for trial in range(2):
                kind, session, sequence, _, prelude = receive(peer)
                assert (kind, session, sequence) == (1, 0, 0)
                assert len(prelude) == 40 and struct.unpack("<II", prelude[32:]) == (2, 60)
                token = prelude[:32]
                if trial == 0:
                    previous = video(peer, token, wifi=False)
                else:
                    # The new host may see late feedback, mode and stop packets
                    # from Android's previous session before its new HELLO.
                    send(peer, 9, bytes(104), previous)
                    send(peer, 2, b"\x03", previous, sequence=2)
                    send(peer, 11, sequence=2)
                    current_receiver(peer, token, wifi=False)
                wait_for_stop(peer)
        print("Simulated USB switch, fragmented frames, stop, stale controls and reconnect passed")


def benchmark_session(peer, token, trial):
    # Advertise just the 60 FPS panel rate. Compare the active quality with
    # Low Bandwidth, then confirm the dashboard restores the original profile.
    flags = (4 | 32 | 128 | 256 | 512 | (24 << 16) | (1 << 33) | (4 << 56))
    send(peer, 1, token + struct.pack("<IIII", 640, 480, 2, 60), pts=flags)
    kind, session, sequence, _, payload = receive(peer)
    assert kind == 6 and sequence == 1
    config, preset, quality, *_ = struct.unpack("<I8B", payload[-12:])
    assert bool(config & 256) == (trial in (1, 2)), (config, trial)
    assert quality == (1 if trial == 2 else 0) and preset == 0
    send(peer, 2, session=session)
    reports = 0
    future = time.monotonic() + 1
    while reports < 12:
        kind, owner, _, pts, _ = receive(peer)
        if kind == 11:
            assert reports >= (8 if trial in (1, 2) else 1), (trial, reports)
            return
        assert owner == session and kind in (7, 9)
        if kind == 7 and time.monotonic() >= future:
            reports += 1
            future += 1
            # The first benchmark candidate has poor delivery. The lighter
            # mode should be recommended without automatically saving it.
            rate = 35000 if trial == 1 else 60000
            data = struct.pack("<8IQ16I", rate, 1, 17, 16667, 17000, 0, 5000, 0,
                               max(0, pts - 20000), 10, 2000, 3000, 6000, 10000, 17000, 4000, 1,
                               5000, 0, 0, 1000000, 100, 0, 0, 0)
            send(peer, 9, data, session, sequence=reports)
    raise AssertionError("Benchmark did not advance")


def check_adb(work):
    fake = work / "adb"
    fake.write_text('''#!/usr/bin/env python3
import json, os, sys
args = sys.argv[1:]
with open(os.environ["ADDI_FAKE_ADB_LOG"], "a") as log:
    print(json.dumps(args), file=log)
if args == ["devices", "-l"]:
    print("List of devices attached\\nother device model:Other\\nchosen device model:Test_Android")
elif args[2:] == ["shell", "pm", "list", "packages", "dev.addidisplay"]:
    print("package:dev.addidisplay")
''')
    fake.chmod(0o700)
    log = work / "adb.jsonl"

    def commands():
        return [json.loads(line) for line in log.read_text().splitlines()]

    environment = {"PATH": str(work) + os.pathsep + os.environ["PATH"], "ADDI_FAKE_ADB_LOG": str(log)}
    if "--benchmark" in sys.argv[2:]:
        with host(work, "adb", ADDI_TEST_BENCHMARK="1", **environment) as process:
            for trial in range(4):
                def launched():
                    launches = [args for args in commands() if args[2:5] == ["shell", "am", "start"]]
                    return launches[trial] if len(launches) > trial else None
                launch = eventually(launched, "Missing benchmark launch")
                assert ("temporaryMode" in launch) == (trial in (1, 2)), (trial, launch[10:])
                with connect(27183) as peer:
                    benchmark_session(peer, launch[9].encode(), trial)
            assert process.wait(8) == 0
        print("Qt benchmark compared two temporary modes, recommended a stable profile and restored ADB")
        return
    with host(work, "adb", **environment):
        launch = eventually(lambda: next((args for args in commands() if args[2:5] == ["shell", "am", "start"]), None),
                            "ADB did not launch Android")
        assert launch[:8] == ["-s", "chosen", "shell", "am", "start", "-n", "dev.addidisplay/.MainActivity", "--es"]
        assert launch[10:] == ["--es", "resolution", "half", "--ei", "fps", "60"]
        token = launch[9].encode()
        assert len(token) == 32
        assert ["-s", "chosen", "reverse", "--no-rebind", "tcp:27183", "tcp:27183"] in commands()
        with connect(27183) as peer:
            send(peer, 1, bytes(32) + struct.pack("<IIII", 640, 480, 2, 60))
            assert peer.recv(1) == b""
        with connect(27183) as peer:
            first = video(peer, token, wifi=False)
            wait_for_stop(peer)
        with connect(27183) as peer:
            assert video(peer, token, wifi=False) != first
            wait_for_stop(peer)
        with connect(27183) as peer:
            current_receiver(peer, token, wifi=False)
            wait_for_stop(peer)
    assert ["-s", "chosen", "reverse", "--remove", "tcp:27183"] in commands()
    assert not any(args[:2] == ["-s", "other"] for args in commands())
    print("ADB selection, reverse setup/cleanup, token validation, HEVC, reconnect and Android 0.8.1 metrics passed")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="addi-linux-test-") as directory:
        if "--usb" in sys.argv[2:]:
            check_usb(Path(directory))
            sys.exit(0)
        if not WAYLAND and "--benchmark" not in sys.argv[2:]:
            check_wifi(Path(directory))
        check_adb(Path(directory))
