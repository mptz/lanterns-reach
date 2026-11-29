#!/usr/bin/env bash
# Builds Tracy's tools at the commit the engine's client is vendored from
# (third_party/vendor.json, the one pin): the viewer (tracy-profiler), and
# the command-line capture and CSV export (tracy-capture, tracy-csvexport).
# They aren't vendored (deps/acquisition: tools are built from a clone), and
# their CMake downloads its own dependencies (about 500 MB, kept in
# DIR/cpm-cache, so a rebuild needs no network).
#
# usage: tools/build_tracy_tools.sh [DIR]     (default: ~/src/tracy)
#
# DIR/src is the clone, checked out at the pinned commit; the tools end up
# in DIR/bin. Rerunning after the pin changes fetches and checks out the new
# commit and rebuilds. The viewer is built LEGACY=ON (X11 through GLFW):
# Tracy's Wayland backend needs Wayland 1.24, and Debian 13 has 1.23.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DIR="${1:-$HOME/src/tracy}"
read -r REPO COMMIT TAG < <(python3 -I - "$ROOT/third_party/vendor.json" <<'EOF'
import json, sys
lib = next(l for l in json.load(open(sys.argv[1]))["libraries"] if l["name"] == "tracy")
print(lib["repo"], lib["commit"], lib["tag"])
EOF
)
echo "Tracy $TAG ($COMMIT) into $DIR"
mkdir -p "$DIR/bin"
if [ ! -d "$DIR/src/.git" ]; then git init -q "$DIR/src"; fi
git -C "$DIR/src" fetch -q --depth 1 "$REPO" "$COMMIT"
git -C "$DIR/src" checkout -q --detach "$COMMIT"
HEAD="$(git -C "$DIR/src" rev-parse HEAD)"
[ "$HEAD" = "$COMMIT" ] || { echo "checked out $HEAD, expected $COMMIT" >&2; exit 1; }

export CC=clang CXX=clang++ CPM_SOURCE_CACHE="$DIR/cpm-cache"
build() {  # name subdir extra-cmake-args...
    local name="$1" sub="$2"; shift 2
    echo "== $name"
    cmake -S "$DIR/src/$sub" -B "$DIR/build/$sub" -G Ninja -DCMAKE_BUILD_TYPE=Release "$@" >/dev/null
    cmake --build "$DIR/build/$sub"
    cp "$DIR/build/$sub/$name" "$DIR/bin/$name"
}
build tracy-profiler profiler -DLEGACY=ON
build tracy-capture capture
build tracy-csvexport csvexport
echo "done: $DIR/bin/tracy-profiler, tracy-capture, tracy-csvexport ($TAG)"
