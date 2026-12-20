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
- **Decisions already made are not up for relitigation** (language, API, axis
  convention, libraries) unless the owner reopens them. If a choice is
  genuinely unspecified and you must make one to proceed, pick the simplest
  reversible option, implement it, and record what you chose in
  `releases.md` at the repo root (the per-release choices, results and
  measurements; `BUILD.md` is how to build). Don't block on it.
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
  rigid gates** (owner, 2026-11-27). This covers only the criteria that ask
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
   the release before them starts building. Releases past the next few
   follow designs still being refined (`engine/goal-source` and
   reclamation are drafts), and are re-checked against the design when
   detailed.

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
  - **Tests may run under tighter constraints than production,** above
    all **lockstep mode** (one worker in strict alternation with the frame
    thread or a test driver, `engine/dispenser`), with separate tests
    (lockstep versus N-worker equivalence, TSan) proving that concurrency
    changes nothing.
  - **Once workers exist, play always has at least one free-running
    worker;** lockstep is selected only by tests or a debug flag.
  - A new test-only API or test-only representation is called out in
    `releases.md`.

### Stand-ins in v0.2, and when they expire
- **Frame-thread `apply`** (edits written by the frame thread to the chunk
  holding them): until v0.2.41, when edits go through the Vicinity.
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
- **The Cartographer's entry guard and sampled regeneration,
  single-threaded:** until v0.2.23 the guard accepts the frame thread's
  inline executor in place of the Dispenser's worker marker, and sampled
  regeneration varies only the cache and the order of requests, not the
  thread; until the Dispenser and workers.
- **Replanning on the frame thread** within a budget a frame: until
  the Dispenser and workers (hysteresis landed in v0.2.16).
- **No Bricks kept and no edits in terrain** (v0.2.12; owner, 2026-12-03:
  the stand-in Vicinity and the edited leaf moved out): until the
  Vicinity (arc 5) and edits through it (v0.2.41), several chunks
  (v0.2.42). **The simulation distance as a constant** of 256 blocks:
  until the Vicinity.
- **Generation called directly by the planner** on the frame thread,
  within a per-frame budget: until v0.2.21, when the Surveyor states goals.
  Height probes (`Terrain::heightAt`) are synchronous on the frame thread
  too, cached at tile centres (`world/trees`), until planning moves off it.
- **Goals run on an inline executor** (on the frame thread, within a
  per-frame budget): until v0.2.23, the Dispenser.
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
Releases are grouped into **arcs** (owner, 2026-11-29). Each arc after the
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

**Moved out of arc 2** (owner, 2026-12-04): far from origin and render
residency, to be placed when arcs 3 and 4 are prepared. GPU-driven draws,
moved out the same day, came back in v0.2.16 and were built there. The
connectivity flood fill is dropped (visibility instead).

**Arc 3 — Goals and the Dispenser** (v0.2.20–v0.2.26), goals
single-threaded, then turns in lockstep:
- **Direction** (owner, 2026-12-20): concurrency is built for worldgen
  first, not everywhere at once. Arc 3 validates the baton and the actor
  model between today's planning and the Cartographer only (not the World
  or the rest as actors yet), single-threaded; arc 4 brings real worker
  threads and parallelises more, step by step. Mechanisms usable without
  simulation are taken as they help; what is purely for simulation goes
  to arc 5. The entries below predate this and are rewritten by v0.2.20.
- **v0.2.20 Preparation for goals** (detailed below): design and
  specification only, and a baseline: arcs 3 and 4 re-aimed at worldgen,
  where the Surveyor runs, what cancelling intended work means, terrain's
  retirement and reclamation, determinism under concurrency, v0.2.21 and
  v0.2.22 detailed. *Claim: arcs 3 and 4 are specified against today's
  terrain code, with a measured frame-time baseline to beat.*
- **v0.2.21 GoalSource on an inline executor:** goal actors owned and
  registered by their clients, dependency pointers, the four-state table
  with the withdrawn flag, `withdraw` with its cascade, cleanup after it, `done()` for outside
  waiters; the Surveyor allocates sibling sets and
  meshes, links them into the tree and registers them, replacing direct
  calls. *Claim: results don't depend on the order goal actors run in (a
  random-order run gives identical digests), and coarse to fine falls out of
  the dependencies.*
  `engine/goal-source`.
