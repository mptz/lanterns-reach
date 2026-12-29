# Versions — point-release roadmap

Incremental point versions, each a runnable slice that validates a thin layer of
the architecture. A version lists what it proves, its fully-specified scope, and
any dependency/decision notes. Versions are build targets, not design decisions —
the design lives in `DESIGN.md` + `design/*`; this file says *in what order* we
realize it.

## How to read this file (read this first)

The repository is the whole record: `DESIGN.md`, `GLOSSARY.md`,
`design/*.md` and this file. Read `GLOSSARY.md` first for the vocabulary. A
version's entry states its scope and the build choices the design leaves
open, and names the `group/slug` entries it builds; **read those entries**,
which specify the design itself (from v0.2 on, entries reference the design
rather than restating it). Rules:

- **This file is authoritative for a version's SCOPE.** Where a version entry
  specifies something concrete (vertex count, shading formula, controls), build
  exactly that — do not expand scope from the broader design docs. The design
  docs describe the *eventual* game; a v0.x entry is a deliberately small slice
  of it and says what is explicitly OUT of scope.
- **`group/slug` references** (e.g. `coords/f64-authoritative`) resolve to a
  `## ` / `### ` heading in some `design/*.md` file — grep for the slug. Read the
  referenced entry when you need the rationale, but the version entry already
  states what to do.
- **The design captures our intentions at the time it was written,** and
  we are open to adapting it as building teaches us things. An
  adaptation is discussed, never made silently: when the code or a
  measurement says the design should change, raise it, and change the
  design once agreed. Detail written before anything was built is
  direction, reviewed when the release that builds it is prepared (rule
  8), not a commitment. If a choice is genuinely unspecified and you must
  make one to proceed, pick the simplest reversible option, implement it,
  and record what you chose in `releases.md` at the repo root (the
  per-release choices, results and measurements; `BUILD.md` is how to
  build). Don't block on it.
- **Platform:** development happens on machines with a GPU and a display
  (`engine/reference-hardware`); there is no separate headless authoring
  host. The build still needs no display to compile, link or run `ctest`,
  and the automated suite runs headlessly (lavapipe under Xvfb), so it is
  reproducible and runs anywhere.
- **Testing conventions:** a test executable (`beacon_tests`, its sources
  split by module from v0.2.1) with a minimal in-house `CHECK(expr)` macro (no test framework dependency),
  registered with CTest; Python tool checks registered as CTest tests;
  `ctest --test-dir build` passes headlessly. Display-required checks run
  on lavapipe under Xvfb (`tools/headless_check.sh`) where noted; the owner
  confirms the rest by eye, interactively.
- **`attic/` is history, not authoritative:** don't read it unless a task
  points there.
- **Verification is part of the task.** Each version lists **acceptance
  criteria**; the build is not done until they pass (or, if they can't be checked
  headlessly, until the headless subset passes and the display-dependent ones are
  clearly listed for the owner to confirm interactively).
- **Image-reproduction criteria are judged by cost and benefit, not as
  rigid gates**. This covers only the criteria that ask
  for a scene to be reproduced near pixel for pixel: pixel-checked
  captures, and comparisons between captures of one view (meshers, quads).
  Every other criterion is a gate as stated. A failing image criterion is
  resolved by a fix, or by a disposition the owner accepts (deferred,
  accepted as is, or the criterion changed), and recorded in `releases.md`.
  A failure doesn't by itself mean a fix: whether an imperceptible or
  barely perceptible difference is worth addressing is weighed against what
  fixing it costs, and the agent brings that weighing (what the difference
  is, whether it shows, what a fix would take) rather than starting the
  fix.
