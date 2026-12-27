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
  centres (`world/trees`): until planning leaves the frame thread (arc 4;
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
v0.2.33's. GPU-driven draws came back in v0.2.16 and were built there. The
connectivity flood fill is dropped (visibility instead).

**Arc 3 — Goals and the Dispenser** (v0.2.20–v0.2.26), goals
single-threaded, then turns in lockstep:
- **Direction**: concurrency is built for worldgen
  first, not everywhere at once. Arc 3 validates the baton and the actor
  model between today's planning and the Cartographer only (not the World
  or the rest as actors yet), single-threaded; arc 4 brings real worker
  threads and parallelises more, step by step. Mechanisms usable without
  simulation are taken as they help; what is purely for simulation goes
  to arc 6. The entries below are planned from
  `attic/goals-for-worldgen.md` (enough to plan
  the arcs, expected to change in contact with the code).
- **v0.2.20 Preparation for goals** (**CLOSED 2026-12-20**; detailed below): design and
  specification only, and a baseline: arcs 3 and 4 re-aimed at worldgen,
  where the Surveyor runs, what cancelling intended work means, terrain's
  retirement and reclamation, determinism under concurrency, v0.2.21 and
  v0.2.22 detailed. *Claim: arcs 3 and 4 are specified against today's
  terrain code, with a measured frame-time baseline to beat.*
- **v0.2.21 Goal actors for terrain, inline** (detailed below): each
  Cartographer request (a root, a sibling set with its mask fixed at
  registration, a re-mesh) a goal actor with the terrain as its client, a
  chain's links as dependencies; the mesher split into a pure half, run in
  the goal actor's turn, and an install half on the frame thread; results
  installed from completed goal actors at the start of the terrain's update,
  their targets checked by generation; goal actors run by an inline executor
  within the frame's budget. *Claim: results don't depend on the order
  runnable goal actors run in (a random-order run gives identical digests),
  and coarse to fine falls out of the dependencies.* `engine/goal-source`,
  `world/surveyor`.
- **v0.2.22 Replanning and cancelling** (detailed below; closed
  2026-12-21): the plan registers what it wants and withdraws what it no
  longer does, before a request starts and between a chain's links, each
  child marked by the goal actor making it; finished but unwanted results
  dropped at install (the install budget moved to v0.2.31, the split
  requests' cost to v0.2.33). *Claim: replanning never redoes completed
  work it keeps, and withdrawing every goal actor leaves only what the
  tree keeps.* `engine/goal-source`, `world/surveyor`.
- **v0.2.23 The Dispenser with one worker in lockstep** (detailed below;
  closed 2026-12-25): first, checking
  a world at idle (`proposals/world-compatibility.md`): one tree in depth
  from what nodes keep, and two runs' trees compared (compatible where
  they agree on every node both made, conflicting where equal detail
  disagrees). Then the baton between
  the frame thread and one worker, GoalSource as its source, System as the
  root actor owning it, with one level of halts for shutdown and pause (the
  halts' TLA+ model written first); the worker marker in place of the
  Cartographer's entry guard; header gates; passkeys and `ActorOwned` as
  types. The two threads never overlap. *Claim: moving the inline
  executor's turns onto the worker changes nothing (as a refactor check:
  the same digests on `--fixed-clock`, as far as runs repeat), and its
  overhead against the v0.2.20 baseline is measured and small.* From here
  equality between configurations is asked only of each node's data; the
  rest is invariants and metrics (`sim/concurrency-model`,
  "Determinism and verification"). `engine/dispenser`.
- **v0.2.24 Reclamation (global QSBR)** (detailed below; closed
  2026-12-25): grace periods,
  quiescent points at the worker's turns' and the frame's ends, `retire`
  and cleanup actors; goal actors freed after a grace period (QSBR is for
  world data shared among threads; node slots wait for persistent Bricks,
  render item ids keep their GPU-side delay). *Claim: nothing is freed while
  borrowed (generation checks on every borrow, stress tests).*
  `engine/dispenser`'s reclamation.
- **v0.2.25 Operations: goal and reclamation inspectors** (detailed
  below; closed 2026-12-25): goal actors by
  state, the runnable set, withdrawals and wasted work (results dropped,
  requests run then withdrawn); grace-period age and pending cleanups.
  *Claim: the terrain's goal actors and reclamation can be inspected live.*
  `engine/telemetry`, `engine/goal-source`, `engine/dispenser`.
- **v0.2.26 Cleanup of arc 3** (detailed below; closed 2026-12-26): ctest's time cut by
  testing several things on one built terrain; the first audit of lockstep
  mode (whether its complexity still pays;
  `sim/concurrency-model`); arc 3's open items dispositioned.

