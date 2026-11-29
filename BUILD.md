# Building and running

How to build, test and run the sandbox. Per-release choices and results are in
`RELEASES.md`; what each release is for is in `versions.md`.

## Requirements

- **Clang** is the only supported compiler (`deps/toolchain`), with the
  platform's standard library (libstdc++ on Linux). `CMakeLists.txt` defaults
  to `clang`/`clang++` and fails configuration for any other compiler. The
  compiler comes from the OS package; it isn't pinned (Debian 13 has 19.1.7).
- **CMake** 3.25 or newer, **Ninja** (any generator works), **Python 3**
  (tool checks and `tools/`).
- **Vulkan 1.3** loader and headers, and `glslc` (shaders compile to SPIR-V at
  build time, so no display is needed to build).
- **No network access**: the third-party sources (GLFW, GLM, VMA,
  vk-bootstrap, stb, Dear ImGui, nlohmann/json, BLAKE3 and the Tracy client)
  are vendored under `third_party/`. `third_party/vendor.json` records each
  one's upstream repository, commit and kept files; `tools/vendor.py NAME`
  imports one again (after its commit is changed) and `tools/vendor.py
  --verify` checks every one against upstream. Those two need the network.
- Running needs a **GPU with a window system**, or Mesa's lavapipe under Xvfb
  for the headless checks.

### Debian 13 (trixie) packages

```
sudo apt install \
  clang cmake ninja-build git python3 \
  libvulkan-dev vulkan-validationlayers vulkan-tools glslc \
  libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libx11-dev libxkbcommon-dev \
  libwayland-dev wayland-protocols libwayland-bin
```

For the headless checks (`tools/headless_check.sh`) add `xvfb` and
`mesa-vulkan-drivers` (lavapipe). A real GPU needs its own Vulkan driver
package as usual.

This is the set installed on the machine the project is developed on, and the
build works there. It hasn't been pruned to a minimum. The earlier Ubuntu 24.04
list is in `attic/build-notes-v0.1.md`. Debian 13's Vulkan headers are 1.4.x,
newer than the 1.3.275 that the vk-bootstrap pin was chosen for; it builds
regardless.

For Tracy's tools (v0.2.7; see "Profiling with Tracy" below) add:

```
sudo apt install libdbus-1-dev libcurl4-openssl-dev libfreetype-dev libpugixml-dev
```

The first two are required: D-Bus for the file dialog (the desktop portal),
and libcurl, whose fallback source build needs OpenSSL. Without FreeType and
pugixml the viewer's build downloads and compiles them itself. A Wayland
build of the viewer would also need `libegl-dev`, but see below.

The Debug build requires the Khronos validation layer
(`vulkan-validationlayers`): without it the binary prints `validation: off` and
exits non-zero.

## Build and test

Out-of-source trees are `build-debug/` and `build-release/` (both gitignored):

```
cmake -S . -B build-debug   -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-debug
ctest --test-dir build-debug -j8        # 16 tests; Release has 15
```

The build uses `-Werror` with `-Wall -Wextra -Wpedantic -Wshadow -Wconversion`
and Clang's `-Wthread-safety`, and must stay warning-free. `ctest` is
headless. A build directory configured with another compiler can't be reused:
make a fresh one (or `CC=clang CXX=clang++`).

## Run

```
build-debug/sandbox                                   # the v0.1 world, interactive
build-debug/sandbox --scenario scenarios/headless/lit.json --capture lit.png
build-release/sandbox --scenario scenarios/perf-1080p.json --gpu-report
build-debug/sandbox --scenario scenarios/v0.1-scene.json --check-absorbance
build-debug/sandbox --log run.log                     # the log also to a file
build-release/sandbox --scenario scenarios/soak-short.json --dump-telemetry soak.json
python3 tools/telemetry_dump.py soak.json             # every metric; --soak checks the soak's criteria
```

A run is a scenario file (`scenarios/README.md` has the schema, flags and
shipped scenarios). Esc quits; Tab toggles mouse capture.

The Vulkan device is a discrete GPU if one can present to the window, else
an integrated one, else a CPU implementation; the startup log lists the
candidates and the chosen device's driver. `SANDBOX_GPU=<part of a name>`
picks one by name (`SANDBOX_GPU=Intel` for the integrated GPU of a laptop
that has both).

