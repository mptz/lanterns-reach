#!/usr/bin/env bash
# Headless smoke test on a software Vulkan driver (Mesa lavapipe) + Xvfb
# (a window still needs a display; images come from the engine's --capture).
# Runs every scenario under scenarios/headless/ (the buffer views, the
# world-space developer features, scripted interaction, translucency,
# previews, tools, textures, a resize), every developer view opened by name,
# the order-invariance, determinism and merged-quad comparisons, the
# Beer–Lambert check, and (Debug) the
# missing-validation-layer check, screenshotting the window mid-run. Every
# run must exit 0 (no validation errors, incl. sync validation).
#
# usage: tools/headless_check.sh [build-dir] [out-dir] [mesher]
#
# With a mesher (greedy | unmerged | per-cell), every scenario runs under it
# through a small wrapper that includes the real one and sets render.mesher;
# the comparisons that fix their own mesher (the quad_* pairs) are skipped.
# Without, scenarios run as written (greedy unless they say otherwise).
set -euo pipefail
BIN="${1:-build-debug}/beacon"
OUT="${2:-build-debug/headless}"
MESHER="${3:-}"
mkdir -p "$OUT"
export VK_DRIVER_FILES="${VK_DRIVER_FILES:-/usr/share/vulkan/icd.d/lvp_icd.json}"

DISP=:97
Xvfb "$DISP" -screen 0 1600x1000x24 >/dev/null 2>&1 &
XPID=$!
trap 'kill $XPID 2>/dev/null || true' EXIT
sleep 1
export DISPLAY=$DISP
# GLFW prefers Wayland whenever a compositor is reachable; force X11 on Xvfb.
export BEACON_GLFW_PLATFORM=x11

fail=0
SCN="$(dirname "$0")/../scenarios"

# One shot: a scenario (scenarios/headless/NAME.json) run until its last
# event settles (the engine's rule: 20 frames past the last event, 60 past a
# resize, at least 60; or the scenario's `frames`), writing its own final
# image (--capture, UI included). Validation covers every frame that runs.
scenario_for() {  # path: the scenario to run, wrapped when a mesher is forced
    if [ -z "$MESHER" ]; then echo "$1"; return; fi
    mkdir -p "$OUT/wrap"
    local w="$OUT/wrap/$(basename "$1")"
    printf '{"include": "%s", "render": {"mesher": "%s"}}\n' "$(realpath "$1")" "$MESHER" >"$w"
    echo "$w"
}
shot() {  # name [capture-name]
    local name=$1 out=${2:-$1}
    if "$BIN" --scenario "$(scenario_for "$SCN/headless/$name.json")" --capture "$OUT/$out.png" >"$OUT/$out.log" 2>&1; then echo "PASS $out"
    else echo "FAIL $out (see $OUT/$out.log)"; fail=1; fi
}
compare() {  # label, a, b, max [allowed pixels over max]
    if python3 -I "$(dirname "$0")/imgdiff.py" "$2" "$3" --max "$4" --allow "${5:-0}" >"$OUT/diff.txt"; then echo "PASS $1: $(cat "$OUT/diff.txt")"
    else echo "FAIL $1: $(cat "$OUT/diff.txt")"; fail=1; fi
}

# The views, world-space features, scripted interaction (v0.1.5), translucency (v0.1.6),
# previews and tools (v0.1.7), textures, glass and the container patch
# (v0.1.8): every scenario under scenarios/headless/ except the comparison
# sets below, in name order.
visible() {  # label, a, b: no visible difference (tolerant, clustered)
    if python3 -I "$(dirname "$0")/imgdiff.py" "$2" "$3" --tolerant 1 --cluster 4 >"$OUT/diff.txt"; then echo "PASS $1: $(head -1 "$OUT/diff.txt")"
    else echo "FAIL $1: $(cat "$OUT/diff.txt")"; fail=1; fi
}