**Arc 4 — Concurrency** (v0.2.30–v0.2.35), real workers, parallelising
step by step:
- **v0.2.30 Preparation for concurrency:** contents decided when it starts;
  whether the Surveyor's planning moves to a worker is decided here
  (`attic/goals-for-worldgen.md`, b), and with it who maintains the
  terrain's bookkeeping for goal actors (registration, the in-flight marks
  and list): the tree, as from v0.2.21, or the Surveyor (expected to be the
  Surveyor's job). If the Surveyor leaves the frame thread, the draw pass's
  installed query (`SurveyorDraw::drawPass` reading the renderer's installed
  versions) becomes a message by item, like the seen samples
  (`attic/surveyor-overhaul.md`, the last decision).
  - **Hi-Z pyramid timing and refinement** (placed here
    2026-12-20): the pyramid is 1.51 ms of the 10.16 ms perf-1080p baseline
    on the HD 620, and almost nothing is occluded at ground views; decide
    before arc 4 builds on GPU culling: a coarser level 0 (`kHiZDivisor`),
    building it every other frame, or dropping occlusion where it doesn't
    pay.
  - **The terrain as a client, before workers overlap it** (placed here to
    shape the arc's prep): `model/GoalSource.tla` checks GoalSource against
    any client ordering (withdrawing a goal actor read as Pending that has
    since been claimed, run or completed; registering against one just
    completed or withdrawn), but not the client's own state. Whether to model
    the terrain as a client (the marks, the in-flight list, generations, a
    replacement, the install checks, with workers ending turns at any point)
    is decided here; until then the install protocol rests on C++ checks and
    tests, enough while nothing overlaps.
  - **GoalSource's queries outside the mutex** (v0.2.21): `hasDependents()`
    (the terrain's retirement) and `runnable()` (the build) read
    GoalSource's lists unlocked, harmless single-threaded but a data race
    once workers end turns concurrently, and unlike the model, which keeps
    all bookkeeping under the mutex (`GOALSOURCE-BRIEF.md`, H). They become
    queries under the mutex with v0.2.31's.
- **v0.2.31 Worker threads:** N workers, the eventcount, wake-one and
  chain wake (their TLA+ model first), GoalSource's mutex and batched
  `withdraw`, `done()` as a condition, TSan. *Claim: generation no longer
  stalls the frame (the worst frames beat the v0.2.20 baseline's), and
  the terrain N workers make has the inline executor's data at every
  node.* `deps/tooling`.
  The install budget a frame, moved from v0.2.22 d:
  a fixed time, at least one install a frame, sized from the bursts
  workers produce (`terrain.install_us`, `install_frame_us`,
  `installs_frame`). Questions from the lockstep audit (v0.2.26), for
  v0.2.30 to settle: how lockstep sits on the pool; how the install
  budget is counted under `--fixed-clock`; whether decisions' reads of
  time want a check; which tests move to free-running workers.
- **v0.2.32 Concurrent meshing to the GPU:** goal actors writing meshes
  straight into staging, the descriptor vector under real concurrency, lock
  hold-time statistics, sync validation. *Claim: the frame thread never
  waits behind work.*
- **v0.2.33 Priorities and ageing:** priorities by distance and render
  class, ageing, rate caps; whether requests split (how wide masks are,
  one 8-child request against eight 1-child ones, measured with workers;
  moved from v0.2.22 e); the install budget's PI
  controller on the frame thread's time (moved from v0.2.22 d). *Claim: fast
  flight keeps frame time steady, and terrain degrades to coarser levels
  rather than gaps.*
- **v0.2.34 Operations: concurrency telemetry:** per-source and per-class
  wait times, lock hold times and contention, worker utilisation. *Claim:
  a stall can be attributed from telemetry alone.* `engine/telemetry`,
  `engine/dispenser`. To evaluate, not necessarily build: the goals tab's
  list of live goal actors (target, kind, state, age), left out of
  v0.2.25.
- **v0.2.35 Cleanup of arc 4:** contents decided when it starts; lockstep
  mode audited again.

**Arc 5 — A worldgen increment** (v0.2.40–): once
there is concurrency (arc 4) and before simulation and Vicinities (arcs 6
and 7). It will include texture updates and stone and other variations on
the surface; its releases are planned when it starts (its preparation,
v0.2.40, is decided as v0.2.35 starts building). It goes before the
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

## v0.2.20 — Preparation for goals
- Status: **CLOSED 2026-12-20** (criteria 1–4 pass: arcs 3 and 4
  rewritten, the HD 620 baseline recorded, v0.2.21 and v0.2.22 agreed by
  the owner, code only for the baseline). The choices and measurements are
  in `releases.md`.
- **The aim**: concurrency built for worldgen first,
  a much easier case than simulation (which doesn't exist yet): a
  Cartographer request is pure, owns its result and never waits. The
  Surveyor's interaction with worldgen is where scheduling and cancelling
  intended work are explored. Retirement and reclamation are validated by
  worldgen's own cases. Design and specification, as v0.2.10 was for arc
  2, plus a baseline.

### Scope
- **Working document:** `attic/goals-for-worldgen.md` (a to e, g).
- **a. Arcs 3 and 4 re-aimed**. Arc 3: the baton
  and the actor model between today's planning and the Cartographer only,
  single-threaded (lockstep); the World and the rest don't become actors
  yet. Arc 4: real worker threads, then more parallelised step by step.
  Each piece of `engine/goal-source`, `engine/dispenser` and
  `sim/concurrency-model` is sorted: used in arc 3, used in arc 4, taken
  later as it helps, or purely for simulation (to arc 6). System as the
  root actor is not simulation-only; halts, continuations,
  passkeys and the rest are judged one by one, by whether worldgen can
  use them. Output: the arc 3 and arc 4 entries rewritten, each release
  with a claim about terrain.
- **b. Where the Surveyor runs:** planning on the frame thread with only
  generation and meshing as goal actors; planning as a turn of its own on
  the worker; or the first, then the second. Weighed by frame-time tail,
  complexity and what each exercises (the second exercises published
  state and level-triggered replanning against work in flight). Decided
  with the owner, who is open to moving it.
- **c. Cancelling intended work.** The Cartographer has no cancellation
  (`invariant/cartographer/no-cancellation`) and a request is never cut
  short (a cube request takes 20 to 180 ms, `design/world-trees.md`). Settled
  here: what withdrawing means before a request starts, between requests
  and after one finishes (its result discarded or kept); whether a sibling
  set's one request should split so withdrawal bites within a set; how
  withdrawal meets hysteresis, held meshes and probes (their invariants in
  `design/terrain-states.md`).
- **d. Retirement and reclamation in terrain:** what terrain retires (node
  records, sibling sets, meshes and their pool ranges, probes, key-cache
  entries), what each one's grace period protects and from whom, and the
  debug generation checks and stress tests that would catch a use after
  free.
- **e. Determinism under concurrency:** the claim for terrain, e.g. for a
  viewpoint path on `--fixed-clock`, once quiet, the same trees' and mesh
  digests in lockstep and with N workers; withdrawing everything leaves
  only what the tree keeps. What makes it checkable (the terrain
  baselines, digests).
- **f. The baseline**: today's cost of generation on
  the frame thread, measured before anything moves: frame time (mean, p99,
  max, frames over 16.7 and 33.3 ms) and request times by kind and node
  size at `walk.json`, `far-field.json` and a jump, Release, on the HD
  620. Arc 3's single-threaded infrastructure is expected to cost a
  little, not to speed anything up: its overhead against this
  baseline is measured and bounded, and arc 4's true concurrency is what
  competes with it.
- **g. The designs reviewed against arc 2's code:** `engine/goal-source`,
  `engine/dispenser`, `sim/concurrency-model` ("The Surveyor", "The
  Cartographer", "Meshes and the GPU"), `engine/frame-thread` and
  `design/world-trees.md`'s open items, against what exists:
  `Terrain::build` a synchronous loop within a budget, `makeChildren` one
  request per sibling set, `TerrainView::update` returning uploads. What
  still fits is kept, what doesn't is corrected (intent kept where the
  code is a stand-in).
- **h. v0.2.21 and v0.2.22 detailed** in their re-aimed form.

### Acceptance criteria
1. The arc 3 and arc 4 entries rewritten (a), with b to e decided by the
   owner and recorded in the design docs or here.
2. The baseline (f) measured and recorded in `releases.md`.
3. v0.2.21 and v0.2.22 specified (h); the owner agrees them.
4. No code changes beyond what the baseline needs (a scenario or a
   measurement flag).

### Out of scope
Building any of it (v0.2.21 on); moving simulation-only machinery into
arc 3 or 4.

## v0.2.21 — Goal actors for terrain, inline
- Status: **CLOSED 2026-12-20** (a to h built: GoalSource; requests as
  goal actors, one chain at a time; the mesher split; install from the
  in-flight list; generations, item ids by a reuse delay; the inline
  executor; digests on demand; the walk by frame. Criteria 1, 2 and 4
  pass, the motion judged fine by the owner; the terrain baselines'
  changes accepted by the owner as sequencing, rough parity; criterion
  3's stored captures go to the arc's headless check).
  From `attic/goals-for-worldgen.md`, planned lean: expected to change in
  contact with the code.
- **The aim:** today's terrain requests become goal actors with the
  terrain as their client, run by an inline executor on the frame thread,
  so the request, result, install and stale-target protocol arc 4's
  workers need is in place and checked before any thread is added.

### Scope
- **a. GoalSource, single-threaded** (`engine/goal-source`): goal actor
  records in a slab with generations; Pending, Running, Completed,
  Abandoned and the withdrawn flag; `registerGoal(deps, priority)`;
  `state()`; `withdraw(span)` with its cascade; cleanup actors after
  withdrawal, freeing at once (grace periods are v0.2.24); the fatal
  checks (a cleanup of a goal actor not withdrawn; a claim of a withdrawn
  one; until v0.2.24, a cleanup of a Running one). Owned by the app for now
  (System in v0.2.23). No mutex yet; `done()` is a state query.
  - **Freeing until v0.2.24 is immediate:** a cleanup runs as it is made.
    Safe while nothing overlaps: the inline executor runs goal actors to
    their end within the build, and in v0.2.23's lockstep the worker ends
    its share before the frame thread plans, so no goal actor is Running
    while the plan withdraws. The GPU's readers already wait for their
    timeline value; seen samples naming a retired item are caught by its
    generation (e). The order and its checks are in place from here, so
    v0.2.24 changes only when a cleanup runs (after a grace period).
- **b. Requests as goal actors:** a root, a sibling set (its mask fixed at
  registration) or a re-mesh, owned by the terrain (GoalSource's client) in
  its slab. The target is marked in flight, so the build doesn't choose it
  twice; the mark holds the goal actor's handle (slab slot and generation)
  and is the client's index to it, not its owner. The goal actor names its
  target by id and generation, never by pointer. Beside the marks, a list
  of the goal actors in flight (tens), which install scans; the marks answer
  "is this target requested?", the list "what is out?". Both are written
  only by the terrain on the frame thread: set at registration, cleared at
  install, cleared by the planning turn before it withdraws (the unlink),
  and cleared before a merge or removal frees the target.
  - **Invariants** (to `design/terrain-states.md` and `Terrain::validate`):
    every mark and list entry names a registered goal actor not withdrawn; a
    target has at most one mark, and every list entry is the mark on its
    target; a node or set being freed has no mark. A chain's next link depends on the link above
  it while that one is in flight, so coarse to fine is the dependencies'
  order; a link's goal actor is retired only once nothing Pending depends
  on it (withdrawing it otherwise abandons its dependents by the cascade).
- **c. The mesher split:** a pure half in the goal actor's turn (the
  Cartographer's result to fine and coarse sub-cube meshes, occupancy and
  column slabs, reading nothing of the tree) and an install half on the
  frame thread (fine or coarse, probes, items).
- **d. Install** at the start of the terrain's update, before release and
  planning: each in-flight record whose goal actor is Completed has its
  target checked (generation, box, unclassified, still wanted) and is
  installed, or dropped with its surface extremes recorded; then unlinked,
  withdrawn and cleaned up. Install reaches only goal actors a mark links,
  and GoalSource never completes a withdrawn one (completion and withdrawal
  are ordered by GoalSource: withdrawn first, it ends Abandoned and
  publishes nothing), so a withdrawn goal actor's result is never
  installed; the target's generation is the last guard.
- **e. Generations** on `TerrainNodeId`, `SiblingSetId` and render item
  ids, checked wherever a stored id is used (an in-flight record, a seen
  sample naming an item).
- **f. The inline executor:** runnable goal actors run on the frame thread
  within today's budget, ranked when pulled as today's build chooses
  (eager, then nearest the viewpoint, the sweep last on its credit).
- **g. Digests on demand** (a check, not a commitment):
  a digest of the trees' state (live nodes of both trees in box order, their detail,
  classification and the drawn set) and a mesh digest (per node box and
  octant, the held fine and coarse quads), from a flag and in
  `tools/terrain_baseline.sh`'s output; never computed in play.
- **h. A walk moved by frame:** `walk.json`'s held W replaced by camera
  events along a fixed path, so it covers the same ground on every machine
  (`attic/goals-for-worldgen.md`, section 2); the HD 620's baseline row
  for it re-run.

### Acceptance criteria
1. Build + `ctest` pass, Debug and Release, Clang, `-Werror`, zero
   warnings; `Terrain::validate` and `TerrainView::validate` after every
   update in the terrain tests.
2. GoalSource's order independence by its unit tests (random graphs run
   in random orders, each goal actor after its dependencies). The build
   registers one chain at a time (a target chosen only when nothing is
   runnable, its links as dependencies), so today's order and pacing are
   kept and the terrain's own order test is v0.2.22's.
3. The stored captures are identical to `baseline/captures-1` (the chunk
   world is untouched); the terrain baselines' changes (a node now lands a
   frame later) are listed and judged by the owner.
4. `tools/frame_baseline.sh` on the HD 620: no worse than the v0.2.20
   baseline beyond run-to-run noise; the owner judges the motion.

## v0.2.22 — Replanning and cancelling
- Status: **CLOSED 2026-12-21** (a to c built; d to v0.2.31, e's
  splitting measurement and d's controller to v0.2.33; acceptance 3
  restated, no full determinism; invariant 9 closed; the
  motion judged fine by the owner on the HD 620). Paused after a for the
  Surveyor overhaul, built and settled the same day (`design/surveyor.md`,
  "Terrain: the trees, the turn and the draw"; its record
  `attic/surveyor-overhaul.md`). Specified
  2026-12-20 (lean, as v0.2.21; decisions on ranking, races and the
  install budget added 2026-12-20).
- **The aim:** the plan registers what it wants and withdraws what it no
  longer does, so cancelling intended work is exercised while there is
  still one thread.

### Scope
- **a. Registration from the plan:** what the plan and the signals want is
  registered and waits Pending, ranked when pulled against the current
  viewpoint, in place of choosing at call time. One pass a build call finds
  the wanted targets (`step2D`'s and `step3D`'s today) and registers the
  missing links of each one's chain, attaching to goal actors already out
  (`makerOf`). Ranking: a fixed priority class (2D,
  then eager, then signals and swaps, then the sweep), distance to the
  viewpoint as the pull's cost within a class, dependencies ranking as
  their dependents (no inversion); the 3D share keeps `budget3DMs`. The
  sweep is unchanged: one chain registered a build call, only when nothing
  else is wanted and its credit isn't negative; its other wants wait in the
  table, renewed or expiring as today.
- **b. Withdrawal:** by the plan (a merge, a retire, a leaf no longer
  wanted), before a request starts and between a chain's links (the
  cascade drops the rest of the chain); wants from signals expire as today
  and are then withdrawn (a probe still visible renews them).
  - **A changed request replaces the old one without waiting:** in one
    planning turn, the mark takes the new goal actor's handle (the old one
    unlinked), the old one is withdrawn and handed to the turn's cleanup
    actor, which alone frees it (its destructor private to cleanup actors),
    and the new one is registered. The node isn't retired; only a merge or
    removal retires a node. With workers (arc 4) a Running old one runs to
    its end as Abandoned and its cleanup waits a grace period; where a due
    cleanup runs (the worker's next pull or the frame thread's quiescent
    point) is v0.2.24's to settle.
  - **Correct whichever way a race goes**: no decision
    assumes a state read as Pending still holds. A replacement unlinks the
    old goal actor, withdraws it, registers the new one and registers fresh
    dependents against it; nothing rewires dependents between goal actors.
    Claimed or completed in the meantime, the old one's results and its
    dependents' fail the install checks (wasted work, never a wrong
    install). A GoalSource unit test claims and runs a goal actor between
    the client's read and its withdrawal, for each outcome. A withdrawal
    exact on Pending (checked under the mutex) waits until wasted work is
    measured with workers.
  - **Built (2026-12-21).** Before each registration pass, every Pending
    goal actor that leads to nothing wanted is withdrawn (its target gone
    or its split changed; for the 3D, no wanted leaf at or under what it
    makes), the cascade taking its Pending dependents, which are unmarked
    and settled so the pass can register again. A chain finding its set
    Pending without the child it needs replaces it (both masks, the higher
    class, the nearer rank box); a swap's chain doesn't (it makes its
    children one at a time; it waits, as before). Every goal actor is
    withdrawn once (the settle path skips those the plan withdrew), as
    `model/GoalSource.tla` and `design/goal-source.md` require. Counters
    `terrain.goals.{run,withdrawn,replaced,abandoned,dropped}`.
  - **Tests:** a GoalSource case for each way the race can go (still
    Pending, claimed, completed: `testWithdrawRaces`); state cases for a
    chain withdrawn under a held parent (no ground point drawn by nobody)
    and a merged set's completed result dropped, not installed into the
    reused octant nodes.
  - **Measured** on the HD 620, `--fixed-clock`, against the same tree
    before b (which reproduces 3f's digests): requests run, leaves made,
    goal actors withdrawn (of them replaced), abandoned with them, results
    dropped, the frame the whole plan was staged by, and holes (walk and
    jump, `--count-uncovered`):

    | scenario | requests | leaves made | withdrawn (replaced) | abandoned | dropped | staged by frame | holes max |
    |---|---|---|---|---|---|---|---|
    | ocean-horizon | 193 → 184 | 127 → 127 | 9 (8) | 11 | 1 → 0 | 66 → 58 | |
    | standing-far-field | 195 → 188 | 153 → 157 | 9 (9) | 4 | 0 → 0 | 52 → 42 | |
    | standing-ground-3d | 221 → 216 | 176 → 175 | 10 (8) | 4 | 2 → 0 | 57 → 49 | |
    | standing-mountains | 203 → 189 | 194 → 194 | 18 (16) | 9 | 2 → 0 | 71 → 56 | |
    | underground | 174 → 161 | 100 → 100 | 14 (14) | 6 | 0 → 0 | 87 → 74 | |
    | walk | 338 → 306 | 282 → 285 | 108 (102) | 5 | 5 → 0 | 61 → 47 | 130 → 131 |
    | jump | 243 → 233 | 224 → 230 | 16 (14) | 19 | 2 → 0 | 44 → 35 | 171 → 170 |

    Replacement does most of it: sets made with every child wanted in one
    request in place of two or more, so 5 to 32 fewer requests and the
    plan staged 8 to 15 frames sooner. The baselines' digests change for
    four of the five (underground's is unchanged); their captures are
    identical but for 3 pixels at 1/255 on ocean-horizon. For the owner to
    judge.
  - **Revised (2026-12-21; what is about a child lives on the
    child): marks on the children.** The parent's `childrenInFlight` and
    `splitGen_` are gone: each node carries the mark of the goal actor
    making it, whether a root, a re-mesh or a children request, and a
    children request keeps a reference to each node it makes, its result
    installing only where every one is still alive and marked by it (a
    merge frees or resets them, a new generation). A chain needing a
    sibling no one is making registers its own request for it at once,
    beside one already out for others of the set; replacement and the
    swap's exception are gone, so nothing waits to be created. Under
    `--fixed-clock` (a flat 40 ms a request, whatever it makes) more,
    smaller requests show as a slower fill: against b as first built,
    requests 184→196, 188→187, 216→225, 189→209, 161→176 on the five
    baselines, staged by frame 58→68, 42→32, 49→60, 56→74, 74→90, about
    where they were before b. The captures are b's (standing-far-field's
    digest moves, its picture doesn't). How a request's cost grows with
    the children it makes is v0.2.33's measurement; the flat charge
    overstates the cost of small requests.
  - **A run that didn't repeat:** one standing-far-field run of eight on
    this tree (and none of the 25 before) ended with another digest and a
    coarser near hill in its capture; seven runs since, three of them
    beside a compile, repeat. Unexplained; acceptance 3's repeated runs
    under random orders are where it would show again.
- **c. Unwanted results dropped at install,** their surface extremes kept.
  - **Built (2026-12-21).** Already in place from v0.2.21 d: a result
    whose target changed or went (a node's own mark and generation, since
    b) is dropped, its surface extremes kept. Added: a result whose goal
    actor was withdrawn after it completed (only workers allow it) is
    dropped the same way. A state case withdraws one after its run and
    checks it is dropped, the child left unmade and unmarked. Nothing
    changes inline: digests and captures identical to b's.
- **d. A budget on installs a frame:** **moved to v0.2.31** (wait until the
  pipeline can fill before throttling). A burst of results after a jump would
  move the stall from generation to installation; inline, none forms
  (measured below), so the budget, a fixed time with at least one install a
  frame, is sized and built with the workers that produce bursts. The
  counters stay. The 4 ms build budget stays fixed until workers make the
  frame thread's share controllable.
  - **Moved to arc 4 (v0.2.33):** the PI controller setting the
    budget from the frame thread's time against a set point (closed loop, no
    derivative term, frozen under `--fixed-clock`). Installs are the
    Surveyor's own frame-thread work, not pulled through the GoalSource, so
    the budget is their only meter; a controller earns its tuning once
    workers make the frame thread's share something to control.
  - **Measured first (2026-12-21, HD 620, walk and `jump.json`, fixed and
    real clock; `terrain.install_us`, `install_frame_us`,
    `installs_frame`):** an install (the tree's transition and the draw's
    install of its meshes) takes 60 µs on the walk and 125 µs on the jump
    on average, at most 0.4 and 0.95 ms; a frame installs one result, at
    most two, at most 1.2 ms in all. The inline executor runs about one
    request a frame and installs it at the next choice, so no burst forms;
    a budget of any useful size would never bind until workers complete
    several results while the frame thread is busy.
- **e. Measured:** goal actors registered, run, withdrawn before running
  (and abandoned with them), and results dropped at install, at
  `jump.json` and the walk (the `terrain.goals.*` counters).
  - **Moved to v0.2.33 (measurement and tuning on one
    thread would be invalidated by real concurrency):** how wide masks are,
    and one 8-child request against eight 1-child ones, deciding whether
    requests split, measured with workers. The `--fixed-clock` charge stays
    flat (a tool for repeatable runs, not a cost model).

### Acceptance criteria
1. Build + `ctest` pass as v0.2.21's.
2. New state-model cases: a chain withdrawn under a held parent leaves no
   hole; a result for a merged set is dropped, not installed into a reused
   id.
3. Withdrawing every goal actor leaves the trees' state as it was;
   standing still never remakes a node (`Terrain::remade`). Under three
   random orders of runnable goal actors (`--goal-order random:SEED`, on
   `--fixed-clock`), the standing baselines and the walk reach a whole
   terrain with the system valid (`Surveyor::validate` at the end) and
   nothing remade standing still. Their digests may differ (the terrain
   follows what was seen, so a different order puts different terrain on
   screen and the signals ask for different nodes; arc 3's lockstep is about
   one thread, not full determinism, which the system doesn't promise). The
   terrain baselines' changes are listed and judged by the owner, as in
   v0.2.21.
   - **Checked (2026-12-21, HD 620):** `testStatesWithdrawAll` withdraws 35
     goal actors mid-build (9 more abandoned with them): the trees' state
     unchanged, nothing marked, settled again with nothing remade. Each
     order is repeatable by its seed; the digests differ between orders
     (underground's random:2 matches ranked). Every standing baseline in
     every order ends whole, valid, nothing remade, nothing in flight. The
     walk ended with invariant 9 broken in every order, ranked too, and so
     did the tree before b: four 128-unit octants of proven air, meshed as
     Coarse2 draw nodes, then given Full by a later plan (a certain node
     takes the rung at its centre, `Surveyor::markCubes`) and, being
     certain, never split. `atRungSize` already held for a certain node
     at any coarse detail whatever its size, but not at Full, which also
     asked for 64 units. Fixed by construction (close
     it before v0.2.22): a certain node is at its rung's size at any wanted
     detail, so it is a draw node at its own size. Benign for air (nothing
     drawn); a proven solid leaf at Full would have been left undrawn,
     which no scenario reaches yet. Digests and captures identical; the
     walk now ends valid in all four orders.
4. The measurements (e) recorded; the owner judges the motion on the HD
   620.

## v0.2.23 — The Dispenser with one worker in lockstep
- Status: **CLOSED 2026-12-25** (a to g built; criteria 1 to 5 pass, the
  motion judged fine by the owner on the HD 620). Planned
  lean, from `attic/goals-for-worldgen.md` (arc 3 validates the baton and
  the actor model between today's planning and the Cartographer only,
  single-threaded in effect).
- **The aim:** the terrain's goal actors' turns run on a worker thread,
  pulled through the Dispenser from the GoalSource, in strict alternation
  with the frame thread, so the source interface, the root actor, halts and
  the worker marker exist before arc 4 lets threads overlap.
- **Decided while planning:**
  - **Verification:** exact equality only for each node's generated data;
    the rest by invariants and metrics; lockstep a debugging
    configuration, repeatable in practice, not by promise, audited at each
    arc's cleanup (`sim/concurrency-model`, "Determinism and
    verification"). This release's digest equality with the inline
    executor is a refactor check only.
  - **Priority: no policy change.** The terrain's classes (2D, eager,
    signals and swaps, sweep) become its advertised priority on the
    Dispenser's scale; the distance to the viewpoint stays the ranking
    within the source, at the pull. Ageing is specified and has nothing to
    do with one source. The sweep's credit, which holds its work back when
    it is created, becomes plain lowest-class work with workers that can
    fill (v0.2.31).

### Scope
- **a. Checking a world at idle, first** (before the
  worker, since it needs nothing of it and makes the refactor check a
  comparison of worlds where digests don't repeat;
  `proposals/world-compatibility.md`): one tree in depth from what nodes
  keep, and two runs' trees compared. `Surveyor::validate` runs only when
  asked (no schedule; a handful of such costs would
  make the Debug build unrunnable): `--validate-every N`, the tests, the
  end of `--goal-order` runs. Measured and optimised first: the probe
  index's check (`Terrain::exposed`) was 58 of its 59 ms in Debug on the
  walk; walked per face, it is about 10 ms in Debug and 1.3 ms in Release.
  - **Built (2026-12-21).** `--check-world` (one tree in depth: bounds
    across levels and against the column over a cube node, with the
    strata's margin, each pairing's largest reach measured; the declared
    limits; proven nodes against their descendants; unproven uniform
    parents' children counted; meshes within their nodes; no items on air;
    boxes made again with other data in the run) and `--write-world FILE`
    with `tools/compare_worlds.py` (each made node's data digest kept on
    it while recording; compared part by part where both runs have the
    part; a certain node against the other run's nodes inside it; coverage
    by size; the merged tree's bounds across levels), both after
    `validate`, on a whole terrain. `compare_worlds_selftest` in ctest (38
    entries).
  - **What the first runs found:** `Terrain::columnOver` answered a cube
    node larger than the column nodes under it with the one at its corner
    (`footprintContains` compares minimum corners), so a 1,024-unit cube
    node's surface reached up to 33 spacings past "its" 512-unit column's,
    and `stratumOf` placed such nodes by a quarter of their footprint.
    Fixed: down only to column nodes no smaller than the box; the reach is
    now at most 0.15 spacings. No scenario's digests or captures moved (no
    underground leaf at draw size is larger than the column nodes over
    it). A re-mesh (a node request) builds a Brick the first making (a
    children request) didn't: compared only where both have the part, as
    the rule says, no route-dependence found in the classification,
    surface or fields. Below the 2D's surface, chunks not solid are caves
    (the toy's caves carve, v0.2.15 g; a coarse node's rock stays Mixed by
    design): counted (11 on the walk, 65 underground), not checked.
  - **Measured (HD 620, `--fixed-clock`):** every baseline, the walk and
    the jump pass `--check-world`; each scenario's ranked order against a
    random one is compatible (430 to 620 nodes in both, none in conflict).
    The largest reach past a sampled parent, in its spacings: 0.13 to 0.93
    (the margin 3).
- **a2. The halts' TLA+ model** (`model/Halts.tla`, beside
  GoalSource's and QSBR's): one level, System halting a source's subtree
  with a continuation. The halt flag the Dispenser's (a halted source is
  never pulled); the subtree's in-flight count; the continuation run once
  the count is zero, as a later turn of System; `resume` consuming the
  token; a halt during a turn, a second halt, resume before quiet.
  Properties: nothing dispatched under a halt; the continuation only when
  quiet; every halt's continuation eventually runs while turns end
  (liveness); resume restores pulling.
  - **Checked (2026-12-25):** `model/Halts.tla`, N workers, every
    configuration as expected (`model/HALTS-RESULTS.md`): no error with 1,
    2 and 3 workers and up to 6 intentions; four variants each violating
    its property; six probes reaching the interesting states. It settles
    for e: the continuation runnable at the halt when nothing is in
    flight; a resume or shutdown during a pause still completing waits for
    its continuation; the Dispenser reads the halt flag at every pull.
