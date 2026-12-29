# Release notes

Per point release: the choices made where `versions.md` left something open
(the simplest reversible option each time, so revisit freely), the results of
verification, and measurements. How to build and run is `BUILD.md`; what a
release is meant to do is `versions.md`. Once an arc closes, its notes move
to `attic/` and a short, dense summary stays here.

## Tagging a release
A point release is tagged `vX.Y.Z` (annotated, `git tag -a`) on the commit
that closes it. That commit sets `project(beacon VERSION X.Y.Z)` in
`CMakeLists.txt`, so the window title, the F1 overlay and the Vulkan app
version match the tag, and marks the release closed in `versions.md` and
here. Documentation commits after it aren't tagged. The tag message is the
release's title and claim from `versions.md`. Tags are pushed only when the
owner says so.

## Retired branches
A branch whose work is done is merged into `main` (a fast-forward where it
can be), tagged `archive/<branch>` (annotated) on its tip, and deleted with
`git branch -d`. The tag message says what the branch was for and where its
record is. `git tag -l 'archive/*'` lists them apart from the `v*` releases.
Pushed, like release tags, only when the owner says so.

## v0.1 (closed 2026-11-04)
The build notes for v0.1 through v0.1.9 are history in
`attic/build-notes-v0.1.md`.

## v0.2.0 to v0.2.8: arc 1, the chunk payload (closed 2026-11-29)
The per-release summaries, v0.2.8's notes and the detailed notes for
v0.2.0–v0.2.7 are in `attic/releases-v0.2-arc1.md`. What still holds from
them:
- Clang only, `-Werror`, `-Wthread-safety`, `-ffp-contract=off`; frame
  pointers in every build.
- Mesh-path invariants are fatal checks in every build; captures are
  compared by visible difference (`tools/compare_captures.sh`).
- The engine is Beacon; the game and project are Lantern's Reach.

## v0.2.10 to v0.2.19: arc 2, terrain coarse to fine (closed 2026-12-20)
The detailed notes for v0.2.10–v0.2.19 (every choice, check and
measurement) are in `attic/releases-v0.2-arc2.md`, the specifications in
`attic/versions-v0.2-arc2.md`. The terrain as built is in
`design/world-trees.md`, `design/terrain-states.md`, `design/render.md`,
`design/surveyor.md`, `design/cartographer.md` and `design/worldgen.md`.
What still holds from them:
- **Captures** (v0.2.18): seven lit views of `scenarios/test-scene.json`
  are stored as scenarios (`scenarios/captures/`). The images
  aren't stored: the newest annotated `baseline/captures-N` tag names the
  reference commit, its message the provenance, and
  `tools/capture_baseline.sh` builds it in Release into
  `build-capture/<tag>/`. A rebaseline is reviewed images, then a new tag.
  `baseline/captures-1` is on `a0d2847` (clang 19.1.7, Mesa 25.0.7
  lavapipe).
- **Test scenes** (v0.2.19): tests wanting a realistic pocket of the game
  use the test scene; tests of one mechanism use narrow fixtures of their
  own, inline or in `tests/fixtures/`. A change to the test scene is a
  rebaseline of the captures and the `perf-1080p` baseline.
