"""Collect direct USB Accessory test-pattern runs or summarize saved Windows logs."""
import argparse
from collections import Counter
import json
from pathlib import Path
import re
import secrets
from statistics import median
import subprocess
import time


HOST = Path(__file__).resolve().parents[1] / "out/build/Release/addi-host.exe"
PRESETS = ("balanced", "fast", "smooth", "adaptive")
STARTUP = 7
TIMES = ("host_startup_us", "config_us", "decoder_start_us", "decoder_wait_us",
         "first_video_us", "first_render_us")


def fields(line):
    result = {}
    for key, value in re.findall(r"\b(\w+)=([\w.+-]+)", line):
        if re.fullmatch(r"-?\d+", value):
            result[key] = int(value)
        elif re.fullmatch(r"-?\d+(?:\.\d+)?(?:[eE][+-]?\d+)?", value):
            result[key] = float(value)
        else:
            result[key] = value
    return result


def read_sessions(path, transport="usb"):
    data = path.read_bytes()
    encoding = "utf-16" if data.startswith((b"\xff\xfe", b"\xfe\xff")) else "utf-8-sig"
    source = session = metrics = None
    native = {}
    sessions = []
    waiting = False
    usb_start = {}
    switch_timeout = False
    for raw in data.decode(encoding, errors="replace").splitlines():
        line = re.sub(r"^\d{4}-\d\d-\d\d \d\d:\d\d:\d\d ", "", raw)
        if line.startswith("Listening on "):
            listener = "Listening on native USB accessory;" if transport == "usb" else "Listening on loopback:"
            source = line.partition("source=")[2] if line.startswith(listener) else None
            session = metrics = None
            native = {}
            if source:
                usb_start = {}
                waiting = switch_timeout = False
        if not source:
            continue
        if transport == "usb":
            if line.startswith("AOA start request 53 completed"):
                usb_start = {"request_53": "completed"}
            elif line.startswith("AOA start request 53 unconfirmed"):
                usb_start = {"request_53": "unconfirmed"}
            elif line.startswith("USB accessory switch timed out"):
                switch_timeout = True
            elif line.startswith("USB accessory enumerated:"):
                usb_start["enumeration_ms"] = fields(line).get("after_start_ms")
            elif line.startswith("USB accessory ready:"):
                waiting = True
                usb_start.setdefault("interface", "switched" if "switched" in line else "existing")
            elif line.startswith("USB handshake:"):
                usb_start["handshake_errors"] = usb_start.get("handshake_errors", 0) + 1
                if re.match(r"USB handshake: USB accessory write: Windows error 121\b", line):
                    usb_start["write_timeouts"] = usb_start.get("write_timeouts", 0) + 1
            elif line.startswith("USB Android HELLO:"):
                waiting = False
                usb_start["hello_ms"] = fields(line).get("after_ready_ms")
            elif line.startswith("USB first render feedback:") and session is not None:
                session.setdefault("usb_start", {})["render_feedback_ms"] = fields(line).get("after_hello_ms")
        if line.startswith("Waiting for Android USB accessory permission/connection"):
            waiting = True
        if line.startswith("Device: "):
            native = fields(line)
            # Receiver capabilities are not benchmark settings.
            native.pop("temporary_modes", None)
        connected = re.match(r"Connected: (\d+)x(\d+) @ (\d+) HEVC", line)
        if connected:
            width, height, fps = map(int, connected.groups())
            mode = dict(native, source=source, width=width, height=height, fps=fps)
            session = dict(log=path.name, settings=mode, feedback=[], host=[])
            if usb_start:
                session["usb_start"] = usb_start
                usb_start = {}
            sessions.append(session)
            metrics = None
        if session is None:
            continue
        if line.startswith("Encoder: "):
            mode.update(fields(line))
        elif line.startswith("frames="):
            session["host"].append(fields(line))
        elif line.startswith(("Display metrics: ", "Wi-Fi metrics: ")):
            if transport != "usb":
                mode["transport"] = "wifi" if line.startswith("Wi-Fi") else "adb"
            metrics = fields(line)
        elif line.startswith("Presentation: "):
            row = {**(metrics or {}), **fields(line)}
            metrics = None
            if not {"latency", "p99_us", "drops"} <= row.keys():
                raise ValueError(f"{path}: incomplete presentation report")
            if mode.setdefault("latency", row["latency"]) != row["latency"]:
                raise ValueError(f"{path}: latency changed within a session")
            rows = session["feedback"]
            for key, delta in (("drops", "android_drops"), ("missed", "new_missed"),
                               ("resets", "new_resets"), ("catchup_drops", "new_catchup_drops")):
                if key in row:
                    row.setdefault(delta, row[key] - (rows[-1].get(key, 0) if rows else 0))
            if "elapsed_us" in row and (not rows or "elapsed_us" in rows[-1]):
                row["interval_us"] = row["elapsed_us"] - (rows[-1]["elapsed_us"] if rows else 0)
            rows.append(row)
    if transport != "usb":
        sessions = [s for s in sessions if s["settings"].get("transport") == transport]
        if not sessions:
            raise ValueError(f"{path}: no {transport} session with receiver feedback")
    if not sessions:
        if switch_timeout:
            raise ValueError(f"{path}: Windows did not detect the accessory. Reconnect the data cable "
                             "and select File transfer on Android.")
        if "hello_ms" in usb_start:
            raise ValueError(f"{path}: Android responded but video did not start. Check the host and encoder logs.")
        if waiting:
            raise ValueError(f"{path}: Android did not connect. Unlock the tablet, open addiDisplay "
                             "in USB mode and accept the accessory prompt if shown. Retry in a new output directory.")
        raise ValueError(f"{path}: no USB Accessory session with a listener and a connection")
    return sessions