- **b. The Dispenser and its source interface** (`engine/dispenser`):
  `DispenserSource` (`pullBatch(Budget)`, `returnRemainder`, `advertise`),
  a batch of one goal actor (no batching); GoalSource a private source,
  registered under its parent's node; System the root actor, created by
  `start`, its published state polled (running, paused, shut down). One
  source: the terrain's. The inline executor's `GoalSource::pull` and
  `run` become the source's `pullBatch` and the worker's turn.
  - **Built (2026-12-21).** `src/dispenser.{h,cpp}` and
    `src/dispenser_source.h` (apart, so GoalSource and the Dispenser don't
    include each other): `DispenserSource` (`pullBatch`, `returnRemainder`
    and `runBatch` private to the Dispenser; `advertise` whether there is
    work and the best's priority); the Dispenser's nodes, System at 0,
    each with the halt flag and subtree in-flight count e needs, the flag
    read at every pull; `runOne(Budget)` choosing the best advertised
    source not halted, urgent first, pulling and running a batch of one
    goal actor. `GoalSource` a private source: ranked by the client's cost
    (or a seeded random order), the budget's filter the 3D's share,
    advertising its best effective priority as its runnable set changes;
    its direct `pull` and `run` kept for the test executor. The app's
    Dispenser outlives its Surveyor (`attachDispenser`); the build runs
    through it, tests inline. Still one thread: `runOne` runs on the
    caller's (c moves it behind the baton). Test: a source through the
    Dispenser (priority, ranking, the filter, nothing runnable).
    Identical on the HD 620 (baselines, walk, jump); ctest 38/38 Release
    and Debug.
- **c. One worker in lockstep:** a thread and a baton (two binary
  semaphores). Where the build runs a goal actor today, the frame thread
  hands the baton over for a counted share of one turn (the inline
  executor's pace: the build still decides when, within its budget, and
  installs what completed) and takes it back; the threads never overlap.
  The request's time measured on the worker and charged to the build's
  budget (`--fixed-clock`: the fixed 40 ms, as now).
  - **Built (2026-12-21).** `Dispenser::startLockstepWorker`: one thread
    and two binary semaphores; each `runOne` hands the worker the budget
    and the baton, the worker pulls and runs one turn and hands it back
    with what ran; the exit item is the baton handed over once more as the
    Dispenser goes. The app starts it; every terrain turn runs on the
    worker. The Cartographer's entry scope, opened in each request
    (`TerrainSource`), admits the worker until d. Tests: the source test
    through the worker, and a terrain built through it against the inline
    executor (130 requests, 130 batches, the same trees' digest).
    Identical on the HD 620 (baselines, walk, jump); ctest 38/38 Release
    and Debug.
- **d. The worker marker** in place of `cartographer::EntryScope`: a
  thread-local mark the Dispenser sets around a turn, which the
  Cartographer's entry check reads (`invariant/cartographer/worker-turns-only`
  as specified). Tests and the dump tool, which call the Cartographer
  directly, take a test-only marker; the frame thread can no longer call it.
  - **Built (2026-12-21).** `src/worker_marker.{h,cpp}`, allowed across the
    Cartographer's include boundary: `worker::Turn` (opened only by the
    Dispenser around a turn, and by TerrainBuilder's inline executor for
    tests), `worker::HeightEstimate` (opened only by
    `TerrainSource::heightAt`: the plan's height probes, the player's
    ground and the jump's aim, synchronous on the frame thread in arc 3;
    it admits `estimateSurface`, never `generate`), `worker::TestTurn`
    (tests and the terrain dump). Each constructor is private to its
    opener. `generate` and sampled regeneration fatal outside a turn;
    `cartographer::EntryScope` gone, its telemetry attachment done by the
    Cartographer at entry. Tests: the guard (generate and the estimate
    refused outside a turn), and the height estimate admitted and generate
    refused outside one. Identical on the HD 620 (baselines, walk, jump);
    the dump tool runs; ctest 38/38 Release and Debug.
