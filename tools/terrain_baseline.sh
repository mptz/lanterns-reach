#!/usr/bin/env bash
# Captures the terrain baseline: each scenario in scenarios/terrain/baseline/
# run to 1,200 frames, its last frame captured and its telemetry dumped, for
# comparing a refactor that should change nothing (proposals/octree-unified-nodes.md).
# The runs need a display and the GPU (they are not ctest cases). They run on a
# fixed clock (--fixed-clock: the terrain's time the frame count, each request a
# fixed cost of the build's budget), so on one machine and build the captures and
# the chunks made repeat exactly, under load too: tools/compare_captures.sh
# REF_DIR NEW_DIR says what a change moved. (On the wall clock the build's budget,
# the sweep's credit and the timeouts made runs differ now and then, a whole
# foreground at times. coast.json is left out: its water differed run to run.)
#
# Each run also logs the terrain's digests (--digest-terrain: the trees' state's and
# the meshes', versions.md v0.2.21 g), printed below with the chunks made, so
# a change that moves nothing shows equal digests as well as equal pictures.
#
# usage: tools/terrain_baseline.sh OUT_DIR [beacon]   (beacon: relative to the
# repository, or an absolute path)
set -uo pipefail
OUT="$1"
BEACON="${2:-build-release/beacon}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
case "$BEACON" in /*) ;; *) BEACON="$ROOT/$BEACON" ;; esac
# The real mouse ignored (--no-mouse): the run moves only as scripted. A
# build from before the option (v0.2.25) doesn't know it.
NO_MOUSE=(); grep -qa -- '--no-mouse' "$BEACON" && NO_MOUSE=(--no-mouse)
# In lockstep (--lockstep: one worker taking turns with the frame thread, the
# reduced-concurrency mode refactor checks compare in; free-running workers
# make no repeatable terrain). Builds before v0.2.31 had only lockstep.
LOCKSTEP=(); grep -qa -- '--lockstep' "$BEACON" && LOCKSTEP=(--lockstep)
mkdir -p "$OUT"
for f in "$ROOT"/scenarios/terrain/baseline/*.json; do
    n="$(basename "$f" .json)"
    echo "== $n"
    "$BEACON" --scenario "$f" "${NO_MOUSE[@]}" "${LOCKSTEP[@]}" --fixed-clock --digest-terrain --capture "$OUT/$n.png" --dump-telemetry "$OUT/$n.tel" > "$OUT/$n.log" 2>&1 || echo "FAILED $n (see $OUT/$n.log)"
done
python3 -I - "$OUT" <<'PY'
import json, sys, glob, os, re
for t in sorted(glob.glob(sys.argv[1] + "/*.tel")):
    m = {x["name"]: x for x in json.load(open(t))["metrics"]}
    made = {k.split(".")[-1]: int(m[k].get("total", m[k].get("value", 0))) for k in m if k.startswith("terrain.made_by.")}
    print("%-20s made %s 3D items drawn at the end %s" % (os.path.basename(t)[:-4], made, m.get("render.drawn.items_3d", {}).get("value")))
    d = re.search(r"terrain digest: (trees \S+ meshes \S+)", open(t[:-4] + ".log", errors="replace").read())
    print("%-20s %s" % ("", d.group(1) if d else "no digest"))
PY