def idle(row):
    return row.get("idle") == 1 or row.get("cause") in ("idle", "static")


def steady_delivery(rows, fps):
    period = 1_000_000 / fps
    for end in range(3, len(rows) + 1):
        window = rows[end-3:end]
        trips = [r.get("render_roundtrip_us", 0) for r in window]
        if min(trips) <= 0 or max(trips) - min(trips) > period:
            continue
        if all(not idle(r) and 750_000 <= r.get("interval_us", 1_000_000) <= 1_500_000
               and abs(r.get("rendered_millifps", 0) - fps*1000) <= fps*50
               and 0 < r["p99_us"] <= period*1.5 and not r["android_drops"]
               and not r.get("host_drops") and not r.get("new_missed")
               and r.get("cause") not in ("backlog", "uneven") for r in window):
            return dict(confirmed_report=end, elapsed_us=window[-1].get("elapsed_us"))
    return None


def summarize(rows):
    summary = {"reports": len(rows), "causes": dict(Counter(r["cause"] for r in rows if "cause" in r))}
    rendered = [r["rendered_millifps"] for r in rows if "rendered_millifps" in r]
    if rendered:
        summary["zero_render_reports"] = rendered.count(0)
        summary["min_rendered_millifps"] = min(rendered)
    for key in ("rendered_millifps", "sent_millifps", "fresh_millifps", "repeated_millifps", "encode_us", "send_us",
                "decode_to_render_us", "render_roundtrip_us", "lead_us", "battery_ua",
                "copy_us", "submit_us", "output_queue_us", "completion_wait_us", "frame_bytes",
                "recent_capture_fps", "recent_fps", "repeated_fps", "recent_mbps", "encode_ms", "copy_ms", "send_ms"):
        values = [r[key] for r in rows if key in r and r[key] != -2147483648
                  and (key not in ("decode_to_render_us", "render_roundtrip_us") or r[key] > 0)]
        if values:
            summary["median_" + key] = round(median(values), 6)
            if key == "render_roundtrip_us":
                summary["min_" + key] = min(values)
                summary["max_" + key] = max(values)
    for key in ("p95_us", "p99_us", "max_gap_us", "arrival_ms", "queue_frames", "queue_age_us",
                "input_wait_us", "encoder_frames", "capture_age_us", "thermal", "peak_encode_us", "peak_send_us",
                "peak_copy_us", "peak_output_queue_us", "peak_frame_bytes"):
        values = [r[key] for r in rows if key in r and r[key] >= 0
                  and (key not in ("p95_us", "p99_us", "max_gap_us") or r[key] > 0)]
        if values:
            summary[key if key.startswith(("max_", "peak_")) else "max_" + key] = max(values)
            if key == "thermal":
                summary["first_thermal"], summary["last_thermal"] = values[0], values[-1]
    for key in ("host_drops", "android_drops", "new_missed", "new_resets", "new_catchup_drops", "capture_retries"):
        if rows and all(key in r for r in rows):
            summary[key] = sum(r[key] for r in rows)
    return summary


