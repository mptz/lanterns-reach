# Versions — v0.2 arc 4, concurrency (history)

The roadmap's arc 4 entries and the full specifications of v0.2.30 through
v0.2.36, moved from `versions.md` on 2026-12-28 when v0.2.36 closed the
arc. **History, not authoritative:** current decisions live in `DESIGN.md`
and `design/`, the roadmap in `versions.md`. References inside ("below",
"above") point to `versions.md` as it was; code comments citing
"versions.md v0.2.3x" mean this file.

## Arc 4 in the roadmap
**Arc 4 — Concurrency** (v0.2.30–v0.2.36), real workers, parallelising
step by step:
- **v0.2.30 Preparation for concurrency** (detailed below): it begins with a review of arc 4's designs against the code
  (`engine/dispenser`'s worker pool: the eventcount, wake-one and chain
  wake, work items and holds, I/O items, worker count, batching; and
  `engine/frame-thread`'s pacing and waiting), separating what v0.2.31
  needs from early detail to drop or defer. Two questions for it from
  planning the Surveyor's move (v0.2.32): whether the renderer can evict an
  installed mesh on its own (lagged install reports are safe only while
  installed state only grows), and how control turns avoid waiting behind
  generation (an urgent class, headroom kept from generation, or a lane of
  their own). The Surveyor leaves the frame thread in v0.2.32, after
  generation has.
  - **The design review, done (2026-12-27):** what arc 4 builds and what
    stays direction is noted in `engine/dispenser` and
    `engine/frame-thread`. The renderer never evicts an installed mesh (a
    full pool makes the install wait), so installed state only grows and
    v0.2.32's lagged reports are safe; control turns waiting behind
    generation is v0.2.32's to decide, measured. Decided with it: the
    worker count (hardware threads T: T − 2 below 6, T − 3 from 6;
    threads or cores measured once workers exist); a cleanup hands its
    goal actors back to the owner, which frees them into its slab (the
    hand-back's cost to be watched); the frame thread's attempt each
    frame in place of the ticker; lockstep as the one-worker pool with a
    counted share; no registration cap (withdrawal is cheap and pull-time
    ranking wants everything wanted registered; the pull's scan and the
    completed results awaiting install are what to watch).
  - **Hi-Z pyramid timing and refinement: deferred,** unscheduled, to the
    next pass over rendering (lighting, perhaps). Nothing arc 4 builds
    touches GPU culling. v0.2.30's measurements are below; weighing the
    pyramid's cost against its saving needs occlusion switched off on its
    own (`render.cull` turns off frustum culling too).
  - **The terrain as a client, not modelled** (decided at v0.2.30): the
    Surveyor is one actor running one turn at a time, before and after
    v0.2.32, and workers touch only GoalSource, under its mutex, which
    `model/GoalSource.tla` covers; the client's state that workers would
    have shared (the ranking's viewpoint, the frees, the build loop) is
    fixed directly in v0.2.31.
  - **GoalSource's queries outside the mutex** (v0.2.21): `hasDependents()`
    (the terrain's retirement) and `runnable()` (the build) read
    GoalSource's lists unlocked, harmless single-threaded but a data race
    once workers end turns concurrently, and unlike the model, which keeps
    all bookkeeping under the mutex (`GOALSOURCE-BRIEF.md`, H). They become
    queries under the mutex with v0.2.31's.
- **v0.2.31 Worker threads** (detailed below): N workers, the eventcount, wake-one and
  chain wake (their TLA+ model first), GoalSource's mutex and batched
  `withdraw`, TSan. *Claim: generation no longer
  stalls the frame (the worst frames beat the v0.2.20 baseline's), and
  the terrain N workers make has the inline executor's data at every
  node.* `deps/tooling`.
  The install budget a frame, moved from v0.2.22 d:
  a fixed time, at least one install a frame, sized from the bursts
  workers produce (`terrain.install_us`, `install_frame_us`,
  `installs_frame`), counted under `--fixed-clock`. From v0.2.30's review,
  what free-running workers expose in today's code: the build stops
  driving pulls (the frame thread registers and installs; workers pull on
  their own; the 3D share and the sweep's credit become a simple rule
  workers can read, priorities proper being v0.2.34's; a request's cost is
  counted at install); the viewpoint the ranking reads at pull
  (`TerrainBuilder::focus_`) published, not shared; cleanups hand goal
  actors back to the build to free, and GoalSource's counts kept
  thread-safe; meshing's reads of the `StateTable` and the Cartographer's
  mutable state (sampled regeneration's) checked safe. Lockstep is the
  one-worker pool, handed a counted share each frame. Still open for its
  spec: whether decisions' reads of time want a check; which tests move to
  free-running workers.
- **v0.2.32 The Surveyor off the frame thread** (detailed below; adapted
  when specified: exploratory, step by step, and the turn on a dedicated
  urgent worker rather than the pool, with the pool's workers at a lower
  OS priority): first prototyped on the
  frame thread, talking only through batches: once a frame the frame
  thread posts the viewpoint, the seen samples and install reports (item,
  version), calls the Surveyor's turn, and applies its output (uploads,
  retirements, the draw delta) whole in one frame; refactor checks stay
  identical. Then the turn moves to a worker as an urgent actor: a turn
  when mail arrives and none is scheduled or running, taking everything
  pending (installs first, then the signals, the replan, registration);
  the frame thread picks up a finished turn's batch at a fixed point and
  never waits for one (lockstep hands the turn over each frame and waits,
  as now). The draw rule moves with it, reading reported installed state:
  lagged but conservative, since installed state only grows and only the
  Surveyor retires items, so swaps land a frame or two later and no gap
  opens. The Surveyor's own height estimates stay synchronous inside its
  turn; the frame thread's queries (the player's ground, the jump's aim,
  tools) read a published snapshot. *Claim: a plan, cold or warm, is never
  a frame's cost.* `world/surveyor`, `engine/dispenser`.
- **v0.2.33 Fullscreen** (detailed below; decided 2026-12-27, in place of
  the concurrent meshing it was planned for, dropped below): a fullscreen
  mode, and whether the slow frames left are the compositor's.
- **Concurrent meshing to the GPU, once v0.2.33: dropped** (decided
  2026-12-27, after v0.2.32). It had goal actors writing meshes straight into staging
  (the descriptor vector under real concurrency, lock hold-time
  statistics, sync validation), for the claim that the frame thread never
  waits behind work. The design predates the sub-cubes' coarse/fine
  toggle, which keeps each node's meshes on the CPU (for switches, held
  meshes and reinstalls), so writing to the GPU first saves no copy that
  matters; and the cost it would move off the frame thread is small. On
  the HD 620 (walk, standing, jump, three runs after v0.2.32) staging the
  terrain's uploads takes 3 to 42 µs a frame on average, 2.7 ms at most;
  of the 20 to 39 intervals a run over 20 ms, nearly all have the
  swapchain acquire as their longest phase with the CPU phases as usual,
  and only 2 or 3 GPU frames a run exceed 16.7 ms (presentation, not our
  work). The releases after it keep their numbers.
- **v0.2.34 Fly speed** (detailed below; decided 2026-12-27, in place of
  the priorities and ageing it was planned for, dropped below): an F3
  slider flying up to ten times faster, for assessing the terrain at speed
  and for getting about.
- **Priorities and ageing, once v0.2.34: dropped** (decided 2026-12-27).
  It had priorities by distance and render class, ageing, rate caps,
  whether requests split (mask width, measured with workers), and the
  install budget's PI controller on the frame thread's time, for the claim
  that fast flight keeps frame time steady and the terrain degrades to
  coarser levels rather than gaps. Planned before workers and before the
  Surveyor left the frame thread, it is largely overtaken: frame time no
  longer depends on generation (v0.2.31, v0.2.32); the 2D and the held
  parents already cover what the 3D hasn't made; the pull already ranks
  by class and distance; installs run in the Surveyor's turn, so the
  controller has no frame-thread time to steer; ageing and rate caps have
  nothing to arbitrate with the terrain the one pool source. Request
  splitting came closest, but arc 5's worldgen will reshape the
  Cartographer's work, so not the time to tune it. When fast movement
  shows a problem, plans are made for the architecture then in place.
- **v0.2.35 Worker utilisation** (detailed below; decided 2026-12-27,
  narrowed from the concurrency telemetry planned before workers): each
  worker's duty cycle. Dropped from the plan: wait times per source and
  per class (one pool source; per class waits for arc 5's throughput
  tuning, if it wants them), lock hold times and contention (no symptom;
  the frame thread no longer takes the shared locks), the goals tab's
  live list. Its claim, a stall attributed from telemetry alone, was
  largely delivered for the frame by the measurements before v0.2.33 (the
  frame's phases, the slow intervals' longest phase, the GPU's frames over
  16.7 ms).
- **v0.2.36 Cleanup of arc 4** (closed 2026-12-28, detailed below;
  lockstep mode audited again): an audit for
  idiosyncratic or misleading nomenclature; an audit of the command-line
  options for ones that can go; the dead code and simplifications those
  leave; the headless check's views capture rebaselined (F3's movement
  tab, v0.2.34); an audit for choices that hold more capable hardware
  below its limits (fixed per-frame or per-thread budgets, caps and
  counts that don't scale with workers, cores or the GPU, as the sweep's
  credit didn't, v0.2.35).

---

## v0.2.30 — Preparation for concurrency
- Status: **CLOSED 2026-12-27** (tagged `v0.2.30` on c83213c, its last
  commit, after v0.2.31 closed; that commit's project version still reads
  0.2.26, a design release changing no code). Design and measurement; the
  one code-side output is a TLA+ model. Its decisions are in arc 4's
  roadmap entries above and in the design docs.
- **The design review:** what arc 4 builds and what stays direction, in
  `engine/dispenser` and `engine/frame-thread`. In today's code,
  free-running workers would expose four things, all v0.2.31's: the build
  driving pulls, the ranking's unpublished viewpoint, cleanups freeing into
  the build's slab from workers, and shared reads to confirm
  (`StateTable`, the Cartographer's mutable state).
- **Decided:** the Surveyor leaves the frame thread in its own release
  (v0.2.32, after generation), with the draw rule on reported installed
  state (safe: the renderer never evicts an installed mesh); the worker
  count (hardware threads T: T − 2 below 6, T − 3 from 6); frees by the
  owner; the frame thread's attempt each frame in place of the ticker;
  lockstep as the one-worker pool; no registration cap; the terrain as a
  client not modelled.
- **Measured on the HD 620** (Release, `tools/frame_baseline.sh`, two runs;
  ms):

  | Case | Frames | Mean | Max | > 33.3 | > 100 | Terrain update mean / max | Cube requests n, mean, max |
  |---|---|---|---|---|---|---|---|
  | walk | 640 | 20.3, 20.4 | 204.2, 192.3 | 104, 106 | 8, 6 | 11.4 / 202.1 | 200, 30.2, 179.3 |
  | standing | 1,080 | 17.1, 17.1 | 210.6, 193.0 | 27, 29 | 5, 3 | 2.6 / 208.9 | 38, 54.9, 198.9 |
  | jump | 1,080 | 18.4, 18.2 | 184.5, 234.0 | 41, 42 | 7, 5 | 4.5 / 183.3 | 64, 50.4, 172.8 |

  The worst frames are still generation in the frame (lockstep's worker
  holds the baton through a request). The walk is not comparable with
  v0.2.20's (it now moves by frame and covers more ground: 200 requests,
  not 13). Plans in the app: on the walk 30 plans, 3.5 to 4.2 ms on
  average, 8 to 9 ms at worst; the jump's one cold plan 26 to 35 ms.
  Installs, the sweep, samples and the frontier scan each stay under half
  a millisecond at worst.
- **The GPU** (`perf-1080p`, two runs): 10.73 and 10.83 ms a frame against
  v0.2.19's 10.16; the Hi-Z pyramid 1.51 ms as before; the G-buffer 1.86
  and 1.90 ms against 1.45. The scenario, its scene and the passes are as
  at v0.2.19 (the only rendering change since is an item-table barrier
  that runs only in frames whose table changes). **The host, not the
  code:** v0.2.19 built and run beside today's build, alternating, gives
  the same (G-buffer 1.79 and 1.87 ms against 1.89 and 1.82; totals 10.71
  and 10.75 against 10.80 and 10.75). A GPU baseline from another day is
  not a reference: compare builds run side by side. Occlusion, from the last frames of the terrain
  runs: about 2% of 3D quads on the walk, 19% at the jump's last frame,
  45% of the far surface's triangles at the standing far field; the
  pyramid there 0.2 to 0.6 ms at those windows' sizes.
- **The eventcount model** (`model/Eventcount.tla`, `EVENTCOUNT-RESULTS.md`),
  v0.2.31's first step: no lost wakeup, no worker asleep while work waits
  that nobody else will take, ready work drained, every worker exiting
  after `destroy()` (3 workers, 4 items); the invariants also over 96
  million states at 4 workers and 6 items; each of four variants fails its
  property.

## v0.2.31 — Worker threads
- Status: **CLOSED 2026-12-27** (tagged `v0.2.31`). Built as specified,
  with the adaptations agreed while building (in `releases.md`): the 3D's
  share left to the pull's classes, the sweep one chain out at a time,
  the install budget a placeholder no run reached. Both halves of the
  claim hold (worst frames 24 to 49 ms against 179 to 210; every node's
  data equal between modes and orders).
- **The aim:** free-running workers take generation off the frame thread.
  *Claim: generation no longer stalls the frame (the worst frames beat
  v0.2.30's), and the terrain N workers make has the inline executor's
  data at every node.*
- **Decided while planning** (v0.2.30): the items in its roadmap entry
  and v0.2.30's review; lockstep stays the reduced-concurrency mode for
  refactor checks, now the one-worker pool.

### Scope
- **a. The pool** (`engine/dispenser`): N workers by the count rule, the
  one acquisition point, waking as modelled (epoch, `atomic::wait`,
  `notify_one`, chain wake), exit items at `destroy()`. Lockstep: the pool
  with one worker plus a call on the frame thread that runs a counted
  share now and waits; the share is what the build's per-frame budget
  admitted (under `--fixed-clock`, counted requests).
- **b. Reclamation with free-running workers:** a worker offline while it
  waits and online as it wakes; the frame thread offline across its waits
  (the pacing wait, a minimised window) and making an attempt each frame;
  a cleanup handing its goal actors back to the build, which frees them
  into its slab at its update; GoalSource's counts kept thread-safe.
- **c. GoalSource under its mutex:** its lists and queries (`runnable`,
  `hasDependents`), batched `withdraw`, the check against a cleanup of a
  running goal actor lifted.
- **d. The build no longer drives pulls:** the frame thread registers what
  the plan wants and installs what has completed, within an install budget
  a frame (a fixed time, at least one install, counted under
  `--fixed-clock`); workers pull on their own, ranked against a published
  viewpoint; the 3D share and the sweep's credit become a simple rule
  workers can read; a request's cost is counted at its install.
- **e. Shared reads made safe:** meshing's reads of the `StateTable`
  against the frame thread's interning; the Cartographer's mutable state;
  the frame thread's height estimates beside workers' generation (the key
  cache has its mutex).
- **f. Tests:** the threaded GoalSource and Dispenser tests on
  free-running workers, a stress test of the pool, and one terrain built
  by N workers compared with the inline executor's node by node; all of
  them under ThreadSanitizer; in lockstep only the check that it builds
  the inline terrain. Settled while building: which further tests move
  to free-running workers, and whether decisions' reads of time want a
  check.
- **g. Measured:** the frame baseline against v0.2.30's; the hand-back's
  cost; the pull's scan of the runnable set; completed results awaiting
  install; hardware threads against full cores for the worker count, with
  the host's responsiveness judged.

### Acceptance criteria
1. Build and `ctest` pass, Release and Debug, no warnings; ThreadSanitizer
   quiet over the threaded tests.
2. On the HD 620, the worst frames of walk, standing and jump beat
   v0.2.30's (the claim's first half).
3. Walk and jump made by N workers have the inline executor's data at
   every node (`--write-world`, `tools/compare_worlds.py`), in the ranked
   order and a random one.
4. Lockstep on `--fixed-clock` is identical to v0.2.30 (baselines and
   their captures, walk, jump): the refactor check across the change.
5. The measurements of g recorded.

## v0.2.32 — The Surveyor off the frame thread
- Status: **CLOSED 2026-12-27** (tagged `v0.2.32`; a, b, c, e, f, g
  built, d deferred, below; notes and measurements in `releases.md`). The
  claim holds: no frame of walk, standing or jump over 33.3 ms on the HD
  620, plans lagging the camera by a frame on average. Exploratory: v0.2.31 holds 60 fps,
  so each step stands on its own and is judged before the next; stopping
  after any of them is a result.
- **The aim:** the Surveyor's turn leaves the frame thread without
  stalling behind generation. *Claim: a plan, cold or warm, is never a
  frame's cost (no frame of walk, standing or jump over 33.3 ms; v0.2.31's
  jump had one, its cold plan), and plans lag the camera by a measured,
  small number of frames.* `world/surveyor`, `engine/dispenser`,
  `engine/frame-thread`.
- **Decided while planning** (adapting the roadmap's "urgent actor in the
  pool", discussed 2026-12-27):
  - **A dedicated urgent worker, not the pool.** A turn can't be
    preempted, and on the HD 620's host a pool request averages 45 to
    90 ms and reaches 300 to 400, so an urgent Surveyor turn would still
    wait for a worker to finish one. The urgent worker is a Dispenser
    worker that pulls only urgent sources: one acquisition point,
    reclamation, halts and shutdown as for the pool. It sleeps on the
    eventcount between turns, so it stands outside the count rule (busy
    only while a plan runs; a warm plan 1 to 4 ms, a cold one 26 to 35).
    Other light actors may join it later; what it admits must be short,
    and its occupancy and waits are measured from the start.
  - **The pool's workers at a lower OS priority:** a modest `nice` (about
    +5, `setpriority` per thread on Linux; elsewhere nothing yet), the
    frame thread and the urgent worker at normal. Inside the process it
    changes little (threads don't outnumber hardware threads, and
    priority doesn't touch two hyperthreads sharing a core); its effect is
    generation yielding to the rest of the host (compositor, driver,
    desktop). Never `SCHED_IDLE`: a worker holding a lock could then
    starve under a loaded desktop (priority inversion). Critical sections
    shared with the frame thread stay short, and the frame thread's lock
    waits are measured.

### Scope
- **a. Batches, on the frame thread** (a refactor: lockstep identical):
  once a frame the frame thread posts the viewpoint, the seen samples, the
  install reports (item, version) and the time; calls the Surveyor's
  turn; and applies its output (uploads, retirements, the draw delta, its
  stats) whole, in that frame. Settled while building: where
  `SurveyorDraw` divides between the frame thread's side (the renderer's
  hand-off, the flags it applies) and the turn.
- **b. The urgent worker** (`engine/dispenser`): a worker pulling only
  urgent sources, woken through the eventcount; in lockstep the turn is
  handed over each frame and waited for, as now. The Surveyor as an
  actor: a turn when mail arrives and none is scheduled or running,
  taking everything pending (installs first, then the signals, the
  replan, registration).
- **c. Off the frame thread:** the frame thread picks up a finished
  turn's output at a fixed point in the frame and never waits for one;
  the draw rule moves with the turn, reading reported installed state
  (lagged but conservative: installed state only grows, and only the
  Surveyor retires items).
- **d. The snapshot: deferred** (decided while building, 2026-12-27).
  The frame thread's terrain queries (the player's ground, the jump's
  aim, and tools through them) read only the Cartographer's height
  estimate, already safe beside workers since v0.2.31, so they run beside
  a turn as they are; the dev views and `--check-seen` read between turns
  under a hold (c). It returns when a frame-thread query needs the
  Surveyor's or the world's state: with terrain edits, the ground under
  the player and a tool's aim depend on edited chunks, not the generator
  alone, so they will read a published snapshot (the one it replaces
  freed through QSBR) or ask the state's owner.
- **e. The pool's priority** lowered (above), measured on its own.
- **f. Tests:** the Surveyor's turn on the urgent worker under
  ThreadSanitizer; mail waking a turn (none lost, never two at once); a
  terrain built through it against the inline executor's node by node;
  lockstep identical.
- **g. Measured:** the wait from mail to a turn's start; the turn's time,
  warm and cold; the plan's lag (frames from a viewpoint posted to its
  output applied); the frame baseline against v0.2.31's, side by side;
  the frame thread's lock waits; a run beside a CPU-heavy job on the
  host, with and without e (worst frames, and the desktop's
  responsiveness judged).

