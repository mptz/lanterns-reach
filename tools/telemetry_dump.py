#!/usr/bin/env python3
"""Read a --dump-telemetry file (src/telemetry.h): metrics by name; a
stat's run summary (count, sum, min, max, mean, standard deviation) and its
values over each limit.

usage:
  telemetry_dump.py DUMP                 list every metric
  telemetry_dump.py DUMP --soak          check the soak's criteria (v0.2.6,
                                         5): no allocation on the mesh path
                                         after the warm-up, and every mesh the
                                         budget had room for drawn within a
                                         frame; exit 1 if either fails
  telemetry_dump.py DUMP --verify        check every stat is consistent
                                         (min <= mean <= max, the mean the
                                         sum over the count, sd >= 0, each
                                         limit's count at most the count);
                                         exit 1 on any that isn't
Standard library only.
"""
import json
import sys


def load(path):
    with open(path, encoding="utf-8") as f:
        dump = json.load(f)
    return dump, {m["name"]: m for m in dump["metrics"]}


def over(m, limit):
    for o in m["over"]:
        if o["limit"] == limit:
            return o["count"]
    return None


def check_soak(metrics):
    allocs = metrics["mesh.alloc.count"]["value"]
    fit = metrics["mesh.upload.latency_fit_frames"]
    frame = metrics["engine.frame_us"]
    ok = allocs == 0 and fit["max"] <= 1
    print(f"soak (from the dump): {allocs} allocation(s) after the warm-up; latency max {fit['max']} frame(s) "
          f"for meshes not held back; frame time mean {frame['mean'] / 1e3:.2f} ms, sd {frame['stddev'] / 1e3:.2f} ms, "
          f"max {frame['max'] / 1e3:.2f} ms, {over(frame, 16667)} over 16.7 ms over {frame['count']} frames: "
          f"{'PASS' if ok else 'FAIL'}")
    return 0 if ok else 1


def consistent(m):
    n = m["count"]
    if n == 0:
        return m["sum"] == 0 and m["max"] == 0 and all(o["count"] == 0 for o in m["over"])
    mean = m["sum"] / n
    return (m["min"] <= m["mean"] * (1 + 1e-12) and m["mean"] <= m["max"] * (1 + 1e-12)
            and abs(m["mean"] - mean) <= 1e-9 * max(1.0, mean) and m["stddev"] >= 0
            and all(0 <= o["count"] <= n for o in m["over"]))


def verify(metrics):
    stats = [(n, m) for n, m in metrics.items() if m["kind"] == "stat"]
    bad = [n for n, m in stats if not consistent(m)]
    for name in bad:
        print(f"{name}: inconsistent: {metrics[name]}")
    print(f"{'FAIL' if bad else 'OK'}: {len(stats) - len(bad)} of {len(stats)} stats consistent")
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
        if m["kind"] == "stat":
            limits = "".join(f"  over {o['limit']}: {o['count']}" for o in m["over"])
            print(f"{name:40} {m['count']:8} values  mean {m['mean']:.1f}  sd {m['stddev']:.1f}  max {m['max']}{limits} {m['unit']}")
        else:
            print(f"{name:40} {m['value']} {m['unit']}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