for f in "$SCN"/headless/*.json; do
    name=$(basename "$f" .json)
    case "$name" in order_*|ghost_order_*|variant_run|quad_*|move_*) continue ;; esac
    shot "$name"
done

# Variant choice is deterministic: two runs, identical. Selection is per
# fragment: one merged quad over 4×4 stone cells looks exactly like the 16
# faces it replaces.
# The world's mesh moved to a new pool range every frame (v0.2.6): the image
# must not change at all.
shot move_walls
compare "moved every frame vs walls" "$OUT/walls.png" "$OUT/move_walls.png" 0

shot variant_run variant_run_a
shot variant_run variant_run_b
compare "variant runs a vs b" "$OUT/variant_run_a.png" "$OUT/variant_run_b.png" 0
# The quad_* pairs run the same view under the per-cell rule and under the
# greedy mesher: merging is invisible. Isolated pinhole cracks at
# T-junctions (attic/releases-v0.2-arc1.md, v0.2.3) and texel seams moved by a pixel
# (v0.2.5) are not perceptible, so the gate is visible difference: no
# cluster of 4 or more pixels whose colours aren't within a pixel in the
# other image (imgdiff.py --tolerant).
if [ -z "$MESHER" ]; then
    for q in quad_cells_v1 quad_merged_v1 quad_cells_v7 quad_merged_v7; do shot "$q"; done
    visible "merged quad (variant view)" "$OUT/quad_cells_v7.png" "$OUT/quad_merged_v7.png"
    visible "merged quad (lit)" "$OUT/quad_cells_v1.png" "$OUT/quad_merged_v1.png"
fi

# Order invariance (v0.1.6): forward / reverse / three shuffles of the
# translucent faces agree to within 1/255 per channel, and with preview
# ghosts in view (v0.1.7).
for o in forward reverse shuffle_1 shuffle_2 shuffle_3; do shot "order_$o"; done
for o in forward reverse; do shot "ghost_order_$o"; done
# Up to 4 isolated pixels may exceed 1/255 (owner, 2026-11-29): since
# reverse-Z (v0.2.12) one nearly black pixel, where moment-based
# translucency is ill-conditioned, shows summation order at 4/255.
compare "ghost order forward vs reverse" "$OUT/ghost_order_forward.png" "$OUT/ghost_order_reverse.png" 1 4
for o in reverse shuffle_1 shuffle_2 shuffle_3; do compare "order forward vs $o" "$OUT/order_forward.png" "$OUT/order_$o.png" 1; done

# Absorbance matches Beer–Lambert, read back from the GPU: the v0.1 scene's
# checks.absorbance cases.
if "$BIN" --scenario "$(scenario_for "$SCN/v0.1-scene.json")" --check-absorbance >"$OUT/absorbance.log" 2>&1; then
    echo "PASS absorbance ($(grep -c 'PASS' "$OUT/absorbance.log") checks)"
else echo "FAIL absorbance (see $OUT/absorbance.log)"; fail=1; fi

# The shaders unpack packed quads as the C++ does (a compute readback, v0.2.5).
if "$BIN" --check-quads >"$OUT/quads.log" 2>&1; then echo "PASS quad unpacking ($(grep -o '[0-9]* quads' "$OUT/quads.log"))"
else echo "FAIL quad unpacking (see $OUT/quads.log)"; fail=1; fi

# Every developer screen and feature opens by name (v0.2.7, acceptance 8):
# the engine exits non-zero if one the scenario opened was never drawn, and
# lists those drawn. Its capture, panels and all, is for looking at by eye:
# it goes in views/, which compare_captures.sh doesn't compare.
mkdir -p "$OUT/views"
if "$BIN" --scenario "$SCN/views/all_views.json" --capture "$OUT/views/all_views.png" >"$OUT/views/all_views.log" 2>&1; then
    echo "PASS every view by name ($(grep -o 'dev views drawn: .*' "$OUT/views/all_views.log" | wc -w | awk '{print $1 - 3}') drawn)"
else echo "FAIL every view by name (see $OUT/views/all_views.log)"; fail=1; fi

# F1's terrain tab (v0.2.18 c) over a terrain scenario: opened by name (the
# run fails if it was never drawn), its memory table worked out while it
# shows. Its capture is for looking at, not compared.
if "$BIN" --scenario "$SCN/views/terrain_tab.json" --capture "$OUT/views/terrain_tab.png" >"$OUT/views/terrain_tab.log" 2>&1; then
    echo "PASS the terrain tab"
else echo "FAIL the terrain tab (see $OUT/views/terrain_tab.log)"; fail=1; fi

# The mesh pool soak (v0.2.6): 100 items churned while frames run; its
# report says PASS (no allocation on the mesh path, no mesh the budget had
# room for held back).
if "$BIN" --scenario "$SCN/soak-short.json" --dump-telemetry "$OUT/soak.json" >"$OUT/soak.log" 2>&1 && grep -q 'soak: PASS' "$OUT/soak.log"; then
    echo "PASS soak ($(grep -o 'worst-buffer contiguity min [0-9.]*' "$OUT/soak.log"))"
else echo "FAIL soak (see $OUT/soak.log)"; fail=1; fi
# Its criteria again, from the telemetry dump (v0.2.7): the counts alone,
# percentiles recomputed offline.
if python3 -I "$(dirname "$0")/telemetry_dump.py" "$OUT/soak.json" --soak >"$OUT/soak_dump.log" 2>&1 &&
   python3 -I "$(dirname "$0")/telemetry_dump.py" "$OUT/soak.json" --verify >>"$OUT/soak_dump.log" 2>&1; then
    echo "PASS soak from the dump ($(grep -o '[0-9]* of [0-9]* stats' "$OUT/soak_dump.log"))"
else echo "FAIL soak from the dump (see $OUT/soak_dump.log)"; fail=1; fi

# Built-in checks fire (each run makes the mistake its check guards against;
# in its own shell, so the abort it expects is reported into the log). The
# report (v0.2.7) names the check, the source location, the frame and the
# thread, on stderr and in the --log file.
report_ok() {  # file expected-text
    grep -q "FATAL: .*$2" "$1" && grep -q "  at .*:[0-9]* in " "$1" && grep -q "  frame [0-9]*, thread [0-9]" "$1"
}
fault() {  # name scenario expected-text
    if sh -c '"$0" --scenario "$1" --inject-fault "$2" --log "$3"' "$BIN" "$2" "$1" "$OUT/fault_$1.file.log" >"$OUT/fault_$1.log" 2>&1; then
        echo "FAIL fault $1 (exited 0)"; fail=1
    elif report_ok "$OUT/fault_$1.log" "$3" && report_ok "$OUT/fault_$1.file.log" "$3"; then echo "PASS fault $1"
    else echo "FAIL fault $1 (no full report; see $OUT/fault_$1.log and fault_$1.file.log)"; fail=1; fi
}
fault upload-over-budget "$SCN/soak-short.json" "uploads over the frame's budget"
fault older-descriptor "$SCN/headless/walls.json" "not newer than the installed mesh"
fault dead-record "$SCN/headless/walls.json" "record naming a dead range"
# A wait for a value never signalled times out fatally.
fault timeline-wait "$SCN/one-frame.json" "timeline wait timed out"
# A device loss (injected) is reported with what VK_EXT_device_fault says.
fault device-lost "$SCN/headless/walls.json" "device lost"

# Debug builds must refuse to run without the validation layer.
if grep -q 'validation: on' "$OUT/lit.log"; then
    if VK_LOADER_LAYERS_DISABLE='~all~' "$BIN" --scenario "$SCN/one-frame.json" >"$OUT/novalidation.log" 2>&1; then
        echo "FAIL novalidation (exited 0 without the layer)"; fail=1
    elif grep -q 'validation: off' "$OUT/novalidation.log"; then echo "PASS novalidation"
    else echo "FAIL novalidation (no 'validation: off')"; fail=1; fi
fi
exit $fail