- **Captures are regression detectors, not specifications.** A
  **pixel-checked** criterion (glossary; from v0.2.5, replacing
  "pixel-identical") catches unintended change; it is never a reason to
  keep a slower or worse design. A capture is compared with its reference
  by visible difference (`tools/compare_captures.sh`): a differing pixel
  passes if its colour is within 1/255 of a pixel of the other image at
  most one pixel away, so a texel seam or an edge moved by a pixel passes
  while a wrong tile or tint, a missing face or a crack line doesn't; what
  remains fails only as a connected cluster of 4 or more pixels. The live
  text of the F1 and F7 panels is masked. Exact identity is still reported,
  and differences that pass are listed in `releases.md`, not investigated.
  Criteria of closed releases keep their wording (they were checked
  exactly). Comparisons that hold a property rather than catch change
  (order invariance at 1/255, the variant runs exactly, for determinism)
  keep their own tolerances. When a capture fails the check,
  investigate the cause far enough to say what it is and whether it shows,
  and record it in `releases.md`; if it is the
  expected consequence of a sound change (different triangulation, a
  compiler's floating point), say so, and the owner rebaselines after
  inspecting it. Exactness that matters is held by its own test (face sets,
  digests, absorbance), not by pixels.

---

## v0.1 — the throwaway harness (closed 2026-11-04)
Each point release validated one thin layer of the eventual design, so that
v0.2 inherits working pieces. The full specifications are history in
`attic/versions-v0.1.md`; what later releases keep is in the design docs
(the world query API in `core/opaque-chunk-queries`, the one downcast site
in `coords/typed-positions`, and the testing conventions above).

| Version | Delivered |
|---|---|
| v0.1 | one lit, textured block and a free camera: Vulkan 1.3, the f64/f32 rebase |
| v0.1.1 | four textured blocks: textures and several objects |
| v0.1.2 | hygiene, the dev UI (Dear ImGui), function-key overlays, light tests, harness bindings |
| v0.1.3 | block orientation (24 rotations, symmetry types), JSON block definitions, per-face textures, material ID |
| v0.1.4 | PBR shading, dynamic point lights, emissive blocks, AgX tonemap |
| v0.1.5 | the intention layer, two hotbars, an editable grid behind `WorldQuery`, raycast targeting, place and break |
| v0.1.6 | commutative translucency (MBOIT) and the order-invariance test |
| v0.1.7 | preview mode, edit sets, wrench, shovel, the orientation ghost, held containers |
| v0.1.8 | 16×16 block textures, anti-aliased nearest sampling, mipmaps, variant sets |
| v0.1.9 | code review and refinement (`attic/REVIEW-v0.1.md`), closing v0.1 |

---

## v0.2 — Octree terrain, the concurrency model and the first soft simulation (overview)
- Status: **restructured around octree terrain** (the earlier chunk-first
  roadmap is in git history). v0.2.0 is built and kept as written;
  v0.2.1 keeps its specification, renumbered stand-ins aside.
- **Goal:** a durable world representation first, then concurrency, then
  simulation. Terrain is a sparse octree of terrain nodes, generated
  strictly coarse to fine and refined progressively (`world/surveyor`,
  `world/octave-pyramid`), with chunks' Bricks at its full-detail leaves; it is
  built single-threaded, then driven by goals (`engine/dispenser`'s
  `GoalSource`), then made concurrent. Only then do chunks become
  simulation objects: actors in a Vicinity (`world/chunk`, `sim/vicinity`),
  proven by a first slice of soft simulation. Hard simulation (conserved
  objects, scarce resources) is v0.4.
- **The order follows the data's dependencies:** a chunk's Brick is a leaf
  TerrainNode's, which needs its ancestors, so terrain nodes come before
  chunk actors, and a chunk mesh wanted as a goal pulls everything outside
  in.

### How v0.2 point releases are made
1. **Small:** one build session plus refinement each; v0.2 has 20 or more.
2. **One claim each:** a release opens with the single design claim it
   proves and the test that would fail if the claim were false.
3. **One new thing at a time:** a release adds a new structure or a new
   concurrency mechanism, never both. Structure is proven single-threaded
   first, then made concurrent.
4. **Specs reference the design, they don't restate it:** a release lists
   the design slugs it builds and states only the build choices the design
   leaves open (layouts, placeholder numbers, scenarios, harnesses), so a
   design change doesn't silently make the spec wrong.
5. **Stand-ins are explicit and expire:** an interim shortcut is named with
   the release that removes it.
6. **Every release ends healthy:** playable, the headless suite green, prior
   captures identical.
7. **Measurements are deliverables:** a release that can first measure an
   open number records it in `releases.md`, naming the machine it was
   measured on (`engine/reference-hardware`).
8. **Detail just in time:** only the next one or two releases are fully
   specified; the rest are one line (claim and slugs) and are detailed when
   the release before them starts building. The same holds for the design
   docs: each arc's preparation reviews the entries the arc builds against
   the code, and decides only what the arc builds; detail for later arcs
   stays direction, and may change or go when its time comes.

**Template for a detailed release:** Claim (and the falsifying test) ·
Builds on (prior release, design slugs) · Scope (build choices only) ·
Stand-ins (each with its expiry) · Out of scope · Acceptance (headless, then
display-required) · Measurements.

### Rules for all of v0.2
- **The v0.1 game layer is unchanged:** hands, hotbars, tools, edit sets,
  preview, the X ghost, containers and the inventory stub (capacity-1 slots
  and held containers, not conserved). The real inventory and scarce
  resources belong to v0.4; the player's body to its write-up in `sim/concurrency-model`.
- **Named constants** as in v0.1.9: every tuning value new in v0.2 is named,
  defined once and explained (a reason, or "placeholder" / "arbitrary").
- **The stored captures are seven lit views of `scenarios/test-scene.json`.**
  Their references are rebuilt from the newest `baseline/captures-N` tag
  (`tools/capture_baseline.sh`); a rebaseline is reviewed images, then a new
  tag. Tests that want a realistic scene use the test scene, and tests of one
  mechanism use narrow fixtures of their own (v0.2.19).
- **No persistence in v0.2:** edited chunks stay in memory and are never
  evicted. (The persistence design is settled, `sim/concurrency-model`; it is
  built later.)
- **Testing: one world implementation.** Tests exercise the real chunk,
  octree and goal code, not a parallel world built for testing.
  - **Test and mocking APIs are added as needed** (inspection, forcing a
    representation, meshing one chunk under different neighbourhoods,
    running goals in a chosen or random order, dropping or duplicating
    nudges), kept out of production: compiled only into test builds or
    reachable only through a test-only access type.
  - **Tests may run under tighter constraints than production,** each in
    one mode chosen by what it tests, never every test in two: the bulk
    inline (no worker); free-running workers under TSan for what only
    overlap can show (lockstep hides races, lost wakes and late results);
    lockstep (one worker taking turns with the frame thread,
    `engine/dispenser`) for refactor checks (`sim/concurrency-model`).
  - **Once workers exist, play always has at least one free-running
    worker;** lockstep is selected only by tests or a flag of verification
    runs.
  - A new test-only API or test-only representation is called out in
    `releases.md`.

### Stand-ins in v0.2, and when they expire
- **Frame-thread `apply`** (edits written by the frame thread to the chunk
  holding them): until v0.2.51, when edits go through the Vicinity.
- **The toy generator** (`terra_toy`, behind the Cartographer API, with
  stub keys): until v0.3, real worldgen. Since v0.2.16 d it samples one
  worldwide noise field built from our own kernels (`src/noise`), with
  corner ownership by key region and no blending (`worldgen/seed-keys`).
  Its height comes from the per-octave shaping engine (`landmass`, ridged
  mountains, a terrace control, `erosion`; `worldgen/terrain-shaping`);
  `uplift`, `detail`, `weirdness` and `overhang` are off and the crust is
  impenetrable, so there is no true 3D terrain (`design/worldgen.md`,
  "As built"). Its surface is declared to
  ±8,192 ft and clamped. Materials are a handful (air, grass on top, a
  soil crust, stone below), with **a coarse block's material that of its
  topmost visible cell**, not the majority, so grassy hills stay green at
  4 units (`render/terrain`).
- **Water as a stand-in** until fluids: static water in chunks and opaque
  water bands in coarse terrain (v0.2.14 f), not simulated.
- **Sampled regeneration, single-threaded:** it varies only the cache and
  the order of requests, not the thread; until the workers overlap
  (v0.2.31). (The entry guard became the Dispenser's worker marker in
  v0.2.23 d; the frame thread's synchronous height estimates are its one
  named exception, `TerrainSource::heightAt`, until planning leaves the
  frame thread.)
- **Replanning on the frame thread** within a budget a frame, and the
  height probes (`Terrain::heightAt`) synchronous there, cached at tile
  centres (`world/trees`): until planning leaves the frame thread (v0.2.32;
  hysteresis landed in v0.2.16).
- **No Bricks kept and no edits in terrain** (v0.2.12: the stand-in Vicinity
  and the edited leaf moved out): until the Vicinity (arc 6) and edits
  through it (v0.2.51), several chunks (v0.2.52). **The simulation distance
  as a constant** of 256 blocks: until the Vicinity.
- **Edited chunks are held at full detail and never coarsened** (no
  override grids in ancestors): until override grids are designed
  (`world/surveyor`'s open question).
- **A tool user standing in for the body** in the Vicinity (it turns
  preview-and-commit edit sets into edit messages; no physics): until
  the body is written up (`sim/concurrency-model`).
- **Edit latency of 2–4 frames accepted** from v0.2.31 (worker threads),
  measured rather than hidden; `tools/breaking-as-action` is the eventual
  answer.

### Roadmap
Releases are grouped into **arcs**. Each arc after the
first starts at a multiple of ten, opens with a **preparation** release
and ends with an **operations** release and then a **cleanup** release;
the numbers between arcs stay unused. Preparation and cleanup contents are
decided when the release before them starts building (rule 8):
- **Preparation:** review the arc's designs against the code as it stands,
  detail the arc's first releases, and build the test scaffolding and
  refactors the arc will need, with no new claim about the world.
- **Cleanup:** disposition the arc's open items (done, scheduled or
  dropped, as v0.2.4 did), retire the stand-ins that expire, remove dead
  code, bring the design docs and `BUILD.md` up to date, and refresh the
  capture references.

The roadmap was renumbered into arcs on 2026-11-29, and v0.2.12 split later; the old numbers used by the release notes and git history are mapped in `attic/versions-v0.2-arc1.md`.
On 2026-12-25 a worldgen increment became arc 5: the arcs after
arc 4 moved up one and their releases by ten (the Vicinity v0.2.40–.46 to
arc 6, v0.2.50–.56; soft simulation to arc 7, v0.2.60–.65; coarse blocks
beyond the handover to arc 8, v0.2.70–.75; the final release v0.2.70 to
v0.2.80). Notes and commits before that date use the old numbers.

**Arc 1 — The chunk payload** (v0.2.0–v0.2.8, closed 2026-11-29),
single-threaded. The full specifications and the roadmap's arc 1 entries
(with v0.2.4's dispositions of the open items) are history in
`attic/versions-v0.2-arc1.md`; what later releases keep is in the design
docs.

| Version | Delivered |
|---|---|
| v0.2.0 | scenario files (`include`, unknown fields as errors), `main.cpp` split |
| v0.2.1 | the world as one 64³ chunk: a palette Brick at one width |
| v0.2.2 | uniform, every palette width, promotion, the reverse lookup, compaction, the content digest |
| v0.2.3 | the bitmask greedy mesher per representation, same faces as per-cell |
| v0.2.4 | block definitions with ULIDs, state hashes, the interned state table; open items dispositioned |
| v0.2.5 | packed 8-byte quads, translucent merging, a cutout block |
| v0.2.6 | the mesh pool: device-local meshes, staging blocks, the record list |
| v0.2.7 | logging, telemetry, Tracy, the developer views (F-keys, Right Alt features) |
| v0.2.8 | cleanup: the roadmap in arcs, notes summarized, docs reconciled, the engine named Beacon |

**Arc 2 — Terrain, coarse to fine** (v0.2.10–v0.2.19, closed 2026-12-20),
single-threaded. The full specifications and the roadmap's arc 2 entries
are history in `attic/versions-v0.2-arc2.md`; what later releases keep is
in the design docs.

| Version | Delivered |
|---|---|
| v0.2.10 | preparation: design and specification only (one tree over the view, what nodes keep, Terra's bias, the first look) |
| v0.2.11 | the Cartographer in its own library behind an include boundary: requests, keys and the key cache, the toy generator, sampled regeneration |
| v0.2.12 | two trees: a quadtree of column nodes (2D) over the view and an octree of cube nodes (3D) near the viewpoint; reverse-Z depth |
| v0.2.13 | visibility feedback: CPU frustum culling, signals read back from the lighting pass, eager and retiring nodes |
| v0.2.14 | coarse 3D to the handover: height probes, coarse Bricks in rungs of 2, 4 and 8 units, water in cells |
| v0.2.15 | far surfaces: haze, triangle surfaces to a pixel tolerance, slope normals, direct sampling, per-octave terrain shaping |
| v0.2.16 | motion: hysteresis, the trees' state model and draw rule, GPU-driven draws with Hi-Z occlusion, one worldwide noise field, the octree overhaul (octants as nodes, sub-cubes, seen samples and probes) |
| v0.2.17 | the moving sun, from world time in closed form or fixed |
| v0.2.18 | F1's terrain tab, summaries in place of histograms, the 64³ test scene and seven stored captures rebuilt from `baseline/captures-N` |
| v0.2.19 | cleanup: tests and performance scenarios off the v0.1 scene, to the test scene or fixtures of their own |

**Moved out of arc 2**: far from origin and render
residency. Both dropped at v0.2.26: far from origin is exercised by the
teleport (±10⁹) and the scenarios' far places; render residency (priority
classes, `visibleUntil`) is mostly built as the Surveyor's draw rule, held
meshes, sub-cube timeouts and eviction, and its render classes are
v0.2.34's. GPU-driven draws came back in v0.2.16 and were built there. The
connectivity flood fill is dropped (visibility instead).

**Arc 3 — Goals and the Dispenser** (v0.2.20–v0.2.26, closed 2026-12-26),
single-threaded, then turns in lockstep. The full specifications and the
roadmap's arc 3 entries are history in `attic/versions-v0.2-arc3.md`; what
later releases keep is in the design docs.

| Version | Delivered |
|---|---|
| v0.2.20 | preparation: arcs 3 and 4 re-aimed, the designs reviewed against arc 2's code, the frame baseline |
| v0.2.21 | terrain requests as goal actors on an inline executor; the Surveyor overhaul (the Surveyor decides what is drawn, the draw its output side, typed tree ids, coverage and strata) |
| v0.2.22 | replanning and cancelling: withdrawal, in-flight marks on the nodes a request makes, results dropped at install, `--goal-order` |
| v0.2.23 | the Dispenser with one worker in lockstep: world checks, the halts model, passkeys and the worker marker, pause and shutdown, role headers, ThreadSanitizer |
| v0.2.24 | QSBR, a light pass: goal actors' cleanups freed after a grace period |
| v0.2.25 | F1's goals tab (goal actors by state, wasted work, reclamation's age); `--no-mouse` |
| v0.2.26 | cleanup: ctest's time cut, the lockstep audit, the worldgen arc, the design's status, typed ids through the draw, open items dispositioned |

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

**Arc 5 — A worldgen increment** (v0.2.40–): once
there is concurrency (arc 4) and before simulation and Vicinities (arcs 6
and 7). It will include texture updates and stone and other variations on
the surface; its releases are planned when it starts (its preparation,
v0.2.40, is decided as v0.2.36 starts building). It goes before the
Vicinity's chunk actors so that the terrain they take over from leaf nodes
is the richer one. Its preparation also decides whether the terrain tests
move onto a synthetic source (raised at v0.2.26): the worldgen change will
alter the scenes they search seeds for, and generation is most of their
time.

**Arc 6 — Chunks in a Vicinity** (v0.2.50–v0.2.56):
- **v0.2.50 Preparation for the Vicinity:** contents decided when it starts.
- **v0.2.51 A single Vicinity, and edits:** chunk actors built from leaf
  terrain nodes' Bricks when they join and returned to terrain nodes when they leave
  (pinned until saved, here never), per-chunk queues, the nudge mask and
  mail bit, the tool-user stand-in, replies; the Vicinity joins the halt
  hierarchy under the World. *Claim: edits through actors
  play as v0.1 did, and the frame thread writes no chunk.* `sim/vicinity`,
  `world/chunk`.
- **v0.2.52 Many chunks in the Vicinity, seams and validated reads:** rays
  and edits across chunk seams, per-chunk isolated meshing, a seqlock per
  palette-form chunk with representation swap inside the write window, retry
  counters, stress-tested by reader threads. *Claim: a brute-force raycast
  agrees with the real one, a chunk's mesh doesn't depend on its
  neighbours, and readers never see a torn chunk.* `world/cubic-chunks`,
  `world/chunk-meshing`, `sim/concurrency-model`.
- **v0.2.53 World time and event streams:** world time, memoryless hashed
  event streams keyed by state, coordinates and time block, under
  time-block keys (`sim/random-ticks`), outcomes keyed by official event
  times, the chunk's last-materialized time,
  and hidden simulation state (never persisted). `coords/typed-time`,
  `sim/block-metadata`.
- **v0.2.54 The reed:** a closed form materialized by random-tick checks,
  capped at the chunk face. *Claim: checked once or often, it reaches the
  same height.* `core/closed-form-first`, `sim/random-ticks`.
- **v0.2.55 Operations: the Vicinity** (placeholder): a Vicinity
  inspector, for instance per-chunk queues, nudges and mail bits, seqlock
  retries and edit latency. Detailed when the arc starts.
- **v0.2.56 Cleanup of arc 6:** contents decided when it starts.

**Arc 7 — Soft simulation at rate** (v0.2.60–v0.2.65):
- **v0.2.60 Preparation for simulation rates:** contents decided when it starts.
- **v0.2.61 Simulation rates:** chunk turns at multi-rate divisors, a
  soft rate falloff with Euclidean nearest-point distance, the rate
  divided by 8 per doubling of distance beyond a core (`world/surveyor`), the simulation distance as a setting in blocks.
  *Claim: rates change how often, not what results.*
  `sim/multi-rate`.
- **v0.2.62 Running and frozen:** running and frozen chunks in the single
  Vicinity, full checks on load and on starting to run, no backlog.
  *Claim: a chunk that starts to run late catches up by the closed form
  alone.* `sim/residency-levels`, `sim/vicinity`.
- **v0.2.63 Cross-chunk growth:** growing-tip markers, nudges with direction
  bits, cut states read through markers, the border boost. *Claim: lost or
  duplicated nudges change nothing.* `sim/block-metadata`,
  `core/level-triggered`.
- **v0.2.64 Operations: simulation telemetry:** turn budgets per
  Vicinity, random-tick check rates, nudge and marker counters, digest
  drift. *Claim: the simulation's rates and budgets can be seen without a
  debugger.* `engine/telemetry`, `sim/vicinity`.
- **v0.2.65 Cleanup of arc 7:** contents decided when it starts.

**Arc 8 — Coarse blocks beyond the handover** (v0.2.70–v0.2.75; option
B, `render/terrain`): only if the first look
(rungs of blocks to about 1,000 units, then a surface) looks wrong beyond
the handover; may be skipped, or deferred until after real worldgen
(v0.3), when there is terrain worth judging it on:
- **v0.2.70 Preparation:** judge the first look on the reference
  machines, decide whether to build the arc, detail it.
- **v0.2.71 Rungs beyond the handover:** 2- and 4-unit blocks kept at
  about 1–2 px out to about 6,000 units, from column nodes' heights and
  cube nodes' coarse Bricks (superclass blocks), with the drawn nodes finer
  than the level rule in that band. *Claim: block size on screen stays
  within about 1–2 px from the handover out to the last rung.*
- **v0.2.72 Height-field ray-marching:** the rungs, and real blocks
  further out, drawn without geometry, against meshes. *Claim: the same
  image at less geometry.*
- **v0.2.73 Rung transitions:** the step where block size doubles, with
  hysteresis (TAA, if v0.2 has it by then). *Claim: no ring visible at a
  rung's edge in motion.*
- **v0.2.74 Operations:** quads and GPU time per band, shimmer measured.
- **v0.2.75 Cleanup of arc 8.**

Close:
- **v0.2.80 Final: review and refinement,** closing v0.2 as v0.1.9 closed v0.1.

### Out of scope (all of v0.2)
Real worldgen and the stage ladder's materials and features (v0.3); hard
simulation, conserved objects, scarce resources, harvesting and the real
inventory (v0.4); persistence; the player's body (`sim/concurrency-model`); fluids;
mobs; multiple dimensions; multiplayer; height-field ray-marching
(`render/terrain`'s option); override grids for edited chunks.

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

## Roadmap beyond v0.2 (direction, 2026-10-30)
- **Note (2026-11-10):** the v0.4 and v0.5 bullets predate
  `sim/concurrency-model` (outboxes and reserve-then-commit are superseded by
  Vicinities, conserved objects and per-Vicinity saves); they will be rewritten
  when v0.4 is planned.
- Status: **direction only**, not build specs. Ordered by
  `core/soft-over-hard` so that a rich world is generated on top of the most
  robust, correct-by-construction subsystems first.
- **v0.2** — octree terrain with progressive level of detail, coarse to fine,
  then goals and the concurrency model, then chunks as simulation objects
  and first soft simulation (roadmap above).
- **v0.3** — worldgen (also from v0.2.4's dispositions: whether the 1-,
  2- and 4-bit Brick widths earn their keep, from where real chunks'
  palettes sit; the owner expects 8 bits): density fields at full SIMD,
  keyed by one worldwide noise field with corner ownership by key region
  (built in v0.2.16 d as our own kernels, `src/noise`;
  `deps/noise`, `worldgen/seed-keys`); field-driven
  features (`worldgen/field-driven-features`), soft content gated by noise
  (rare cross-machine flips accepted, mitigated e.g. by per-world SIMD
  pinning), hard content placed in the integer domain
  (`core/worldgen-integer-domain`); replacing v0.2's toy generator behind the
  Cartographer API, and completing level of detail
  (`world/progressive-lod`'s stage ladder for materials and features) on
  the octree v0.2.11–v0.2.16 established.
  - **Buried caves**: the toy terrain's
    caves are sealed under the crust and make 57–76% of the coarse rungs'
    quads (`attic/versions-v0.2-arc2.md`); noted, not reduced: caves become
    a key content area, designed with real worldgen (`overhang`).
  - **To visit: neighbour cells past a node's faces**. A
    3D node's Brick ends at its box, so its slope normals clamp at its faces
    (they bend there and disagree with the neighbour's) and the blocks near
    its faces miss the fast coarse-normal path (18 to 28 ms a run of real
    surface near node faces, `attic/octree-unified-nodes.md`, stage 5). The Cartographer
    already samples an apron (`kApronSamples`, 2) that stops at the Brick: one
    sample deeper (3) covers the normals' box reach. With it, the question of
    a Brick of any m × n × p (the coarse meshes' 32³ in a 64³ array; a halo
    of 66³ or 70³), and one option to explore: a **fringe** class
    packing a Brick's 26 neighbouring regions (6 faces, 12 edges, 8 corners)
    into one 64³ Brick beside it, with lookups so callers don't know the
    arrangement. Up to 8 cells deep: 196,608 + 49,152 + 4,096 = 249,856 cells
    (95% of a Brick; 9 deep needs 110%), as plain boxes: the six 64 × 64 × 8
    face slabs in 48 of the 64 layers, the twelve 64 × 8 × 8 edges (those
    along y and z turned to lie along x) and the eight 8³ corners in the
    remaining 16. The
    mesher still treats outside a node as air (a neighbour's drawn
    resolution isn't known at meshing): the fringe is for the normals and
    the like.
- **v0.4** — hard simulation, local first: the TLA+ model of the hard core is
  written and checked **before** the code (`sim/exact-core`); then two-phase
  outboxes, reserve-then-commit, the entity ledger with harvest minting, the
  real inventory, valuable blocks (`sim/valuable-blocks`).
- **v0.5 (tentative)** — global hard simulation: regions and global scope
  interleaving (`sim/regions`).