def summarize_session(session):
    rows, host = session["feedback"], session["host"]
    later = rows[STARTUP:]
    active = [r for r in later if not idle(r) and r.get("cause") != "startup"]
    result = dict(log=session["log"], settings=session["settings"], reports=len(rows),
                  render_observed=any(r.get("rendered_millifps", 0) > 0 for r in rows),
                  first_seven=rows[:STARTUP], startup=summarize(rows[:STARTUP]),
                  steady=steady_delivery(rows, session["settings"]["fps"]),
                  after_startup=summarize(active), idle_or_static=summarize([r for r in later if idle(r)]),
                  host_intervals=summarize(host))
    if "usb_start" in session:
        result["usb_start"] = session["usb_start"]
    if rows and "elapsed_us" in rows[-1]:
        longest = duration = 0
        for row in later:
            gap = row.get("interval_us", 0)
            if (idle(row) or row.get("cause") == "startup" or not 750_000 <= gap <= 1_500_000
                    or not row.get("rendered_millifps") or not row.get("fresh_millifps")):
                duration = 0
            else:
                duration += gap
                longest = max(longest, duration)
        result["longest_active_feedback_s"] = longest / 1_000_000
    for key in TIMES:
        for row in rows:
            if row.get(key, 0) > 0:
                result[key] = row[key]
                break
    if rows:
        for key in ("elapsed_us", "missed", "resets", "catchup_drops", "drops"):
            if key in rows[-1]:
                result[key] = rows[-1][key]
    if host:
        for key in ("sample_s", "frames", "dropped_raw"):
            if key in host[-1]:
                result["last_host_" + key] = host[-1][key]
    return result


def compare(current, baseline):
    """Compare per-trial measurements to matching baseline medians."""
    matches = [r for r in baseline if r["settings"] == current["settings"]]
    result = {"matching_trials": len(matches)}
    for key in TIMES:
        values = [r[key] for r in matches if key in r]
        if values and key in current:
            result[key] = current[key] - median(values)
    for phase in ("startup", "after_startup"):
        delta = {}
        for key in ("max_p99_us", "max_render_roundtrip_us", "median_render_roundtrip_us",
                    "median_rendered_millifps", "median_decode_to_render_us", "median_encode_us",
                    "median_output_queue_us", "median_completion_wait_us", "median_send_us"):
            values = [r[phase][key] for r in matches if key in r[phase]]
            if values and key in current[phase]:
                delta[key] = current[phase][key] - median(values)
        result[phase] = delta
    return result


def report(paths, baseline=None, transport="usb"):
    trials = [summarize_session(s) for path in paths for s in read_sessions(path, transport)]
    result = {"trials": trials}
    if baseline:
        result["baseline"] = [summarize_session(s) for path in baseline for s in read_sessions(path, transport)]
        for trial in trials:
            trial["delta_from_baseline"] = compare(trial, result["baseline"])
    return result


