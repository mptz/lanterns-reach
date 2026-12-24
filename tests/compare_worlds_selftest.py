#!/usr/bin/env python3
"""tools/compare_worlds.py on records written by hand (v0.2.23 a): two runs
agreeing, one with more detail, a part that differs, a certain node
contradicted by the other run's descendant, bounds past the margin in the
merged tree, and headers that differ. Exits non-zero on any wrong verdict."""

import os
import subprocess
import sys
import tempfile

TOOL = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools", "compare_worlds.py")
HEADER = "# world record 1\nbuild test\nseed s\nrules r\n"


def node(kind, log2, x, y, z, content="mixed", certain=False, surface="1", low=0.0, high=10.0, exact=0, brick="-", fields="f",
         top="-", meshes="-"):
    return "node %s %d %d %d %d content %s%s surface %s low %r high %r exact %d brick %s fields %s top %s meshes %s\n" % (
        kind, log2, x, y, z, content, " certain" if certain else "", surface, low, high, exact, brick, fields, top, meshes)


PARENT = node("cube", 7, 0, 0, 0, low=0.0, high=10.0)
CHILD = node("cube", 6, 0, 0, 0, brick="b1", low=1.0, high=9.0)


def verdict(a, b, header_b=HEADER):
    with tempfile.TemporaryDirectory() as d:
        pa, pb = os.path.join(d, "a.txt"), os.path.join(d, "b.txt")
        open(pa, "w").write(HEADER + a)
        open(pb, "w").write(header_b + b)
        return subprocess.run([sys.executable, "-I", TOOL, pa, pb], capture_output=True, text=True).returncode


cases = [
    ("the same world", PARENT + CHILD, PARENT + CHILD, 0),
    ("one with more detail", PARENT, PARENT + CHILD, 0),
    ("a part present in one only", PARENT + node("cube", 6, 0, 0, 0, low=1.0, high=9.0), PARENT + CHILD, 0),
    ("a Brick that differs", PARENT + CHILD, PARENT + node("cube", 6, 0, 0, 0, brick="b2", low=1.0, high=9.0), 1),
    ("a classification that differs", PARENT, node("cube", 7, 0, 0, 0, content="solid"), 1),
    ("a certain node, contradicted inside", node("cube", 7, 0, 0, 0, content="air", certain=True),
     node("cube", 7, 0, 0, 0, content="air", certain=True) + node("cube", 6, 0, 0, 64, content="mixed"), 1),
    # 128 units at 64 samples: a spacing of 2, so the margin is 6 units.
    ("bounds within the margin", PARENT, PARENT + node("cube", 6, 0, 0, 0, low=-5.0, high=9.0), 0),
    ("bounds past the margin", PARENT, PARENT + node("cube", 6, 0, 0, 0, low=-7.0, high=9.0), 1),
    ("bounds past an exact parent", node("cube", 7, 0, 0, 0, exact=1), node("cube", 7, 0, 0, 0, exact=1) + node("cube", 6, 0, 0, 0, high=10.5), 1),
]
bad = 0
for what, a, b, want in cases:
    got = verdict(a, b)
    if got != want:
        print("FAIL %s: exit %d, wanted %d" % (what, got, want))
        bad += 1
got = verdict(PARENT, PARENT, HEADER.replace("seed s", "seed t"))
if got != 2:
    print("FAIL headers that differ: exit %d, wanted 2" % got)
    bad += 1
print("compare_worlds: %d of %d cases right" % (len(cases) + 1 - bad, len(cases) + 1))
sys.exit(1 if bad else 0)
