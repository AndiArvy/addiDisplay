"""Read app-layer presentation timestamps over ADB; never capture screen pixels."""
import argparse
import collections
import datetime
import json
import pathlib
import shlex
import statistics
import subprocess
import time

parser = argparse.ArgumentParser()
parser.add_argument('--adb', default=str(pathlib.Path(__file__).resolve().parents[1] / '.tools/android-sdk/platform-tools/adb.exe'))
parser.add_argument('--serial', help='ADB serial when more than one device is connected')
parser.add_argument('--seconds', type=int, default=12)
parser.add_argument('--output', required=True)
args = parser.parse_args()
adb = [args.adb] + (['-s', args.serial] if args.serial else [])

def shell(command):
    return subprocess.run([*adb, 'shell', command], capture_output=True,
                          text=True, check=True, timeout=10).stdout

samples = []
deadline = time.monotonic() + args.seconds
while time.monotonic() < deadline:
    layers = shell('dumpsys SurfaceFlinger --list').splitlines()
    layer = next((line.removeprefix('RequestedLayerState{').split(' parentId=')[0]
                  for line in layers if 'SurfaceView[dev.addidisplay/' in line and '(BLAST)' in line), None)
    if layer:
        lines = shell('dumpsys SurfaceFlinger --latency ' + shlex.quote(layer)).splitlines()
        rows = [list(map(int, line.split())) for line in lines[1:] if len(line.split()) == 3]
        valid = [row for row in rows if 0 < row[1] < 9223372036854775807]
        intervals = [(b[1] - a[1]) / 1e6 for a, b in zip(valid, valid[1:]) if b[1] > a[1]]
        if intervals:
            period = int(lines[0]) / 1e6
            samples.append(dict(recorded=datetime.datetime.now().astimezone().isoformat(),
                                refreshPeriodMs=period, intervalCount=len(intervals),
                                presentationFps=1000 / statistics.mean(intervals),
                                missedIntervalFraction=sum(x > period * 1.5 for x in intervals) / len(intervals),
                                maxIntervalMs=max(intervals),
                                intervalHistogramMs=dict(collections.Counter(round(x, 2) for x in intervals))))
    time.sleep(1)

try:
    decoder = json.loads(shell('run-as dev.addidisplay cat files/stream-stats.json'))
except (subprocess.SubprocessError, ValueError):
    decoder = None
report = dict(samples=samples, decoder=decoder,
              note='Read-only compositor/fence observations, not optical scanout or distinct-image counts. Rolling snapshots may overlap.')
if samples:
    report['medianPresentationFps'] = statistics.median(s['presentationFps'] for s in samples)
    report['medianMissedIntervalFraction'] = statistics.median(s['missedIntervalFraction'] for s in samples)
output = pathlib.Path(args.output)
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({k: v for k, v in report.items() if k != 'samples'}, indent=2))
if not samples:
    raise SystemExit('No valid app-layer presentation samples; start streaming first.')