- **e. Shutdown and pause through System:** shutdown is an intention to
  System: its turn halts the terrain's source, its continuation (once
  quiet) stops the worker, which exits; the app polls System's state. Pause
  halts the source and resume resumes it (a developer key and a scenario
  event, so a test can drive both).
  - **Built (2026-12-21)**, as `model/Halts.tla` settled it.
    `Dispenser::intend(Pause | Resume | Shutdown)` from outside;
    `service()`, System's turn, once a frame from the app (in lockstep on
    the worker, handed the baton): a runnable continuation run, the
    intentions in the order sent (a resume or shutdown behind a halt still
    completing waits), then one they made runnable. A halt sets the
    Dispenser's flag on System's sources; its continuation runnable at
    once if nothing is in flight, else at the completion that empties the
    count; run once. Pause's continuation publishes Paused, resume clears
    the flags, shutdown's retires the sources for good (never pulled) and
    publishes ShutDown; at exit the app sends it and runs System's turns
    until it reads shut down, then the Surveyor withdraws and frees its
    goal actors and the Dispenser joins its worker. P pauses or resumes
    the terrain's making (a scenario presses it as an event:
    `scenarios/terrain/pause.json`).
  - **Checked:** a unit test inline and through the worker (a pause stops
    pulling with work runnable, a resume restores it, a shutdown retires
    it, a resume after it does nothing; inline, a halt taken while a batch
    runs waits for it, and a resume sent meanwhile waits for the
    continuation). On the HD 620: `pause.json` pauses at frame 20 (the
    frame the key is pressed), no request runs while paused, resumed at
    frame 200 it is whole by frame 229 and checks out valid
    (`--check-world`); a 12-frame run shuts down mid-build (25 wanted)
    and exits 0, Release and Debug. Without P, identical (baselines, walk,
    jump); ctest 38/38 Release and Debug.
