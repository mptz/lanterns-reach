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
- **The v0.1 scene survives as a scenario** (v0.2.0) and its headless
  captures stay identical, first in one chunk (v0.2.1), then as an edited
  chunk held at full detail inside octree terrain: the strongest test that
  the `WorldQuery` API held.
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
- **Palette entries as today's `BlockState`** (registry index plus
  orientation): until v0.2.4, when they become state hashes.
- **The toy pyramid generator** (a few summed sinusoid octaves per field,
  standing in for FastNoise2 behind the Cartographer API, with stub
  keys): until v0.3, real worldgen. It must still exercise what arc 2
  claims (owner, 2026-11-29): Terra's bias profile (the cap with its ramp
  above `surface`, the crust below, caves deeper,
  `worldgen/dimension-profiles`), `surface` split into its shaped base and
  detail octaves, a 3D term near the surface (overhangs, cave mouths) so
  cube nodes appear, and a weird-region field for rule 2
  (`world/surveyor`; v0.2.12: the ramp and crust follow a 2D `overhang`
  field instead, owner 2026-11-29); a handful of materials (air, grass on top, a soil
  crust, stone below, and water below sea level as blue glass, the
  existing stand-in for water), and **a coarse block's
  material is that of its topmost visible cell**, not the majority, so
  grassy hills stay green at 4 units (`render/terrain`).
- **The Cartographer's entry guard and sampled regeneration,
  single-threaded:** until v0.2.23 the guard accepts the frame thread's
  inline executor in place of the Dispenser's worker marker, and sampled
  regeneration varies only the cache and the order of requests, not the
  thread; until the Dispenser and workers.
- **Terra's 3D extent:** a root is a column node covering every height,
  but its regional 3D grid needs a span, z within ±2¹⁶ (v0.2.11), and
  terrain outside it isn't generated: until a dimension needs more.
- **v0.2.12's replanning without hysteresis,** on the frame thread
  within a split budget, one split at a time: until v0.2.14 (hysteresis)
  and the Dispenser and workers.
- **Column nodes beyond the handover drawn as blocks** at their spacing
  (v0.2.12): until v0.2.13's far surfaces.
- **No Bricks kept and no edits in terrain** (v0.2.12; owner, 2026-12-03:
  the stand-in Vicinity and the edited leaf moved out): until the
  Vicinity (arc 5) and edits through it (v0.2.41), several chunks
  (v0.2.42). **The simulation distance as a constant** of 256 blocks:
  until the Vicinity.
- **Rule 2 for cube nodes (weird regions) not applied** (v0.2.12): until
  far cube nodes are drawn as an isosurface.
- **Generation called directly by the planner** on the frame thread,
  within a per-frame budget: until v0.2.21, when the Surveyor states goals.
- **Goals run on an inline executor** (on the frame thread, within a
  per-frame budget): until v0.2.23, the Dispenser.
- **Every node keeps its mesh while it exists,** the mosaic's and its
  ancestors' (owner, 2026-11-29: coarsening is then instant and an
  ancestor is the fallback while children generate, for perhaps 15–30%
  more VRAM): until fallback meshing (`world/surveyor`'s open question on
  which levels are meshed) is designed, if VRAM asks.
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

**Arc 2 — Terrain, coarse to fine** (v0.2.10–v0.2.19; renamed from "Terrain outside in", owner, 2026-12-03), single-threaded:
- **v0.2.10 Preparation for terrain** (owner, 2026-11-29: design and
  specification only, no code; **CLOSED 2026-11-29**): review arc 2's designs (`world/octave-pyramid`,
  `worldgen/cartographer`, `world/surveyor`, `world/brick` and `world/chunk`
  against the code arc 1 built), settle what a terrain node stores at each
  distance, and detail v0.2.11 and v0.2.12. Done: "seam" kept for
  visible joints only; one tree spans the view, column nodes (2D) by
  default and cube nodes (3D) near viewers, in weird regions and where
  players have built (`world/surveyor`); Terra's bias a cap with a
  ramp above the surface and a solid crust below, `surface` reaching
  block scale (`worldgen/dimension-profiles`); column nodes keep only
  metadata and are drawn as simplified meshes (`world/surveyor`); cube
  nodes capped at 2¹³; Terra's constants hard-coded, not per dimension;
  the first look, real blocks to about 250 units, 2- and 4-unit coarse
  blocks to the handover at about 1,000, a block-shaded surface beyond,
  with real blocks to the handover kept as the comparison
  (`render/terrain`); outside the Vicinity cube nodes keep metadata only
  as well, roots keep their fields, and ancestors of the mosaic keep their
  meshes; the rung radii runtime settings, the real-block radius at least
  the simulation distance; the toy generator's contents and the coarse
  material rule; v0.2.12 split into blocks (.12) and far surfaces (.13);
  far cube nodes drawn from their height field in v0.2 (isosurface
  deferred); rung steps by hysteresis alone (no TAA in v0.2); v0.2.14
  keeps up at walking speed single-threaded; worldgen palettes, water as
  blue glass, BLAKE3 for keys; v0.2.11 and v0.2.12 detailed (below).
