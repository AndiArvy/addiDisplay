"""Exercise a full NVENC queue with synthetic desktop changes. Requires ffmpeg on PATH."""

from pathlib import Path
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]


def verify(path, final_level):
    levels = subprocess.run([
        "ffmpeg", "-v", "error", "-xerror", "-i", path, "-vf", "scale=1:1,format=gray",
        "-f", "rawvideo", "pipe:1",
    ], stdout=subprocess.PIPE, check=True, timeout=15).stdout
    # Initial black frame, four occupied slots, the final image, and one repeat.
    expected = [0] * 5 + [final_level] * 2
    if len(levels) != len(expected) or any(abs(value - want) > 25 for value, want in zip(levels, expected)):
        raise AssertionError(f"{path.name} decoded {list(levels)}, expected approximately {expected}")
    print(f"{path.name} decoded gray levels {list(levels)}")


if __name__ == "__main__":
    probe = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "out/build/Release/addi-encode-probe.exe"
    output = ROOT / "out/tests/encoder-overload"
    output.mkdir(parents=True, exist_ok=True)
    for case, level in (("overload", 255), ("overload-replace", 128)):
        stream = output / f"{case}.hevc"
        subprocess.run([probe, "--width", "1600", "--height", "1068", "--fps", "120", f"--{case}", stream],
                       check=True, timeout=20)
        verify(stream, level)
