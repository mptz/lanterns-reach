#!/usr/bin/env python3
"""Read a --dump-telemetry file (src/telemetry.h): metrics by name, and
histograms' percentiles recomputed from their bucket counts with the
engine's layout (each power of two split into S linear buckets).

usage:
  telemetry_dump.py DUMP                 list every metric
  telemetry_dump.py DUMP --soak          check the soak's criteria (v0.2.6,
                                         5): no allocation on the mesh path
                                         after the warm-up, and every mesh the
                                         budget had room for drawn within a
                                         frame; exit 1 if either fails
  telemetry_dump.py DUMP --verify        recompute every histogram's p50, p90,
                                         p99 and max from its buckets and
                                         compare with the engine's; exit 1 on
                                         any difference
Standard library only.
"""
import json
import math
import sys


class Histogram:
    def __init__(self, entry):
        self.s = entry["sub_buckets"]
        self.sub_bits = self.s.bit_length() - 1
        self.counts = {i: c for i, c in entry["buckets"]}
        self.count = sum(self.counts.values())
        self.sum = entry["sum"]

    def low(self, i):
        if i < self.s:
            return i
        group, sub = divmod(i, self.s)
        return (self.s + sub) << (group - 1)

    def width(self, i):
        return 1 if i < self.s else 1 << (i // self.s - 1)

    def value_at(self, q):
        """The middle of the bucket holding the ceil(q * count)-th smallest value."""
        if self.count == 0:
            return 0
        rank = min(max(math.ceil(q * self.count), 1), self.count)
        seen = 0
        for i in sorted(self.counts):
            seen += self.counts[i]
            if seen >= rank:
                return self.low(i) + (self.width(i) - 1) // 2
        return 0

    def max(self):
        if not self.counts:
            return 0
        i = max(self.counts)
        return self.low(i) + self.width(i) - 1


def load(path):
    with open(path, encoding="utf-8") as f:
        dump = json.load(f)
    return dump, {m["name"]: m for m in dump["metrics"]}


def check_soak(metrics):
    allocs = metrics["mesh.alloc.count"]["value"]
    fit = Histogram(metrics["mesh.upload.latency_fit_frames"])
    frame = Histogram(metrics["engine.frame_us"])
    ok = allocs == 0 and fit.max() <= 1
    print(f"soak (from the dump): {allocs} allocation(s) after the warm-up; latency max {fit.max()} frame(s) "
          f"for meshes not held back; frame time p50 {frame.value_at(0.5) / 1e3:.2f} ms, "
          f"p99 {frame.value_at(0.99) / 1e3:.2f} ms over {frame.count} frames: {'PASS' if ok else 'FAIL'}")
    return 0 if ok else 1


def verify(metrics):
    bad = 0
    histograms = [(n, m) for n, m in metrics.items() if m["kind"] == "histogram"]
    for name, m in histograms:
        h = Histogram(m)
        got = (h.value_at(0.5), h.value_at(0.9), h.value_at(0.99), h.max(), h.count)
        want = (m["p50"], m["p90"], m["p99"], m["max"], m["count"])
        if got != want:
            print(f"{name}: recomputed {got}, the engine's {want}")
            bad += 1
    print(f"{'FAIL' if bad else 'OK'}: {len(histograms) - bad} of {len(histograms)} histograms recompute the engine's percentiles")
    return 1 if bad else 0


def main(argv):
    if len(argv) not in (1, 2) or (len(argv) == 2 and argv[1] not in ("--soak", "--verify")):
        print(__doc__.strip())
        return 2
    dump, metrics = load(argv[0])
    if len(argv) == 2:
        return check_soak(metrics) if argv[1] == "--soak" else verify(metrics)
    print(f"{dump['frames']} frames; the run window starts after frame {dump['run_since_frame']}")
    for name, m in metrics.items():
        if m["kind"] == "histogram":
            h = Histogram(m)
            print(f"{name:40} {h.count:8} values  p50 {h.value_at(0.5)}  p99 {h.value_at(0.99)}  max {h.max()} {m['unit']}")
        else:
            print(f"{name:40} {m['value']} {m['unit']}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