- **v0.2.11 The Cartographer API and the toy pyramid** (**CLOSED
  2026-11-29**; detailed below):
  generation behind
  its API in its own library, whose sources may include only an allowed
  set of headers (seed keys, the generator specification, Brick types, the
  noise library), within the one build; requests of (dimension, box, level,
  ancestor node data), the ancestor being a root's resident fields or a
  node's data earlier in the same turn, so regenerating any node is one
  request from its root; node-sized grids with their apron; refinement as
  one request for a node's children (four column nodes, eight cube nodes,
  or the cube nodes a column node switches to), sharing internal aprons;
  the recursive, cumulative composition per field; bounds and
  classification; `requiredKeys`, stub keys and the key cache; the
  include-visibility check; the entry guard and sampled regeneration in
  their single-threaded stand-ins (Stand-ins above); the toy generator
  (Stand-ins above). *Claim: a field composed level by level through the
  tree is bit-identical to the recursion evaluated from the root, and
  generation can't see the world.* `worldgen/cartographer`,
  `world/octave-pyramid`.
- **v0.2.12 TerrainNodes and the mosaic, drawn as blocks, for a fixed
  viewpoint** (detailed below): sparse roots and strict halving to chunk leaves, column
  nodes switching to cube nodes, solid and air nodes left unsubdivided,
  the desired mosaic by screen-space error with 2:1 balance; drawn as
  `render/terrain`'s rungs: real blocks to about 250 units, 2- and 4-unit
  coarse blocks from transient coarse Bricks to the handover, with the
  toy generator's coarse material rule; the rung radii as runtime
  settings, the real-block radius at least the simulation distance, zero
  coarse rungs giving real blocks to the handover for comparison; beyond
  the handover, nodes drawn as blocks at their spacing until v0.2.13;
  full-detail leaves owning chunks' Bricks, the v0.1 scene's chunk as an
  edited leaf; nodes keeping metadata and meshes only, roots their fields,
  ancestors of the mosaic their meshes. Measured: nodes per level and per
  kind, where nodes switch from column to cube, bytes per node on the CPU
  and in VRAM, quads and VRAM per band against the comparison, peak
  scratch memory during generation, and regeneration time for column
  nodes and for a chunk's chain of ancestors (`world/surveyor`). *Claims:
  the mosaic covers the view exactly once, with no gaps at seams; outside
  the Vicinity no node but a root holds fields or a Brick between turns.*
  `world/surveyor`, `world/octave-pyramid`, `world/chunk`.
- **v0.2.13 Far surfaces:** beyond the handover, each node's
  topmost-solid height field (cube nodes' too; an isosurface for them is
  deferred, so a far floating island shows as a mesa) meshed and
  simplified to about a pixel of error, a triangle-mesh format in the
  mesh pool beside packed quads with its own pipeline, face-weighted
  shading through the existing lighting pass, skirts. Measured: triangles
  and VRAM for the far field, CPU bytes for it (target about 1 MB), mesh
  build time per node. *Claim: no cracks between far nodes of different
  levels, and far terrain's CPU memory is metadata only.*
  `render/terrain`, `world/surveyor`.