### Acceptance criteria
1. Build and `ctest` pass, Release and Debug, no warnings;
   ThreadSanitizer quiet over the threaded tests.
2. After a, lockstep on `--fixed-clock` is identical to v0.2.31 (the
   baselines and their captures, walk, jump).
3. On the HD 620, no frame of walk, standing or jump over 33.3 ms (the
   claim).
4. Walk and jump have the same data at every node across modes
   (`--write-world`, `tools/compare_worlds.py`), ranked and random.
5. The measurements of g recorded, and each step's go or stop judged.

### Out of scope
Meshing straight to the GPU (v0.2.33, since dropped); priorities and ageing (v0.2.34, since dropped);
splitting long requests or partial completion; other actors on the
urgent worker.

## v0.2.33 — Fullscreen
- Status: **CLOSED 2026-12-27** (tagged `v0.2.33`; notes and measurements
  in `releases.md`). Fullscreen at 1280 × 720 has about a third fewer slow
  intervals than windowed, the rest presentation's pacing; native
  1920 × 1080 is GPU-bound on the HD 620 in these scenes.
  Added while building: `--fullscreen-mode WxH` and `--window-size WxH`,
  for measuring both ways at one size.
- **The aim:** a fullscreen mode, a good option in itself; and with it,
  whether the slow frames left after v0.2.32 (20 to 39 a run over 20 ms,
  the swapchain acquire their longest phase) are the compositor's. On the
  HD 620's host xfwm4 composites, and unredirects a window that covers the
  screen (`unredirect_overlays`); GLFW asks for the bypass
  (`_NET_WM_BYPASS_COMPOSITOR`) on a window fullscreen on a monitor.
  *Claim: fullscreen, frames go to the display without the compositor; what
  that does to the slow frames is measured, not promised.*