Every line the engine prints goes through the logger (`src/log.h`). Its
stderr lines are the `[sandbox] ...` and `[vulkan ...]` lines; `--log FILE`
writes the same lines with each one's time in seconds, frame, thread,
level and channel. A failed fatal check prints `FATAL:` with the check, the
source location, the frame and the thread, to both.

Every measurement is a metric in the telemetry registry (`src/telemetry.h`):
counters, gauges and log-linear histograms, merged once a frame into
windows (this frame, the last second, the last minute, the run after a
120-frame warm-up). F1, `--gpu-report` and the soak's report read it;
`--dump-telemetry FILE` writes the run window as JSON, histograms as their
bucket counts, and `tools/telemetry_dump.py` recomputes percentiles from
them (`--verify` checks they match the engine's).

## Headless checks

```
tools/headless_check.sh build-debug [out-dir] [mesher]   # about 3 minutes
```

With a mesher (`greedy`, `unmerged`, `per-cell`), every scenario runs under it.

Runs every scenario under `scenarios/headless/` on Mesa lavapipe inside Xvfb,
screenshotting each, plus the order-invariance, determinism, merged-quad and
Beer–Lambert comparisons, and `--check-quads` (the shaders' packed-quad
unpacking read back from a compute dispatch and compared with the C++). Every run must exit 0 (no validation errors). It
sets `VK_DRIVER_FILES` to lavapipe's ICD and forces
`SANDBOX_GLFW_PLATFORM=x11`, since GLFW prefers Wayland when a compositor is
reachable. Run only one at a time: each starts Xvfb on display `:97`.

To compare a run's captures with a reference run:

```
tools/compare_captures.sh build-debug/cap-REF build-debug/cap-NEW   # about a minute
```

Each capture is reported as `identical`, `invisible` (every differing
pixel's colour is within a pixel in the other image, or what's left forms no
cluster of 4 or more pixels) or `VISIBLE`, with its largest clusters; the
live text of the F1 and F7 panels is masked. For one pair,
`python3 tools/imgdiff.py A.png B.png [--max N [--allow K]] [--mask
X0,Y0,X1,Y1] [--tolerant R [--cluster N]]`.

## Measurements

```
build-release/sandbox_tests --time-states   # interning, loading, the state table's size
build-release/sandbox_tests --time-meshers  # greedy, unmerged, per-cell: time, phases, sizes
build-release/sandbox_tests --time-mesh   # time to mesh a full 64³ chunk (per-cell)
build-release/sandbox_tests --time-chunk  # edits, growth, compaction, the digest, memory
build-release/sandbox_tests --time-log    # the logger: a call below threshold, a record, its sinks
build-release/sandbox_tests --time-telemetry  # the registry: a record, a frame's merge, memory
build-release/sandbox_tests --long        # the tests with the longer equivalence run
```

The mesh pool soak (v0.2.6) and the placement A/B, on a display:

```
build-release/sandbox --scenario scenarios/soak-short.json   # 100 items, 400 frames (the headless check runs it)
build-release/sandbox --scenario scenarios/soak-long.json    # 400 items, 20,000 frames
build-release/sandbox --scenario scenarios/soak-1080p.json --gpu-report       # meshes in device-local memory
build-release/sandbox --scenario scenarios/soak-1080p-host.json --gpu-report  # the same, in host-visible memory
```

Each prints a report at exit (`soak:` lines: frame times, uploads, the
pool's health, allocations on the mesh path) and exits non-zero if the
soak's criteria fail. Run the two 1080p runs alternately, twice each, with
no input.

## Profiling with Tracy

The engine's Tracy client is vendored (`third_party/tracy/`, at the commit
`third_party/vendor.json` pins) and compiled in only when
`SANDBOX_PROFILING` is on, in a build directory of its own:

```
cmake -S . -B build-release-prof -G Ninja -DCMAKE_BUILD_TYPE=Release -DSANDBOX_PROFILING=ON
cmake --build build-release-prof
build-release-prof/sandbox --scenario scenarios/perf-1080p.json   # then connect the viewer
```

With it off (the default), every Tracy macro is empty and nothing of Tracy
is built. With it on, the client is built `TRACY_ON_DEMAND`, so it records
only while a viewer is connected (a run with none costs next to nothing),
and `TRACY_ONLY_LOCALHOST`, so it listens on 127.0.0.1 only (port 8086).
Start the run, then in the viewer connect to `127.0.0.1`; what happened
before the connection isn't recorded.

What it shows (`src/profiling.h`):
- **CPU zones:** the frame loop's phases (input, simulation, meshing,
  staging, plans and dev UI, the soak, the telemetry merge), the
  renderer's (the frames-in-flight wait, install, record list, recording,
  submit, present), the mesher's stages (masks, opaque, cutout and
  translucent faces) and the log's flush to its file. One frame mark a
  frame.
