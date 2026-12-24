#!/usr/bin/env python3
"""Two runs' worlds compared (proposals/world-compatibility.md, part 2;
versions.md v0.2.23 a): beacon --write-world FILE writes a record of the
terrain when idle, one line a made node, its data's digests by part.

usage: compare_worlds.py A B

A node's data is a pure function of its request, so on the same build and
seed two runs must agree on every node both made, and differ only in which
they made:
  - the same box in both: every part present in both equal (the
    classification, surface, fields, Brick, top; the meshes too where the
    rules match), else a conflict;
  - a box in one only: a difference of detail, compatible (coverage);
  - a certain node in one against a node inside it in the other: the same
    content, else a conflict.
Then the two trees merged (each box once, at the finer detail of each run)
have their surface bounds checked across levels: a finer node's range
within an exact coarser one's, or within the strata's margin of a sampled
one (Terrain::kStratumPadSpacings, in the coarser node's sample spacings).

Exit status: 0 compatible, 1 a conflict or a bounds failure, 2 records
that can't be compared (a run's world invalid, or the build or seed
differs: coverage only).
"""

import sys
from collections import defaultdict

MARGIN_SPACINGS = 3.0  # Terrain::kStratumPadSpacings
GRID_SAMPLES = 64      # cartographer::kGridSamples
PARTS = ("surface", "fields", "brick", "top")


def load(path):
    header, nodes = {}, {}
    with open(path) as f:
        for line in f:
            line = line.rstrip("\n")
            if not line or line.startswith("#"):
                continue
            if not line.startswith("node "):
                key, _, value = line.partition(" ")
                header[key] = value
                continue
            w = line.split()
            kind, log2, x, y, z = w[1], int(w[2]), int(w[3]), int(w[4]), int(w[5])
            i = 6
            assert w[i] == "content"
            content, i = w[i + 1], i + 2
            certain = False
            if w[i] == "certain":
                certain, i = True, i + 1
            fields = dict(zip(w[i::2], w[i + 1::2]))
            nodes[(kind, log2, x, y, z)] = {
                "content": content, "certain": certain,
                "surface": fields["surface"], "low": float(fields["low"]), "high": float(fields["high"]),
                "exact": fields["exact"] == "1",
                "fields": fields["fields"], "brick": fields["brick"], "top": fields["top"], "meshes": fields["meshes"],
            }
    return header, nodes


def inside(outer, inner):
    """inner's box within outer's: the same kind, no larger (a column's by footprint)."""
    ok, ol, ox, oy, oz = outer
    ik, il, ix, iy, iz = inner
    if ok != ik or il > ol:
        return False
    s = 1 << ol
    if not (ox <= ix < ox + s and oy <= iy < oy + s):
        return False
    return ok == "column" or oz <= iz < oz + s


def name(key):
    k, l, x, y, z = key
    return "%s log2 %d at %d %d %d" % (k, l, x, y, z)


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    ha, a = load(argv[1])
    hb, b = load(argv[2])
    comparable = True
    for key in ("build", "seed"):
        if ha.get(key) != hb.get(key):
            print("headers differ on %s: %r against %r (coverage only)" % (key, ha.get(key), hb.get(key)))
            comparable = False
    meshes = ha.get("rules") == hb.get("rules")
    if not meshes:
        print("the rules differ: meshes not compared")

    # Coverage, by kind and size.
    cover = defaultdict(lambda: [0, 0, 0])
    for key in set(a) | set(b):
        c = cover[(key[0], key[1])]
        c[0 if key in a and key in b else 1 if key in a else 2] += 1
    print("coverage (both / only A / only B):")
    for (kind, log2), (both, oa, ob) in sorted(cover.items()):
        print("  %-6s log2 %2d: %5d / %5d / %5d" % (kind, log2, both, oa, ob))
    if not comparable:
        return 2

    conflicts = []
    for key in sorted(set(a) & set(b)):
        x, y = a[key], b[key]
        if (x["content"], x["certain"]) != (y["content"], y["certain"]):
            conflicts.append("%s: classification %s%s against %s%s" % (name(key), x["content"], " certain" * x["certain"],
                                                                    y["content"], " certain" * y["certain"]))
            continue
        for part in PARTS + (("meshes",) if meshes else ()):
            if x[part] != "-" and y[part] != "-" and x[part] != y[part]:
                conflicts.append("%s: %s %s against %s" % (name(key), part, x[part], y[part]))
                break
    # A certain node against what the other run made inside it.
    for one, other, label in ((a, b, "A"), (b, a, "B")):
        for key, n in one.items():
            if not n["certain"]:
                continue
            for k2, m in other.items():
                if k2 != key and inside(key, k2) and m["content"] != n["content"]:
                    conflicts.append("%s certain %s in %s, but %s is %s in the other" % (name(key), n["content"], label, name(k2), m["content"]))

    # The merged tree's bounds across levels.
    merged = dict(b)
    merged.update(a)
    by_size = sorted(merged, key=lambda k: -k[1])
    failures, worst = [], defaultdict(float)
    for fine in merged:
        # Its parent in the merged tree: the box one level up, if made in either run.
        k, l, x, y, z = fine
        s = 1 << (l + 1)
        parent = (k, l + 1, x - x % s, y - y % s, (z - z % s) if k == "cube" else z)
        p = merged.get(parent)
        if p is None:
            continue
        f = merged[fine]
        reach = max(0.0, p["low"] - f["low"], f["high"] - p["high"])
        if p["exact"]:
            if reach > 0.0:
                failures.append("%s reaches %.3f past the exact range of %s" % (name(fine), reach, name(parent)))
            continue
        spacings = reach / ((1 << (l + 1)) / GRID_SAMPLES)
        worst[(k, l + 1)] = max(worst[(k, l + 1)], spacings)
        if spacings > MARGIN_SPACINGS:
            failures.append("%s reaches %.2f spacings past %s (the margin %.1f)" % (name(fine), spacings, name(parent), MARGIN_SPACINGS))
    print("merged bounds, the most a finer node reaches past its parent, in the parent's spacings:")
    for (kind, log2), w in sorted(worst.items()):
        print("  %-6s log2 %2d: %.2f" % (kind, log2, w))
    for c in conflicts[:40]:
        print("CONFLICT " + c)
    for f in failures[:40]:
        print("BOUNDS " + f)
    print("%d nodes in both, %d conflicts, %d bounds failures: %s" % (
        len(set(a) & set(b)), len(conflicts), len(failures), "compatible" if not conflicts and not failures else "NOT compatible"))
    return 1 if conflicts or failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