### Scope
- **a. Fullscreen:** `window.fullscreen` in a scenario, `true` for the
  primary monitor at its current mode (no mode change), or `[width,
  height]` for the nearest video mode (a mode change, for a host short of
  native resolution); `--fullscreen` and `--windowed` override it; the
  mode logged at the start.
- **b. F11** toggles fullscreen and back to the window as it was.
- **c. Measured on the HD 620:** the frame baseline windowed and
  fullscreen (the slow intervals, their longest phases, the GPU's frames
  over 16.7 ms), at native resolution and at a lower mode, beside a
  windowed run at the same size, so the compositor's part is told from
  the resolution's.

### Acceptance criteria
1. Build and `ctest` pass, Release and Debug, no warnings.
2. Fullscreen and back works on the HD 620's host (F11, and both flags);
   captures are taken at the fullscreen size.
3. Lockstep's references unchanged (windowed, as before).
4. The measurements of c recorded, with what they say about the
   compositor.

## v0.2.34 — Fly speed
- Status: **CLOSED 2026-12-27** (tagged `v0.2.34`). With it, a fix found
  flying fast (`releases.md`): one predicate for "made for drawing".
- **The aim:** fly up to ten times faster, to see how the terrain keeps up
  and to get about. *Claim: none beyond the slider working.*