- **v0.2.14 Refinement as the viewpoint moves** (its core, replanning
  with group swaps in one frame, came forward into v0.2.12; owner,
  2026-11-29)**:** refine by replacing a
  parent with all its children, coarsening the reverse from the kept
  ancestor mesh, swaps applied as a group in one frame, hysteresis bands
  between levels and at rung steps (no TAA in v0.2; a dithered crossfade
  if steps show), generation on the frame thread within its per-frame
  budget, lag showing as coarser rungs. *Claim: refinement and coarsening
  never show a gap or a half-applied swap, and terrain keeps up at
  walking speed single-threaded* (sprinting and flight are arc 4's).
  `world/surveyor`, `engine/frame-thread`.
- **v0.2.15 The sky and joining:** the sky tier chosen from the viewpoint and
  one coarse sample (in Terra, black below `surface`), haze scaled
  to the view radius, the joining cascade the player waits for. *Claim:
  joining always completes coarse to fine, and the sky is right above and
  below the surface.* `world/surveyor`, `world/octave-pyramid`.
- **v0.2.16 Far from origin, and render residency:** 10⁸ cells out; render
  priority classes and `visibleUntil`. *Claim: nothing degrades at
  distance.* `coords/f64-authoritative`.
- **v0.2.17 GPU-driven draws:** compute culling, indirect-count draws, the
  connectivity flood fill on the render table. *Claim: per-frame CPU cost
  is O(changes).* `render/gpu-driven`.
- **v0.2.18 Operations: terrain inspectors and capture curation:** a
  mosaic overlay (node outlines coloured by level and kind, rung bands,
  swaps highlighted); memory per band (CPU and VRAM); Cartographer
  request timings; tooling to curate scenarios and captures (naming,
  pruning, reviewed rebaselines). *Claim: the planner's state can be
  inspected live, and a capture rebaseline is one reviewed step.*
  `engine/telemetry`, `world/surveyor`.
- **v0.2.19 Cleanup of arc 2:** contents decided when it starts. Noted
  so far: a `beacon_util` library for the shared, worldgen-safe pieces
  (`beacon_uid` and the headers the Cartographer may include), leaving
  `beacon_core` its name (owner, 2026-11-29; pulled earlier if the
  boundary keeps needing exceptions).

**Arc 3 — Goals and the Dispenser** (v0.2.20–v0.2.26), goals
single-threaded, then turns in lockstep:
- **v0.2.20 Preparation for goals:** contents decided when it starts.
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

## v0.2.11 — The Cartographer API and the toy pyramid
- Status: **CLOSED 2026-11-29.** Criteria 1–9 pass; 9 confirmed by the
  owner (the dumps; weird terrain "rare and patchy" as wanted). Built in
  steps a–f. Depends on v0.2.8. To be built in steps a–f (below), each committed with its own
  checks. No change to what the game draws: nothing outside tests and the
  dump tool calls the Cartographer until v0.2.12.
- **Claim:** a field composed level by level through the tree is
  bit-identical to the recursion evaluated from the root, and generation
  can't see the world. **Falsifying tests:** any sample of any field, at
  any node, that differs by one bit between refining from the parent,
  composing a chain from the root in one request, and a sibling set's
  shared grid against each child computed alone; a Cartographer source
  that includes a header outside the allowed set; a key used outside
  `requiredKeys(request)`.
- **Builds on:** v0.2.8; `worldgen/cartographer` (the API, requests and
  keys, checks, invariants), `world/octave-pyramid` (the recursion, grids
  and aprons, the ends of the tree, bins, bounds), `worldgen/seed-keys`
  (tiers, key regions, cells and columns), `worldgen/dimension-profiles`
  (Terra's bias profile), `worldgen/noise-fields` (`surface` and its
  inputs), `world/surveyor` (column and cube nodes, what a node keeps),
  `world/brick`, `data/content-digest`, `deps/tooling` (the visibility
  check). The toy generator and the single-threaded checks are stand-ins
  (Stand-ins in v0.2).

### Scope
- **a. The library and its boundary.**
  - **A target of its own,** `beacon_cartographer`, its sources under
    `src/cartographer/`, linked into `beacon_core`'s users but not
    linking `beacon_core`. Its public header is the API: requests,
    results, `requiredKeys`, the key cache; nothing else is exported.
  - **The allowed headers:** the standard library, glm, its own headers,
    and an explicit list from `src/`: coordinates (`coords.h`,
    `chunk_coord.h`), the Brick and what it needs (`brick.h`, `digest.h`,
    `hash.h`, `fatal.h`), logging, telemetry and profiling
    (`log.h`, `telemetry.h`, `profiling.h`; side effects outside the API
    are allowed, `invariant/cartographer/pure-function`), BLAKE3. Any
    other header is a build failure.
  - **The visibility check:** `tools/check_includes.py`, a CTest test over
    `src/cartographer/`: every `#include` resolves to the allowed list
    (the list lives in the script, one place). It also runs against a
    fixture source that includes `chunk_world.h`, which must fail.
  - **A worldgen palette, translated outside** (owner, 2026-11-29): the
    Cartographer's Bricks hold its own small, stable **worldgen material**
    ids (`Brick<WorldgenMaterial>`; the toy's grass, dirt, stone, gravel,
    water), never `StateId`s, so it never sees the state table. Each
    generator's **worldgen palette** maps its materials to block ULIDs
    (water to blue glass for now), and a translation step outside the
    library, in `beacon_core`, interns those once at startup and remaps a
    Brick's palette entries to `StateId`s (the indices are untouched, so
    it costs a palette, not a Brick). The Cartographer's digest is over
    its worldgen materials, which is what sampled regeneration compares;
    a chunk's digest is the chunk's own, after translation.
  - **The entry guard, single-threaded** (Stand-ins in v0.2): a
    thread-local marker set by a scope the caller opens (tests, the dump
    tool, from v0.2.12 the planner's inline executor); a call outside it
    is fatal.
  - A `worldgen` log channel; request counts and timings in the registry
    (`worldgen.request.*`, by node kind and level).
- **b. Stub keys and the key cache.**
  - **The seed** is a UTF-8 string, NFC normalisation and trimming
    deferred (ASCII scenario seeds only); the world seed is its BLAKE3
    hash. **Stub keys** are BLAKE3 in key-derivation mode over (world
    seed, dimension, tier, cell or column coordinates): one-way, as
    `worldgen/seed-keys` asks (BLAKE3 is the crypto hash, owner
    2026-11-29), though the real derivation is v0.3's.
  - **Tiers and regions** as `worldgen/seed-keys`'s placeholder table
    (near, mid, far; key spacings 2¹⁰, 2¹³, 2¹⁷; cells for 3D fields and
    columns for 2D; each tier's grid offset from the others').
  - **A field's seed and rotation per key region,** derived from the
    region's tier key, **blended linearly across a transition band**
    (a placeholder width per tier, an eighth of its key spacing) between
    neighbouring regions; no boundary warp in the toy.
  - **`requiredKeys(request)`:** the box widened by the transition width,
    per tier the request's level uses.
  - **The key cache:** keys given are kept until restart; a missing
    declared key returns "needs keys X"; a key needed outside the
    declared set is fatal in every build, and debug builds check every
    lookup against `requiredKeys`. Only the server's kind of key exists
    in v0.2 (no client), so the capability types are one type for now.
- **c. The toy generator.** Its contents are in Stand-ins in v0.2; the
  build choices:
  - **Toy noise:** an octave is a sum of three sinusoids of its
    wavelength at rotated directions (2D) or orientations (3D), with
    phases and rotation from the region's field seed, normalised to
    amplitude 1; evaluated directly at grid points, never cached.
  - **Fields:** 2D `landmass`, `uplift`, `erosion` and `surface` detail;
    3D `weirdness` (regional, slow, a weak vertical gradient) and `caves`
    (the 3D density noise, octaves of about 4 to 256 units). Octave
    wavelengths halve (owner, 2026-11-29: one octave per field per level,
    evenly, which suits the pyramid; real noise keeps lacunarity near but
    not exactly 2 against lattice artifacts, `worldgen/noise-fields`, and
    the toy's sinusoids have no lattice), and the binning's handling of a
    bin with two octaves or none is tested on made-up wavelengths.
  - **`surface` = S(`landmass`, `uplift`, `erosion`) + detail octaves**
    down to about 2–4 units, S a piecewise-linear coast profile and a
    ridged uplift (placeholders); amplitudes in the `surface`-like ratio
    A ≈ λ/8.
  - **The bias**, piecewise linear in depth below `surface`: a cap above
    over a ramp of width w (a few units normally, tens in weird
    regions), a crust just below (strongly positive over a few units,
    weaker where weird), falling towards zero deeper. All constants
    named and marked placeholders, Terra's, hard-coded.
  - **Materials:** grass at the topmost solid, a soil crust of dirt a few
    units deep, stone below; below a sea level (a placeholder height)
    the air is water, as blue glass (Stand-ins in v0.2), over gravel
    sea floors. A material depends only on depth below the local topmost
    solid, height and `surface`, so it is defined at any spacing.
  - **Octave binning** by `world/octave-pyramid`'s rule (coarsest level
    refined by the time the octave is drawn, at least two samples per
    wavelength); the resulting table (field, octave, λ, A, level) is
    printed by the dump tool and recorded in `releases.md`.
- **d. Composition.**
  - **Grids:** below the roots N = 64 per axis plus one far-edge sample;
    roots fold every octave drawn across the whole view onto each field's
    own grid (about 128² for the 2D terrain fields, 33³ for `weirdness`);
    a root's 3D grid spans z within ±2¹⁶ (Stand-ins).
  - **The kernel `Iₖ`:** the 4-point Dubuc–Deslauriers interpolating
    cubic, level by level, with a two-sample apron, for every field,
    `world/octave-pyramid`'s leaning; linear is the fallback if it costs
    too much, with the apron at one.
  - **The recursion** per field, `Pₖ = Iₖ(Pₖ₋₁) + Σ Sⱼ(Gₖ)` in order of
    index; a field with no octave in a level's bin isn't copied, and is
    read from the nearest ancestor holding it.
  - **Requests:** (dimension, box, level, ancestor data), the ancestor
    being a root's resident fields or a node's data from earlier in the
    same call; **a chain request** composes every level from the root down
    to the box; **refinement** returns a sibling set: four column nodes,
    eight cube nodes, or the cube nodes a column node switches to, from
    one contiguous grid at the children's spacing (2N + 1 plus the apron
    around the whole) with internal aprons shared, and each 2D field
    evaluated once per footprint for upper and lower children.
  - **Results are owned, const values,** move-only; node grids are const
    in the type system (`world/octave-pyramid`).
