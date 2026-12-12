# Building and running

How to build, test, run, measure and profile Beacon, the Lantern's Reach
engine (the `beacon` binary). What each release is for is in `versions.md`;
what was built, chosen and measured is in `releases.md`.

## Requirements

- **Clang** (the only supported compiler, `deps/toolchain`) with the
  platform's libstdc++. Configuration fails with any other compiler.
- **CMake** 3.25 or newer, **Ninja**, **Python 3**.
- **Vulkan 1.3** loader and headers, the Khronos validation layer (Debug
  builds refuse to run without it), and `glslc`.
- A **GPU with a window system** to run; Mesa's lavapipe under Xvfb for the
  headless checks.

The build needs no network: every third-party source is vendored under
`third_party/` (see "Third-party sources" below).

On Debian 13 (trixie):

```
sudo apt install \
  clang cmake ninja-build git python3 \
  libvulkan-dev vulkan-validationlayers vulkan-tools glslc \
  libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libx11-dev libxkbcommon-dev \
  libwayland-dev wayland-protocols libwayland-bin
sudo apt install xvfb mesa-vulkan-drivers        # the headless checks (lavapipe)
sudo apt install libgl-dev libdbus-1-dev libcurl4-openssl-dev libfreetype-dev libpugixml-dev   # Tracy's tools
```

A real GPU needs its own Vulkan driver package as usual.

## Build and test

Build trees are `build-*/` (gitignored):

```
cmake -S . -B build-debug   -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-debug
ctest --test-dir build-debug -j8
```

The build must stay warning-free (`-Werror`). `ctest` needs no display. A
build directory configured with another compiler can't be reused: make a
fresh one (or set `CC=clang CXX=clang++`).

## Run

```
build-debug/beacon                                   # the v0.1 world, interactive
build-debug/beacon --scenario scenarios/headless/lit.json --capture lit.png
build-release/beacon --scenario scenarios/perf-1080p.json --gpu-report
build-debug/beacon --log run.log                     # the log also to a file, with time, frame, thread, level, channel
build-release/beacon --scenario scenarios/soak-short.json --dump-telemetry soak.json
python3 tools/telemetry_dump.py soak.json             # list a dump's metrics (--soak: the soak's criteria)
```

A run is a scenario file; `scenarios/README.md` has the schema, the flags
and the shipped scenarios. Esc quits; Tab toggles mouse capture.

Environment variables:
- `BEACON_GPU=<part of a device name>` picks the Vulkan device (default: a
  discrete GPU, then an integrated one, then a CPU implementation; the log
  lists the candidates and the chosen driver).
- `BEACON_GLFW_PLATFORM=x11|wayland` forces GLFW's window system.
- `BEACON_NOISE_SIMD=sse2|sse41|avx2|avx512` runs the noise at that SIMD
  level (default: the best the CPU has; the app and `beacon_tests` both
  read it). For measuring; every level gives the same bits.

## Headless checks

```
tools/headless_check.sh build-debug [out-dir] [mesher]   # about 10 minutes
tools/compare_captures.sh build-debug/cap-REF build-debug/cap-NEW   # about a minute
```

`headless_check.sh` runs every scenario under `scenarios/headless/` on
lavapipe inside Xvfb (display `:97`, so one at a time), captures each, and
runs the comparison, soak, fault and readback checks. Every run must exit 0,
with no validation errors. With a mesher (`greedy`, `unmerged`,
`per-cell`), every scenario uses it.

**When to run it** (owner, 2026-12-04): only when the owner and the agent
explicitly agree to, until further notice. It has never caught a bug and
costs over ten minutes a run; it gets streamlined in this arc's cleanup
release. For every step, ctest and captures of the scenarios the step
concerns (for terrain, `scenarios/terrain/far-field.json` with
`--capture`), compared with `tools/imgdiff.py`, are enough. (Before: at
the close of a point release, and for changes to the renderer, the chunk
world or the scenarios, owner 2026-12-03.) Keep the
captures of the latest run and the last tagged release only (under
`build-debug/cap-*`, untracked). Later, the owner would like fewer
captures with more in each.

`compare_captures.sh` reports each capture as `identical`, `invisible`
(each differing pixel's colour is found within a pixel in the other image,
or the rest form no cluster of 4 or more) or `VISIBLE`, with its largest
clusters, and exits 1 on any visible difference. For one pair: `python3 tools/imgdiff.py A.png B.png [--max N
[--allow K]] [--mask X0,Y0,X1,Y1] [--tolerant R [--cluster N]]`.

## Measurements

Release builds; each prints its results.

```
build-release/beacon_tests --time-states     # interning, loading, the state table's size
build-release/beacon_tests --time-meshers    # greedy, unmerged, per-cell: time, phases, sizes
build-release/beacon_tests --time-chunk      # edits, growth, compaction, the digest, memory
build-release/beacon_tests --time-log        # the logger: below threshold, a record, its sinks
build-release/beacon_tests --time-telemetry  # the registry: a record, a frame's merge, memory
build-release/beacon_tests --long            # the tests with the longer equivalence run
```