### Scope
- **a.** F3's new movement tab: "fly speed", 1× to 10× (logarithmic), on
  free flight fast or not (`Camera::speedScale`), with the speeds it gives
  in units a second (4 and 16 at 1×).

### Acceptance criteria
1. Build and `ctest` pass, Release and Debug; the speed's scaling and its
   clamp tested.
2. The tab shows and works on the HD 620's host.
3. Lockstep's references unchanged (scripted runs move the camera
   themselves).

## v0.2.35 — Worker utilisation
- Status: **CLOSED 2026-12-27** (tagged `v0.2.35`; notes in `releases.md`).
  With it, what the duty cycles showed: the sweep fills spare workers in
  place of its credit, and lockstep's references moved (accepted).
- **The aim:** a clear indication of each worker's duty cycle.
  *Claim: the share of time each worker spends in turns is in telemetry,
  the F1 goals tab and the frame baseline.*

### Scope
- **a.** The Dispenser times each worker's turns (`dispenser::busy`: the
  pool's by index, then the urgent worker's; a running turn counts the
  part done, so a sample mid-turn isn't lumpy).
- **b.** Each frame, the share of its time each spent in turns:
  `dispenser.worker<i>.busy_pct`, `dispenser.pool.busy_pct` (the pool's
  mean), `dispenser.urgent.busy_pct`; in the F1 goals tab's Dispenser
  table; printed by `tools/frame_baseline.sh`.