- **e. Bounds, heights and Bricks.**
  - **Bounds:** per field, the amplitude of the octaves not yet added;
    for density, below `surface − A` certainly solid and above
    `surface + A` (widened by the ramp) certainly air; a sibling set's
    certainly solid or air children carry a flag and no data.
  - **A column node's topmost-solid height field** on its N² grid, from
    the 2D fields and the bias alone, the 3D noise taken as zero (column
    nodes hold no 3D data; recommended, to confirm): density down each
    column from `surface + w` at the node's spacing. So a column node
    shows the 2D terrain, and when a cube node takes over the surface
    moves by at most the ramp and the crust's reach. Plus the materials
    at the tops.
  - **Coarse Bricks:** a cube node of size 64·s yields a Brick at cell
    size s (s = 2 and 4 for the rungs; `world/brick`) by thresholding
    its composed density on its grid, **each cell's material that at
    the cell's topmost solid point** (`render/terrain`).
  - **Full detail:** a chunk-sized leaf yields a Brick of worldgen
    materials, uniform where classification says so, palette otherwise,
    and its content digest.
  - **Translation** (outside the library, above): worldgen palette to
    `StateId`s for full-detail and coarse Bricks, tested here, first used
    by v0.2.12.
- **f. Checks and the dump tool.**
  - **Sampled regeneration, single-threaded** (Stand-ins in v0.2): a
    sampled fraction of results regenerated with a cold key cache and in
    a shuffled request order, compared by digest at full detail and by the
    data itself above; on by default in debug builds and in tests.
  - **`beacon --dump-terrain DIR`** (no window, no GPU): for a scenario's
    seed and a viewpoint, writes PNGs of one root's `surface` at each
    level, a vertical slice of density and materials through the viewpoint
    at chosen levels, and the bin table, so the toy's shape can be
    judged by eye; registered with CTest as a smoke test.

### Stand-ins
(Also listed in Stand-ins in v0.2.)
- **The toy generator** and **stub keys:** until v0.3.
- **The entry guard and sampled regeneration, single-threaded:** until the
  Dispenser (v0.2.23) and workers (v0.2.31).
