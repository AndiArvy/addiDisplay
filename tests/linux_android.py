# SPDX-FileCopyrightText: 2026 AndiArvy
# SPDX-License-Identifier: GPL-3.0-only

"""Test the Android install dialog against an isolated ADB command double."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def fake_adb():
    args = sys.argv[1:]
    case = os.environ["ADDI_INSTALL_CASE"]
    log = Path(os.environ["ADDI_FAKE_ADB_LOG"])
    with log.open("a") as events:
        print(json.dumps(args), file=events)
    if args == ["devices", "-l"]:
        print("List of devices attached\nlocked unauthorized")
        if case != "unauthorized":
            print("other device model:Phone\nchosen device model:My_Tablet")
    elif args == ["-s", "chosen", "shell", "dumpsys", "package", "dev.addidisplay"]:
        installed = '"install"' in log.read_text()
        build = int(os.environ["ADDI_TEST_BUILD"])
        if case == "newer":
            build += 1
        elif not installed or case == "unconfirmed":
            build -= 1
        print(f"  versionCode={build} minSdk=31")
    elif args[:4] == ["-s", "chosen", "install", "-r"]:
        assert len(args) == 5 and args[4] == os.environ["ADDI_TEST_APK"]
        if case == "signature":
            print("Failure [INSTALL_FAILED_UPDATE_INCOMPATIBLE]")
            sys.exit(1)
        print("Success")
    else:
        raise AssertionError(args)


def test(host, original):
    _, build, _ = Path("linux/android-release.txt").read_text().split()
    with tempfile.TemporaryDirectory(prefix="addi install ") as temp:
        work = Path(temp)
        adb = work / "adb"
        adb.write_text("#!/usr/bin/python3\n" + Path(__file__).read_text())
        adb.chmod(0o700)
        apk = work / "Android app.apk"
        apk.symlink_to(original)
        log = work / "calls.jsonl"
        for case in ("cancel", "unauthorized", "success", "signature", "newer", "unconfirmed", "damaged"):
            log.write_text("")
            if case == "damaged":
                apk.unlink()
                apk.write_bytes(b"corrupt")
            env = {**os.environ, "PATH": temp, "QT_QPA_PLATFORM": "offscreen", "ADDI_INSTALL_CASE": case,
                   "ADDI_FAKE_ADB_LOG": str(log), "ADDI_TEST_APK": str(apk), "ADDI_TEST_BUILD": build}
            subprocess.run([host, "--test-install", apk], check=True, env=env, timeout=20)
            events = [json.loads(line) for line in log.read_text().splitlines()]
            assert events[0] == ["devices", "-l"]
            assert all(args[:2] == ["-s", "chosen"] for args in events[1:])
            assert sum("install" in args for args in events) == (case in ("success", "signature", "unconfirmed"))
            if case in ("cancel", "unauthorized", "damaged"):
                assert len(events) == 1
    print("Android installer selection, cancellation, digest, update, version and failure checks passed")


if __name__ == "__main__":
    if Path(sys.argv[0]).name == "adb":
        fake_adb()
    else:
        test(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(strict=True))