- **`perf-1080p` baseline** (v0.2.19, HD 620, the test scene's overview):
  10.16 ms a frame on the GPU (lighting 3.06, present 2.46, hiz 1.51,
  gbuffer 1.45, blur 1.29). Not comparable with earlier baselines on the
  v0.1 scene. On 2026-12-27 the same v0.2.19 build measured 10.71 and
  10.75 ms (the G-buffer 1.79 and 1.87), as today's build does: the host
  moves between days, so compare builds run side by side, alternating.
- **Terrain scenarios** (`scenarios/terrain/README.md`) stand far from the
  origin with their own seeds and test the engine, not the game.
  `--fixed-clock` makes runs repeat exactly on one machine and build;
  `tools/terrain_baseline.sh` runs the five terrain baselines for changes
  that should move nothing. They aren't among the stored captures.
- **Every compared scenario fixes the sun** (`render.sun.mode: "fixed"`);
  the sun's defaults (a 10-minute cycle, latitude 32.5°) are placeholders.
- **The noise is our own** (`src/noise`, v0.2.16 d): one worldwide field
  per octave, each lattice corner hashed with its key region's seed, no
  blending or rotation, the same bits at every SIMD level. FastNoise2 stays
  vendored as the reference for tests and `--time-noise`.
- **Debug stays playable**: the Cartographer, the noise, the
  surface mesher and the slope normals build at -O2 in Debug. Requests
  over the 4 ms build budget still drop frames until the Dispenser's
  workers.
- **Telemetry** (v0.2.18 b) keeps summaries, not histograms
  (`engine/telemetry`); F1 has render and terrain tabs.
- **The octree overhaul's branch** is the tag `archive/octree`; its record
  is in `attic/octree-overhaul.md` and `attic/octree-overhaul-history.md`.

## v0.2.20 to v0.2.26: arc 3, goals and the Dispenser (closed 2026-12-26)
The detailed notes for v0.2.20–v0.2.26 (every choice, check and
measurement) are in `attic/releases-v0.2-arc3.md`, the specifications in
`attic/versions-v0.2-arc3.md`. The work as built is in
`design/goal-source.md`, `design/dispenser.md`, `design/concurrency.md`
(`sim/concurrency-model`), `design/surveyor.md` and
`design/terrain-states.md`. What still holds from them:
- **Goal actors and the Dispenser:** each Cartographer request is a goal
  actor of the terrain's build, registered with its dependencies,
  withdrawn when the plan stops wanting it, its result dropped at install
  if withdrawn after it completed. One Dispenser a process, reached
  through role headers (`tools/check_dispenser_headers.py` checks who
  includes which), with System's pause and shutdown; the app runs its one
  worker in lockstep until v0.2.31. Turns run under the worker marker.
  Goal actors' cleanups free after a QSBR grace period.
- **Verification:** exact equality only of each node's generated data,
  between any configurations (`--write-world`, `tools/compare_worlds.py`);
  the rest by invariants (`--validate-every`, `--check-world`) and
  metrics. Whole-run digests are a check on demand for refactors: with
  `--fixed-clock`, `--no-mouse` and (from v0.2.31) `--lockstep`, runs repeat in
  practice, not by promise. On the HD 620 the references were walk `trees
  948187aac6ecd598 meshes 6458037479f4b143` and jump `trees
  c06ddba2d88285b9 meshes 2bfcc6612be50cc7` until v0.2.35 (since then
  walk `trees 73832304eeb7e83e meshes c4d2e6409a6185b4`, jump `trees
  b0accc0c68d96941 meshes 02630cf5ce10575f`: the sweep builds as it
  goes), with the five baselines of
  `tools/terrain_baseline.sh`.
- **Lockstep** is reduced concurrency for refactor checks and reading
  bugs, not a reference; tests run in one mode each.
- **The frame baseline** (v0.2.20 f, HD 620, `tools/frame_baseline.sh`):
  walk 16.7 ms mean, 86.3 max; standing 16.9, 195.8; jump 17.9, 158.8;
  the worst frames are generation on the frame thread, which arc 4's
  workers are to remove.
- **Tests:** the terrain cases share built scenes in a set order, each
  checking what it relies on (v0.2.26); the terrain entries are split for
  `ctest -j`; ThreadSanitizer covers the threaded tests (`ctest -R tsan`
  in its own build); TLA+ models of QSBR, GoalSource and the halts are in
  `model/`.
- **F1's goals tab** (v0.2.25): goal actors by state, wasted work,
  reclamation's age, as telemetry too.
- **The design** captures our intentions at the time it was written,
  adapted as building teaches us, by discussion (`versions.md`, "How to
  read this file").

---

## v0.2.31 — Worker threads (closed 2026-12-27)
Free-running workers by default (`dispenser::defaultWorkers`: two on the
HD 620's host, 2 cores and 4 threads; `--workers N`); lockstep with
`--lockstep`, which the baseline tools pass when the build knows it.
- **Choices, agreed while building** (where the spec left room or was
  adapted):
  - **The build no longer drives pulls** with free workers: once a call it
    registers what is wanted; the step installs what has landed within an
    install budget a frame (1 ms, at least one install; on the fixed clock
    0.125 ms an install, eight a frame). A request's cost is counted, and
    the sweep's charged to its credit, as it lands.
  - **The 3D's share is left to the pull's classes** (the 2D ranks first);
    nothing of it applies with free workers.
  - **The sweep: one chain out at a time,** gated at registration, so
    workers read nothing of it (the spec had "a simple rule workers can
    read").
  - **The install budget stays a placeholder:** no run reached it (1.1 to
    1.2 installs a frame, at most one result waiting), so there were no
    bursts to size it from; v0.2.34's controller revisits it.
  - **At startup** the frame thread waits for the 2D in full, as the
    inline call made it; the 3D fills in over frames.
  - **A source deregistering waits** for its batches in flight; a cleanup
    may retire a running goal actor (freed after its grace period, which
    can't pass before its turn ends), never free one at once.
  - **The frame thread is offline** across drawing (the timeline and
    swapchain waits) and a minimised window.
  - The "requests ran while paused" log line now counts results that land
    after a pause is asked for.
- **Shared reads:** a request's goal actor is filled in before it is
  registered (TSan found a worker reading a request still being written);
  the state table's rows are an `AppendOnlyArray` (`src/append_only.h`:
  grown by copy, published with release, older arrays kept), so interning
  on the frame thread never moves a row a worker's meshing reads; the
  Cartographer's checks and the key cache were already under their
  mutexes. Validation's goal counts are taken with the lists under
  GoalSource's mutex.
- **Fixed on the way** (present in v0.2.30 too): invariant 15 broke on the
  wall clock in walk (frame 606, a 2^8 node): what was seen of a child
  released under a drawn parent folded into a parent octant that draws
  nothing (a sliver of ground its coarser cells miss). The fold now keeps
  only octants the parent draws, as a new mesh and a reinstall already
  did; `testSeenFoldOverEmpty` reproduces it on walk's seed. The world
  record gives no mesh digest for a node installed with no meshes, so a
  box drawn in one run and not in another is no conflict.
- **Verification:** ctest 41/41 in Release and Debug (three times in a row
  under `ctest -j4`); ThreadSanitizer quiet over the threaded tests (about
  110 s; it catches the array freeing what it grew out of). New tests on
  free workers: the pool under a client registering, withdrawing
  (Pending, Running, Completed) and retiring as it pulls; System's halts,
  the pause asked while every worker is held in a turn; the append-only
  array under readers; the terrain built by 3 workers against the inline
  executor's (388 nodes equal, ranked and random orders). Lockstep on the
  fixed clock is identical to v0.2.30 on the HD 620 (the five baselines
  and their captures, walk, jump). Walk and jump written by free workers,
  ranked and random, are compatible with lockstep's node by node
  (`compare_worlds.py`: walk 586 and 577 nodes, jump 481 and 467, no
  conflicts); walk free, random (3 seeds) and jump validated every frame
  clean.
- **Measured on the HD 620** (`tools/frame_baseline.sh`, v0.2.30 built
  and run beside it, two runs each; ms):

  | Case | v0.2.30 mean / max | v0.2.31 mean / max | > 33.3 ms, v0.2.30 → v0.2.31 |
  |---|---|---|---|
  | walk | 20.3 / 182, 192 | 16.7 / 25, 24 | 109, 106 → 0, 0 |
  | standing | 17.1, 17.0 / 210, 210 | 16.7 / 24, 24 | 28, 27 → 0, 0 |
  | jump | 18.3 / 179, 189 | 16.7 / 34, 49 | 41, 41 → 1, 1 |

  The jump's worst frames are its cold plan (terrain update 17 to 30 ms),
  v0.2.32's. A request takes longer on a worker (walk's cubes 29 ms in
  v0.2.30, 45 to 47 now): the workers share the frame thread's two cores.
  The hand-back's frees: 20 to 50 µs a call on average, at most 316 µs.
  The pull's runnable set: at most 33. Results awaiting install: at most
  one. Installs: 130 to 260 µs on average, at most 1.9 ms (one install).
- **The worker count** (`--workers 1/2/3`): walk's whole plan staged by
  frame 142, 103, 92 (jump 118, 97, 87); walk's cube requests 32, 45,
  57 ms each, so throughput about 1.4× one worker's with two and 1.65×
  with three. Two (T − 2) kept: smooth at 60 fps on the HD 620.

---

## v0.2.32 — The Surveyor off the frame thread (closed 2026-12-27)
Status: closed 2026-12-27, tagged `v0.2.32`. Free-running, the
Surveyor's turn runs on the Dispenser's urgent worker and the frame never
waits for it; lockstep hands it over each frame and waits.
- **Choices, agreed while building:**
  - **A dedicated urgent worker, not the pool** (decided at the spec): its
    own eventcount; outside the worker count. Lockstep's hand-over is
    synchronous (the frame waits until the worker has run the turn or
    found nothing to pull), after a hand left unanswered by a paused frame
    let a turn share the baton with System's (TSan, then the new check, in
    `ctest -j4`). Its turns carry no worker marker.
  - **System's pause halts the Surveyor too:** P freezes the terrain
    (no plans, installs or draw changes); the frame's mail waits, merged.
  - **d, the snapshot, deferred:** the frame thread's height queries read
    only the Cartographer's thread-safe estimate; the dev views and
    `--check-seen` read between turns under a hold. It returns with
    terrain edits.
  - **The pool at nice 5** (`--worker-nice N`), kept after measuring (e).
  - **Mail merges** while it waits: the latest viewpoint, time, budgets and
    settings; every install, in order; the latest rules and signals (a
    read-back and a sweep are streams).
  - **Installs reported to the turn** (`Renderer::takeInstalls`), its draw
    pass reading its own record of them, so it asks nothing of the
    renderer.
- **Built:** `SurveyorDraw::turn(Mail) -> Output` (a); the urgent lane and
  `MailActor` (`src/mail_actor.h`), `SurveyorActor` one (b); take-then-post
  free-running, holds for reads between turns (c); per-thread offline and
  online (the build's wait for its workers now runs inside the turn).
- **Verification:** at every step lockstep on the fixed clock identical to
  the references on the HD 620 (the five baselines and their captures,
  walk, jump); ctest 41/41 Release and Debug, repeatedly under `-j4`;
  ThreadSanitizer quiet (`tsan_concurrency`, now 190 s). New tests: the
  batch equals the frame's old pieces frame by frame (`testTurnAsPieces`);
  the actor in lockstep equals inline turns through a pause with new rules
  in it; the free-running random-order terrain built through the actor
  (taking, posting, holding and asking heights beside its turns) equals
  the inline executor's node by node; a mail actor beside a busy pool
  loses no mail, never overlaps turns, keeps mail order and starts nothing
  during a hold. In the app, walk, jump and a random-order walk
  free-running validated every frame, their worlds compatible with
  lockstep's (584, 457 and 589 nodes, no conflicts).
- **Measured on the HD 620** (`tools/frame_baseline.sh`, v0.2.31 built and
  run beside it, alternating, two runs each; ms):

  | Case | v0.2.31 worst | v0.2.32 worst | Frames over 33.3, v0.2.31 → v0.2.32 |
  |---|---|---|---|
  | walk | 25.7, 27.2 | 30.3, 23.5 | 0, 0 → 0, 0 |
  | standing | 27.2, 24.6 | 26.8, 22.9 | 0, 0 → 0, 0 |
  | jump | 46.7, 44.1 | 29.7, 24.9 | 1, 1 → 0, 0 |

  The claim holds: no frame over 33.3 ms; the jump's cold plan (26 to
  35 ms) is off the frame thread. The frame thread's time handing the
  terrain off (`terrain.frame_us`): under 0.1 ms on average, at most 0.7
  to 3.7. The turns: 1.3 to 2.8 ms on average, at most 34.5 (the jump's
  cold plan); a turn's mail waits 0.1 to 0.2 ms on average to start, at
  most 28.8 (behind that plan); the plans lag the camera by 1 frame on
  average, at most 3 (5 in an earlier run). With lockstep's hand-over the
  frame's extra wait was 0.20 ms on average, 8.1 at most (b).
- **The pool's priority** (e; two runs each, idle and beside four busy
  loops at normal priority): frame times the same at nice 0 and 5 (idle
  worst 24 to 33 ms; loaded 30 to 46, ten frames over 33.3 ms in each);
  under load the terrain fills about four times slower at nice 5 (jump's
  whole plan staged by frame 713 to 738 against 173 to 183), the cost of
  yielding to the rest of the host.

---

## v0.2.33 — Fullscreen (closed 2026-12-27)
Status: closed 2026-12-27, tagged `v0.2.33`.
- **Built:** `window.fullscreen` (`true`: the primary monitor at its
  current mode; `[w, h]`: the nearest video mode, a mode change);
  `--fullscreen`, `--windowed`, `--fullscreen-mode WxH`, `--window-size
  WxH`; F11 toggles fullscreen and back to the window as it was (the key
  `input/debug-keys` had left free for it). GLFW makes the window the
  monitor's, which asks xfwm4 to bypass compositing
  (`_NET_WM_BYPASS_COMPOSITOR`; `unredirect_overlays` is on). The mode is
  logged at the start and at each toggle. Before it, measuring v0.2.33's
  old plan: the frame's phases each frame and before each slow interval
  (`frame.phase.*`, `frame.slow.*`), the terrain's staging
  (`terrain.stage_us`), the GPU's frames over 16.7 ms.
- **Verification:** fullscreen and back by F11 (scripted keys) and by the
  flags on the HD 620's host; a capture taken fullscreen is 1920 × 1080,
  one taken after toggling back is the window's size; lockstep's
  references unchanged (windowed); ctest 41/41 Release and Debug, with the
  scenario field's parsing.
- **Measured on the HD 620** (`frame_baseline.sh`, two runs each; slow:
  intervals over 20 ms, summed over walk, standing and jump):

  | Configuration | Slow intervals | Frames over 33.3 ms | GPU mean (walk, standing, jump), ms | GPU frames over 16.7 ms |
  |---|---|---|---|---|
  | windowed, the scenarios' sizes (640 × 360 walk, 1280 × 720 the others) | 107, 100 | 0, 0 | 5.7, 10.1, 9.2 | 4, 4 |
  | windowed 1280 × 720 | 116, 123 | 0, 0 | 11.6, 10.0, 9.0 | 2, 7 |
  | fullscreen, 1280 × 720 mode | 85, 80 | 0, 0 | 12.2, 12.4, 12.1 | 24, 10 |
  | fullscreen, native 1920 × 1080 | 1600, 1566 | 12, 8 | 21.5, 19.0, 18.8 | 2772, 2693 |

  - **The compositor's part:** at the same size, fullscreen has about a
    third fewer slow intervals than windowed (85 and 80 against 116 and
    123); the rest stay, with the swapchain acquire still their longest
    phase, so most are presentation's pacing, not compositing.
  - **Native resolution is beyond this host** in these scenes: the GPU
    takes 19 to 21.5 ms a frame (frames 20 to 23 ms on average, the
    frames-in-flight wait their longest phase), as expected from
    perf-1080p's 10.7 ms for the lighter test scene.
  - Fullscreen at 1280 × 720 the GPU takes a little longer than windowed
    at that size (12 against 9 to 11.6 ms; more frames over 16.7 ms):
    not explained yet.

---

## v0.2.34 — Fly speed (closed 2026-12-27)
Status: closed 2026-12-27, tagged `v0.2.34`. In place of the priorities
and ageing planned before workers (dropped: `versions.md`).
- **Built:** F3's movement tab, "fly speed" 1× to 10× (logarithmic) on
  free flight, fast or not (`Camera::speedScale`), the resulting speeds
  shown (4 and 16 units a second at 1×, up to 40 and 160).
- **Verification:** ctest 41/41 Release and Debug, with the scaling, its
  clamp and F11's binding tested (`testFlySpeed`); the tab captured on the
  HD 620. The F3 screen's tab bar gains a tab, so the views capture of the
  headless check (`scenarios/views/all_views.json`) will differ from
  `baseline/captures-N` at the arc's end: a rebaseline, reviewed then.- **Fixed, found flying fast:** a coarse node's mesh left drawn
  indefinitely over lower real terrain. A node made as an inner node
  carries no meshes and can become a draw leaf as the rungs move; under a
  held node (an upgrade) it was neither a seen child the swap would mesh
  nor an unmade one it could leave out, so the held node waited for it
  with nothing to mesh it. The draw side asked "made" (`classified`) where
  it meant "made for drawing": one predicate now
  (`TerrainNode::madeForDraw`: uniform, or meshed) for the swap's seen
  children and what it leaves out, the probes, and the build's 3D
  candidates. No longer reproducible; no test added (fast movement's
  tests are to be designed together when it is next looked at). Lockstep
  identical on the HD 620 (baselines, captures, walk, jump); ctest 41/41
  Release and Debug; walk and jump free-running validated every frame.

---

## v0.2.35 — Worker utilisation (closed 2026-12-27)
Status: closed 2026-12-27, tagged `v0.2.35`. Narrowed from the
concurrency telemetry planned before workers (the rest dropped:
`versions.md`).
- **Built:** each worker's time in turns (`dispenser::busy`), and each
  frame the share of its time each worker spent in them
  (`dispenser.worker<i>.busy_pct`, `dispenser.pool.busy_pct`,
  `dispenser.urgent.busy_pct`), shown in F1's goals tab and printed by
  `frame_baseline.sh`.
- **Verification:** the mail actor's test checks the urgent worker's busy
  time is at least what its turns slept and at most the time that passed,
  and the pool's is counted (it fails with the timing removed); ctest
  41/41 Release and Debug; TSan quiet; lockstep identical (walk, jump).
- **Measured on the HD 620** (the run window, two pool workers at nice 5):
  walk: the pool 48% busy (each worker 48%), the urgent worker 17%;
  standing: 12% (11%, 12%), 8%; jump: 17% (17%, 17%), 8%. The walk's
  workers are half idle: filling it isn't bound by their throughput
  alone (the earlier estimate, from the requests' summed time over the
  whole run, put them nearer saturation).
- **The sweep fills spare workers** (what the duty cycles showed): logged
  every 15 frames, the walk's workers were idle while nothing was
  registered and the terrain settled, with 15 to 36 of the sweep's wants
  waiting on its credit (10% of the frame's time, each request charged
  its own, so a request about every 30 frames; a rule from when requests
  ran on the frame thread, and one that never grew with the workers). The
  credit is gone (and `terrain.sweepBuildShare` with it); the sweep still
  builds only while nothing else is wanted, the lowest class, with at most
  `max(1, workers − 1)` of its chains out, so a worker stays free for the
  plan's work (a turn can't be cut short); inline and in lockstep one.
  Settled (the build idle) no longer counts the sweep's work: it is
  background and never ends. On the HD 620, beside the build before it
  (two runs each): the pool busier (walk 47%, 52% → 54%, 54%; standing 10%,
  8% → 19%, 18%; jump 16%, 18% → 31%, 31%), cube requests up (walk 183 →
  272 in one run), slow intervals the same (132, 84 against 91, 93), no
  frame over 33.3 ms in either. Walk and jump free-running validated every
  frame and compatible with lockstep's worlds (621 and 608 nodes, no
  conflicts).