On a display, with no input during the run:

```
build-release/beacon --scenario scenarios/perf-1080p.json --gpu-report        # each pass's mean GPU time
build-release/beacon --scenario scenarios/soak-long.json                      # the mesh pool soak, 20,000 frames
build-release/beacon --scenario scenarios/soak-1080p.json --gpu-report        # the soak at 1080p, meshes in VRAM
build-release/beacon --scenario scenarios/soak-1080p-host.json --gpu-report   # the same, meshes in host memory
```

A soak exits non-zero if its criteria fail. Frame times are capped by
vsync on most displays; `--gpu-report` gives the GPU's own times. To
compare two configurations, run each once; if the difference is near the
run-to-run noise, run them again in alternation.

## Profiling with Tracy

```
cmake -S . -B build-release-prof -G Ninja -DCMAKE_BUILD_TYPE=Release -DBEACON_PROFILING=ON
cmake --build build-release-prof
build-tracy/bin/tracy-profiler &              # the viewer (built below)
build-release-prof/beacon                    # then connect the viewer to 127.0.0.1
```

`BEACON_PROFILING` (off by default) compiles in Tracy's client
(`src/profiling.h`). It records only while a viewer is connected, and
listens on 127.0.0.1 only. A trace has the frame loop's, renderer's and
mesher's CPU zones, a GPU zone per render pass, the mesh path's locks, the
log's warnings and errors, and plots of frame time, uploads and pool
occupancy.

Tracy's tools are built from a clone of Tracy checked out at the commit
`third_party/vendor.json` pins for the client (the viewer refuses a client
from another release):

```
git clone https://github.com/wolfpld/tracy.git ~/git/tracy && git -C ~/git/tracy checkout v0.14.0
tools/build_tracy_tools.sh ~/git/tracy        # about 15 minutes; tools in build-tracy/bin
```

The script only reads the clone and refuses one at another commit. The
first build downloads about 500 MB of the tools' dependencies, kept in
`build-tracy/cpm-cache`. When the pin changes, check out the new commit in
the clone and rerun. It leaves `build-tracy/README.md` pointing here; the
clone keeps a `README-lanterns-reach.md` that does the same (don't build
in the clone).

A saved trace is easier to read than the live view, which keeps
scrolling. To record one and open it, or list its zones without a display:

```
build-tracy/bin/tracy-capture -o run.tracy -a 127.0.0.1 -f &   # waits for the client
build-release-prof/beacon --scenario scenarios/soak-short.json
build-tracy/bin/tracy-profiler run.tracy                       # open it in the viewer
build-tracy/bin/tracy-csvexport run.tracy                      # or list its CPU zones; -g GPU zones
```

## Finding slow or hung tests

Every mesh-equivalence case is its own `ctest` entry with a timeout, and
`beacon_tests --mesh-case=N` runs one. To see where a run spends its time
(every build has frame pointers):

```
perf record -F 500 --call-graph fp -o /tmp/perf.data build-release/beacon_tests --mesh-case=4
perf report -i /tmp/perf.data --children --stdio      # call graph
perf report -i /tmp/perf.data --no-children --stdio   # flat profile
tools/sample_stacks.sh -n 20 -- build-debug/beacon_tests --mesh-case=4   # gdb stack samples, no perf needed
```

### Setting up `perf`

`sudo apt install linux-perf`. Debian sets `kernel.perf_event_paranoid` to
3, which forbids `perf` for normal users; call graphs need 1 (a user may
then profile their own processes, kernel included, but not the whole
system; leave it at 2 or 3 on a shared machine):

```
sudo sysctl kernel.perf_event_paranoid=1                                     # now
echo 'kernel.perf_event_paranoid = 1' | sudo tee /etc/sysctl.d/90-perf.conf  # at every boot
```

To undo, delete `/etc/sysctl.d/90-perf.conf` and reboot.

## Third-party sources

Every library the engine builds is vendored under `third_party/<name>/`,
pruned to the files the build uses. `third_party/vendor.json` records each
one's repository, full commit SHA, tag, license and kept paths. To upgrade
one, change its commit and tag there, then:

```
tools/vendor.py NAME        # fetch that commit, check its SHA, replace third_party/NAME
tools/vendor.py --verify    # fetch everything again; report any file that differs
```

Build, run the checks, and commit the import on its own. Both commands need
the network.

## Block definitions and ULIDs

Every block definition has a `"ulid"`, minted once and kept for good
(`data/stable-identity`):

```
tools/mint_ulid.py --add assets/blocks/*.json   # give definitions without one a ULID; nothing else changes
tools/mint_ulid.py 3                            # print three new ULIDs
```