- **f. Types without new runtime checks:** passkeys for the turns a call
  may come from (`GoalTurn`, `ClientTurn`, a `ParentTurn` for halts), and
  `ActorOwned<T>` naming what an actor owns, as types; header gates
  (`tools/check_includes.py` rules) so the Dispenser's internals are
  included only by the Dispenser and its sources.
  - **Built (2026-12-21).** `ParentTurn`, the passkey of a
    parent's turn, made only by the Dispenser for System's turn: halting,
    resuming and the continuation take it. `ActorOwned<T, Key>`
    (`src/actor_owned.h`), reachable only with its turn's passkey; no users
    until the first actors that keep turn-only state (arc 6). Static
    checks: `GoalTurn` and `ParentTurn` can't be made outside their
    schedulers, `ActorOwned` can't be reached without the key.
  - **Header gates, built (2026-12-21; option 1, the design's: one
    scheduler a host's threads, more worlds being sources under one
    System).** The Dispenser's one instance lives in `src/dispenser.cpp`
    with internal linkage (no `dispenser.h`), reached by role:
    `dispenser_lifecycle.h` (`start`, `destroy`, `Run` for a scope: the
    app, tests), `dispenser_source.h` (`DispenserSource`, registration:
    GoalSource), `dispenser_frame.h` (`runOne`, `service`, counts: the
    build's driver, the app's frame loop), `dispenser_system.h`
    (intentions, state, `ParentTurn`: the app). `check_dispenser_headers.py`
    (ctest `dispenser_headers`, 39 entries) fails an include outside its
    role (checked against a planted one). Tests start and destroy it
    around each case (`dispenser::Run`). Identical on the HD 620
    (baselines, walk, jump); ctest 39/39 Release and Debug; the TSan entry
    passes.