- **New lockstep references** (accepted at the close): the fixed-clock runs
  now build the sweep as they go, so walk is `trees 73832304eeb7e83e meshes
  c4d2e6409a6185b4`, jump `trees b0accc0c68d96941 meshes 02630cf5ce10575f`,
  and four of the five baselines' digests move (underground's stays); every
  baseline capture is identical, and two runs give the same digests.

## v0.2.36 — Cleanup of arc 4 (closed 2026-12-28)
Status: closed 2026-12-28, tagged `v0.2.36`. Closes arc 4.
- **Nomenclature** (the obvious misnomers only): the dead `urgent`
  advertisement flag removed; `terrain.frame_us` → `terrain.hand_off_us`,
  `terrain.hand_over_us` → `terrain.turn_wait_us`, `terrain.goals.*` →
  `terrain.build.*`; the builder's `inFlight_` → `outstanding_`,
  `settled_` → `finished_`; stale comments. "Classified" kept: the design
  docs define it.
- **Options:** `--windowed` removed (`--fullscreen` alone overrides
  `window.fullscreen`); `--seed` and `--at` renamed `--dump-seed` and
  `--dump-at`; removed with their tests: the `SANDBOX_*` warnings and
  CMake carry-over, and the scenario errors for `view.overlays`,
  `world.grid` and `render.mergedQuad`. `--count-fragments` kept.