### Acceptance criteria
1. Build and `ctest` pass, Release and Debug; ThreadSanitizer quiet; the
   busy time checked against what turns are known to have taken.
2. Lockstep's references unchanged.
3. Measured on the HD 620 (walk, standing, jump).

## v0.2.36 — Cleanup of arc 4
- Status: **CLOSED 2026-12-28** (tagged `v0.2.36`; notes in `releases.md`).
  Closes arc 4.

### Built
- **Nomenclature:** the obvious misnomers (group A): the dead `urgent`
  advertisement flag removed; metrics renamed (`terrain.hand_off_us`,
  `terrain.turn_wait_us`, `terrain.build.*`); the builder's lists
  (`outstanding_`, `finished_`); stale comments. "Classified" kept (the
  design docs define it).
- **Command-line options:** `--windowed` removed; the terrain dump's
  `--seed` and `--at` renamed `--dump-seed` and `--dump-at`; the
  `SANDBOX_*` carry-overs (environment and CMake) and the scenario
  migration errors (`view.overlays`, `world.grid`, `render.mergedQuad`)
  removed; `--count-fragments` kept.
- **Dead code:** what nothing read (`TerrainBuilder::landed_`,
  `Renderer::installedVersion` and `itemLastSeen`,
  `FeatureInfo::worldSpace`, `kGridLog2`); the `--fullscreen` override a
  plain bool.
- **Limits that held more capable hardware back:** the install budget 1
  ms a turn for every two pool workers; the sweep's rays
  (`terrain.sweepRays`) for each chain it may have out, and the requests
  it may hold at least twice those chains; the staging cap 64 MB (from
  16). Unchanged with two workers and in lockstep. Left as they are, with
  room or not a rate: the upload budget (walk's peak 200 KB a frame of 4
  MB), the wanted set's cap, the sample walks, lockstep's terrain budget,
  the mesh pool and item caps.
- **Lockstep audited again:** kept (`sim/concurrency-model`, "Lockstep
  mode"): the "nothing moved" check of every step of the arc, repeating
  exactly, for little code of its own; no decision reads the wall clock
  under `--fixed-clock`. Its blind spot named: it runs the inline build,
  not the free-running scheduling. The docs brought up to the urgent
  worker's hand-over.
- **The end-of-arc headless check** on lavapipe: 51/51 Release, 52/52
  Debug, the stored captures identical to `baseline/captures-1`; the
  views capture reviewed (it differs only in the version and F3's
  movement tab).