def run_trials(args):
    args.out.mkdir(parents=True, exist_ok=True)
    logs = []
    previous = None
    for index in range(1, args.repeat + 1):
        devices = json.loads(subprocess.check_output([args.host, "--usb-list"], timeout=15))
        if len(devices) != 1:
            raise ValueError("Connect exactly one device with the addiDisplay USB driver")
        device = devices[0]
        # The startup interface and product name can change on entering accessory mode.
        if previous and previous["Path"] != device["Path"] and (previous["Accessory"] or not device["Accessory"]):
            raise ValueError("USB device changed between trials")
        previous = device
        log = args.out / f"trial-{index:02}.log"
        command = [args.host, "--usb", "--usb-auto", "--usb-path", device["Path"],
                   "--token", secrets.token_hex(16), "--test-pattern", "--seconds", str(args.seconds),
                   "--resolution", args.resolution, "--fps", str(args.fps),
                   "--encoder", args.encoder, "--latency", args.latency]
        if args.target_mbps is not None:
            command.extend(["--streaming-quality", "custom", "--target-mbps", str(args.target_mbps)])
        print(f"Trial {index}/{args.repeat} recording {log}", flush=True)
        with log.open("xb") as stream:
            try:
                process = subprocess.run(command, stdout=stream, stderr=subprocess.STDOUT,
                                         timeout=args.seconds + 45)
            except subprocess.TimeoutExpired:
                raise ValueError(f"Host timed out. Inspect {log}") from None
        if process.returncode:
            data = log.read_bytes()
            if b"Open USB interface: Windows error 5" in data:
                raise ValueError(f"Windows denied USB access. Close other controllers and check "
                                 f"USB driver access before retrying. Inspect {log}")
            if b"USB accessory switch timed out" in data:
                raise ValueError(f"Windows did not detect the accessory. Reconnect the data cable "
                                 f"and select File transfer on Android. Inspect {log}")
            raise ValueError(f"Host exited with {process.returncode}. Inspect {log}")
        sessions = read_sessions(log)
        if len(sessions) != 1 or len(sessions[0]["feedback"]) < STARTUP:
            raise ValueError(f"Interrupted stream or fewer than seven reports. Inspect {log}")
        mode = sessions[0]["settings"]
        divisor = 2 if args.resolution == "half" else 1
        if (mode["fps"] != args.fps or mode["latency"] != PRESETS.index(args.latency)
                or (args.target_mbps is not None and mode.get("bitrate_mbps") != args.target_mbps)
                or any(mode[k] != (mode["native_" + k] // divisor & ~1) for k in ("width", "height"))):
            raise ValueError(f"Receiver did not use requested settings. Check local overrides and {log}")
        logs.append(log)
        if index < args.repeat:
            time.sleep(2)
    return logs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    run = commands.add_parser("run", help="Record a synthetic stream using the Windows host")
    run.add_argument("--host", type=Path, default=HOST)
    run.add_argument("--out", type=Path, required=True)
    run.add_argument("--seconds", type=int, default=20, help="Total host lifetime including connection setup")
    run.add_argument("--repeat", type=int, default=1)
    run.add_argument("--resolution", choices=("native", "half"), default="native")
    run.add_argument("--fps", type=int, choices=(30, 40, 45, 60, 72, 90, 120, 144, 165), default=60)
    run.add_argument("--target-mbps", type=int, choices=range(3, 121), metavar="3..120",
                     help="Fix the Custom bitrate target across trials")
    run.add_argument("--encoder", choices=("auto", "nvenc-p1", "nvenc-p3", "intel", "amd"), default="nvenc-p3")
    run.add_argument("--latency", choices=PRESETS, default="adaptive")
    saved = commands.add_parser("report", help="Analyze existing Windows logs without a device")
    saved.add_argument("--transport", choices=("usb", "adb", "wifi"), default="usb")
    saved.add_argument("logs", nargs="+", type=Path)
    saved.add_argument("--output", type=Path)
    for command in (run, saved):
        command.add_argument("--baseline", type=Path, action="append", help="Repeat for each control log")
    args = parser.parse_args()
    try:
        if args.action == "run":
            if args.seconds < 10 or args.repeat < 1:
                parser.error("Use at least 10 seconds per trial and at least one trial")
            args.logs = run_trials(args)
            args.output = args.out / "summary.json"
        data = report(args.logs, args.baseline, getattr(args, "transport", "usb"))
        result = json.dumps(data, indent=2)
        if args.output:
            args.output.parent.mkdir(parents=True, exist_ok=True)
            with args.output.open("x", encoding="utf-8") as stream:
                stream.write(result + "\n")
            print(args.output)
        else:
            print(result)
        if args.action == "run" and not all(t["render_observed"] for t in data["trials"]):
            parser.error("No render callbacks in at least one trial. See the saved report.")
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