- **GPU zones:** each render-graph pass and the uploads, on the graphics
  queue, beside the engine's own pass timestamps.
- **Locks:** the staging pool's and the descriptor queue's mutexes.
- **Messages and plots:** warnings and errors from the log; frame time,
  upload KiB a frame and pool occupancy.

Tracy's tools (the viewer, `tracy-capture` and `tracy-csvexport`) are
built from your own clone of Tracy, which must be checked out at the commit
`third_party/vendor.json` pins for the client, so the two match:

```
git clone https://github.com/wolfpld/tracy.git ~/git/tracy && git -C ~/git/tracy checkout v0.14.0
tools/build_tracy_tools.sh ~/git/tracy        # into build-tracy/ here (or name a directory); about 15 minutes
build-tracy/bin/tracy-profiler &              # the viewer; connect to 127.0.0.1
```

The script only reads the clone: it refuses one at another commit and
builds nothing inside it. The tools aren't vendored like the client: their
CMake downloads its own dependencies (ImGui, zstd, capstone and others,
about 500 MB) on the first build, kept in `build-tracy/cpm-cache` so a
rebuild needs no network. The viewer is built `LEGACY=ON` (X11 through
GLFW) because Tracy's Wayland backend needs `wl_display_dispatch_timeout`
from Wayland 1.24, and Debian 13 has 1.23. When the pin changes, check out
the new commit in the clone and rerun.

Without a display, `tracy-capture` records a trace to a file and
`tracy-csvexport` lists its zones:

```
build-tracy/bin/tracy-capture -o run.tracy -a 127.0.0.1 -f &   # waits for the client
build-release-prof/sandbox --scenario scenarios/soak-short.json
build-tracy/bin/tracy-csvexport run.tracy                      # CPU zones; -g GPU zones
```

The viewer and the client must come from the same release: the viewer
refuses a client whose network protocol version differs.

## Finding slow or hung tests
Every mesh-equivalence case is its own `ctest` entry with a timeout, and
`sandbox_tests --mesh-case=N` runs one. To see where a slow run spends its
time:
```
perf record -F 500 --call-graph fp -o /tmp/perf.data build-release/sandbox_tests --mesh-case=4
perf report -i /tmp/perf.data --children --stdio      # call graph (every build has frame pointers)
perf report -i /tmp/perf.data --no-children --stdio   # flat profile
tools/sample_stacks.sh -n 20 -- build-debug/sandbox_tests --mesh-case=4   # gdb stack samples, no perf needed
```

### Setting up `perf` on a machine
`sudo apt install linux-perf` on Debian. Debian ships
`kernel.perf_event_paranoid` at 3, which forbids `perf` for normal users.
Flat profiles need 2 or below; call graphs (`--call-graph fp`) need **1** on
Debian 13's kernel, even for user-space-only events. 1 lets a user profile
their own processes, kernel included, but not the whole system; leave it at
2 or 3 on a shared machine.

Set it now:
```
sudo sysctl kernel.perf_event_paranoid=1
```
Keep it across reboots (files in `/etc/sysctl.d` are read at boot):
```
echo 'kernel.perf_event_paranoid = 1' | sudo tee /etc/sysctl.d/90-perf.conf
sudo sysctl --system   # applies every file there now, as a reboot would
```
Check: `cat /proc/sys/kernel/perf_event_paranoid` prints `1`. To undo,
delete `/etc/sysctl.d/90-perf.conf` and reboot, or set the value back
with `sysctl`.

## Block definitions and ULIDs
Every block definition has a `"ulid"`, minted once and kept for good
(`data/stable-identity`). To give new definitions one:
```
tools/mint_ulid.py --add assets/blocks/*.json   # only files without a "ulid"; nothing else changes
tools/mint_ulid.py 3                            # print three new ULIDs
```