- **g. A ThreadSanitizer build** (a preset), run over the lockstep tests
  and a terrain scenario, so the handoff's happens-before edges are
  checked from the first release with two threads.
  - **Built (2026-12-21).** `BEACON_TSAN` (`-fsanitize=thread`), a
    `build-tsan` of its own (`BUILD.md`), and in it the ctest entry
    `tsan_concurrency`: `beacon_tests --only-concurrency` (GoalSource, the
    Dispenser inline and through the lockstep worker, halts, a terrain
    built through the worker), failing on any report. No report, about 50
    s. Checked that it would catch one: with the baton broken (the frame
    thread reading the worker's result before taking the baton back), it
    reports the race on the result and fails (exit 66). The allocation
    counter's replaced `new` and `delete` are compiled out under it (the
    runtime replaces them).

### Acceptance criteria
1. Build and `ctest` pass, Release and Debug, no warnings; the TSan build's
   lockstep tests and one terrain scenario report nothing.
2. The halts' model passes its properties, with an expected-failure variant
   for each (e.g. pulling a halted source; the continuation before quiet).
3. Refactor check, on `--fixed-clock` on the HD 620: the terrain baselines,
   the walk and `jump.json` give the same digests and captures through the
   worker as inline (as far as runs repeat); each node's data equal to its
   inline regeneration on a sample of made nodes.
4. Shutdown mid-build exits cleanly (every goal actor withdrawn and freed,
   the worker joined); pause stops making within one turn and resume
   continues to whole; the system valid at the end (`Surveyor::validate`).
5. `tools/frame_baseline.sh` on the HD 620: the handoff's overhead against
   v0.2.20's baseline measured and small; the owner judges the motion.
   - **Measured (2026-12-25, HD 620, wall clock, two runs each, the
     interleaved order v0.2.22, v0.2.23, v0.2.20, v0.2.23, v0.2.22,
     v0.2.20; each from frame 120; ms):** the handoff costs nothing
     measurable: v0.2.23 through the worker against v0.2.22 inline, walk
     frame mean 20.2-20.4 against 20.2-20.3 and terrain update 11.2-11.5
     against 11.2; standing 17.0-17.1 against 17.1 (terrain 2.5 against
     2.5-2.6); jump 18.3 against 18.2-18.3 (terrain 4.4 both). Against
     v0.2.20: walk 21.2-21.5 and frames past 66.7 ms 24-27 (v0.2.22's
     fewer requests brought them to 11-18), standing's terrain update 1.8
     (four more requests since, 39 against 35), jump unchanged. A handoff
     is two semaphore operations around a 20 to 50 ms request; not timed
     alone.

### Decided
- **The counted share:** one turn a handoff, the inline executor's pace
  (the refactor check needs it); the handoff's overhead measured.
- **Pause:** the terrain's making only (its source halted); the plan and
  the draw go on. "Pause a world" means more once there is a world step.
- **Tests:** an inline executor kept in the test support only, pulling and
  running on the test thread under a test-only marker; a few tests drive
  the real lockstep worker and baton; the app always through the worker.
- **The TSan build** (ThreadSanitizer) over the headless and lockstep
  tests, not the app (the Vulkan driver and layers report races of their
  own).

## v0.2.24 — Reclamation (global QSBR)
- Status: **CLOSED 2026-12-25** (a to d built as a light pass; criteria 1
  to 4 pass, the motion judged unchanged by the owner). Specified lean, from `design/dispenser.md`
  ("Reclamation") and `model/QSBR.tla` (checked: `model/QSBR-RESULTS.md`).
- **The aim:** quiescent-state-based reclamation built and checked while
  the threads still never overlap, so arc 4 lets them overlap on a
  mechanism already in use. In lockstep nothing is borrowed across threads
  yet (a worker's turn reads its own request and the inputs copied into
  it), so grace periods protect nothing in play; what this release proves
  is the mechanism, its ordering and its tests.
- **Decided while planning (2026-12-25):**
  - **What it is for:** world data shared among threads, many of them
    writers. Its first users are goal actors' cleanups.
  - **Not tree node slots, yet:** a freed node's slot rejoins the free
    list at once, as now; persistent Bricks (arc 6), which other threads
    will read, are the obvious first node data to retire through it.
  - **Not render item ids:** their reader is the GPU, not a participant,
    and its seen samples come back frames late; the reuse delay (8
    updates, v0.2.21 e) stays, a reuse after the GPU's fence when it
    matters.
  - **The ticker** (grace periods while every worker sleeps) specified,
    not built: in lockstep the worker never sleeps of its own accord, and
    System's turn each frame hands it the baton; built with free-running
    workers (v0.2.31).
  - **Cleanups run at the worker's opportunistic attempts,** as the design
    has them, through the baton like System's turn.

### Scope
- **a. The core** (`engine/dispenser`, "Reclamation"): one grace-period
  counter G (64-bit, from 1) and one 64-bit word a participant (0
  offline), the frame thread and the worker; a quiescent point copies G
  with a full fence before and after; offline stores 0 after a quiescent
  point, online copies G before any shared read; `retire(CleanupActor&)`
  after the unlink, a full fence, then the tag t = G + 1; an attempt (when
  the worker asks for its next batch, while cleanups are pending): G
  advanced by a compare-and-swap if a pending tag exceeds it, then a scan
  of the online words making runnable every cleanup every online word has
  reached; the pending count includes those runnable and not yet run.
