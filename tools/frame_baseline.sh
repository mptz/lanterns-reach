#!/usr/bin/env bash
# The frame-time baseline for generation on the frame thread (versions.md
# v0.2.20 f): what arc 4's workers compete with. Runs three terrain cases on
# the wall clock (not --fixed-clock: the time is the measurement), each with
# --dump-telemetry, and prints frame time, the frame thread's time in the
# terrain (before v0.2.32 its update: planning, generation and meshing; from
# v0.2.32 handing the Surveyor's turn off, terrain.hand_off_us) and the
# Cartographer's request times, then (from v0.2.32) the Surveyor's turns:
# their time, their mail's wait to start and their lag in frames, and (from
# v0.2.35) the workers' duty cycles:
#   walk         scenarios/terrain/walk.json (a fixed camera path through every rung)
#   standing     scenarios/terrain/baseline/standing-far-field.json
#                (standing still at the start: the 3D filling in; the 2D is
#                made within the first 120 frames, before the run window)
#   jump         scenarios/terrain/jump.json (J at frame 300, thousands of
#                units across the valley, into unmade terrain)
# Every stat's run window starts at frame 120 (telemetry::kRunWarmupFrames).
# Frame times mean something only on a real GPU (the HD 620 for the
# record); on lavapipe the rendering swamps them, though the terrain's and
# the requests' times (CPU) still hold.
#
# Arguments after the binary go to every run (v0.2.31: --lockstep, or
# --workers N, to compare the Dispenser's modes side by side).
#
# usage: tools/frame_baseline.sh OUT_DIR [beacon [beacon args...]]
set -euo pipefail
OUT="${1:?usage: tools/frame_baseline.sh OUT_DIR [beacon [beacon args...]]}"
BIN="${2:-build-release/beacon}"
EXTRA=("${@:3}")
SCN="$(dirname "$0")/../scenarios/terrain"
# The real mouse ignored (--no-mouse): the run moves only as scripted. A
# build from before the option (v0.2.25) doesn't know it.
NO_MOUSE=(); grep -qa -- '--no-mouse' "$BIN" && NO_MOUSE=(--no-mouse)
mkdir -p "$OUT"
fail=0
for c in walk:walk.json standing:baseline/standing-far-field.json jump:jump.json; do
    name="${c%%:*}"
    if "$BIN" --scenario "$SCN/${c#*:}" "${NO_MOUSE[@]}" "${EXTRA[@]}" --dump-telemetry "$OUT/$name.json" >"$OUT/$name.log" 2>&1; then echo "ran $name"
    else echo "FAIL $name (see $OUT/$name.log)"; fail=1; fi
done
[ "$fail" -eq 0 ] || exit 1
grep -h "^\[beacon\] GPU:" "$OUT/walk.log" || true
python3 -I - "$OUT" <<'EOF'
import json, sys
out = sys.argv[1]
def stat(m, name):
    s = m[name]
    return s
def ms(us): return f"{us / 1000:.1f}"
print(f"{'case':9} {'frames':>6} {'mean':>6} {'max':>6} {'>16.7':>6} {'>33.3':>6} {'>66.7':>6} {'>100':>6} | "
      f"{'terrain mean':>12} {'max':>6} | {'cube n':>6} {'mean':>6} {'max':>6} | {'column n':>8} {'mean':>6} {'max':>6}   (ms)")
for name in ("walk", "standing", "jump"):
    with open(f"{out}/{name}.json", encoding="utf-8") as f:
        m = {x["name"]: x for x in json.load(f)["metrics"]}
    fr = m["engine.frame_us"]
    # The frame thread's, whichever the build has (terrain.frame_us at v0.2.32-35).
    tu = m.get("terrain.hand_off_us", m.get("terrain.frame_us", m["terrain.update_us"]))
    cu, co = m["worldgen.request.cube_us"], m["worldgen.request.column_us"]
    over = {o["limit"]: o["count"] for o in fr["over"]}
    print(f"{name:9} {fr['count']:>6} {ms(fr['mean']):>6} {ms(fr['max']):>6} "
          + " ".join(f"{over.get(l, 0):>6}" for l in (16667, 33333, 66667, 100000))
          + f" | {ms(tu['mean']):>12} {ms(tu['max']):>6} | {cu['count']:>6} {ms(cu['mean']):>6} {ms(cu['max']):>6}"
          + f" | {co['count']:>8} {ms(co['mean']):>6} {ms(co['max']):>6}")
for name in ("walk", "standing", "jump"):
    with open(f"{out}/{name}.json", encoding="utf-8") as f:
        m = {x["name"]: x for x in json.load(f)["metrics"]}
    if "terrain.turn_lag_frames" in m:
        t, w, l = m["terrain.turn_us"], m["terrain.turn_start_wait_us"], m["terrain.turn_lag_frames"]
        print(f"{name:9} turns {t['count']}: {ms(t['mean'])} ms mean, {ms(t['max'])} max; start wait {ms(w['mean'])}, "
              f"{ms(w['max'])}; lag {l['mean']:.2f} frames mean, {l['max']} max")
    if "dispenser.pool.busy_pct" in m:  # v0.2.35: the workers' duty cycles, over the run window
        workers = sorted(k for k in m if k.startswith("dispenser.worker") and k.endswith(".busy_pct"))
        each = ", ".join(f"{m[k]['mean']:.0f}%" for k in workers)
        print(f"{name:9} workers busy: pool {m['dispenser.pool.busy_pct']['mean']:.0f}% ({each}); "
              f"urgent {m['dispenser.urgent.busy_pct']['mean']:.0f}%")
EOF