- **v0.2.22 Replanning:** registering new goal actors and withdrawing unwanted
  ones each planning turn, priorities by distance ring, bulk withdrawals
  under fast flight. *Claim: replanning never redoes completed work it keeps, and
  withdrawing every goal actor leaves nothing behind but what the tree
  keeps.* `engine/dispenser`, `world/surveyor`.
- **v0.2.23 The Dispenser with one worker in lockstep:** the baton between
  the frame thread and the worker, the actor convention types (passkeys,
  `ActorOwned`), the worker marker, function actors, and GoalSource as a
  source whose goal actors run as turns; System as the Dispenser's root
  actor and the World as its child, with halts and continuations for
  shutdown, pause and resume, reached from outside only through intentions
  to System. The two threads never overlap, so there is still no
  concurrency to get wrong. *Claim: the world is
  identical when built through turns.* `engine/dispenser`,
  `sim/concurrency-model`.
- **v0.2.24 Reclamation (global QSBR):** the grace-period counter,
  quiescent points at every turn's and frame's end, offline and online,
  `retire` cleanup actors, the ticker source, withdrawn goal actors
  freed after a grace period. *Claim: nothing is freed
  while borrowed (debug generation checks, stress tests).*
  `engine/dispenser`'s reclamation.
- **v0.2.25 Operations: goal and reclamation inspectors:** a GoalSource
  inspector (goal actors by state, the runnable set, abandonments by
  cascade); grace-period age and pending cleanups. *Claim: GoalSource's and
  reclamation's state can be inspected live.* `engine/telemetry`,
  `engine/goal-source`, `engine/dispenser`.
- **v0.2.26 Cleanup of arc 3:** contents decided when it starts.

**Arc 4 — Concurrency** (v0.2.30–v0.2.35):
- **v0.2.30 Preparation for concurrency:** contents decided when it starts.
  - **Hi-Z pyramid timing and refinement** (owner, 2026-12-11; placed here
    2026-12-20): the pyramid is 1.51 ms of the 10.16 ms perf-1080p baseline
    on the HD 620, and almost nothing is occluded at ground views; decide
    before arc 4 builds on GPU culling: a coarser level 0 (`kHiZDivisor`),
    building it every other frame, or dropping occlusion where it doesn't
    pay.
- **v0.2.31 Worker threads:** N workers, the eventcount, wake-one and chain
  wake, GoalSource's bookkeeping under its mutex, TSan, the header gates.
  *Claim: lockstep and N workers give identical digests.* `deps/tooling`.
  Builds on passing TLA+ models of the eventcount (no lost wakeup,
  wake-one, chain wake) and of halts (no dispatch under a halt, a
  continuation firing once and only after its children are quiet,
  bottom-up order), written as design work beforehand, since halts first
  run alongside other workers here.
- **v0.2.32 Concurrent meshing to the GPU:** the shared staging pool and the
  descriptor vector under real concurrency, lock hold-time statistics, sync
  validation. *Claim: the frame thread never waits behind work.*
- **v0.2.33 Priorities and ageing:** advertised priorities, render-class
  meshing urgency, rate caps. *Claim: fast flight keeps frame time steady,
  and terrain degrades to coarser levels rather than gaps.*