- **Dead code:** `TerrainBuilder::landed_`, `Renderer::installedVersion`
  and `itemLastSeen`, `FeatureInfo::worldSpace`, `kGridLog2`; found by a
  scan for symbols referenced once and a clang build with extra unused
  warnings (none).
- **Limits that scale with the workers** (a host with more of them was
  held back by fixed caps): the install budget is 1 ms a turn for every
  two pool workers; the sweep casts `terrain.sweepRays` for each chain it
  may have out (the pool's workers less one) and may hold at least twice
  that many requests (32 at least); the staging cap is 64 MB (from 16).
  Measured first on the HD 620's walk: 1.1 installs a turn of a budget of
  about 8, the upload 200 KB at most a frame of 4 MB, staging 67 blocks
  at most of 256. Nothing changes with two workers or in lockstep; a walk
  with `--workers 6` (oversubscribed here, so a smoke test) ran with the
  scaled values and `--check-world` clean.
- **Lockstep audited again:** kept. It was every step's "nothing moved"
  check through the arc and repeated exactly, for about 60 lines of its
  own. Under `--fixed-clock` no decision reads the wall clock. Its blind
  spot: it runs the inline build, so the free-running scheduling is
  checked only by the free-running tests, ThreadSanitizer and the world
  checks.
- **Checked:** identical on the HD 620 on `--fixed-clock` after each
  change (baselines and captures, walk, jump); ctest 41/41 Release (2½
  min) and Debug (4 min); the end-of-arc headless check on lavapipe 51/51
  Release and 52/52 Debug (about 7 min each), the stored captures
  identical to `baseline/captures-1`; the views capture reviewed (the
  version string and F3's new movement tab).
