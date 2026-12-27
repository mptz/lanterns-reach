#!/usr/bin/env bash
# Builds the reference captures from a baseline tag (versions.md v0.2.18 a,
# attic/test-scene.md section 5). References aren't stored: an
# annotated tag baseline/captures-N names the commit whose captures are the
# reference, and the newest such tag is the one compared against.
#
# usage: tools/capture_baseline.sh [TAG]      (default: the newest baseline/captures-N)
#
# The tag is checked out as a detached git worktree under
# build-capture/worktrees/, built there in Release (always Release, for
# speed on lavapipe), and its own stored captures (the tag's
# scenarios/captures/*.json, run by the tag's own binary) are written to
# build-capture/<tag>/. Then compare with
#   tools/compare_captures.sh build-capture/<tag> <new captures>
# where the new captures come from a Release tools/headless_check.sh run.
#
# Cached: nothing is rebuilt if build-capture/<tag>/provenance.txt records
# the same commit, compiler and Mesa (lavapipe) as now. Lavapipe has
# repeated exactly on one machine and driver, but nothing promises that
# across Mesa or compiler versions, so a change in either rebuilds.
set -euo pipefail
ROOT="$(git -C "$(dirname "$0")/.." rev-parse --show-toplevel)"
cd "$ROOT"

TAG="${1:-$(git tag --list 'baseline/captures-*' | sort -t- -k2 -n | tail -1)}"
if [ -z "$TAG" ]; then echo "no baseline/captures-N tag" >&2; exit 1; fi
COMMIT="$(git rev-parse --verify --quiet "$TAG^{commit}")" || { echo "no such tag: $TAG" >&2; exit 1; }

export VK_DRIVER_FILES="${VK_DRIVER_FILES:-/usr/share/vulkan/icd.d/lvp_icd.json}"
CXX_BIN="${CXX:-clang++}"
compiler="$("$CXX_BIN" --version | head -1)"
mesa="$(vulkaninfo --summary 2>/dev/null | sed -n 's/^[[:space:]]*driverInfo[[:space:]]*= //p' | head -1)"
if [ -z "$mesa" ]; then echo "can't read the lavapipe driver's version (vulkaninfo, $VK_DRIVER_FILES)" >&2; exit 1; fi

OUT="build-capture/$TAG"
WT="build-capture/worktrees/${TAG//\//_}"
STAMP="$OUT/provenance.txt"
want="$(printf 'tag: %s\ncommit: %s\ncompiler: %s\nmesa: %s\n' "$TAG" "$COMMIT" "$compiler" "$mesa")"

if [ -f "$STAMP" ] && [ "$(cat "$STAMP")" = "$want" ]; then
    echo "$OUT is current ($TAG, $compiler, $mesa)"
    exit 0
fi

echo "building $TAG ($COMMIT) in $WT"
if [ ! -d "$WT" ]; then
    mkdir -p "$(dirname "$WT")"
    git worktree add --detach "$WT" "$COMMIT"
elif [ "$(git -C "$WT" rev-parse HEAD)" != "$COMMIT" ]; then
    echo "$WT is at another commit; remove it (git worktree remove $WT) and rerun" >&2
    exit 1
fi
cmake -S "$WT" -B "$WT/build-release" -G Ninja -DCMAKE_BUILD_TYPE=Release >"$WT/configure.log"
cmake --build "$WT/build-release"

# A display for the window (images come from --capture); -displayfd picks a
# free display and reports it once the server accepts connections.
DFD="$(mktemp)"
Xvfb -displayfd 3 -screen 0 1600x1000x24 3>"$DFD" >/dev/null 2>&1 &
XPID=$!
trap 'kill $XPID 2>/dev/null || true; rm -f "$DFD"' EXIT
for _ in $(seq 50); do [ -s "$DFD" ] && break; sleep 0.1; done
if [ ! -s "$DFD" ]; then echo "Xvfb didn't start" >&2; exit 1; fi
export DISPLAY=":$(head -1 "$DFD")"
# GLFW prefers Wayland whenever a compositor is reachable; force X11 on Xvfb.
export BEACON_GLFW_PLATFORM=x11

shopt -s nullglob
captures=("$WT"/scenarios/captures/*.json)
if [ ${#captures[@]} -eq 0 ]; then echo "$TAG has no scenarios/captures/*.json" >&2; exit 1; fi
# The real mouse ignored (--no-mouse): the run moves only as scripted. A
# build from before the option (v0.2.25) doesn't know it.
NO_MOUSE=(); grep -qa -- '--no-mouse' "$WT/build-release/beacon" && NO_MOUSE=(--no-mouse)
# In lockstep (--lockstep, v0.2.31: one worker taking turns with the frame
# thread), as the references were made before free-running workers.
LOCKSTEP=(); grep -qa -- '--lockstep' "$WT/build-release/beacon" && LOCKSTEP=(--lockstep)
rm -rf "$OUT"
mkdir -p "$OUT"
fail=0
for f in "${captures[@]}"; do
    n="$(basename "$f" .json)"
    if "$WT/build-release/beacon" --scenario "$f" "${NO_MOUSE[@]}" "${LOCKSTEP[@]}" --capture "$OUT/$n.png" >"$OUT/$n.log" 2>&1; then echo "captured $n"
    else echo "FAIL $n (see $OUT/$n.log)"; fail=1; fi
done
if [ "$fail" -ne 0 ]; then echo "not stamped: a capture failed" >&2; exit 1; fi
echo "$want" >"$STAMP"
echo "references in $OUT"