- **One key type** (no client): until replication of keys
  (`net/replication`).
- **Terra's 3D extent** (z within ±2¹⁶) and its constants hard-coded:
  until a dimension needs otherwise.
- **Water as blue glass:** until fluids.

### Out of scope
The tree, the mosaic, meshing and drawing (v0.2.12, .13); the planner
calling the Cartographer; threads; FastNoise2 and real worldgen (v0.3);
features, structures and the stage ladder beyond the toy's materials;
boundary warp; client keys; the Cartographer's cache of shared work
(nothing to share yet); edited content (never the Cartographer's).

### Acceptance criteria
Headless:
1. Build + `ctest` pass, Debug and Release, Clang, `-Werror`, zero
   warnings; every capture pixel-checks against v0.2.8's (nothing drawn
   changes).
2. The visibility check passes on `src/cartographer/` and fails on its
   fixture.
3. **Bit-identity:** for seeded random boxes at every level from the root
   to chunks, column and cube, every sample of every field is identical
   between parent-by-parent refinement, one chain request from the root,
   and a sibling set's shared grid against each child alone; and between
   two runs in shuffled order with a cold key cache.
4. **Keys:** a request touches only keys in `requiredKeys` (the debug
   audit over the seeded boxes above); a missing declared key returns
   "needs keys" and the reissued request succeeds with an identical
   result; a fixture that uses an undeclared key is fatal (an
   `expect_failure` test); a call outside the entry guard is fatal.
5. **Bounds:** at seeded points, every cell a level classifies as
   certainly solid or air is so at full detail.
6. **Shape:** across seeded columns, the topmost solid at full detail
   lies within the ramp and crust's reach of `surface`; a column node's
   height is within the same reach of full detail's; the crust leaves no
   hole in the surface outside weird regions (cave mouths only where
   weird).
7. **Bricks:** a full-detail Brick's digest is the same however it was
   reached; a coarse Brick's cell at the top of a column holds the
   material of the topmost solid point; Bricks round-trip
   (`invariant/cartographer/exact-representation`); translation maps every
   worldgen material to its block's state, leaves indices unchanged, and a
   translated chunk's digest is the same however its Brick was reached.
8. The dump tool runs headlessly and writes its files.

Display-required:
9. The owner looks at the dump's PNGs: the toy's shape (coasts, ridges,
   ramps and crust, weird regions) is enough to judge v0.2.12's tree and
   look against.

### Measurements
On the low-spec reference machine (`engine/reference-hardware`), single
thread:
- Time per request by kind and level (root, column node, cube sibling
  set, chunk leaf), and samples evaluated per request.
- A chain request from the root to one chunk: the cost of regenerating a
  chunk's ancestors, the number `world/surveyor` asks for.
- Bytes per result by kind, and a root's resident fields (the "few MB"
  estimate).
- The fraction of cube children classified solid or air without data, and
  of chunk cells decided by bounds.
- The cubic kernel's cost against linear, on one chain.

## v0.2.12 — TerrainNodes and the mosaic, drawn as blocks
- Status: **specified 2026-11-29** (v0.2.10; its build choices, reverse-Z,
  the 256/512/1,024 radii, the stand-in Vicinity, the scenarios, rule 1 at
  the handover and rule 2 deferred, stretched coarse textures, far slabs
  and kept ancestor meshes, confirmed by the owner); **in progress:** steps
  a and b built, restructured after review; next, drawing the 2D far field
  (owner: one layer at a time, subdividing the release if it proves too
  big). Depends on v0.2.11. To be built in steps a–f (below), each committed with its own
  checks.
- **The 3D layer's aim, and changes** (owner, 2026-12-03), over what
  follows:
  - **The aim:** 3D terrain only for the look, with no simulation (ticking
    and physics are separate systems, later): the fewest 3D nodes that
    show the surface without holes, and air settled as cheaply as
    possible.
  - **Full detail first:** every 3D leaf a 64³ chunk across the 3D patch;
    the coarse 2- and 4-unit cube nodes of the rungs come after.
  - **2D until 3D:** a converted column's 2D mesh stays drawn until all its
    3D meshes are installed (the swap rule), so the patch never shows a
    hole while loading.
  - **No stand-in Vicinity and no edited leaf** in v0.2.12: every node
    keeps metadata and its mesh only, a Brick is dropped once meshed.
    `WorldQuery` over terrain, `v0.1-scene-in-terrain`, acceptance 7 and
    the Bricks half of acceptance 3 move out (to arc 5 and v0.2.41).
  - **Artifacts assessed before they are handled:** no handling made in
    advance of seeing a problem; no skirts where 3D meets 2D, to start.
  - **A wireframe of the trees** (Right Alt+N, `terrainNodes`): each drawn
    node's boundary, column nodes' squares and cube nodes' boxes.
  - **One chunk per column, strictly** (owner, 2026-12-03), even on
    cliffs: the top chunk of each chunk column within the real-block
    radius (256), planned from the 2D surface, made depth first with only
    the children on the paths; full detail only there, nothing drawn
    beyond it in a converted column for now.
  - **Filled in by visibility feedback, later** (owner, 2026-12-03): what
    shows through gaps asks for the next chunk along the ray, so terrain
    fills in visibly and the process is the same in every direction. A
    hole is a pixel whose depth is still the clear value with its view
    ray pointing down (no plane drawn, no colour used as data); the GPU
    picks one such pixel at random per tile of a coarse grid (about
    32×18); a frame or two later the CPU walks each tile's ray to the
    first unmade chunk within reach (so the horizon and the undrawn zone
    drop out) and makes a few a frame from that short queue. Magenta is a
    debug view only. Made meshes aren't edited for it. Preferred over
    per-chunk connectivity flood fills.
  - **The first plan** makes the 2D in full before the first frame and
    leaves the 3D to fill in within the frame budget (owner, 2026-12-03:
    filling-in rather than a planning freeze).
