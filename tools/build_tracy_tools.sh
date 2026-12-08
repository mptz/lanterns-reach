#!/usr/bin/env bash
# Builds Tracy's tools from your clone of Tracy: the viewer
# (tracy-profiler), and the command-line capture and CSV export
# (tracy-capture, tracy-csvexport). They aren't vendored (deps/acquisition:
# tools are built from a clone), and must match the engine's client, so the
# clone's HEAD must be the commit third_party/vendor.json pins (the one pin).
#
# usage: tools/build_tracy_tools.sh SOURCE [OUT]
#   SOURCE  a clone of Tracy checked out at the pinned commit (e.g. ~/git/tracy).
#           It is only read: nothing is fetched, checked out or written there.
#   OUT     where to build (default: build-tracy/ in this repository, which
#           git ignores): OUT/build/<tool>, the tools in OUT/bin, and their
#           CMake's downloaded dependencies (about 500 MB) in OUT/cpm-cache,
#           so a rebuild needs no network.
#
# The viewer is built LEGACY=ON (X11 through GLFW): Tracy's Wayland backend
# needs Wayland 1.24, and Debian 13 has 1.23. When the pin changes, check out
# the new commit in SOURCE and rerun.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
if [ $# -lt 1 ] || [ $# -gt 2 ]; then sed -n '2,19p' "$0" | sed 's/^# \{0,1\}//'; exit 2; fi
SOURCE="$(cd "$1" && pwd)"
OUT="${2:-$ROOT/build-tracy}"
read -r COMMIT TAG < <(python3 -I - "$ROOT/third_party/vendor.json" <<'EOF'
import json, sys
lib = next(l for l in json.load(open(sys.argv[1]))["libraries"] if l["name"] == "tracy")
print(lib["commit"], lib["tag"])
EOF
)
HEAD="$(git -C "$SOURCE" rev-parse HEAD)"
if [ "$HEAD" != "$COMMIT" ]; then
    echo "$SOURCE is at $HEAD; the engine's client is Tracy $TAG ($COMMIT)." >&2
    echo "Check that out there (git -C $SOURCE checkout $TAG), or change the pin in third_party/vendor.json." >&2
    exit 1
fi
if [ -n "$(git -C "$SOURCE" status --porcelain --untracked-files=no)" ]; then
    echo "warning: $SOURCE has local changes; building them" >&2
fi
echo "Tracy $TAG ($COMMIT) from $SOURCE into $OUT"
mkdir -p "$OUT/bin"
# A pointer back to how these are built and used (owner, 2026-12-05).
cat > "$OUT/README.md" <<README
# Tracy's tools for Beacon

Built by \`tools/build_tracy_tools.sh\` from $SOURCE, Tracy $TAG
($COMMIT), the release third_party/vendor.json pins for the engine's
client. The tools are in bin/: tracy-profiler (the viewer), tracy-capture
and tracy-csvexport. How to rebuild them, build Beacon with profiling and
record a trace: "Profiling with Tracy" in $ROOT/BUILD.md.
README
export CC=clang CXX=clang++ CPM_SOURCE_CACHE="$OUT/cpm-cache"
build() {  # tool subdir extra-cmake-args...
    local tool="$1" sub="$2"; shift 2
    echo "== $tool"
    cmake -S "$SOURCE/$sub" -B "$OUT/build/$sub" -G Ninja -DCMAKE_BUILD_TYPE=Release "$@" >/dev/null
    cmake --build "$OUT/build/$sub"
    cp "$OUT/build/$sub/$tool" "$OUT/bin/$tool"
}
build tracy-profiler profiler -DLEGACY=ON
build tracy-capture capture
build tracy-csvexport csvexport
echo "done: $OUT/bin/tracy-profiler, tracy-capture, tracy-csvexport ($TAG)"
