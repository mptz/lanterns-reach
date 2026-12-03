"""CTest check (versions.md v0.2.11 acceptance 8): `beacon --dump-terrain`
runs headlessly and writes every file it lists, each PNG a valid image.

usage: check_dump_terrain.py BEACON OUT_DIR
"""
import os
import shutil
import struct
import subprocess
import sys

PNGS = (["root.png", "overview-32768.png", "overview-8192.png", "density-1.png"]
        + [f"level-{1 << s}.png" for s in range(6, 17)]
        + [f"{p}slice-{c}.png" for p in ("", "overhang-") for c in (1, 4, 16)])
TEXTS = ["bins.txt", "summary.txt"]


def png_size(path):
    with open(path, "rb") as f:
        head = f.read(24)
    if head[:8] != b"\x89PNG\r\n\x1a\n" or head[12:16] != b"IHDR":
        return None
    return struct.unpack(">II", head[16:24])


def main(beacon, out):
    shutil.rmtree(out, ignore_errors=True)
    r = subprocess.run([beacon, "--dump-terrain", out, "--seed", "dump test", "--at", "5000,-3000"],
                       capture_output=True, text=True, timeout=540)
    sys.stdout.write(r.stdout + r.stderr)
    if r.returncode != 0:
        print(f"FAIL: exit {r.returncode}")
        return 1
    bad = []
    for name in PNGS:
        size = png_size(os.path.join(out, name)) if os.path.exists(os.path.join(out, name)) else None
        if not size or size[0] < 64 or size[1] < 64:
            bad.append(name)
    for name in TEXTS:
        p = os.path.join(out, name)
        if not os.path.exists(p) or os.path.getsize(p) == 0:
            bad.append(name)
    with open(os.path.join(out, "bins.txt")) as f:
        if "caves" not in f.read():
            bad.append("bins.txt (no caves)")
    for b in bad:
        print(f"missing or bad: {b}")
    print(f"{'FAIL' if bad else 'OK'}: {len(PNGS) + len(TEXTS) - len(bad)} of {len(PNGS) + len(TEXTS)} files")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