- **b. Where the threads are quiescent and offline:** the worker at the end
  of every turn, offline while it waits for the baton and online (G
  copied) as it takes it; the frame thread at the end of every frame, and
  offline across its pacing wait (present and vsync) and any wait that may
  block.
- **c. Goal actors through it:** `GoalCleanup` retires in place of freeing;
  the cleanup's turn frees, on the worker, after the grace period; the
  rule against a cleanup of a running goal actor lifted, as designed.
- **d. Tests:** the core's ordering by unit tests in the shapes the model's
  failing variants found (a reader holding what was unlinked is waited
  for; one that copies G after the unlink isn't; a thread coming online
  copies G, so it can't hold a cleanup back); a stress test with real
  threads (readers borrowing a published object through an atomic,
  writers swapping and retiring it, a freed object poisoned and every
  borrow checked against it), under ThreadSanitizer too; every retired
  object freed in the end.

- **Built (2026-12-25), a light pass** (it comes into full relevance
  with real multithreading and the data it will free):
  - **a.** `src/qsbr.{h,cpp}`: G, one word a participant, quiescent,
    offline and online points, `retire` (a full fence, then t = G + 1),
    attempts (one compare-and-swap step, then a scan of the online words);
    a drain at the end with nobody online.
  - **b.** The worker: offline while it waits for the baton, online (G
    copied) as it takes it, an attempt as it is asked for work (cleanups
    run there), quiescent at each turn's end. The frame thread: joined as
    it starts the Dispenser, quiescent at each frame's end. Its offline
    across the pacing wait is left for free-running workers (v0.2.31): it
    matters only for their liveness.
  - **c.** `GoalCleanup` retires while the Dispenser runs (`dispenser_reclaim.h`,
    for the owners that retire) and frees at once otherwise or when asked
    (a source being destroyed: nothing of it in flight). A build waits for
    its retired cleanups before its slab goes (`dispenser::reclaim`). The
    rule against a cleanup of a running goal actor stays while turns never
    overlap the client's.
  - **d.** Tests: the ordering in the model's shapes (a reader holding it
    waited for, a late copy not, online copying G, the tag G + 1), which
    catch t = G at once (checked); a stress test, 3 readers and 2 writers
    on real threads, 60,000 borrows, 4,001 retired and freed, no borrow of
    a freed object; both in `--only-concurrency`, so under ThreadSanitizer
    too (quiet).
  - **Measured on the HD 620:** the walk's goal actors through it (335
    retired, 335 freed after a grace period, at most 99 pending, at the
    first update's unbounded build); identical on `--fixed-clock`
    (baselines, walk, jump); frame means against v0.2.23's two runs: walk
    20.3 (20.2, 20.4), standing 17.2 (17.0, 17.1), jump 18.3 (18.3, 18.3),
    within noise. ctest 39/39 Release and Debug.

### Acceptance criteria
1. Build and `ctest` pass, Release and Debug, no warnings; the TSan build's
   entries report nothing.
2. The stress test: no reader ever sees a freed object, every retired one
   is freed; ThreadSanitizer quiet.
3. Goal actors freed after a grace period, counted (retired, freed, the
   largest pending); the terrain identical on the HD 620 on
   `--fixed-clock` (baselines, walk, jump).
4. The frame and terrain means unchanged against v0.2.23 within noise on
   the HD 620 (one fenced store at each quiescent point).

## v0.2.25 — Operations: goal and reclamation inspectors
- Status: **CLOSED 2026-12-25** (a to f built as a light pass; criteria 1
  to 4 pass, the tab judged by the owner). Specified as a light pass (like
  v0.2.24: it comes into full relevance with overlapping workers, v0.2.31).
- **The aim:** what the goal sources, the Dispenser and reclamation are
  doing, readable live in F1 and logged as telemetry, without touching
  what they do.
- **Decided while planning (2026-12-25):**
  - **Their own F1 tab,** "goals", not more of the terrain tab: the
    terrain tab is large already, and goal work isn't the terrain's
    (though the terrain's requests are, for now, its only goal actors).
  - **Counts, not a list of live goal actors:** a table of each one's
    target, kind, state and age (a walk every frame) waits for real
    threads, where a stuck one matters.
  - **Telemetry metrics,** not values only the UI reads, so a run's log
    and the baselines have them.

### Scope
- **a. GoalSource's counts** (`engine/goal-source`): goal actors by state
  (Pending, of them runnable; Running; Completed and Abandoned, not yet
  freed), kept as states change, so nothing walks the goal actors; totals
  since the start: registered, run, completed, abandoned before running
  (withdrawn, or by the cascade), abandoned after running (withdrawn while
  running, or a failed turn), freed. Relaxed atomics: a count, not a
  synchronisation, so a reader on another thread later reads them as they
  are.
- **b. The terrain's wasted work:** a result run and then dropped (its
  goal actor withdrawn after it completed, v0.2.22 c) counted with the
  time its turn took, beside the time of every request run; so wasted work
  as a count, a time and a share.
- **c. Reclamation's age** (`engine/dispenser`, "Reclamation"): the oldest
  pending cleanup's age in grace periods (G advanced since it was retired)
  and in time; G itself; with the counts already kept (retired, freed,
  pending, the most pending at once). The Dispenser's batches run and
  pulls that found nothing.
- **d. Metrics and the tab:** gauges and counters under `goals.`,
  `terrain.goals.` (the terrain's, kept where they are) and `reclaim.`,
  `dispenser.`; F1's "goals" tab shows them in sections (goal actors by
  state; their totals; the terrain's requests and wasted work, its share
  of request time as a line; the Dispenser; reclamation); the terrain tab
  stops showing `terrain.goals.`. A view scenario selecting the tab, in
  the headless check.
- **e. Tests:** the counts through every transition (registered dead,
  pulled, completed, abandoned before and after running, the cascade,
  freed at once and after a grace period); the oldest pending cleanup's
  age and its clearing.

- **f. `--no-mouse`** (added while verifying): the
  real mouse ignored (motion, buttons, wheel, and the focus changes that
  release and recapture it); a scenario's scripted mouse events still
  arrive. Every tool's scripted run passes it (the terrain, frame and
  capture baselines, guarded for builds older than the option; the
  headless check; the seen check). Found when a verification run on the
  HD 620 moved with jitter while nobody touched the input devices: every
  digest differed, and v0.2.24's own build matched again on undisturbed
  runs.