- **Two trees, the Surveyor marking out and the tree building** (owner,
  2026-12-04; replaces convert, the swap rule and strictly one chunk per
  column above, and `world/surveyor`'s one-tree rule):
  - **The Surveyor marks out; the tree builds.** The Surveyor changes the
    trees' structure only (children added as boxes, nodes merged away),
    from the viewpoint and the tree's metadata alone: no noise, fast
    enough for the frame thread. The tree makes what is marked out, coarse
    to fine, within a time budget a frame (later on workers): every
    Cartographer request, height estimate and Brick is the tree's work.
  - **The quadtree: 2D everywhere, coarse, cheap and far** (owner,
    2026-12-04). Column nodes split by the distance to their square at
    z = 0 (owner, 2026-11-29: no generated heights; high ground and high
    flight get coarser 2D than their true distance asks, accepted), never
    finer than the detail at the handover (1,024: about 8-unit blocks,
    512-unit nodes), where coarse 3D will take over. Until coarse 3D
    exists, the 2D between the real-block radius and the handover is
    coarser than its rungs (accepted). Roots, and drawn nodes, only within
    the view radius by the same distance: the far edge is round, and from
    more than 2¹⁷ up nothing loads. No column converts.
  - **The octree: geometric, around the viewpoint.** Cube roots of 1,024
    on a fixed grid where they meet the sphere of the real-block radius;
    cube nodes split while they meet it, down to chunks. Spheres of
    coarser detail (the 2- and 4-unit rungs) come later.
  - **What the tree makes in the octree:** a cube node only if it may hold
    the visible surface: the 2D's bounds settle air above the surface
    (and buried rock below it) without a request; a made cube node's own
    estimate picks its chunk columns' top chunks, made first, depth
    first. Nothing fills in below them (owner, 2026-12-04: holes are later
    releases' work, found by the visibility test while drawing).
  - **Whether the 2D shows is the view's,** per column node (owner,
    2026-12-04: no 2D-3D transition at chunk granularity): a node is
    hidden whole while any 3D chunk over its footprint is drawn. That
    leaves a gap around the 3D's edge up to a node wide, accepted, like
    other holes in this release.
- **Claims:** the mosaic covers the view exactly once, with no gaps at
  seams; outside the Vicinity no node but a root holds fields or a Brick
  between turns. **Falsifying tests:** a point of a loaded root covered by
  no mosaic node or by two; two mosaic neighbours more than one level
  apart; a node coarser than the rungs or the level rule allow at its
  nearest point; a terrain capture with a crack (sky showing through a
  thin gap between nodes); after planning, a node other than a root, a
  stand-in Vicinity leaf or the edited leaf holding fields or a Brick.
- **Builds on:** v0.2.11 (the Cartographer, worldgen palettes and
  translation), v0.2.6 (the mesh pool and record list), v0.2.3 (the greedy
  mesher); `world/surveyor` (the tree, column and cube nodes, when a node
  is 3D, what a node keeps, the mosaic, 2:1 balance, ancestors first),
  `render/terrain` (the rungs, the handover, bands, block transitions),
  `world/octave-pyramid` (levels and distance), `world/chunk`,
  `world/brick`, `world/chunk-meshing`.

### Scope
- **a. The tree and the Surveyor** (built; restructured after review,
  owner 2026-11-29).
  - **`Terrain` is a store** (`terrain_tree.h`): roots on the fixed 2¹⁷
    grid, each keeping its fields; nodes and their children as plain
    structs in slabs (box, kind, certainty, surface bounds, the edited
    flag, links); data handed to a visitor and dropped. It decides
    nothing. Children are not yet goal actors (Stand-ins in v0.2).
  - **Two operations, kept apart:** split (a column into four columns, a
    cube into eight cubes) and convert (a column into cube nodes of its
    own size over its surface band, `Produce::Convert`). So any column,
    at any size, becomes 3D by itself. A column never splits into cubes.
  - **The Surveyor decides** (`surveyor.h`): roots within 2¹⁷ of the
    viewpoint, detail by distance, 2:1 balance, conversion.
  - **When a node is 3D** (`world/surveyor`'s rules, placeholders): a
    column node converts only if it is at most 1,024 across and its own
    terrain comes within the handover (rule 1), or it holds the edited
    leaf (rule 3). Below 2¹³ only. Rule 2 (wide overhangs, a larger
    radius) is deferred.
- **b. The 2D plan, for a fixed viewpoint** (built).
  - **The allowed spacing at a node's nearest point:** at most 1 unit
    within the real-block radius, 2 within the 2-unit rung, 4 within the
    handover, and beyond it the level rule, d / K with K = 125 (a
    placeholder, from `world/octave-pyramid`'s 125 λ). For a column node,
    d is the distance from the viewpoint to its square at z = 0 (owner).
  - **Planned in full before anything is made** (`plan2D`): splits by
    distance, then 2:1 balance. Column nodes at most 1,024 across within
    the handover, horizontally, are left as leaves, for the 3D rules to
    decide with their heights.
  - **Made depth first, in the children's fixed order** (owner). Each
    node's data is kept until its children are made from it, so each
    level is computed once, and data kept within a pass peaks at about 2
    MiB.
  - Measured (`--time-far-field`): the whole 2D far field out to 2¹⁷ in
    1.3–1.6 s on one thread (Release), in about 6 MiB, almost all the
    roots' fields (`releases.md`).
  - **The order of what follows** (owner, 2026-11-29): one layer at a
    time. First draw the 2D far field (meshing, uploading, drawing, VRAM)
    to see it whole; then the 3D layer, measured on its own, where cost
    needs the most care.
  - **Placeholders:** the real-block radius 256 units, the 2-unit rung to
    512, the handover at 1,024 (`render/terrain`'s "about 250, 500,
    1,000", as powers of two, the first equal to the default simulation
    distance).
  - **Planned in full** for the scenario's viewpoint before the first
    frame, then **replanned as the camera moves** (owner, 2026-11-29:
    brought forward from v0.2.14, without a cache of generated data):
    when the camera is more than 16 units from the last complete plan,
    within 4 ms of splitting a frame, an unfinished pass carried on next
    frame. A parent stays drawn until all its children's meshes are
    installed, then they swap in one frame; merging is immediate (the
    parent kept its mesh). Evicted nodes' render items are hidden at once
    and retired with an empty mesh. v0.2.14 keeps hysteresis and its claim
    at speed.
  - **What is kept** (`world/surveyor`): every node its metadata and its
    mesh, ancestors of the mosaic included; roots their fields; a
    **stand-in Vicinity**, the full-detail leaves within the simulation
    distance of the viewpoint, their translated Bricks; the edited leaf
    its Brick. Everything else is dropped when its mesh is built.
- **c. Meshing.**
  - **Bricks at any cell size:** a cube node of size 64·s is meshed from
    its Brick at cell size s (s = 1 for leaves, 2 and 4 in the rungs, and
    coarser for ancestors and the far stand-in) by the existing greedy
    mesher after translation, so packed quads are unchanged: positions
    and extents are in the node's cells.
  - **Faces at a node's boundary** are culled against the node's own
    one-cell apron at its spacing, which the Cartographer evaluates with
    the node (no neighbour is read), and **skirts:** where a boundary
    face is exposed, its side faces continue one cell of the coarser
    neighbour's spacing (2s) further down, covering the mismatch between
    a fine node's view of the joint and a coarse one's
    (`render/terrain`'s transitions).
  - **Column nodes beyond the handover, as blocks** (Stand-ins, until
    v0.2.13): a mesher from the topmost-solid height field, a top face
    per column (greedy-merged where neighbours are level and alike) and
    side faces down to the lower neighbour, with the same skirts; a
    node's mesh split into vertical slabs of 64 cells, each its own range
    with its own origin, since quads hold 6-bit positions.
  - **Coarse blocks look like blocks:** a coarse face shows its block's
    texture once, stretched over its s × s units (mipmapped), not tiled.
- **d. Drawing.**
  - **The record list gains a cell size** (log₂ s, in the record and the
    push constants), and the vertex shaders scale a quad's positions by
    it; one record per mesh range, as today. Only the mosaic's meshes are
    in the list; ancestors' stay resident in the pool, undrawn.
  - **Reverse-Z with an infinite far plane** (depth 1 at the near plane,
    0 at infinity, `GREATER` tests, cleared to 0), since terrain reaches
    2¹⁷ units and the 1,000-unit far plane goes; the near plane stays
    0.05 units.
  - The background stays today's clear colour (the sky is v0.2.15).
- **e. Settings and the world.**
  - **Scenario keys:** `world.generator` gains `toy` (Terra's toy
    generator; `empty` stays, and is what every existing scenario uses),
    `world.seed` (a string), and `terrain.real_blocks`,
    `terrain.rung2`, `terrain.handover` (units). The rung radii are also
    a terrain tab in the F3 tuning panels, changed at runtime, replanning
    the mosaic. The real-block radius is clamped to at least the
    simulation distance, a named constant of 256 blocks until the
    Vicinity's setting exists (Stand-ins), and each rung to at least the
    one inside it; `terrain.real_blocks` equal to `terrain.handover`
    gives the comparison (A).
  - **`WorldQuery` over terrain:** `raycast` and `probe` read every kept
    Brick (the stand-in Vicinity and the edited leaf) and treat other
    cells as air; `apply` edits only the edited leaf and rejects the rest
    (Stand-ins); `emitters` come from kept Bricks.
  - **The v0.1 scene as an edited leaf:** a new scenario,
    `v0.1-scene-in-terrain`, places the v0.1 scene's chunk as the edited
    leaf at chunk (0, 0, 0) inside toy terrain; the existing `v0.1-scene`
    stays on `empty`, so its captures are unchanged.
- **f. Checks and measurements.**
  - **Terrain scenarios** with headless captures: a viewpoint on open
    ground, one on a ridge looking across the rungs to the horizon, one
    in a weird region, one underground in a cave, and the comparison (A)
    of the ridge view.
  - **The crack check** (`tools/check_cracks.py`): terrain scenarios
    clear to a key colour; a connected component of key-colour pixels that
    doesn't reach the region above the horizon and is at most 2 px across
    is a crack.
  - **A test-only inspection API** over the tree (nodes, kinds, levels,
    what each holds), for the mosaic and memory tests.
  - Telemetry: nodes per level and kind, quads and bytes per band, VRAM
    by band, planning and generation time, per-request timings.

### Stand-ins
(Also in Stand-ins in v0.2.)
- **Replanning without hysteresis,** on the frame thread, a split at a
  time within the budget (a split costs 5–12 ms in Release, over the 4 ms
  budget alone): until v0.2.14 (hysteresis) and the Dispenser's workers.
- **Column nodes beyond the handover drawn as blocks at their spacing**
  (giant blocks towards the horizon, in vertical slabs): until v0.2.13.
- **No Bricks kept and no edits in terrain** (owner, 2026-12-03: the
  stand-in Vicinity and the edited leaf moved out): until the Vicinity
  (arc 5) and v0.2.41–.42. **The simulation distance as a constant**
  (256): until the Vicinity.
- **Sibling sets as plain structs,** called directly by the planner:
  until v0.2.21.

### Out of scope
Refinement as the viewpoint moves, hysteresis and rung transitions in
motion (v0.2.14); far surfaces, simplification and face-weighted shading
(v0.2.13); the sky, haze and joining (v0.2.15); render residency classes
(v0.2.16); GPU culling (v0.2.17); override grids; height-field
ray-marching; TAA; more than one viewpoint; threads.

### Acceptance criteria
Headless:
1. Build + `ctest` pass, Debug and Release, Clang, `-Werror`, zero
   warnings. Every existing capture pixel-checks against v0.2.11's
   (reverse-Z may move depth-tied pixels within the check's tolerance;
   any failure is investigated per the image rules).
2. **The mosaic** at seeded viewpoints (on the ground, on a ridge, 5,000
   units up, underground, at a root corner so 3×3 roots load): every
   point of every loaded root covered exactly once (box arithmetic, no
   gaps or overlaps); 2:1 balance; every node within its allowed spacing
   at its nearest point; every node's ancestors present; certainly solid
   or air nodes have no children and no data.
3. **Memory:** after planning, through the inspection API, only roots
   hold fields, and only stand-in Vicinity leaves and the edited leaf
   hold Bricks.
4. **Cracks:** every terrain capture passes the crack check; a fixture
   with skirts disabled (a test-only switch) fails it.
5. **Rungs:** each node's cell size matches its band at its nearest point;
   with `terrain.real_blocks` set to the handover, every node inside it is
   full detail (the comparison); a runtime change replans, and setting
   the old radii back gives the same mosaic and the same mesh digests.
6. **Determinism:** two runs of a terrain scenario give the same mosaic
   and the same quads (a digest over every mesh).
7. **The edited leaf:** in `v0.1-scene-in-terrain` the chunk's digest
   equals the v0.1 scene's, edits inside it apply, edits outside are
   rejected, and raycasts hit terrain within the stand-in Vicinity.

Display-required:
8. The owner judges the look on the HD 620 (and the HD 530 when at hand):
   A′ against A on the ridge view, whether the rung steps show, how
   coarse blocks read. Giant blocks beyond the handover are expected.
9. Frame time on the terrain scenarios, against `perf-1080p`.

### Measurements
On the low-spec reference machine:
- Nodes per level and per kind; where nodes switch from column to cube.
- Bytes per node on the CPU (metadata), the roots' fields, the stand-in
  Vicinity's Bricks; quads and VRAM per band (real blocks, each rung, far
  blocks, ancestors' meshes), A′ against A.
- Planning time and generation time for the whole mosaic; regeneration
  time per column node and per chunk's chain of ancestors; peak scratch
  memory during generation.
- Frame time and GPU time per pass on each terrain scenario.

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
  palettes sit; the owner expects 8 bits): density fields on stock
  FastNoise2 at full SIMD,
  keyed by blending fields across release-tier key regions (`deps/noise`,
  `worldgen/seed-keys`); first, a prototype of the blend's transition zones,
  with the fork as the fallback if they show; field-driven
  features (`worldgen/field-driven-features`), soft content gated by noise
  (rare cross-machine flips accepted, mitigated e.g. by per-world SIMD
  pinning), hard content placed in the integer domain
  (`core/worldgen-integer-domain`); replacing v0.2's toy pyramid behind the
  Cartographer API, and completing level of detail
  (`world/progressive-lod`'s stage ladder for materials and features) on
  the octree v0.2.11–v0.2.15 established.
- **v0.4** — hard simulation, local first: the TLA+ model of the hard core is
  written and checked **before** the code (`sim/exact-core`); then two-phase
  outboxes, reserve-then-commit, the entity ledger with harvest minting, the
  real inventory, valuable blocks (`sim/valuable-blocks`).
- **v0.5 (tentative)** — global hard simulation: regions and global scope
  interleaving (`sim/regions`).
