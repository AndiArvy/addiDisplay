import json
from pathlib import Path
import subprocess
from types import SimpleNamespace
import unittest
from unittest.mock import patch
from uuid import uuid4

from tools import usb_performance as usb


HEADER = """Listening on native USB accessory; source=TEST PATTERN
Device: native_width=3200 native_height=2136
Connected: 3200x2136 @ 60 HEVC
Encoder: backend=NVENC slots=4 preset=P3 quality=balanced bitrate_mbps=40
"""


def sample(*, rtt=75000, detail=""):
    return ("Display metrics: rendered_millifps=60000 bitrate_mbps=40\n"
            f"Presentation: p95_us=16666 p99_us=16666 drops=10 lead_us=21444 latency=3 "
            f"render_roundtrip_us={rtt} {detail}\n")


def synthetic(rows=10):
    return HEADER + sample() * rows


class UsbTest(unittest.TestCase):
    def setUp(self):
        self.root = Path("out/tests") / f"usb-{uuid4().hex}"
        self.root.mkdir(parents=True)

    def tearDown(self):
        for log in self.root.glob("*.log"):
            log.unlink()
        self.root.rmdir()

    def log(self, data, name="session.log", encoding="utf-8"):
        path = self.root / name
        path.write_text(data, encoding=encoding)
        return path

    def test_legacy_timestamps_and_reconnects(self):
        data = synthetic() + "frames=604 recent_capture_fps=59.82 dropped_raw=20 sample_s=10.05\n" + synthetic(2)
        log = self.log("".join("2026-12-17 13:20:45 " + s for s in data.splitlines(True)), encoding="utf-16")
        first, second = usb.report([log])["trials"]
        self.assertEqual(first["after_startup"]["reports"], 3)
        self.assertEqual(first["steady"], dict(confirmed_report=4, elapsed_us=None))
        self.assertEqual(first["startup"]["android_drops"], 10)
        self.assertEqual(first["after_startup"]["android_drops"], 0)
        self.assertEqual(first["last_host_dropped_raw"], 20)
        self.assertEqual(first["host_intervals"]["median_recent_capture_fps"], 59.82)
        self.assertNotIn("first_render_us", first)
        self.assertIsNone(second["steady"])
        self.assertEqual(second["startup"]["android_drops"], 10)

    def test_usb_start_tracks_switch_and_handshake_retries_separately(self):
        listener, rest = HEADER.split("\n", 1)
        data = listener + """
AOA start request 53 unconfirmed: Windows error 31
USB accessory enumerated: after_start_ms=1200
USB accessory ready: switched interface
USB handshake: USB accessory write: Windows error 121
Waiting for Android USB accessory permission/connection...
USB accessory ready: existing interface
USB Android HELLO: after_ready_ms=17000
""" + rest + "USB first render feedback: after_hello_ms=1190 first_render_us=23000\n" + sample()
        data += "USB Android HELLO: after_ready_ms=22\n" + rest + sample()
        first, second = usb.report([self.log(data)])["trials"]
        self.assertEqual(first["usb_start"], dict(interface="switched", request_53="unconfirmed",
                                                   enumeration_ms=1200, handshake_errors=1, write_timeouts=1,
                                                   hello_ms=17000, render_feedback_ms=1190))
        self.assertEqual(second["usb_start"], {"hello_ms": 22})
        self.assertEqual(first["settings"], second["settings"])

    def test_usb_write_timeouts_are_scoped_to_the_next_session(self):
        listener, rest = HEADER.split("\n", 1)
        timeout = "USB handshake: USB accessory write: Windows error 121\n"
        data = listener + "\n" + timeout + timeout + "USB handshake: USB accessory read: Windows error 121\n"
        data += "USB handshake: USB accessory write: Windows error 1210\n"
        data += "USB Android HELLO: after_ready_ms=2900\n" + rest + sample()
        data += "Session: USB accessory write: Windows error 121\n"
        data += "USB Android HELLO: after_ready_ms=17\n" + rest + sample()
        first, second = usb.report([self.log(data)])["trials"]
        self.assertEqual(first["usb_start"], dict(handshake_errors=4, write_timeouts=2, hello_ms=2900))
        self.assertEqual(second["usb_start"], dict(hello_ms=17))

    def test_last_usb_attempt_determines_startup_guidance(self):
        listener = HEADER.splitlines()[0] + "\n"
        switched = listener + "USB accessory switch timed out. Windows did not list a new accessory.\n"
        ready = listener + "USB accessory ready: existing interface\n"
        with self.assertRaisesRegex(ValueError, "File transfer"):
            usb.report([self.log(ready + switched)])
        with self.assertRaisesRegex(ValueError, "Unlock the tablet"):
            usb.report([self.log(switched + ready)])
        with self.assertRaisesRegex(ValueError, "Android responded"):
            usb.report([self.log(ready + "USB Android HELLO: after_ready_ms=15\n")])

    def test_pipeline_with_idle_periods_and_feedback_gap(self):
        data = HEADER
        for i, cause in enumerate(["startup"] + ["ok"] * 7 + ["idle", "static", "unknown", "transport"], 1):
            elapsed = (i + (2 if i > 10 else 0)) * 1_000_000
            sensors = "thermal=2 battery_ua=-123400" if i >= 8 else "thermal=-1 battery_ua=-2147483648"
            data += sample(rtt=120000 if cause == "idle" else 85400,
                           detail=f"elapsed_us={elapsed} cause={cause} first_render_us=173200 fresh_millifps=60000 "
                                  f"missed={i} queue_age_us=9200 host_drops={int(i == 1)} {sensors}")
        trial = usb.report([self.log(data)])["trials"][0]
        self.assertEqual(len(trial["first_seven"]), 7)
        self.assertIsNone(trial["steady"])  # Each report contains a new long interval.
        self.assertEqual(trial["first_render_us"], 173200)
        self.assertNotIn("max_thermal", trial["startup"])
        self.assertNotIn("median_battery_ua", trial["startup"])
        self.assertEqual(trial["after_startup"]["median_battery_ua"], -123400)
        self.assertEqual(trial["after_startup"]["max_thermal"], 2)
        self.assertEqual(trial["after_startup"]["max_queue_age_us"], 9200)
        self.assertEqual(trial["after_startup"]["max_render_roundtrip_us"], 85400)
        self.assertEqual(trial["after_startup"]["new_missed"], 3)
        self.assertEqual(trial["idle_or_static"]["reports"], 2)
        self.assertEqual(trial["longest_active_feedback_s"], 1)

    def test_no_steady_during_drain_or_missing_rtt(self):
        data = HEADER + "".join(sample(rtt=rtt) for rtt in (215527, 200088, 181010, 159000, 0))
        trial = usb.report([self.log(data)])["trials"][0]
        self.assertIsNone(trial["steady"])
        self.assertEqual(trial["startup"]["min_render_roundtrip_us"], 159000)

    def test_steady_requires_recovery_from_backlog_and_gaps(self):
        data = HEADER + sample(detail="cause=startup missed=0")
        data += sample(detail="cause=backlog missed=0") * 3
        data += sample(detail="cause=uneven missed=6") + sample(detail="cause=ok missed=6") * 3
        trial = usb.report([self.log(data)])["trials"][0]
        self.assertEqual(trial["steady"]["confirmed_report"], 8)
        self.assertEqual(trial["startup"]["new_missed"], 6)
        self.assertEqual(trial["after_startup"]["new_missed"], 0)

    def test_permission_timeout_and_normal_disconnect(self):
        waiting = "Waiting for Android USB accessory permission/connection...\n"
        with self.assertRaisesRegex(ValueError, "accept the accessory prompt"):
            usb.read_sessions(self.log(HEADER.splitlines(True)[0] + waiting))
        self.assertEqual(len(usb.read_sessions(self.log(synthetic() + waiting))), 1)

    def test_no_callbacks_does_not_count_as_zero_latency(self):
        log = self.log(synthetic().replace("60000", "0").replace("75000", "0").replace("16666", "0"))
        trial = usb.report([log])["trials"][0]
        self.assertFalse(trial["render_observed"])
        self.assertEqual(trial["after_startup"]["zero_render_reports"], 3)
        self.assertNotIn("max_p99_us", trial["startup"])
        self.assertNotIn("median_render_roundtrip_us", trial["after_startup"])

    def test_gpu_copy_is_measured_separately_from_send(self):
        trace = HEADER + sample(detail="copy_us=14760 peak_copy_us=16420 send_us=1550 cause=copy")
        trace += "frames=197 copy_ms=14.76 send_ms=1.55\n"
        trial = usb.report([self.log(trace)])["trials"][0]
        self.assertEqual(trial["startup"]["median_copy_us"], 14760)
        self.assertEqual(trial["startup"]["peak_copy_us"], 16420)
        self.assertEqual(trial["startup"]["median_send_us"], 1550)
        self.assertEqual(trial["host_intervals"]["median_copy_ms"], 14.76)

    def test_nvenc_queue_and_frame_sizes(self):
        trace = HEADER + sample(detail="submit_us=400 output_queue_us=12200 peak_output_queue_us=15000 "
                                      "completion_wait_us=20 frame_bytes=76000 peak_frame_bytes=90000")
        trace += sample(detail="submit_us=600 output_queue_us=800 peak_output_queue_us=2500 "
                               "completion_wait_us=2000 frame_bytes=80000 peak_frame_bytes=110000")
        trace += "frames=198 recent_mbps=37.44\n"
        trial, = usb.report([self.log(trace)])["trials"]
        startup = trial["startup"]
        self.assertEqual(startup["median_submit_us"], 500)
        self.assertEqual(startup["median_output_queue_us"], 6500)
        self.assertEqual(startup["peak_output_queue_us"], 15000)
        self.assertEqual(startup["median_completion_wait_us"], 1010)
        self.assertEqual(startup["median_frame_bytes"], 78000)
        self.assertEqual(startup["peak_frame_bytes"], 110000)
        self.assertEqual(trial["host_intervals"]["median_recent_mbps"], 37.44)

    @patch.object(usb.subprocess, "check_output", return_value=b'[{"Path":"usb"}]')
    @patch.object(usb.subprocess, "run")
    def test_fixed_target_verified_against_encoder(self, launch, inventory):
        def run(command, **args):
            self.assertEqual(command[-4:], ["--streaming-quality", "custom", "--target-mbps", "78"])
            args["stdout"].write(synthetic().replace("@ 60", "@ 144").encode())
            return subprocess.CompletedProcess(command, 0)
        launch.side_effect = run
        args = SimpleNamespace(host="mock", seconds=20, out=self.root, repeat=1, resolution="native", fps=144,
                               encoder="nvenc-p3", latency="adaptive", target_mbps=78)
        with self.assertRaisesRegex(ValueError, "requested settings"):
            usb.run_trials(args)

    @patch.object(usb.subprocess, "check_output", return_value=b'[{"Path":"usb"}]')
    @patch.object(usb.subprocess, "run")
    def test_access_denied_explains_next_step(self, launch, inventory):
        def denied(command, **args):
            args["stdout"].write(b"Open USB interface: Windows error 5\n")
            return subprocess.CompletedProcess(command, 1)
        launch.side_effect = denied
        args = SimpleNamespace(host="mock", seconds=20, out=self.root, repeat=1, resolution="native", fps=60,
                               encoder="nvenc-p3", latency="adaptive", target_mbps=None)
        with self.assertRaisesRegex(ValueError, "Windows denied USB access"):
            usb.run_trials(args)

    def test_synthetic_half_hour_excludes_startup(self):
        header = HEADER.replace("@ 60", "@ 120")
        rows = "".join(sample(detail=f"elapsed_us={i*1_000_000} fresh_millifps=120000")
                       for i in range(1, 1808))
        rows = rows.replace("rendered_millifps=60000", "rendered_millifps=120000").replace("=16666 ", "=8333 ")
        trial = usb.report([self.log(header + rows)])["trials"][0]
        self.assertEqual(trial["longest_active_feedback_s"], 1800)
        self.assertEqual(trial["after_startup"]["reports"], 1800)

    def test_matched_baselines_only(self):
        baseline = self.log(synthetic(), "control.log")
        current = self.log(synthetic().replace("75000", "58000"))
        other = self.log(synthetic().replace("preset=P3", "preset=P1"), "alternate.log")
        a, b = usb.report([current, other], [baseline])["trials"]
        self.assertEqual(a["delta_from_baseline"]["startup"]["max_render_roundtrip_us"], -17000)
        self.assertEqual(b["delta_from_baseline"]["matching_trials"], 0)

    def test_preview4_transports_and_capability(self):
        adb = synthetic().replace("native USB accessory", "loopback:27183")
        wifi = adb.replace("Display metrics:", "Wi-Fi metrics:")
        log = self.log(synthetic() + adb + wifi)
        for transport in ("adb", "wifi"):
            trial, = usb.report([log], transport=transport)["trials"]
            self.assertEqual(trial["settings"]["transport"], transport)
            self.assertTrue(trial["render_observed"])
        new = self.log(synthetic().replace("Device: ", "Device: temporary_modes=1 "), "new.log")
        self.assertEqual(usb.report([new], [log])["trials"][0]["delta_from_baseline"]["matching_trials"], 1)

    def test_non_usb_logs_do_not_mix(self):
        different_listener = synthetic().replace("native USB accessory", "loopback:10000")
        with self.assertRaisesRegex(ValueError, "no USB Accessory"):
            usb.report([self.log(different_listener)])
        self.assertEqual(len(usb.report([self.log(synthetic() + different_listener)])["trials"]), 1)

    @patch.object(usb.time, "sleep")
    @patch.object(usb.subprocess, "run")
    @patch.object(usb.subprocess, "check_output")
    def test_runner_rechecks_interface_and_rejects_ambiguity(self, inventory, launch, sleep):
        def run(command, **args):
            args["stdout"].write(synthetic().encode())
            return subprocess.CompletedProcess(command, 0)

        launch.side_effect = run
        bootstrap = {"Path": "startup", "Accessory": False, "Name": "Test device"}
        accessory = {"Path": "accessory", "Accessory": True, "Name": "Android"}
        inventory.side_effect = [json.dumps([bootstrap]), json.dumps([accessory]), json.dumps([bootstrap, accessory])]
        args = SimpleNamespace(host="mock", seconds=20, out=self.root, repeat=2, resolution="native", fps=60,
                               encoder="nvenc-p3", latency="adaptive", target_mbps=None)
        logs = usb.run_trials(args)
        self.assertEqual(len(logs), 2)
        commands = [request.args[0] for request in launch.call_args_list]
        paths = [cmd[cmd.index("--usb-path")+1] for cmd in commands]
        self.assertEqual(paths, ["startup", "accessory"])
        tokens = {cmd[cmd.index("--token")+1] for cmd in commands}
        self.assertEqual(len(tokens), 2)
        for cmd in commands:
            self.assertIn("--usb", cmd)
            self.assertIn("--test-pattern", cmd)
        with self.assertRaisesRegex(ValueError, "exactly one device"):
            usb.run_trials(args)
        self.assertEqual(launch.call_count, 2)


if __name__ == "__main__":
    unittest.main()