- **v0.2.34 Operations: concurrency telemetry:** per-source and per-class
  wait times, lock hold times and
  contention (Tracy's lock instrumentation), worker utilisation. *Claim: a
  stall can be attributed from telemetry alone.* `engine/telemetry`,
  `engine/dispenser`.
- **v0.2.35 Cleanup of arc 4:** contents decided when it starts.

**Arc 5 — Chunks in a Vicinity** (v0.2.40–v0.2.46):
- **v0.2.40 Preparation for the Vicinity:** contents decided when it starts.
- **v0.2.41 A single Vicinity, and edits:** chunk actors built from leaf
  terrain nodes' Bricks when they join and returned to terrain nodes when they leave
  (pinned until saved, here never), per-chunk queues, the nudge mask and
  mail bit, the tool-user stand-in, replies; the Vicinity joins the halt
  hierarchy under the World. *Claim: edits through actors
  play as v0.1 did, and the frame thread writes no chunk.* `sim/vicinity`,
  `world/chunk`.
- **v0.2.42 Many chunks in the Vicinity, seams and validated reads:** rays
  and edits across chunk seams, per-chunk isolated meshing, a seqlock per
  palette-form chunk with representation swap inside the write window, retry
  counters, stress-tested by reader threads. *Claim: a brute-force raycast
  agrees with the real one, a chunk's mesh doesn't depend on its
  neighbours, and readers never see a torn chunk.* `world/cubic-chunks`,
  `world/chunk-meshing`, `sim/concurrency-model`.
- **v0.2.43 World time and event streams:** world time, memoryless hashed
  event streams keyed by state, coordinates and time block, under
  time-block keys (`sim/random-ticks`), outcomes keyed by official event
  times, the chunk's last-materialized time,
  and hidden simulation state (never persisted). `coords/typed-time`,
  `sim/block-metadata`.
- **v0.2.44 The reed:** a closed form materialized by random-tick checks,
  capped at the chunk face. *Claim: checked once or often, it reaches the
  same height.* `core/closed-form-first`, `sim/random-ticks`.
- **v0.2.45 Operations: the Vicinity** (placeholder): a Vicinity
  inspector, for instance per-chunk queues, nudges and mail bits, seqlock
  retries and edit latency. Detailed when the arc starts.
- **v0.2.46 Cleanup of arc 5:** contents decided when it starts.

**Arc 6 — Soft simulation at rate** (v0.2.50–v0.2.55):
- **v0.2.50 Preparation for simulation rates:** contents decided when it starts.
- **v0.2.51 Simulation rates:** chunk turns at multi-rate divisors, a
  soft rate falloff with Euclidean nearest-point distance, the rate
  divided by 8 per doubling of distance beyond a core (`world/surveyor`), the simulation distance as a setting in blocks.
  *Claim: rates change how often, not what results.*
  `sim/multi-rate`.
- **v0.2.52 Running and frozen:** running and frozen chunks in the single
  Vicinity, full checks on load and on starting to run, no backlog.
  *Claim: a chunk that starts to run late catches up by the closed form
  alone.* `sim/residency-levels`, `sim/vicinity`.
- **v0.2.53 Cross-chunk growth:** growing-tip markers, nudges with direction
  bits, cut states read through markers, the border boost. *Claim: lost or
  duplicated nudges change nothing.* `sim/block-metadata`,
  `core/level-triggered`.
- **v0.2.54 Operations: simulation telemetry:** turn budgets per
  Vicinity, random-tick check rates, nudge and marker counters, digest
  drift. *Claim: the simulation's rates and budgets can be seen without a
  debugger.* `engine/telemetry`, `sim/vicinity`.
- **v0.2.55 Cleanup of arc 6:** contents decided when it starts.

**Arc 7 — Coarse blocks beyond the handover** (v0.2.60–v0.2.65; option
B, `render/terrain`, owner 2026-11-29): only if the first look
(rungs of blocks to about 1,000 units, then a surface) looks wrong beyond
the handover; may be skipped, or deferred until after real worldgen
(v0.3), when there is terrain worth judging it on:
- **v0.2.60 Preparation:** judge the first look on the reference
  machines, decide whether to build the arc, detail it.
- **v0.2.61 Rungs beyond the handover:** 2- and 4-unit blocks kept at
  about 1–2 px out to about 6,000 units, from column nodes' heights and
  cube nodes' coarse Bricks (superclass blocks), with the mosaic finer
  than its level rule in that band. *Claim: block size on screen stays
  within about 1–2 px from the handover out to the last rung.*
- **v0.2.62 Height-field ray-marching:** the rungs, and real blocks
  further out, drawn without geometry, against meshes. *Claim: the same
  image at less geometry.*
- **v0.2.63 Rung transitions:** the step where block size doubles, with
  hysteresis (TAA, if v0.2 has it by then). *Claim: no ring visible at a
  rung's edge in motion.*
- **v0.2.64 Operations:** quads and GPU time per band, shimmer measured.
- **v0.2.65 Cleanup of arc 7.**

Close:
- **v0.2.70 Final: review and refinement,** closing v0.2 as v0.1.9 closed v0.1.

### Out of scope (all of v0.2)
Real worldgen and the stage ladder's materials and features (v0.3); hard
simulation, conserved objects, scarce resources, harvesting and the real
inventory (v0.4); persistence; the player's body (`sim/concurrency-model`); fluids;
mobs; multiple dimensions; multiplayer; height-field ray-marching
(`render/terrain`'s option); override grids for edited chunks.

---

## v0.2.20 — Preparation for goals
- Status: **SPECIFIED** (owner, 2026-12-20).
- **The aim** (owner, 2026-12-20): concurrency built for worldgen first,
  a much easier case than simulation (which doesn't exist yet): a
  Cartographer request is pure, owns its result and never waits. The
  Surveyor's interaction with worldgen is where scheduling and cancelling
  intended work are explored. Retirement and reclamation are validated by
  worldgen's own cases. Design and specification, as v0.2.10 was for arc
  2, plus a baseline.

### Scope
- **Working document:** `proposals/goals-for-worldgen.md` (a to e, g).
- **a. Arcs 3 and 4 re-aimed** (owner, 2026-12-20). Arc 3: the baton
  and the actor model between today's planning and the Cartographer only,
  single-threaded (lockstep); the World and the rest don't become actors
  yet. Arc 4: real worker threads, then more parallelised step by step.
  Each piece of `engine/goal-source`, `engine/dispenser` and
  `sim/concurrency-model` is sorted: used in arc 3, used in arc 4, taken
  later as it helps, or purely for simulation (to arc 5). System as the
  root actor is not simulation-only (owner); halts, continuations,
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
  viewpoint path on `--fixed-clock`, once quiet, the same mosaic and mesh
  digests in lockstep and with N workers; withdrawing everything leaves
  only what the tree keeps. What makes it checkable (the terrain
  baselines, digests).
- **f. The baseline** (owner, 2026-12-20): today's cost of generation on
  the frame thread, measured before anything moves: frame time (mean, p99,
  max, frames over 16.7 and 33.3 ms) and request times by kind and node
  size at `walk.json`, `far-field.json` and a jump, Release, on the HD
  620. Arc 3's single-threaded infrastructure is expected to cost a
  little, not to speed anything up (owner): its overhead against this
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
  (owner, 2026-12-11; built in v0.2.16 d as our own kernels, `src/noise`;
  `deps/noise`, `worldgen/seed-keys`); field-driven
  features (`worldgen/field-driven-features`), soft content gated by noise
  (rare cross-machine flips accepted, mitigated e.g. by per-world SIMD
  pinning), hard content placed in the integer domain
  (`core/worldgen-integer-domain`); replacing v0.2's toy generator behind the
  Cartographer API, and completing level of detail
  (`world/progressive-lod`'s stage ladder for materials and features) on
  the octree v0.2.11–v0.2.16 established.
  - **Buried caves** (owner, 2026-12-05 and 2026-12-20): the toy terrain's
    caves are sealed under the crust and make 57–76% of the coarse rungs'
    quads (`attic/versions-v0.2-arc2.md`); noted, not reduced: caves become
    a key content area, designed with real worldgen (`overhang`).
  - **To visit: neighbour cells past a node's faces** (owner, 2026-12-17). A
    3D node's Brick ends at its box, so its slope normals clamp at its faces
    (they bend there and disagree with the neighbour's) and the blocks near
    its faces miss the fast coarse-normal path (18 to 28 ms a run of real
    surface near node faces, `attic/octree-unified-nodes.md`, stage 5). The Cartographer
    already samples an apron (`kApronSamples`, 2) that stops at the Brick: one
    sample deeper (3) covers the normals' box reach. With it, the question of
    a Brick of any m × n × p (the coarse meshes' 32³ in a 64³ array; a halo
    of 66³ or 70³), and one option to explore (owner): a **fringe** class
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
