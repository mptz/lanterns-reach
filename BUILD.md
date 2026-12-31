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

The build must stay warning-free (`-Werror`). `ctest` needs no display
except `seen_check` (Release builds only): it runs under Xvfb on lavapipe
and is skipped (exit 77) where either is missing. A build directory
configured with another compiler can't be reused: make a fresh one (or set
`CC=clang CXX=clang++`).

`ctest` has 41 entries. The terrain tests take most of its time and are two
entries each (`terrain_states_1`, `_2`, `terrain_tree_1`, `_2`, from
`beacon_tests --only-terrain-states=N` and `--only-terrain-tree=N`), so
`-j` runs them side by side; on the reference laptop (2 cores, 4 threads)
`ctest -j4` takes about 2½ minutes in Release and 4 in Debug (v0.2.36). Many terrain
cases share one built scene, in a set order (v0.2.26): the case functions
say what they rely on. To see each test function's time:

```
BEACON_TEST_TIMES=1 build-release/beacon_tests --only-terrain-states
```

**ThreadSanitizer** (v0.2.23 g), a build of its own for what runs on two
threads (GoalSource, the Dispenser's lockstep worker and free-running
pool, halts, terrains built through both, QSBR's ordering and stress tests,
the append-only array), not the app
(the Vulkan driver and layers report races of their own). Any report fails
the test; it takes 3 to 10 minutes (v0.2.36: `tsan_concurrency`, 180 to
590 s run to run):

```
cmake -S . -B build-tsan -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DBEACON_TSAN=ON
cmake --build build-tsan --target beacon_tests
ctest --test-dir build-tsan -R tsan
```

The allocation counter (`src/alloc_count.cpp`) replaces `new` and `delete`,
which ThreadSanitizer's runtime replaces too, so under it the count stays
zero.

## Run

```
build-debug/beacon                                   # scenarios/start.json: terrain from a new random seed and start, interactive
build-debug/beacon --scenario scenarios/captures/overview.json --capture overview.png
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
tools/headless_check.sh build-release [out-dir] [mesher]   # out-dir defaults to build-debug/headless
```

`headless_check.sh` runs on lavapipe inside Xvfb (display `:97`, so one run
at a time). It runs:

- the seven stored captures (`scenarios/captures/`, lit views of
  `scenarios/test-scene.json`), written to the out dir itself;
- the comparison runs (order invariance, the variant runs, merged against
  per-cell quads, the mesh moved every frame), the buffer views and the
  overlays, and the Beer-Lambert absorbance check, as unstored runs in
  `out-dir/runs/`;
- every developer view opened by name (`scenarios/views/all_views.json`)
  and F1's terrain and goals tabs (`scenarios/views/terrain_tab.json`,
  `goals_tab.json`);
- the mesh pool soak, the fault reports, and in Debug the
  missing-validation-layer check.

That is 51 checks in Release and 52 in Debug. Every run must exit 0, with
no validation errors. With a mesher (`greedy`, `unmerged`, `per-cell`),
every scenario uses it. A run takes about 7 minutes in Release and in
Debug on the reference laptop (v0.2.36).

**When to run it**: at the end of an arc, or when the
owner and the agent agree to; not at every point release (`versions.md`,
"Closing a release"). For every step, ctest and captures of the
scenarios the step concerns (for terrain, `scenarios/terrain/far-field.json`
with `--capture`), compared with `tools/imgdiff.py`, are enough.

**Reference captures** are not stored. An annotated tag
`baseline/captures-N` names the commit whose captures are the reference.
`tools/capture_baseline.sh [TAG]` (default: the newest such tag) builds that
commit in a worktree under `build-capture/worktrees/`, always in Release,
runs its stored captures, and writes them to `build-capture/<tag>/`. It
rebuilds only when `provenance.txt` there records a different commit,
compiler or Mesa. Then compare a Release run with them:

```
tools/capture_baseline.sh
tools/headless_check.sh build-release OUT
tools/compare_captures.sh build-capture/baseline/captures-3 OUT   # the newest tag
```

To rebaseline, review the new images, then create a new `baseline/captures-N`
tag. Its message records why, which images changed, the version, the
compiler and the Mesa version.

For a change that should move nothing in the terrain,
`tools/terrain_baseline.sh OUT_DIR [beacon]` (default `build-release/beacon`)
runs the five scenarios in `scenarios/terrain/baseline/` on `--fixed-clock`,
`--lockstep` (one worker taking turns with the frame thread; free-running
workers, the default since v0.2.31, make no repeatable terrain) and
`--no-mouse` (the real mouse ignored: a touch, or a touchpad's jitter,
would otherwise turn the camera), capturing each and dumping its telemetry;
two runs of one build repeat exactly, so `tools/compare_captures.sh REF_DIR NEW_DIR` shows what a change
moved. It needs a display and the GPU.

For generation's cost on the frame thread, `tools/frame_baseline.sh OUT_DIR
[beacon [beacon args...]]` runs `walk`, the standing far field and `jump` on the wall clock
and prints frame time (with frames over 16.7, 33.3, 66.7 and 100 ms), the
terrain update's time a frame and the Cartographer's request times (v0.2.20
f), passing any further arguments to every run (`--lockstep`, `--workers
N`, `--worker-nice N`, to compare modes side by side), then (from v0.2.32)
the Surveyor's turns: their time, their mail's wait to start, their lag. Run it on the HD 620 for the record; on
lavapipe only the terrain's and the requests' times mean anything.

`compare_captures.sh` reports each capture as `identical`, `invisible`
(each differing pixel's colour is found within a pixel in the other image,
or the rest form no cluster of 4 or more) or `VISIBLE`, with its largest
clusters, and exits 1 on any visible difference. For one pair: `python3 tools/imgdiff.py A.png B.png [--max N
[--allow K]] [--mask X0,Y0,X1,Y1] [--tolerant R [--cluster N]]`.

## World checks

For what a run made, beside the digests: `--validate-every N` validates the
terrain every N frames (exits non-zero if an invariant broke);
`--check-world` checks one tree in depth at the run's end (bounds across
levels, content against the surface, meshes in their nodes); `--write-world
FILE` writes each node's data digest, and `tools/compare_worlds.py A B`
compares two such files (exit 0 compatible, 1 a conflict, 2 not
comparable), for runs whose order of making differs (`--goal-order
random:SEED`).

## Models

`model/` holds TLA+ models of the engine's protocols (QSBR, GoalSource,
System's halts), each with a run script and a results file. They need Java
and `tla2tools.jar` (`TLA2TOOLS=/path/to/tla2tools.jar model/run_halts.sh`);
`model/README.md` has the versions used, the configurations and how to read
the results. Run a model again when its protocol changes.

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

The terrain's measurements (`--time-cartographer`, `--time-noise`,
`--time-far-field`, `--time-replan`, `--time-drawn-far-field`, `--time-3d`,
`--time-held`, `--time-draw-pass`, `--time-swaps`) are listed at the top of
`tests/beacon_tests.cpp`; `scenarios/terrain/README.md` says which
scenario's camera each one measures at.

On a display, with no input during the run:

```
build-release/beacon --scenario scenarios/perf-1080p.json --gpu-report        # each pass's mean GPU time
build-release/beacon --scenario scenarios/soak-long.json                      # the mesh pool soak, 20,000 frames
build-release/beacon --scenario scenarios/soak-1080p.json --gpu-report        # the soak at 1080p, meshes in VRAM
build-release/beacon --scenario scenarios/soak-1080p-host.json --gpu-report   # the same, meshes in host memory
```

`perf-1080p.json` runs the test scene's overview. Its v0.2.19 baseline
(10.16 ms a frame on the HD 620) is in `releases.md`; earlier figures came
from the v0.1 scene and are not comparable.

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