- **Built (2026-12-25), a light pass:**
  - **a.** `GoalSource::count(state)` and `totals()`: relaxed atomics kept
    by one `setState`, decremented as a cleanup frees.
  - **b.** `BuildStats::droppedMs`; counters `terrain.goals.run_us` and
    `terrain.goals.dropped_us` (time counters shown in ms).
  - **c.** `Qsbr::oldest()` (the least tag pending and its retire time,
    kept at each retire and each attempt's end); `dispenser::Reclaimed`
    with G, pending and the oldest's age in grace periods and in time.
  - **d.** Metrics `goals.*`, `goals.total.*`, `dispenser.*`, `reclaim.*`;
    F1's goals tab; `scenarios/views/goals_tab.json` in the headless check;
    `validate` checks the counts against the build's lists.
  - **e.** Tests: the counts through every transition, inline and through
    the Dispenser (freed after a grace period); the oldest pending cleanup.
  - **Measured on the HD 620:** identical on `--fixed-clock` (baselines and
    their captures, walk, jump); the walk validated every frame broke
    nothing (1.3 ms mean, 4.2 ms max); the tab, judged by the owner, spikes
    with movement and drains. ctest 39/39 Release and Debug; TSan quiet.

### Acceptance criteria
1. Build and `ctest` pass, Release and Debug, no warnings.
2. The counts agree with the goal actors: by state, summed, equal to those
   registered and not yet freed; checked by the tests, and by `validate`
   against the terrain's in-flight and settled lists.
3. The terrain identical on the HD 620 on `--fixed-clock` (baselines,
   walk, jump): nothing here changes what is made.
4. The tab readable on a walk (the owner's judgement), the values moving
   as they should: pending and running rising and draining with the
   frontier, reclamation's pending emptied within a few frames.

## v0.2.26 — Cleanup of arc 3
- Status: **CLOSED 2026-12-26** (a to f; criteria 1 to 4 pass; the end-of-arc
  headless check 51/51 Release and 52/52 Debug, the stored captures
  identical). Closes arc 3.
- **Decided while planning (2026-12-25):**
  - **A worldgen increment as arc 5** (done at the start: the roadmap
    renumbered, arcs after arc 4 up one).
  - **ctest's time slows iteration.** Measured one entry at a time:
    `terrain_states` 197 s Release, 329 s Debug; `terrain_tree` 105 s and
    210 s; everything else about 45 s Release, 120 s Debug. About 70% of
    the terrain tests' time is generating terrain, nearly every test
    building its own scene, most of them the same few scenes (the same
    seed and viewpoint, settled).
  - **Several things tested per built terrain,** not terrain reused across
    tests: what matters is that some test fails on a regression, not that
    every case is isolated. Cases keep their own functions and
    comments, taking the scene; a walk's stages check the preconditions
    they rely on.

### Scope
- **a. Timing:** `TIMED(fn)` in `tests/check.h` (each test's seconds with
  `BEACON_TEST_TIMES` set), over the terrain runners.
- **b. Observers on one scene:** the cases that only read a settled scene
  share it: "states test" with the 3D filled (both trees drawing, air
  above, the memory table, intent settled, seen octants), and the same
  for the other seeds' observers where their rules agree (the underground
  seed's frontier probes and coverage; "lantern" at radius 96).
- **c. The upgrade's lifecycle as a walk:** the `upgradeRules()` cases
  that are stages of one story (an upgrade by swap, the swap per octant,
  a child left to feedback, seen, the retreat, seen after it, eviction)
  on one scene, in order; the sub-cube timers (coarse first, coarsening,
  the backoff, the fine reach) on another, each on its own sub-cube.
- **d. The rest** combined where their changes don't clash, measured
  after b and c; splitting the remaining long entries across `ctest -j`,
  or a quick label for routine runs, only if still needed.
- **e. The lockstep audit:** whether lockstep's complexity still pays.
- **f. Arc 3's open items** dispositioned (done, scheduled or dropped);
  the design docs and `BUILD.md` brought up to date.

- **Built so far (2026-12-25):**
  - **a.** `TIMED()` over both terrain runners.
  - **b.** Three shared scenes. The filled "states test" scene: 6
    observer cases, 14 s in place of about 60. The settled "states test"
    scene: 25 cases in turn (the upgrade's lifecycle first, the moves after,
    the long clock last), 43 s in place of about 140; each case takes a
    node no earlier case took (`drawnCubeNode`: eight directions, the
    ground inside the node), the timer cases a coarse sub-cube nobody saw.
    The cave: frontier probes and coverage on one walk. Not combined, for
    a small gain against what the cases mean: solid chunks with the unseen
    probes, signals with registered at once, the mountains pair (their
    rules differ).
  - **Checks sharpened on the way:** a gap count over no ground points
    fails (`Rig::undrawn`; one case had passed so on a node with no
    ground); seen octants checks its stated property (coarse or fine),
    over 151 nodes in place of 18; coarse first counts a fine sub-cube
    wrong only if unseen; withdraw-all counts what its own run makes
    twice.
  - **d.** `terrain_states` and `terrain_tree` two ctest entries each.
  - **Measured** (Release, one entry at a time): `terrain_states` 197 s to
    78 s, `terrain_tree` 105 s to 99 s. ctest `-j4` wall time 124 s
    Release, 220 s Debug (41/41); the host has 2 cores with 2 threads
    each, so parallel entries each run about twice as slowly as alone.
  - **Regressions still caught** (acceptance 2; each applied alone and
    reverted): results withdrawn after completing installed in place of
    dropped (the withdrawn result); no reinstall from held meshes (the
    retreat, seen after a retreat); no backoff doubling (the backoff); the
    probe rule without exposure (frontier probes); fine bytes miscounted
    (the memory table). A gap found, not made: the memory table's count of
    sub-cube probes isn't reached by its scene, before or after (no
    sub-cube there has a probe item).

- **e. The lockstep audit (2026-12-25):**
  - **The question** was not whether to keep a baton but whether to keep
    the design's intention of a fully deterministic mode. **No:** with
    GPU-driven feedback and budgets set by time, a guarantee would be very
    hard to make, and the machinery to enforce it with free-running
    workers would make the mode stop predicting play. Dropped from the
    design (written before anything was built, never discussed): turn
    counts by a seeded draw, intentions tagged with base ticks,
    viewpoints published at the handoff.
  - **What holds today, single-threaded:** under `--fixed-clock` a run is
    a function of the frame number (requests counted, world time the
    frame count, cameras placed by frame, readbacks a fixed number of
    frames late, resolved by `atomicMax`), so runs repeat in practice;
    `--no-mouse` closed the last input that broke it.
  - **Kept for now:** lockstep as reduced concurrency, for "nothing moved"
    refactor checks and reading bugs, repeatable in practice, not
    promised; tests in one mode each, never all in two. How it is built
    on the pool, and the rest, are questions for v0.2.30.
  - **Written into** `sim/concurrency-model` ("Lockstep mode"),
    `engine/dispenser`, `engine/frame-thread`, `data/content-digest`,
    `design/sim.md`, `design/deps.md`, the overview, the testing rules
    above, and v0.2.31's questions.

- **f. Arc 3's open items (2026-12-26):**
  - **Done here:** typed ids (the overhaul's leftover): the draw's
    sub-cubes, held meshes and probes keyed by `CubeId`, typed children and
    octant nodes from each tree; on the way, a dangling read of a
    temporary's octants caught by the compiler. The memory table's count
    of held probes, reached by no test before, now checked in the upgrade
    case.
  - **Scheduled:** the install budget, GoalSource's mutex, QSBR's ticker
    and the frame thread offline across its pacing wait, the running-goal
    cleanup check, the sweep's credit as lowest-class work (v0.2.31); the
    install budget's PI controller and the request-splitting measurement
    (v0.2.33); node slots through QSBR with persistent Bricks (arc 6); the
    goals tab's live list, to evaluate (v0.2.34); the terrain tests on a
    synthetic source, to decide (v0.2.40).
  - **Unscheduled:** cover by the 2D in the surface stratum, the coverage
    test's expected failure. Seeing the 2D through a missing surface leaf
    is not a hole (not sky), so the count should take the 2D drawn over a
    leaf's footprint as cover; what it still counts after that is where
    the 2D can't stand for the 3D (cliffs, overhangs), the hard part.
  - **Waiting:** splitting the settled scene across two rigs for `ctest
    -j` (its Debug entry is the longest, 174 s), until the multithreaded
    builds show how fast the tests run.
  - **Dropped:** the second hole mechanism (rays escaping at installed
    probes, never explained); far from origin and render residency (above,
    "Moved out of arc 2"). The ADL-N flicker is not arc 3's and stays open
    (`proposals/adl-n-flicker.md`).
  - **Housekeeping:** the stand-ins that expired in arc 3 removed (the
    planner calling generation, the inline executor); replanning on the
    frame thread now until arc 4.

### Acceptance criteria
1. Build and `ctest` pass, Release and Debug, no warnings.
2. Every check the terrain tests made before is still made (each case's
   checks kept, on a shared scene), and a deliberate regression in each
   combined group still fails a test.
3. `terrain_states` and `terrain_tree` measured before and after, one
   entry at a time, Release and Debug.
4. The lockstep audit's conclusion recorded, with what it keeps or drops.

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
