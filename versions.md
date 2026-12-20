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
  within a budget a frame: until v0.2.16 (hysteresis) and the Dispenser
  and workers.
- **Column nodes drawn as blocks** at their spacing (v0.2.12): until
  v0.2.15's far surfaces.
- **3D only in the real-block sphere, holes accepted** (v0.2.12; owner,
  2026-12-04): v0.2.13 fills holes by visibility within it, and v0.2.14
  adds coarse 3D to the handover. Until then the
  2D between the real-block radius and the handover is coarser than its
  rungs, and a gap up to a column node wide shows around the 3D's edge.
- **No Bricks kept and no edits in terrain** (v0.2.12; owner, 2026-12-03:
  the stand-in Vicinity and the edited leaf moved out): until the
  Vicinity (arc 5) and edits through it (v0.2.41), several chunks
  (v0.2.42). **The simulation distance as a constant** of 256 blocks:
  until the Vicinity.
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

**Arc 2 — Terrain, coarse to fine** (v0.2.10–v0.2.19; renamed from "Terrain outside in", owner, 2026-12-03; replanned after v0.2.12, owner 2026-12-04), single-threaded:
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
- **v0.2.12 Two trees** (**CLOSED** 2026-12-04; detailed below): the
  Surveyor marks out structure only and the terrain tree builds it; a
  quadtree of column nodes (2D, coarse, cheap and far) over the view and
  an octree of cube nodes in the real-block sphere around the viewpoint,
  each chunk column's top chunk made at full detail; drawn as blocks,
  replanned as the viewpoint moves. *Claims: the quadtree covers the view
  exactly once, within its detail rules; between builds only roots hold
  fields; the 2D never draws under a drawn chunk.* `world/surveyor`,
  `world/octave-pyramid`, `render/terrain`.
- **v0.2.13 Visibility feedback** (owner, 2026-12-04: before coarse 3D, so
  3D is made where it is seen): a seed of 3×3×3 chunks around the
  viewpoint, then GPU signals (gaps below the horizon, chunk boundary
  faces looking into unmade neighbours) and a guess that grows outward
  from made chunks, one request a frame; no 2D below the lowest the
  surface can be; view-frustum culling on the CPU. *Claims: the signals stop
  finding gaps within the real-block sphere within a bounded time, every chunk
  made came from a guess or a signal, and a mesh wholly outside the
  frustum is never drawn.* `render/terrain`, `world/surveyor`.
- **v0.2.14 Coarse 3D to the handover:** 2-, 4- and 8-unit rungs of cube
  nodes by their centres' distance (to 512, 1,024 and 2,048), coarse
  Bricks at their cell size, made where visibility asks; 512-unit tiles
  classed 3D or 2D by probed ground heights, no 2D inside 3D tiles and
  no 3D under 2D ones; the rung radii as runtime settings. *Claim:
  nothing coarse is made that no ray reaches, and inside the handover
  the 2D never shows where 3D can.* `render/terrain`, `world/surveyor`.
- **v0.2.15 Far surfaces** (was .13): first, atmospheric haze (tint and
  blur; pulled forward from v0.2.17, owner 2026-12-05), tied to the view
  radius and starting a bit beyond it, so the far terrain is judged under
  it and the distance where haze makes terrain indistinguishable is
  found (no drawing terrain the haze hides). Then, beyond the handover,
  each column node's topmost-solid height field meshed as triangles,
  kept to few (owner, 2026-12-05: the far field gives an accurate
  impression of the world to the horizon, not precise detail), within a
  tolerance in pixels that grows as the haze thickens, set from the
  haze captures; the sampling may change to suit the triangulation (no
  samples are cached below the roots). A triangle-mesh format in the
  mesh pool beside packed quads with its own pipeline, chosen for time
  and space; face-weighted shading through the lighting pass. Seams:
  nothing done up front, handled as they show (owner, 2026-12-05).
  Measured: triangles and VRAM for the far field, CPU bytes (target
  about 1 MB), mesh build time per node, the haze's cost. *Claim: far
  terrain's CPU memory is metadata only.* `render/terrain`.
- **v0.2.16 Motion** (the rest of the old refinement release; retiring and
  the margin rule came in v0.2.13, owner 2026-12-04): hysteresis
  between levels and at rung steps (a dithered crossfade if steps show),
  lag showing as coarser terrain. *Claim: refinement and coarsening never
  show a gap or a half-applied swap, and terrain keeps up at walking speed
  single-threaded* (sprinting and flight are arc 4's). `world/surveyor`,
  `engine/frame-thread`. Specified 2026-12-09 (below): also the 2D and
  3D's overlap (near water's cost and the material selection moved out).
- **v0.2.17 The moving sun** (**CLOSED 2026-12-19**; detailed below;
  replaces the sky and joining planned earlier, owner 2026-12-19): the sun
  moves round the sky with world time, in closed form, or stands fixed
  for tests and captures. *Claim: the sun's direction depends on world
  time alone, and a fixed sun changes no capture.* `render/shadows`.
- **v0.2.18 Operations: terrain inspectors and capture curation**
  (**CLOSED 2026-12-20**; detailed below): a terrain tab on F1 (memory per tree and level, CPU
  and VRAM; Cartographer request timings); lightweight statistics in
  place of the telemetry's histograms; a 64³ test scene and seven lavapipe reference captures (at most ten), rebuilt
  from a `baseline/captures-N` tag rather than stored. *Claim: the
  planner's state can be inspected live, and a capture rebaseline is one
  reviewed step.* `engine/telemetry`, `world/surveyor`.
- **v0.2.19 Cleanup of arc 2** (**CLOSED 2026-12-20**; detailed below): the unit tests and the
  performance scenarios moved off `v0.1-scene.json`: those wanting a
  realistic pocket of the game to the test scene, those about one
  mechanism to narrow fixtures of their own; the v0.1 scene deleted.
  *Claim: no test depends on a scene that changes for other reasons.* The earlier notes (a `beacon_util` library,
  the root data in its own cache, the Cartographer's material selection)
  are dropped (owner, 2026-12-20): the include boundary is already
  checked and `beacon_uid` is already its own library; roots keep no
  fields since v0.2.16.
- **Moved out of arc 2** (owner, 2026-12-04): far from origin and render
  residency (was .16) and GPU-driven draws (was .17), to be placed when
  arc 3 and arc 4 are prepared; GPU culling fits arc 4's priorities. The
  connectivity flood fill is dropped (visibility instead).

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

## v0.2.12 — Two trees
- Status: **CLOSED 2026-12-04** (criteria 1–5 pass; 6 judged by the owner
  on the HD 620, frame rate in the mid-50s, GPU-bound). Specified 2026-11-29 (v0.2.10) as one
  tree with columns converting to cubes and coarse rungs; rebuilt as two
  trees after review (owner, 2026-12-04). The specification as it
  evolved and the build log are history in `attic/v0.2.12-history.md`;
  the choices and measurements are in `releases.md`.
- **The aim** (owner, 2026-12-03): 3D terrain only for the look, no
  simulation; the fewest chunks that show the surface, filled in
  progressively; artifacts assessed before they are handled (no skirts).

### Scope (as built)
- **The Surveyor marks out; the tree builds** (`surveyor.h`,
  `terrain_tree.h`). The Surveyor adds roots and children as unmade boxes
  and merges nodes away, from the viewpoint alone, with no noise (about
  1–2 ms). `Terrain::build` makes what is marked out within a budget a
  frame, coarse to fine and nearest first; every Cartographer request is
  the tree's. A node keeps metadata only; its data goes to a visitor and
  is dropped, except a root's fields and, while building, a node's data
  until its children are made from it.
- **The quadtree: 2D everywhere, coarse, cheap and far.** Column roots on
  the 2¹⁷ grid within the view radius. A node's distance is to its
  square at z = 0 (no generated heights). Nodes split while their spacing
  is coarser than the rungs (1, 2, 4 units within 256, 512, 1,024) or
  the level rule d / 125 beyond allow, never finer than the detail at the
  handover (about 8-unit blocks, 512-unit nodes), with 2:1 balance.
  Nodes beyond the view radius aren't drawn, so the far edge is round;
  from more than 2¹⁷ up nothing loads.
- **The octree: geometric.** Cube roots of 1,024 where they meet the
  sphere of the real-block radius (256), over loaded column roots; cube
  nodes split while they meet it, down to chunks; a certain (air, water,
  solid) node gets no children. The tree makes each chunk column's top
  chunk (the lowest `chunkTops` upper bound from any made node over it),
  with only the ancestors on the way, each request masked to the
  children that lead to wanted chunks. Nothing fills in below (holes are
  v0.2.13's).
- **Drawing.** Column nodes meshed as blocks at their spacing (a top face
  per sample, greedy-merged, sides down to the lower neighbour, in slabs
  of 64 cells); chunks by the chunk mesher. The record list carries a
  cell size. Reverse-Z with an infinite far plane. A column node is
  hidden whole while any chunk over its footprint is drawn. The mosaic
  follows what is installed: a parent stays drawn until all its
  children are, then they swap in one frame; merging is immediate.
- **Moving.** Marked out again when the viewpoint moves 16 units; the
  first frame builds the 2D in full, then 4 ms a frame. Evicted nodes'
  items are retired with an empty mesh.
- **Scenarios and tools:** `world.generator: "toy"`, `world.seed`;
  `scenarios/terrain/far-field.json` and `ground-3d.json`; a capture of a
  terrain scenario waits until the terrain is whole; Right Alt+N draws
  each drawn node's boundary; `beacon_tests --time-far-field`,
  `--time-replan`, `--time-3d`, `--diag-3d`.

### Stand-ins
See Stand-ins in v0.2: replanning without hysteresis (until v0.2.16),
column nodes as blocks (v0.2.15), 3D only in the real-block sphere with
holes (v0.2.13, .14), no Bricks kept and no edits (arc 5), sibling sets
as plain structs (v0.2.21).

### Out of scope
Moved out while building (owner, 2026-12-03 and 2026-12-04): coarse 2-
and 4-unit 3D and the rung settings (v0.2.14); filling holes (v0.2.13);
skirts and the crack check (dropped: seams and holes are judged as they
show); the stand-in Vicinity, `WorldQuery` over terrain and the edited
leaf (arc 5, v0.2.41); a mesh digest for determinism (arcs 3 and 4 claim
it where order varies); the ridge, weird-region, cave and comparison
scenarios (with the releases that need them).

### Acceptance criteria
Headless:
1. Build + `ctest` pass, Debug and Release, Clang, `-Werror`, zero
   warnings.
2. **The quadtree** (`testQuadtree`): every point of every loaded root
   covered by exactly one leaf; 2:1 balance; no leaf coarser than its
   distance allows, none split at or below the cap; 8 roots at a root
   corner; none from more than 2¹⁷ up.
3. **Memory** (`testTree`): between builds, only roots hold fields.
4. **The octree** (`testOctree`): every top chunk is made unless a
   certain node is over it, and every chunk made was a top chunk;
   building again makes nothing; 2,000 up nothing 3D is made.
5. **The view in motion** (`testView`, a walk at 1 ms a frame with late
   installs): no drawn node over another, every root covered, no column
   node drawn under a drawn chunk, nothing drawn beyond the view radius;
   settled, the same shape as a fresh plan, and only live items drawn.

Display-required:
6. The owner judges the look and the frame time on the HD 620.

### Measurements
At `far-field.json`'s camera (Release, lavapipe; `releases.md`): marking
out about 1.4 ms; 601 column nodes, the 2D in 1.1 s over 157 requests;
64 chunks, the 3D in 2.2 s over 35 requests; whole by frame 34, 61
chunks meshed (120k quads) in about 30 ms.

## v0.2.13 — Visibility feedback
- Status: **CLOSED 2026-12-04** (criteria 1–7 pass; 8 and 9 judged by
  the owner: Debug 40–55 fps, Release mostly 60 fps standing still on the
  HD 620, the gaps view and the performance good; the full headless check
  run by agreement, every run passing and all 58 captures identical to
  v0.2.12's). Mapped with the owner question by question; step e (the
  growth guess) deferred. The choices and measurements are in
  `releases.md`.
- **The aim** (owner, 2026-12-04): make 3D where it is seen, and nothing
  that can't be. Each kind of terrain (2D far, 3D coarse, 3D full detail)
  gets its own set of heuristics. **Guesses** run on the CPU and predict
  what is needed before anything is seen; **signals** come back from the
  GPU and report what is seen to be missing.

### Scope
- **a. View-frustum culling on the CPU** (owner, 2026-12-04: v0.2.12 runs in
  the mid-50s fps on the HD 620, GPU-bound). Each drawn mesh has a
  conservative box: 64 cells a side from its origin at its cell size,
  which packed quads can't reach past (a chunk's box; a column node's
  slab). The draw list skips boxes wholly outside the view frustum
  (`frustum.h`); `render.cull: false` turns it off for comparisons. Culling decides only what is drawn; the
  tree, guesses and signals don't read it. There is no shadow pass yet.
  GPU culling stays with GPU-driven draws (arc 4).
- **b. Gap test, counter and debug view** (owner, 2026-12-04: "gaps",
  matching Right Alt+G, not "holes"). A gap candidate is a pixel
  whose depth is still the clear value with its view ray below the
  horizon (owner, 2026-12-04: below the horizon only, for now), steeply
  enough to reach the 2D's lowest top within the view radius (a slope of
  the camera's height above that top over 2¹⁷, about 1° at 640 up), so the
  view's far edge isn't flagged (owner, 2026-12-04). The
  fragment shader can't tell whether the missing terrain is an unmade
  chunk inside 256 or the expected 256–1,024 ring or the view's far edge;
  step d's CPU walk of the picks decides that (owner, 2026-12-04: no
  scaffolding that v0.2.14 would replace, the criteria relaxed instead).
  The GPU counts candidates each frame; the count goes to telemetry as a
  measurement, ring included. A Right Alt feature `gaps` (Right
  Alt+G) shows
  candidates and unmasked boundary faces (step d) in magenta; in the normal
  view boundary faces stay drawn as they are. Made meshes are never
  edited for any of this.
  **No 2D below the surface's lowest point:** when the viewpoint is
  below the lowest height the generator's surface can reach anywhere,
  no 2D is drawn. It is a global test only (owner, 2026-12-04: no local
  test of the terrain at the viewpoint, which could be a cave looking
  out at distant terrain).
  **2D skirts restored** (owner, 2026-12-04, after seeing the seams; v0.2.12
  had removed them): at a column node's edge a side reaches two cells
  below the neighbour's top and is drawn unless the neighbour is two or
  more cells higher (`terrain_mesh.h`).
- **c. Pick and readback.** The screen is split into a fixed grid of
  8×6 tiles (owner, 2026-12-04: a few more than the CPU walks a frame,
  not 576). For each tile the GPU keeps one random pick among its gap
  pixels and boundary-face pixels (atomic max over a random key, the
  pixel index scrambled per frame so ties don't favour a corner). The CPU
  reads the picks 2 frames later, without waiting on the GPU, with the
  camera they were drawn from. The `gaps` view paints the latest picks
  yellow (owner, 2026-12-04: nothing elaborate; they show 2 frames late).
- **d. Signals, and the wanted set.**
  - **Boundary faces:** a quad at cell 0 or 63 of a 3D chunk facing
    outward, found in the G-buffer shader (a per-draw flag marks 3D
    chunks). It counts only if its bit in a per-draw 6-bit mask is clear;
    a bit is set unless the neighbour on that side is an unmade chunk in
    the octree (owner, 2026-12-04), so a face looking into known air
    doesn't keep firing. Its direction goes in GB2's alpha, so the
    lighting pass picks among visible faces only. The masks are computed
    when the tree or the items change, not every frame.
  - **One walk for both kinds:** the CPU walks a picked ray to the first
    unmade chunk inside 256 that isn't under a certain solid node
    (`chunk_walk.h`), and wants it. A boundary face faces the camera, so
    its unmade neighbour is on the ray before the face: the same walk
    finds it (reaching a chunk's diagonal past 256 for faces). A gap ray
    that leaves the sphere first does nothing (until v0.2.14).
  - **Throttled** (owner, 2026-12-04): at most 16 walks a frame, rotating
    through the picks; when a batch wants nothing, the next waits twice
    as many frames, up to 64 (about a second), and the backoff resets
    when the camera moves 4 units or a chunk is made.
  - **The wanted set:** chunks named by signals, duplicates and chunks
    already made dropped, each with the time a signal last named it. A
    chunk drops out after 3 s unnamed. The tree's 3D step wants unmade
    chunks the guesses want or the set holds, nearest first, at most
    one Cartographer request a frame (owner, 2026-12-04), so frames
    stall while terrain fills in until the Dispenser's workers.
- **Eager and retiring** (owner, 2026-12-04: the Surveyor marks intent,
  the tree carries it out). Each cube node carries its intended detail
  (`Full` while it meets the sphere, else `None`; v0.2.14 adds the coarse
  rungs) and an eager flag (the 3×3×3 chunks around the viewpoint's,
  recomputed each plan; made first, never released). A node no longer
  wanted is merged at once only if no chunk under it is made; otherwise
  it is marked `None` (retiring); a retiring chunk isn't drawn and the
  tree releases it at the next update (owner, 2026-12-04: at once; the
  gap between the sphere and the hidden 2D is accepted until v0.2.14,
  whose coarse chunks will replace retiring ones before they go). Coming
  back into range before the release restores `Full` with nothing
  remade. A hysteresis margin exists as a rule, 0 until v0.2.16.
- **e. The growth guess: deferred** (owner, 2026-12-04: the signals do
  well inside the view frustum; more guesses wait for coarse terrain,
  v0.2.14 or later). The `Growth` tag stays, unused.
- **f. The claim check and measurements** (below).

Already built (`releases.md`): the Cartographer at -O2 in Debug; the
guess set, `Terrain::Guesses`, with the seed on (the 3×3×3 chunks around
the viewpoint's chunk, owner 2026-12-04) and the top chunk per column
kept but off, for use alongside other guesses. When all 27 seed chunks
are air (flying), nothing hides the 2D and nothing is requested.

Each step is committed with its own checks. Tile size, the 2-frame
delay, the 3 s expiry and a cap of 256 wanted chunks are placeholders.

### Stand-ins
See Stand-ins in v0.2: everything on the frame thread, one request a
frame (until the Dispenser's workers); 3D only in the real-block sphere
(v0.2.14). A made node's grids are kept until all its children are made,
capped, and dropped when the tree is idle; results are the same without
them (v0.2.12; reviewed with the open items below).

### Out of scope
Coarse 3D (v0.2.14); gaps above the horizon; censoring gaps by other
means, such as altering made meshes (to be discussed, owner 2026-12-04);
filling gaps by connectivity (dropped); GPU culling (arc 4); a cheaper
certainty test for ancestor nodes.

### Open, for discussion
Raised while mapping (owner, 2026-12-04), not decided: the cost of
ancestor requests (each computes a full grid mainly for its certainty);
the parent-grid cache, its cap and clearing when idle; frame stalls
until the Dispenser's workers.

### Acceptance criteria
Headless:
1. Build + `ctest` pass, Debug and Release, Clang, `-Werror`, zero
   warnings. No expensive checks in Debug (owner, 2026-12-04).
2. **Culling** (unit test): a box against a frustum, inside, outside and
   straddling each plane.
3. **Culling changes nothing visible:** `far-field.json` and
   `ground-3d.json` captured with and without culling pass `imgdiff`.
4. **Eager and guesses** (`testOctree`): with only the Surveyor's eager
   chunks, at most 27 are made, all eager; with the top chunks on, more;
   2,000 up nothing 3D is made; after a move the old roots retire and are
   released. **Retiring** (`testView`): a retiring chunk is never drawn,
   and a long move releases them.
5. **Signals** (unit tests, no GPU): the ray walk stops at the first
   unmade chunk (the camera's own included), passes made and air chunks,
   stops at a solid one and at its reach, and visits every chunk it
   crosses; the pick key round-trips; each chunk's mask marks the sides
   whose neighbour is known; the wanted set renews rather than duplicates,
   wants only unmade chunks, expires entries after 3 s, and tags what it
   makes (`testSignals`).
6. **The 2D rule** (`testBelow2D`): below the surface's lowest point no
   2D is drawn; just above, it is.
7. **`gaps.json`** (ctest `gaps_check`, Release only, run alone, under
   Xvfb and lavapipe through a wrapper that reports skipped if either is
   missing; owner, 2026-12-04: in ctest if it takes 20 s or less):
   `far-field.json`'s view at 640×360. Within 15 s of the first frame the
   signals go quiet (a second of batches finding nothing, nothing wanted,
   the tree idle); every chunk made is tagged with what wanted it
   (eager, guess, gap, face, growth) and none is untagged; no chunk is
   made twice. The clock starts at the first frame, not when the plan
   settles: the signals start while the eager chunks are being made, so
   the tree's first idle comes after them. The candidate count isn't a
   gate (owner, 2026-12-04: criteria relaxed rather than scaffolding
   built).

Display-required:
8. Debug stays playable (owner).
9. The owner judges the look, the `gaps` view and the frame time on the
   HD 620.

### Measurements
Recorded in `releases.md` (Release, lavapipe; frame times are the
owner's on the HD 620): draws with and without culling; the time until
the signals go quiet, the 3D requests and the chunks made by what wanted
them; the gap-candidate count before and after; a batch of walks' cost.


## v0.2.14 — Coarse 3D to the handover
- Status: **CLOSED 2026-12-05** (criteria 1–8 pass; 9 and 10 judged by
  the owner: Debug usable once planning settles, the look and the frame
  time on the HD 620 good; the full headless check run by agreement,
  every run passing, 46 of 58 captures differing slightly in lit
  translucency from `kOitFar`'s change). Step e skipped; step f (water)
  added (owner, 2026-12-05). The choices and measurements are in
  `releases.md`.
- **The aim:** 2-, 4- and 8-unit 3D out past the handover (1,024), made
  only where it is seen, so the ring beyond the real blocks closes and
  inside the handover the 2D never shows where 3D can. The Surveyor marks
  intent (the detail each volume should have, and which tiles are 3D);
  the tree makes on demand.
- **Block size by distance** (owner, 2026-12-04): 1 unit to 256, 2 to
  512, 4 to 1,024, then 8 (3D on 3D tiles); beyond, the 2D at 8 and
  doubling with distance (the level rule). 3D and 2D share the 8-unit
  band where they meet, so stitching them is a matter of shape (a height
  field against blocks), not of block size. Blocks stay about 6–13 px on
  screen throughout.

### Scope
- **a. Rungs and tiles in the Surveyor** (structure only, nothing made
  yet).
  - **Height probes** (owner, 2026-12-04, relaxing v0.2.12's "no
    generated heights"): `Terrain::heightAt(x, y)` asks the Cartographer
    for an estimate of the surface: its octaves summed at the point, down
    to the finest the 2D draws (wavelengths of 16 and up: 21 octaves,
    leaving out at most 1.75 units), not matched to the pyramid's
    interpolated values. Synchronous, inside the plan, not memoized (a
    placeholder). Estimated about 1 µs a sample.
  - **The 2D's distance:** a column node's distance is to the ground at
    its centre (its probed height there), not to its square at z = 0.
  - **Tiles** (owner, 2026-12-04): the 2D's 512-unit cap nodes. A tile
    is 3D if the ground at its centre is within the handover, else 2D.
    Inside 3D tiles no 2D is made or drawn (they count as covered in the
    2D's mosaic, so a coarser column node over them gives way); 2D tiles
    are made and drawn at 8 units or coarser.
  - **The 3D by node centres** (owner, 2026-12-04: chunks are large, so
    few at full detail at once): `Detail` gains `Coarse2`, `Coarse4` and
    `Coarse8`. Each rung marks the nodes it draws by the distance to
    their centres, no heights, the radii doubling: Full chunks where
    their 128-unit parent's centre is within 256; 2-unit 128-unit nodes
    within 512; 4-unit 256-unit nodes within 1,024; 8-unit 512-unit nodes
    within 2,048; each outside the finer rung. Each boundary wanders by
    about half its node's diagonal (2-unit blocks as close as about 145
    at worst, accepted). Cube roots wherever the outermost sphere meets
    them, over loaded column roots.
  - **No 3D under 2D tiles** (owner, 2026-12-04: an intent, like
    detail): the Surveyor marks the cube nodes under 2D tiles `None`.
  - **The rung radii as runtime settings** (owner, 2026-12-04): scenario
    keys (`terrain.rungs`), and a Terrain tab on the F3 tuning screen with
    a slider per radius (real blocks, the 2-unit rung, the handover, the
    8-unit rung), each kept at least the one inside it, applied when the
    slider is released; a change re-plans, as a move does. For tuning by
    eye (`render/terrain`: the radii are placeholders).
  - Eager stays the 3×3×3 chunks at Full.
- **b. Coarse Bricks and their look.** The Cartographer makes a coarse
  leaf's Brick (`Request::coarseBricks`), 64³ cells at its cell size; it
  is meshed by the chunk mesher at that size (`WorldMesh::cellLog2`).
  **A coarse block's material** (owner, 2026-12-04): decided at the cell
  from its solidity and its depth below the column's `surface`, the same
  rule at every cell size and for Full chunks too, with no search of the
  column (`worldgen/local-generation`); overhangs and caves may show the
  wrong material at 2–8 units, and grass depth varies (accepted for the
  toy terrain).
  `--time-3d` reports requests, quads and time per rung.
- **c. Building and signals across the rungs.**
  - The tree makes the drawable leaves of any rung that are eager,
    guessed or wanted, nearest first, one request a frame; no separate
    share for coarse requests (a coarse node's request costs about what
    a chunk's does, but covers 8×, 64× or 512× the volume).
  - The wanted set holds drawable leaves of any size; `chunkState`
    becomes the state of the drawable leaf at a point.
  - The walk reaches the outermost marked rung, stepping through leaves
    of any size; boundary faces at cell 0 or 63 of a coarse mesh signal
    too, their mask bit set unless the leaf just across the face's
    centre is an unmade drawable leaf.
  - The 2D's "hidden under a drawn chunk" rule gives way to tiles.
- **d. Motion between rungs.** Upgrades and downgrades are retiring, as
  in v0.2.13 (owner, 2026-12-04: only if very simple; no holding until
  the replacement is drawn): the old node is released at once, and the
  gap it leaves lies inside marked 3D, so the signals refill it. Seams
  between rungs and between the 8-unit 3D and the 2D at tile edges are
  judged as they show (owner, 2026-12-04). Measured: how long gaps show
  at walking speed.
- **e. Guesses for coarse terrain, if needed** (v0.2.13's deferred
  growth guess, owner 2026-12-04): decided after c's numbers. **Skipped**
  (owner, 2026-12-05): gaps showed in a few percent of frames while
  walking, and the signals filled them (releases.md, step d).
- **f. Water** (owner, 2026-12-05; done, releases.md). Water has only
  shown within a fixed radius since before this release (the owner; step
  c's capture lost the lakes about 2.4 km out though their 2D node is
  drawn).
  - **Static water**, a new block for full-detail 3D terrain: uniform, no
    joining outlines (blue glass has them), a less cobalt blue than blue
    glass, translucent. Worldgen's water translates to it in place of
    blue glass.
  - **Opaque water**, a new block for coarse terrain, the coarse 3D and
    the 2D (owner, 2026-12-05): its colour matched to static water, not
    translucent. The same worldgen rules decide where water is; only the
    translation differs (full-detail chunks, or coarse leaves and column
    nodes).
  - **Why far water vanished** (owner, 2026-12-05: understand the
    reason, though opaque water outside full-detail 3D may be the fix):
    found and explained, not necessarily fixed.
  - **Colours** (owner, 2026-12-05: no target yet): iterated with the
    owner by capture; opaque water should match the colour translucent
    static water shows at depth (its extinction colour), so the two are
    chosen together.
  - **An audit of the water rules** (`worldgen/local-generation`: no
    local probing), reviewed with the owner before any change.
  - **The audit's findings and decisions** (owner, 2026-12-05):
    - Far water vanished because the translucent pass integrates
      absorbance only to `kOitFar` (128 units). **Raised to 384**, which
      covers full detail (chunks reach about 370); an engine limit that
      the F3 tab doesn't move. No moment is added: the in-front estimate
      gets less precise, totals stay exact.
    - (Step c's "lost lakes" 2.4 km out were gaps showing the sky, left by
      the old rule hiding whole 2D nodes under drawn chunks.)
    - **The 2D's sea:** an opaque water top at sea level wherever
      `surface < 0`, in place of a rounded floor and a water face (which
      left seas shallower than half the spacing dry).
    - **Water in cells:** not solid, below sea level and above `surface`
      less the column's crust depth (its bias profile's: 8, or 6 where
      the surface overhangs). Caves below that stay dry; a cave reaching
      within the crust depth of the surface takes water at its top
      ("leaking", which makes sense).
    - **Open sea at full detail:** a cube node certain to be water and at
      full detail is meshed (a uniform box of static water), so a ray
      through deep sea absorbs to the floor; real water will want it
      when simulated.
  - **A terrain scenario with water** in the foreground, the middle
    ground and the distance, from a viewpoint found on the existing seed
    (a coast at about (79390, 31939), looking south-west).
- **g. The claim check and measurements** (below; done, releases.md).

### Stand-ins
See Stand-ins in v0.2: everything on the frame thread, one request a
frame (until the Dispenser's workers). Height probes inside the plan,
synchronous and recomputed each plan (owner, 2026-12-04: they get in the
way of multithreading); until planning moves off the frame thread.
Retiring released at once, gaps while moving (until v0.2.16 at the
earliest).

### Noted for later (owner, 2026-12-04; not being solved now)
- **Sudden height jumps where the 2D meets the 3D.** Not the pyramid's
  interpolation (2D and 3D hold the same bits where they share a
  position) and probably not the 3D's density (no overhangs or cave
  mouths have shown). The likely cause is the 2D's partial sums and
  rounding: at 8-unit spacing it omits octaves shorter than 16 (up to
  1.75 units) and rounds tops to its spacing (up to 4); coarser 2D omits
  far more (up to about 60 units at 256-unit spacing). To confirm:
  `--diag-3d` comparing, per chunk column, the 3D's top with the top of
  the 2D leaf over it (today it reports the whole 2D node's range).
- **FastNoise2 sooner** (`deps/noise`): SIMD noise would speed probes and
  node generation, and let octaves be binned at more samples per
  wavelength (today 2, where the 512-unit detail octave departs from its
  sinusoid by up to its amplitude, 64 units). Costs: the terrain's
  character changes (captures rebaselined) and the certainty bounds
  (|value| ≤ 1, the rate of change) need re-deriving.
- **Buried caves dominate the coarse rungs' meshes** (owner, 2026-12-05:
  caves are a placeholder; note, don't fix). Removing caves deeper than 8
  units cuts quads per drawn leaf by 57–76% (2,705 → 1,161 at the 2-unit
  rung, 5,747 → 1,394 at 4, 7,231 → 2,160 at 8; `far-field.json`'s
  camera, 16 nearest leaves of each). Cave faces merge equally poorly at
  every rung (1.3–1.5 cells a quad); a coarser leaf reaches deeper, so it
  holds about four times the cave wall. The caves are sealed under the
  crust (no mouths outside `overhang` patches), so these faces can't be
  seen from the surface. Materials make 2–3% of the quads, the leaf floor
  15–40 a leaf.

### Out of scope
Far surfaces beyond the 3D (v0.2.15); hysteresis tuning (v0.2.16, the
margin stays 0); the gaps where a tile's centre test and a cube's centre
test disagree (owner, 2026-12-04: addressed later); 3D certainty from
probes (skipping air nodes without requests); coarse octant pieces at
rung boundaries; the sky (v0.2.17).

### Acceptance criteria
Headless:
1. Build + `ctest` pass, Debug and Release, Clang, `-Werror`, zero
   warnings. No expensive checks in Debug.
2. **Rungs** (unit test, the Surveyor alone): every marked cube node's
   detail is its rung by its centre's distance; no drawable leaf is
   finer or coarser than its rung; nodes under 2D tiles are `None`; the
   eager 27 are Full; a radius change (as the F3 Terrain tab makes it)
   re-plans to the same shape as a fresh plan with those radii.
3. **Tiles** (unit test): a tile is 3D exactly when the ground at its
   centre is within the handover; no column node inside a 3D tile is
   made or drawn; from 3,000 above the ground every tile is 2D and
   nothing 3D is made.
4. **Probes** (unit test): `heightAt` against a made column node's tops
   at its samples, within a placeholder tolerance; its cost per sample
   and per plan reported.
5. **Coarse Bricks** (unit test): at least 95% of land columns in coarse
   Bricks are grass-topped (two grass cells in a column allowed and
   reported); a coarse mesh is at its leaf's origin and cell size.
6. **Signals across rungs** (unit tests, no GPU): the walk stops at the
   first unmade drawable leaf of any rung and passes made, air and
   outside ones; a coarse boundary face's mask bit follows the leaf
   across its centre; the wanted set holds leaves of any size.
7. **`gaps_check`** (ctest, Release, alone): as in v0.2.13 with the
   coarse rungs, `far-field.json`'s view: the signals go quiet within a
   limit set from measurement, keeping the run at 20 s or less; every
   leaf made is tagged; none twice.
8. **A walk across the rungs** (a scenario, headless): moving through
   all four rung boundaries completes with no validation error; the gap
   candidates while moving are reported, not gated.

Display-required:
9. Debug stays playable.
10. The owner judges the look (rungs, their seams, the 3D against the
    2D at tile edges) and the frame time on the HD 620.

### Measurements
Recorded in `releases.md`: requests, time, quads and VRAM per rung; the
probes' cost per plan; the time until the signals go quiet at
`far-field.json` and the gaps while walking. Not measured: real blocks
out to the handover (`render/terrain`'s comparison "A"; owner,
2026-12-04: dropped, full detail that far is too costly to want).

## v0.2.15 — Far surfaces
- Status: **CLOSED 2026-12-09** (criteria 1–5 pass; 6 and 7 judged by
  the owner: Debug playable, the haze and the far field good; the full
  headless check run by agreement, every run passing, 45 of 58 captures
  differing visibly, all from step a's daytime sky). Steps h to j grew
  into the terrain's shaping and tuning (the per-octave engine, erosion's
  contrast, the mountains and their triggers, winding terracing by
  style, coasts from the mountains); the viewpoints moved to seed
  "beacon". The choices and measurements are in `releases.md`.
- **The aim** (owner, 2026-12-05): the far field gives an accurate
  impression of the world out to the horizon, not precise detail, at as
  few triangles as will do: we are fighting to keep 60 fps with much
  still to add. Haze (tint and blur) comes first, so far terrain is
  judged as it will be seen, and nothing is drawn that the haze hides.
- **Where triangles start** (owner, 2026-12-05): the 2D keeps today's
  blocks wherever it meets or overlaps the 3D, out to the 8-unit rung
  (2,048); column nodes beyond it are triangles.
- **Seams** (owner, 2026-12-05): nothing done up front, between far
  nodes, at the handover or against the coarse 3D; handled as they show.

### Scope
- **a. Haze.** Tint toward a haze colour and blur, both by distance from
  the depth buffer, applied after the translucency composite (so water
  is hazed too). The blur mixes toward a reduced-resolution blurred copy
  of the frame, not a per-pixel depth-of-field blur. Tied to the view
  radius (`design/world.md`: terrain fades out where drawing stops), at
  first reaching full a bit beyond it; distance and strength are runtime
  settings in the F3 tab, apart from the view radius, so the haze can be
  pulled in while looking. The haze colour matches today's flat sky (the
  sky's tiers stay in v0.2.17). Measured: the haze's GPU time per pass.
  To find: the distance where hazed terrain can no longer be told apart,
  and with the owner whether the view radius comes in to meet it.
  Decided (owner, 2026-12-05):
  - **Distance only** (isotropic): no thinning with altitude.
  - **One haze amount** `h = (1 − e^(−r/L)) / (1 − e^(−F/L))`, 1 from
    the full distance F on, r the distance along the view ray; tint and
    blur each take their own strength times `h`.
  - **The blur is dual-Kawase**: the composited image down to ½, ¼ and
    ⅛ and back up to ½; present mixes toward it. Built: the blur is of
    the opaque lit image, since translucency only draws where h is about
    0 (a separate composite pass cost more than any blur pass for no
    visible difference; releases.md).
  - **Starting values:** F = 1.25 × the view radius (about 164,000), L
    so the haze is about half at a third of the radius (about 63,000);
    then pulled in by eye.
  - **Sky pixels** are left alone (already the haze colour). Water and
    glass are hazed by the opaque depth behind them, not special-cased
    (translucency only draws up close).
  Done (releases.md): the HD 620's blur is 0.75 ms (p50).
- **b. Baseline.** Today's far field under the haze, at
  `far-field.json`: the 2D's quads, VRAM and the frame time by pass, so
  the triangles have numbers to beat. Captures for the owner's judgement.
  Done (releases.md): the 2D beyond 2,048 is 831,507 quads and about
  2.6 ms of the HD 620's G-buffer pass (8.1 ms in all); dev features
  "no far 2D" and "no 2D" hide it.
- **c. A triangle mesh format and pipeline.** Beside packed quads in the
  mesh pool, chosen for time and space: per node, the heights its
  triangles use (16 bits, a material byte) and a triangle list of 16-bit
  indices into its grid (65 × 65 = 4,225 points), pulled by the vertex
  shader (no vertex attributes), into the G-buffer, with face-weighted
  shading through the lighting pass. Exercised first by meshing a column
  node's whole grid (two triangles a cell): the pipeline's check, not
  the far field's shape.
  Decided (owner, 2026-12-05):
  - **A compact vertex list**, not indices into the whole grid (which
    would cost every node a 65 × 65 height array however few its
    triangles): 8-byte vertices (grid x and y, 7 bits each; the
    material byte; a 16-bit height in eighths of a unit above a per-node
    base; an octahedral normal, 8 + 8 bits, from the full grid while the
    node is meshed), and 16-bit indices into them. Drawn indexed (the
    pool buffers bound as the index buffer too, for the GPU's reuse of
    shaded vertices), the vertex pulled by `gl_VertexIndex`.
  - **Replaced outright**: beyond 2,048, column nodes are triangles and
    no longer blocks (the whole grid at first: about 2.9 million
    triangles, about 29 MiB, until d).
  - **Ordinary shading first**: a smooth normal and the top material's
    colour through the lighting pass, as cheap as will do; whether
    face-weighted (block-staircase) shading is worth emulating under
    the haze and blur is judged from that.
  - **The wireframe view** draws triangles' edges too.
  Done (releases.md; owner, 2026-12-05: the far field looks better than
  the blocks, the plain shading great, so face-weighted shading isn't
  pursued for now): the whole grid's 2.9 million triangles cost the
  HD 620 about 1.8 ms of the G-buffer pass where the blocks cost 2.6.
- **d. Far surfaces by right-triangle bisection** (option 1; owner,
  2026-12-05). Beyond the 8-unit rung (2,048, the outermost 3D), each
  drawn column node's
  topmost-solid height field is triangulated over its existing grid by
  splitting triangles at their long edges' midpoints (RTIN: the grid's
  2^6 + 1 samples nest with its children's, so each split's error is
  the finer octaves' detail at that point). A triangle splits only where
  its error, in pixels at its distance, exceeds a tolerance that grows as
  the haze thickens (set from a's captures). Where the remaining
  octaves' amplitude bound is already within the tolerance, the node
  isn't refined further. Sea is a flat top at sea level coloured by its
  depth band. The mesh is built from the node's data while it is made,
  then the data is dropped. Measured: triangles and VRAM for the far
  field, build time per node, CPU bytes (target about 1 MB), against
  b's numbers.
  Built (releases.md; choices for the owner to confirm): an exact error
  bound per triangle; the tolerance from the node's size alone (its
  nearest drawn distance), 4 reference pixels by default
  (`terrain.farPixels`; owner, 2026-12-05: as good as 2, half the
  memory); materials don't split triangles (the colour is
  interpolated instead); the early stop only where the children would be
  surfaces too. 298,925 triangles beyond 2,048 (700,920 at 2 pixels);
  the far field about 0.3 ms of the HD 620's G-buffer pass.
- **d2. Slope normals for coarse blocks** (owner, 2026-12-05: coarse
  blocks darken as they coarsen, their big side faces lit by their axis
  normals, and meet the triangles' smooth shading starkly on mountains).
  In every mesh coarser than 1 unit (2× and up), an opaque quad's bits
  33–40 (side and corner bits, used only by connected translucent faces
  at full detail) hold a low-resolution normal of the terrain's slope
  instead: 4 + 4 bits octahedral, 0 for none. The mode is per mesh, a
  per-draw flag, not inferred by the shader; the mesher fatally rejects
  frame bits in a coarse mesh. The 2D blocks' normals from their grid
  (as the triangles'); the coarse 3D's from a smoothed gradient of their
  cells. Normals never split a merge: a merged quad carries its cells'
  average (owner, 2026-12-05; matching normals cost 48% more quads within
  2,048). The G-buffer pass
  blends a face's lighting normal from its axis toward the slope's over a
  distance ramp (start and end tunable in F3); textures keep the face's
  own axes. Full-detail 3D has no slope normals (near, its faces' own are
  right). Measured: quads, meshing time, the HD 620's passes; captures
  across the block-to-triangle boundary on mountains. Decided (owner,
  2026-12-05): over the alternative of rebuilding the slope from the
  depth buffer, since shadows and more lights are coming and every
  lighting term should see one stable normal; the staircase's own
  shadows are the shadows' work.
- **e. Evaluate sampling on demand** (option 2; owner, 2026-12-05:
  assessed later, not built here). The same bisection, but generating
  samples only at the midpoints it tests, a level of the tree at a time
  across every node being built (one batched call a level, for SIMD
  noise: FastNoise2 is 8 lanes on AVX2). To answer, with d's numbers:
  whether a scattered sample's coarser octaves can come from its parent
  or must be evaluated again (`world/octave-pyramid`), the generation
  time it would save, and whether that is worth building. The result
  and a recommendation go to the owner.
- **Evaluate triangles for all the 2D** (owner, 2026-12-05; with d's
  numbers): if triangles prove radically cheaper than blocks, whether
  every column node, including those between the handover and the
  8-unit rung (1,024 to 2,048) beside the 3D, should be triangles, even
  if they blend less well with the 3D. Captures of both and the costs
  go to the owner to decide. Built as a rule for the A/B,
  `terrain.blockSpacingMax` (8 blocks to 2,048, 4 triangles from the
  handover; releases.md has the numbers). Decided (owner, 2026-12-05):
  triangles from the handover, 4 the default; a little worse against the
  3D on today's uniform single-texture terrain, about 0.8 ms less of the
  HD 620's G-buffer pass.
- **e2. FastNoise2** (owner, 2026-12-05: the toy noise's sinusoids show
  artifacts at 120° and characteristic frequency bands, which makes
  rendering options hard to judge; the claim check rebaselines the images
  anyway).
  FastNoise2 v1.1.1 and the FastSIMD commit it pins, vendored
  (`tools/vendor.py`; its CPM fetch pointed at the vendored FastSIMD, so
  configuring needs no network), built with `FASTNOISE2_STRICT_FP` (owner:
  exact floating point, so every SIMD level gives the same bits, worth a
  10–30% cost for reproducibility across devices). SuperSimplex for
  `landmass`, `uplift`, `erosion`, `overhang` and `weirdness`; Simplex for
  `detail` and `caves` (owner). It replaces the toy noise outright: one
  batched call per octave and key region over the samples the region
  weights, positions relative to the key point through the existing
  rotation, frequency and offset, seeded with the field seed plus the
  octave's index (`worldgen/seed-keys`); sums in double, in a fixed order.
  SuperSimplex octaves skip the per-octave rotation, since it is close to
  isotropic; Simplex octaves keep it (owner).
  The bounds assume an octave stays within its amplitude: FastNoise2
  scales its output to [−1, 1] (owner), checked on samples by a test.
  Checks: the same bits at every SIMD level this machine has; the
  composition's identities and bounds; build times before and after
  (strict and relaxed); captures. Scenario cameras move where the new
  terrain needs it.
- **Noise sampled at the tree's grid points** (owner, 2026-12-05, a
  proposal: FastNoise2's noise lacks the flaws much of the pyramid's
  machinery works around; the tree and the noise's sampling become one
  hierarchy; fields parameterize each other rather than add; no
  interpolation and its seams; no 2D detail reaching into the 3D. Judged
  by eye; scouting locations waits until it looks good). Open questions
  in brackets.
- **f. Direct sampling, `landmass` alone** (the proposal's A, B and D;
  done, owner 2026-12-05: as built in `releases.md`).
  - **Sampling:** every node samples its fields at its own grid points,
    apron included, with the octaves of wavelength at least 4 times its
    spacing (owner, 2026-12-05: today's 2 is at the Nyquist limit, where
    Simplex, not band-limited, aliases). No parent data, no interpolation, no
    octave bins, no regional grid at the roots. A point (the planning
    probe) takes the same sum as a grid, so the probe becomes exact.
  - **Keys stay** (owner, 2026-12-05: they bridge f64 and f32, and keep
    the seed secret by tier). Each tier's octaves are one fractal field
    per key, in that key point's frame (positions relative to it, so f32
    holds at ±10⁹), blended over up to 4 keys (2D) or 8 (3D) in the
    transitions with today's weights.
  - **Octaves:** FastNoise2's FBm, lacunarity 2 (one octave per level),
    one node per tier, so a tier's octaves are one call per key.
    Gradient noise is 0 at its lattice's vertices, and at lacunarity 2
    each octave's lattice holds the coarser ones, so a tier's sum is 0 at
    every vertex of its coarsest lattice (measured, both kinds). The tiers
    are separate fields in separate frames, so those points take the other
    tiers' values; what remains is where a tier passes through 0, with its
    slope, which shouldn't show (owner, 2026-12-05: the zero points kept
    far enough apart not to interfere with the continental scale). If a
    regular pattern shows by eye, an offset per octave fixes it within a
    tier (a FastNoise2 graph, about 15–30% more for the 3D). No per-octave
    rotations.
  - **A continental tier** (owner, 2026-12-05): a few octaves coarser
    than the far tier, one field from a single world-wide key, not
    blended (blending them across the far tier's 131,072 spacing would
    put ridges along its key grid). f32 holds without keys at that scale
    (its step at 10⁹ is about 10⁻⁴ of a 524,288 wavelength), and the
    continents' layout is fine to leak. Its own gain; its wavelengths by
    eye [from 131,072 up]. Sampled at every grid point like the rest, not
    interpolated from node corners: a few octaves add about 20% to a
    cheap 2D grid, where interpolating would bring back the seams and
    margins this step removes.
  - **The spectrum, as built** (owner, 2026-12-05): λ/32 an octave from
    65,536 down (λ/64 was first tried and was too low near the ground; 3×
    that made the 65,536 octave the largest of all); the continental tier
    524,288 to 131,072 at 4,000 and gain 0.8, so amplitude falls octave
    by octave all the way down and the continents set the large form.
    Peaks near 10,000 (measured over 4.2 million units square, four seeds:
    mean max 9,650, worst 9,986). More drama is to come from fields that
    multiply it (steps g and h), not from larger amplitudes.
  - **Bounds:** a node's grid is exact; what it lacks is the omitted
    octaves' amplitudes, and between samples the sampled octaves' slope
    times half the spacing.
  - **Fields:** `uplift`, `erosion`, `detail`, `weirdness` and `overhang`
    off (owner, 2026-12-05: the crust is impenetrable today, so there is
    no true 3D terrain yet; `overhang` returns when it can be made to
    work). `landmass` (SuperSimplex) runs from 65,536 down to the 2D's
    finest wavelength, and the height is H × `landmass`, symmetric about
    sea level (no coast profile). H and the gain by eye: at gain ½ every
    octave has the same steepest slope, 8.93 × its amplitude over its
    wavelength (testNoise), so H sets the roughness at every scale
    (today's `detail`, λ/8, reaches about 1.1 an octave).
  - **The 3D** keeps today's bias (its normal profile) and `caves`,
    sampled the same way.
  - **Goes:** the sampler and its interpolation, the binning, the
    composition chain from parent data; their tests. The keys, the key
    cache, the Cartographer's requests and NodeData stay.
  - Measured beforehand (strict floating point, AVX2, this machine): a
    68² 2D grid takes 0.18 ms for 13 SuperSimplex octaves; a 68³ 3D grid
    9.3 ms for 7 Simplex octaves (18.6 for SuperSimplex), against 13 ms
    for a chunk's chain today. Blending adds the transitions' share,
    about 1.2× on average for the near tier (`design/seed-keys.md`).
- **g. The 2D height to 4, and carve-only caves** (the proposal's C,
  revised: owner, 2026-12-05, the surface and the caves as separate
  fields, not one 3D field; the surface is fundamentally 2D).
  - **The 2D height field reaches into the 3D** (owner, 2026-12-05:
    "surface roughness" means extending the 2D height all the way down
    into the detailed 3D terrain). `landmass` continues its octaves below
    16, down to 4 (a 2-unit octave would be under a tenth of a block
    tall), so the 3D's height h is the 2D's field with its finest octaves;
    no separate `detail` field. The 2D and the 3D meet exactly apart from
    the octaves a 2D spacing leaves out. At λ/32 the new octaves are 0.25
    (8) and 0.125 (4) tall, under a block [whether the finest octaves
    want more amplitude: by eye].
  - **`caves`, a 3D field that only carves** (owner): solid where z < h
    and the cave field doesn't cut, never solid above h. Cut where
    n < −floor(d), d = h − z: an uncuttable crust (floor 1.5 above n's
    bound of 1) to 8 below, falling linearly to the floor by 40 below,
    as today. The floor 0.15 (owner: bigger, more common caves; today's
    0.25 carves 13% of the deep volume), and the octaves 512 down to 4 at
    gain 0.6 (owner: 512 added for bigger chambers). Measured on that
    spectrum: 0.15 carves about 21%, 0.25 about 10%. Blobby chambers,
    accepted. Buried for now (the crust), briefly.
  - **The 3D samples only below h** (the cost; owner, 2026-12-05):
    caves only carve, so above h is air whatever n is, and n is sampled
    only at points below h. Nothing is built on the crust: caves are
    buried only until openings come (owner: "very temporarily"), so the
    crust's solidity is not used to skip sampling. Also to look at: how
    many fine octaves caves need, the finest adding little.
  - **Materials** from the final h (grass, dirt, stone by depth below it).
  - **Bounds:** a node wholly above h's range is air, with no 3D
    sampling.
  - **Later** (owner): 3D detail above the ground, once `overhang` is
    worked out, comes from the cave field, not from the 2D height.
- **h. Shaping by a parameter field** (the proposal's E). The height
  through a single-parameter rational sigmoid (owner, 2026-12-05), its
  parameter from a 2D field whose octaves are all at least 4 times the
  roots' spacing (so every level samples it whole). A candidate:
  f(x) = (1 + k)x / (1 + k|x|), k > −1, maps [−1, 1] onto itself with
  slope 1 + k at sea level: flat there for k near −1 (alluvial plains),
  steep for large k (cliffs into the water, shelves above and below). It
  rises with x, and with k on land (falls with k at sea), so a node's
  bounds are its value at the corners of its ranges of x and k. Plain loops
  of +, −, ×, ÷ and |x| after the noise calls: each gives the same bits
  at any vector width with `-ffp-contract=off` (already set), so the
  compiler's vectorizing is reproducible; hand-written AVX2 only if it
  shows in a profile. FastNoise2 nodes (Abs, Add, Divide, Multiply, with
  sources as parameters) are the alternative.
- **i. No bounds derived from the generator's formulas** (owner,
  2026-12-05; `world/octave-pyramid`'s decision): the surface's declared
  range, −8,192 to 8,192, clamped, and the contract that nothing solid lies
  above it; cube nodes classified from their own samples, relative to their
  level (Air carries no data but splits by distance), Certain Air from
  exact full-detail surface extremes kept on column nodes and propagated up
  the quadtree, remembered outside the 3D zone; the far surfaces' early
  stop by sample density alone. `surfaceMargin`, `cavesMargin`'s use,
  `omittedAmplitude` and `betweenSamples` as level-of-detail inputs,
  `shapedBound`, `localSurfaceMargin`, `highestSurface` and
  `lowestSurface` go; the bounds tests become soundness checks over random
  tunings, with what is classified reported. Expect more far nodes without
  the early stop's estimate (measured before and after). (Done,
  releases.md.)
- **j. Terrain tuning** (owner, 2026-12-05): step h's shaping tuned by eye
  on the new tiers and amplitudes (erosion's and C's decays and curves,
  the terraces' k and riser, the mesa look, the mountains' share).
- **k. The claim check and measurements** (below; done, releases.md).

### Noted for later (owner, 2026-12-05; not being solved now)
- **Spires from ridged terracing** (owner, 2026-12-09: deferred). A
  lowering-only stair without jumps meets the surface at every step
  boundary, so a ridged summit whose value falls in a riser's band (the
  top 10% of a step) keeps its height while its flanks are cut by most
  of a step: at seed "01M9DWBQ03EVAVEWWAS3A5KYB6" (300332007,
  −818194845) a column about 1,150 tall over 120 units, 18:1, mostly
  from the 32,768 octave (its surroundings 625 against 1,265 without
  ridged terracing). Winding doesn't prevent it. To cap: a finer top for
  the ridged octaves (8,192: fins of about 100–150) or a smaller k on the
  coarse ones; or accept rare ones as hoodoos.
- **Water close to the eye is expensive on the HD 620.** At `coast.json`
  (10 above the sea, looking over it) the absorbance and translucent
  passes take 8.7 and 4.6 ms, all passes 23.8 ms, the frame 24.8 ms p50
  (against about 10 ms of GPU time and the 16.6 ms vsync elsewhere).
- **The 2D and the 3D may both draw the same volume under 2D tiles.**
  Cube nodes there are planned by distance, knowing nothing of the
  surface (the plan a pure function of the viewpoint), and made when a
  ray sees them; where a 3D leaf and a 2D mesh both exist, both are
  drawn, so a leaf holding the surface may show it twice (owner: visual
  glitches deferred until the code stabilises). Until then cube nodes
  there had to lie below the probed surface less `probeReach`, a bound
  from the noise's octaves that left caves within it undrawn (172 at a
  chunk, 1,748 at 1,024 before erosion; 923 and 5,485 with its loose
  factor bound), and coupled the 3D to how the surface is generated. A
  fix in the view, not the plan: each frame `TerrainView::drawFlags` (which
  already reads both trees) hides a made 3D leaf under 2D tiles whose top
  is above the lowest sample of the 2D drawn over its footprint (each made
  column node's own grid minimum, cheap to keep). Gap walks pass a hidden
  leaf (it is made), so nothing is left waiting; some leaves holding the
  surface are made and never shown.
- **Gap walks pass cells outside the octree.** `leafAt`'s Outside covers
  cells known to be empty and cells not represented (straddling or
  retiring nodes, unsplit leaves off a drawn rung); a walk passes both,
  and doesn't reveal a solid chunk behind either.



### Out of scope
The sky's tiers and joining
(v0.2.17); hysteresis between levels (v0.2.16); making seams seamless;
`uplift`, `erosion`, `weirdness`, `overhang` and further parameter
fields after h (added as needed).

### Acceptance criteria
Headless:
1. Build + `ctest` pass, Debug and Release, Clang, `-Werror`, zero
   warnings. No expensive checks in Debug.
2. **Haze** (capture): terrain at the haze's full distance matches the
   haze colour; nothing nearer than its start changes.
3. **Triangle meshes** (unit tests): a node's whole-grid mesh reproduces
   its heights at every sample; a bisected mesh is within its tolerance
   at every grid sample; meshes enter and leave the mesh pool like
   packed quads.
4. **Far memory** (unit test): no column node's data is kept after its
   mesh is built (CPU memory for the far field is metadata only).
5. `gaps_check` still passes.

Display-required:
6. Debug stays playable.
7. The owner judges the haze, the far field's look under it, and the
   frame time on the HD 620.

### Measurements
Recorded in `releases.md`: the haze's GPU time; the far field's quads
(b) against its triangles (d), VRAM and frame time by pass; build time
per node; far CPU bytes; option 2's assessment (e); triangles against
blocks between 1,024 and 2,048.

## v0.2.16 — Motion
- Status: **CLOSED 2026-12-19** (criteria 1–5 pass; 6 and 7 judged by
  the owner: Debug playable, the motion good on the HD 620). Built: a to
  d, e to g as the octree overhaul (`design/world-trees.md`; the record in
  `attic/octree-overhaul.md` and `attic/octree-overhaul-history.md`, the
  branch now the tag `archive/octree`), and j, the transition-table audit
  and the claim check; h moved to the water's deep dive, i to v0.2.19 and
  then dropped (owner, 2026-12-20). The
  choices and measurements are in `releases.md`.
- **The aim** (owner, 2026-12-09): moving through the terrain shows no
  mesh swapping, no gaps and no half-applied swaps. Coarser terrain
  stays drawn until the finer terrain that replaces it is ready, and the
  other way round. Lag shows as coarser terrain, never as a hole.
- **Care with the 2D and the 3D** (owner, 2026-12-09): their overlap has
  been one of the main sources of bugs, with many tricky cases, so it is
  changed only after its cases are written down and tested one by one.

### Scope
- **a. Hysteresis** (first, while the swapping is plain to see). Today a
  node splits and merges at the same distance, so a viewer moving back
  and forth across a boundary swaps meshes each time; `retireMargin`
  exists and is 0.
  - A margin between splitting and merging for cube nodes (each rung's
    radius) and for column nodes (the level rule), so a node that split
    stays split until the viewer is that margin further away.
    Placeholder margins, tuned by eye on `walk.json`.
  - Measured: swaps per 100 units walked, and at a standstill none, on
    the "beacon" viewpoints.
  - A dithered crossfade at the rung steps only if the steps still show
    once the swapping is gone (owner: hysteresis first).
- **b. The trees' states, and the draw rule over them** (owner,
  2026-12-09: in one framework, with great care; the 2D and 3D's overlap
  has been a main source of bugs).
  - **States** (drafted in `design/terrain-states.md`, with the trees'
    invariants: owner, 2026-12-09, invalid states as well as invalid
    transitions). Each node's states and legal transitions written down for
    both trees, as a table: planned, made, installed and drawn, held
    (drawn, no longer wanted, waiting for its replacement), retiring,
    released, and the certain ones (air, water, solid). Today `leafAt`'s
    Outside merges truly empty, not to be made (under 2D tiles, or
    retiring) and not represented at this level (an unsplit leaf off a
    drawn rung), so a gap walk passes them all, and a ray that passed one
    may not reveal a solid chunk behind it (v0.2.15, noted); those become
    states of their own, and each consumer (the gap walks, reveal,
    release, the planner) acts on the ones it means.
  - **The draw rule.** Which tree draws a volume, as one function of the
    two trees' states, in place of rules spread through the view (2D and
    3D by tile, a column node hidden under drawn 3D, no 2D below the
    lowest top, cube nodes under 2D tiles planned by distance alone).
  - **The cases, as tests first:** a catalogue of the tricky cases, each
    a test of the draw rule and the transitions before any behaviour
    changes: a 3D tile beside a 2D tile; a column node over a footprint
    partly 3D; a coarse 2D node waiting for its children over 3D; a 3D
    leaf and a 2D mesh drawing one volume under 2D tiles; the viewpoint
    below the 2D's lowest top; retiring and held nodes on either side of
    the boundary; a gap walk through cells not represented.
  - **Then holding** (owner, 2026-12-09: revising v0.2.14's "no holding
    until the replacement is drawn" between rungs), as transitions of the
    table. The 2D already holds a parent until all its children are
    installed; the 3D doesn't: an upgrade releases a coarse leaf's meshes
    as it splits, and a downgrade retires the finer leaves before the
    coarse one is made. Upgrade: the coarse leaf held until every finer
    leaf under it is installed (or certain), then all swap in one frame.
    Downgrade: the finer leaves held until the coarse leaf is installed.
    Across the 2D and 3D boundary the same. The memory held while both
    exist is measured.
  - **Then the volumes drawn twice:** the fix noted in v0.2.15 (hide a
    made 3D leaf under 2D tiles whose top lies above the 2D's lowest
    sample over its footprint), if the cases show it holds.
  - **Then an upgrade makes only the children likely seen** (owner,
    2026-12-09; b6). Holding as first built (b4) made every unmade draw
    node under a held node, seen or not, in one Cartographer request:
    stalls of 150 to 250 ms in Release on the walk (up to 370 in Debug),
    and nodes made that may never be seen. The aim is to swap finer for
    coarser meshes without a seam, not to defeat the visibility feedback,
    which pulls in what is seen.
    - **The swap waits for the candidates:** a held node is dropped once
      every child that is to have a mesh has one and is drawn. The other
      children stay unmade; one that is seen shows as a gap until the
      feedback pulls it in.
    - **A candidate** is a child at its draw size that may hold the
      surface and has a face toward the viewpoint that borders air.
      - **May hold the surface:** its guess (below) isn't air or buried,
        and its z range meets the range of the world's visible
        opaque surface over the column nodes corresponding to its
        footprint (under it, above it, or spanning it).
      - **The visible opaque surface** (owner, 2026-12-09): outside the
        transparent water's range (above chunk size, where water is drawn
        opaque), the higher of the ground and sea level; water there is
        no special case, it is flat ground at sea level for this. At
        chunk size, where water is transparent, the ground, and water
        counts as air (a guess of water is like air, and water borders
        like air).
      - **Borders air:** across the parent's boundary, a classified
        neighbour whose content is air, or a region the 2D puts above the
        visible opaque surface; inside the parent, a sibling guessed air.
        So the child farthest from the viewpoint, whose viewpoint-facing
        faces are all inside the parent, is a candidate only through a
        sibling guessed air. A child holding the viewpoint needs no rule:
        it lies over the eager chunks, wanted at full detail anyway.
    - **Refinement one rung at a time** (owner, 2026-12-09): a split of a
      drawn node by distance goes one level per plan; the next plan goes
      on. Other mechanisms that make several levels at once (the eager
      chunks, a fresh root) are not refinement and are unchanged. The
      Cartographer needn't reach the end state in one pass; waiting lets
      more information surface. The Surveyor flags a plan that left
      refinement, and the view plans again 0.5 s later (owner,
      2026-12-09), so a viewer standing still still reaches fine detail;
      later, racing generation on other threads, too short a wait costs
      only a plan over data not ready yet.
    - **Content guesses:** a cube node, when made, also gives a guess for
      each of its 8 children from the surface over the child's columns,
      which it already sampled (owner, 2026-12-09): air or water where
      every cell lies above the surface (nothing is solid above it:
      worldgen carves below the surface, and built or floating things come
      into the octree apart from worldgen), buried where every cell lies
      below it (rock or caves, not known), else mixed. A guess may be
      wrong where a child's own, finer samples differ; a wrong guess costs
      a gap or one child made in vain, never a wrong draw.
    - **No sampling for the decision:** only bounds, classifications and
      guesses already in the trees (owner, 2026-12-09).
    - **One candidate per request,** nearest first, so the frame's
      budget spreads them over frames.
    - **Downgrades unchanged:** they make one node, the replacement.
    - **Measured:** children made per upgrade (of 8), the longest
      build stall on the walk, and the gaps the feedback fills after a
      swap.
- **c. GPU-driven draws** (owner, 2026-12-09: in this release, before
  water's cost; revising 2026-12-04's move out of arc 2). Today each item
  is recorded on the CPU every frame (push constants and a draw per item
  and pass): 10 to 12 ms a frame in Debug, with the validation layers,
  about 2 ms in Release. `render/gpu-driven`: resident items, culled by
  a compute pass, one indirect-count draw per pass. Built in steps, each
  measured on the HD 620 (Debug and Release, ground-3d standing and
  walking: Tracy's `recording`, `record list` and `submit`, GPU time by
  pass, the share of late frames), against a baseline taken first.
  - **Coordinates** (owner, 2026-12-09): an item's origin is kept as its
    integer cell (origins lie on the lattice; ±10⁹ fits 32 bits), set
    when it is installed. Once a frame the CPU splits the camera's f64
    position into its integer cell and its f32 fraction, pushed once a
    pass with the view-projection. The vertex shader makes the f32
    camera-relative position: (item cell − camera cell) as floats, exact
    within 16.7 million units, plus the vertex's local position at its
    cell size, less the camera's fraction and the sink.
  - **Far surfaces' indices** (owner, 2026-12-09): each surface's 16-bit
    indices stay in its pool buffer, drawn with one indexed indirect draw
    per pool buffer, which keeps the vertex reuse indexed drawing gives (a
    surface grid shares a vertex among about 6 triangles). Reading
    indices in the shader, unindexed, would shade about 6 times as many
    vertices: not viable on this hardware. Fallback if bucketing by pool
    buffer gets in the way: one shared index buffer for every surface's
    indices.
  - **The debug line views** (wireframe, quad and surface edges) stay
    recorded per item (developer only).
  - **c1. Indirect draws from the CPU's list:** each item's draw data
    (its arrays' addresses, origin cell, cell size, flags, sink) in a
    buffer the shaders read by draw index, nothing pushed per item; the
    CPU still builds the list every frame with its frustum test, written
    as indirect commands; one indirect draw per pass and kind (surfaces:
    per pool buffer).
  - **c2. The list resident and built on the GPU:** the item table kept
    across frames and changed only by installs, retires and flags
    (O(changes) on the CPU); a compute pass writes the indirect commands
    and their counts; drawn with `drawIndexedIndirectCount`. No culling.
  - **c3. Frustum culling in the compute pass,** replacing the CPU's.
  - **c4. Hi-Z occlusion** (owner, 2026-12-11: worth building as a generic
    mechanism, smaller meshes to come): two passes, so no item is missing
    for a frame when the view changes. The items visible last frame are
    drawn first; a depth pyramid is built from that depth and every item
    in the frustum is tested against it, which gives next frame's visible
    set; those that pass and were not drawn first are drawn in a second
    G-buffer pass. Built and measured in two steps:
    - **c4a. The pyramid and the test, measured** (owner, 2026-12-11): the
      pyramid from the frame's whole depth after the G-buffer pass, every
      item drawn tested against it, counting the items, quads and surface
      triangles that would be occluded; what is drawn unchanged. Measured
      at ground-3d, coast and mountains, with the pyramid's and the test's
      GPU cost, for the owner to decide c4b.
    - **c4b. Occlusion culling, two passes,** as above.
    - **Choices** (owner, 2026-12-11): the pyramid an R32F mip chain made
      by a compute reduction, unpadded (level 0 any ratio of the depth,
      half to start; its timing and refinement after c4b), each texel the
      farthest depth (reverse-Z: the least) of every texel below its
      footprint touches, conservatively at odd sizes; an item
      with no pyramid behind it (new, the first frame, after a resize)
      passes; a box crossing the near plane passes; water and the other
      translucent items tested against the opaque depth like the rest.
    - **Visibility bits** (owner, 2026-12-11): one bit per item, set if it
      was drawn and passed the test, read back once the frame's fence has
      signalled and exposed by the Renderer with the frame they describe (a
      fatal check that they are read only once written); unused by the
      Terrain until b6's "faces air" is replaced.
- **d. A worldwide noise field** (owner, 2026-12-09: after GPU-driven
  draws, before water's cost): the blended noise fields made one
  worldwide field, still secure. Each octave's skewed lattice cell is
  found in f64 and its integer base added to the lattice indices, so f32
  holds only offsets within a cell anywhere in the world; each lattice
  corner is hashed with the seed of the key region it belongs to, so
  regional keys stay secret without blending. Specified with the owner
  before it is built.
  - **First, a deep dive on the key regions' shape** (owner, 2026-12-09):
    which key region a lattice corner belongs to, decided exactly so that
    every chunk agrees (else a seam). Either regions in lattice space (an
    integer test, cheapest, but skewed in world space by the simplex
    skew: parallelograms in 2D, slanted in z for 3D fields), or today's
    axis-aligned regions, a corner assigned by its unskewed position
    (exactly in f64 from the global integers, or in integers, the
    comparison being of the form a + b√3 < c). Assessed for security
    (what a key reveals beyond its region, the border bands) and for
    future-proofing (key release, the box-to-keys lookup, the Surveyor's
    geometry, other noise kinds), with each option's cost per corner.
    Written up in `proposals/global-noise-field.md` (with the owner's
    summary of the original discussion, preserved there).
  - **Decided** (owner, 2026-12-11): axis-aligned key regions (today's
    grids), a lattice corner owned by the region its world position lies
    in, and no border bands (owner: two overlapped grids are a grid at half
    the spacing, and bands generous enough for any kernel are regions; a
    box near a boundary takes both regions' keys, the kernel's reach
    entering only `requiredKeys` and release, so no kernel size is
    committed to, and a client can predict at most about a region past
    what it may generate, as `design/seed-keys.md` already accepts); today's
    tiers (near 2¹³ for octaves of 512 and finer, far 2²⁰ for 1,024 and
    coarser); 3D fields keyed by cell, 2D by column, as today; one key per
    tier and region (and per shared band), each field's and octave's seed
    derived from it on the client, one-way with its own label: the server
    sends only what the client can't derive (keys from the world seed),
    batched, and does no per-octave work, which would limit the players
    it serves.
  - **The corner hash, a measured experiment** (owner, 2026-12-11): no
    expensive hash in the SIMD loop. Both versions are our own kernels
    (ported from FastNoise2's Simplex 2D and 3D and SuperSimplex 2D),
    differing only in where a corner's gradient comes from:
    - **Baseline, built first:** the box's integer lattice base added to
      the indices in the loop; each corner hashed by FastNoise2's prime
      hash with the seed of the region it lies in. A box farther than the
      kernel's reach from every region boundary takes one seed (no test);
      near a boundary the owner is decided per corner, exactly: in 3D an
      integer test (the unskew is rational, 5i − j − k against
      thresholds), in 2D against per-row thresholds the scalar code finds
      once per box from the global indices. This is the worldwide field
      itself, correct terrain on its own.
    - **Experiment, against it:** the lattice points within reach of the
      box found, owned and hashed once each, in scalar code, into a small
      gradient table; the loop gathers from it in place of hashing.
      Preferred if it measures well (owner: better security, the hash out
      of the loop), not essential. Measured first with the prime hash in
      the table (the gather's cost), then with a full keyed hash, AES-128
      (security's cost: one AES round, as the original summary costed,
      is not a keyed function; its key falls to one known pair).
    - **Measured:** today's stock path, the baseline and both experiment
      variants, 2D and 3D, at each SIMD level, on the Cartographer's real
      requests (`--time-cartographer`, `--time-3d`), with the measurements
      below.
    - **One path in the loop** (owner, 2026-12-12, after step 4's
      measurement): no non-uniform path in the SIMD loop. Every corner of
      every box is owned by the same tests, none skipped inside a region
      (the one-seed shortcut and its per-corner twin are gone): exact
      integer tests on indices relative to the box's origin, in 3D 6x = 5i
      − j − k, in 2D against a rational G₂ (413403/1956244, the line within
      3.3e-4 of a cell of the true boundary at the largest indices, inside
      regionPad's margin); at most 2 regions an axis (a box across more,
      a coarse octave over a large node, split through a region's middle);
      the seed by the tests' bits, one permute on AVX2 and AVX-512 (8 seeds
      in a register), a select tree on SSE. Target: on average under 2×
      stock FastNoise2. The scalar preparation (anchors, offsets) next if
      still needed (done 2026-12-12, bit for bit: 1.5–2.05× stock at the
      finest octave, about 1.85× weighted; releases.md).
    - **The experiment dropped** (owner, 2026-12-12: superseded by the one
      path in the loop): its two aims are met or not wanted. The loop is
      already uniform without a table; the security scheme is enough as it
      is (fog of war and the key hierarchies; the stock hash is fine, so no
      keyed hash). A table would also need a gather FastSIMD lacks
      (hardware on AVX2 and AVX-512, scalar loads on SSE), likely slowing a
      kernel now near stock's speed. Neither variant was built.
    - **The baseline's shape** (owner, 2026-12-11): the kernels a
      FastSIMD dispatch library of our own in `src/noise` (noise may serve
      more than generation), FastNoise2 left as vendored, the stock
      reference. Kinds: SuperSimplex 2D for `landmass` and the ridged
      `mountains`; Simplex 2D for `erosion`, `terraces`, the trigger, land
      style and ridge style; Simplex 3D for the caves. A point's anchor (the
      lattice point its f32 offset is from, whose indices go to the hash)
      from a fixed global grid of anchor blocks, so a point has the same
      bits in every box (shared node edges, the planning probe): 2D blocks
      one cell, axis-aligned, anchored at the lattice point found from their
      corner (no axis-aligned sublattice: the skew is irrational), found per
      box in a small table; 3D blocks 3 cells, whose corners are lattice
      points (the points 3 cells apart on every axis are), so anchors and
      offsets are separable by axis and the offsets exact. Built in four
      steps: the kernels and their tests; wired into the Cartographer, with
      blending gone; new scenario places (the owner chooses) and updated
      expectations; the measurement.
    - **Security** (the owner's analysis, confirmed 2026-12-11): a point's
      noise depends only on the keys owning the lattice corners within
      the kernel's reach, and keys are BLAKE3 derivations with unique
      labels, independent of each other and of the world seed; so neither
      the field beyond the reach of held keys nor any other key can be
      learnt from the keys held or the terrain seen. Nothing rests on the
      prime hash. Its 32-bit seed can be brute-forced from observed
      terrain, revealing that octave across that key's region, which a
      holder of the key already has; so the server must never send
      generated data for places whose keys it withholds, unless the hash
      is keyed (then what observation reveals stays within about a
      kernel's reach of what was seen).
  - **Decided** (owner, 2026-12-09): regional keys in every tier, no
    worldwide key; border bands of corners shared by neighbouring regions,
    as wide as each kernel's reach (SuperSimplex 2D reads −1 to +2 cells
    from its base, Simplex 3D only its simplex's corners); no rotations;
    our own Simplex and SuperSimplex for this model (unrotated, the
    lattice base and per-corner seeds as inputs), plain Simplex for the
    less visible fields, for speed.
  - **Then measured before anything is built:** the noise's cost per field
    and octave on the Cartographer's real requests (`--time-cartographer`,
    `--time-3d`) and the share of evaluations in blend bands; Simplex
    against SuperSimplex per sample, 2D and 3D, at each SIMD level; the
    position-array path today against a uniform grid of the same points.
- **e. The new octree/quadtree: the design finalized** (owner,
  2026-12-12: three steps of work on it, ahead of water). Written as a
  proposal in `proposals/` and agreed with the owner before f is built.
  Held for it during this release, and to be placed in e, f or g:
  coverage for stacked 3D nodes; the uncertain
  mesh leak and the teleport test (what is drawn and held after a jump);
  the HiZ pyramid's timing and refinement (deferred until the octree,
  detail and mesh-scale changes, c4).
- **f. The new octree/quadtree: a basic implementation, with smooth LOD
  transitions** (owner, 2026-12-12): built to e's design, fixing the
  issues with smooth transitions between levels of detail.
- **g. The new octree/quadtree: the 2D and 3D terrain's fighting
  resolved** (owner, 2026-12-12), among them the 2D drawn over the 3D's
  translucent water (the strip along the far edge of the water in
  `coast.json`'s capture, v0.2.16 d step 3), and case 4 (owner,
  2026-12-12): the surface straddling two stacked 3D nodes, neither
  holding its whole range, so the 2D is drawn unsunk under them; an
  expected failure (`EXPECT_UNTIL` in `tests_terrain_tree.cpp`) until g. With the care asked above
  for the 2D and the 3D: the cases written down and tested one by one.
  Planned as the octree proposal's step 6a (owner, 2026-12-12:
  `design/world-trees.md`, "2D and 3D").
- **h. Near water's cost** and **i. the Cartographer's material
  selection**: moved out, as not about motion. h waits for the water's
  deep dive (below, "Noted for later"); i went to v0.2.19 and was
  dropped there (owner, 2026-12-20).
- **j. The claim check and measurements** (below), with an audit of
  the state transition table: every transition in the code is in the
  table and every one in the table is tested (owner, 2026-12-09); and
  `design/terrain-states.md` cut down to design intent, its
  implementation detail moved into code comments (owner, 2026-12-09).
  - **Done, 2026-12-17:** `terrain-states.md` cut down (its history to
    `attic/terrain-states-history.md`), and the octree overhaul's design
    intent written as `design/world-trees.md`, and the design docs brought
    up to date with the trees (intent not yet reached kept and marked).
  - **Done, 2026-12-19: the transition-table audit.** Every state change
    in the tree, the Surveyor and the view compared with the table: rows
    added for what the code does that the table lacked, wrong rows
    corrected, and hide/show, the column node's Hidden and Not wanted
    states and invariant 12 removed (the stencil since octree 6a). Found
    and fixed: retirements between updates never reached the renderer, so
    dropped meshes stayed on the GPU until their item was reused; seen was
    forgotten on a retreat, so moving back toward terrain just seen stood
    probes over it (now an octant is seen if any of it was); a node no
    longer always fine kept never-seen sub-cubes fine until the next
    readback. Tests added for each untested transition likely to break
    (eviction of held and probed nodes, the octant nodes, reinstall, a
    frontier probe seen, the request cap), the view's bookkeeping and
    invariants 14, 16 and 17 checked every update, and each fatal check
    reachable through the tree's calls made to fire. `terrain-states.md`
    then trimmed to the model (its mechanics and numbers in the code's
    comments).
  - **Done, 2026-12-19: the claim check** (`releases.md`, j): headless
    criteria 1 to 5 hold; no hole on captures every 30 frames of two walks.
    Left: the owner's criteria 6 and 7 (Debug playable; the motion judged
    on the HD 620).
- **The overhaul's measurement pass** (from its plan): read the metrics
  registered for it (`terrain.plan_us`, `terrain.plans`,
  `terrain.request_to_made_us`, `terrain.frontier_scan_us`), and check that an
  above-ground hole (a mesh not installed, an eviction, a jump) closes quickly
  through the 2D.
  - **Done, 2026-12-17.** On the wall clock, the baseline scenarios and the
    walks: plans 1 standing, 4–7 walking; `plan_us` p50 0.9–3.3 ms, max
    3.5 ms; the frontier scan p50 0.1–0.2 ms, p99 1.2 ms or less; request to
    made p50 0.9–5.6 s, p99 11–17 s, mostly the sweep waiting on its credit
    (underground p50 88 ms). A jump (? at frame 600, from three baseline
    scenarios, landing at sea): no sky-coloured hole from 3 to 600 frames
    after it. At start-up `standing-ground-3d` shows about 100 sky pixels on
    the skyline until frame 400–800, then closes; the others show none.
  - Seen and left with the water (owner: the water is a placeholder, its
    appearance a later deep dive): after the jump one 3D water node next to
    the viewer stays missing, and the 2D's sea shows through as a dark box
    (its samples land on the 2D standing as a probe).
- **Not planned, no current need** (from the overhaul): an invisible probe
  pass; coarse back to a probe for GPU memory; `fill` and `refine` extracted
  from `requestFromSamples` and `noteSamples` (check first that each seen item
  has one owner); the sweep moved into the Surveyor; whole-subgroup gating of
  the seen samples; a different tile grid or samples per tile.

### Noted for later (not being solved now)
- **Near water's cost, evaluated** (was h; owner, 2026-12-09: not a
  commitment to 60 fps; moved out of v0.2.16: the water is a placeholder
  whose appearance needs a deep dive first, this with it). At `coast.json` on the HD 620 the absorbance and
  translucent passes take 13.4 ms of 23.8. Water is drawn as translucent
  geometry through the moment-based OIT's two passes, not the
  single-layer water pass `render/deferred-pipeline` plans.
  - Measure where the time goes (fragments, overdraw, quads).
  - Options to measure, not to build yet: the single-layer water pass;
    water at reduced resolution; a nearer translucency limit for water
    than `kOitFar`; fewer, larger water quads. A short report with each
    option's cost and look, for the owner to choose.

### Out of scope
Sprinting and flight (arc 4); the generation off the frame thread (the
Dispenser); the sky and joining (v0.2.17); the spires from ridged
terracing (v0.2.15, noted).

### Acceptance criteria
Headless:
1. Build + `ctest` pass, Debug and Release, Clang, `-Werror`, zero
   warnings. No expensive checks in Debug.
2. **Hysteresis** (unit test): a viewpoint moved back and forth across
   any split boundary by less than the margin swaps nothing.
3. **The state table** (audit and unit tests): every state and
   transition the code has is in the table, and each transition in the
   table has a test; no transition outside it occurs, and no invalid
   state combination exists (the invariants: cheap ones as fatal checks
   in every build, whole-tree walks in tests).
4. **The draw rule** (unit tests): each catalogued case has a test, and
   passes; during a downgrade every point that was drawn stays drawn by
   the old or the new node, never neither, and never both once the swap
   is done; during an upgrade the same for every point in a candidate
   child (b6).
5. `gaps_check` passes; `walk.json` shows no gap pixel attributable to a
   swap (the gap telemetry while walking).

Display-required:
6. Debug stays playable.
7. The owner judges the motion on the HD 620: walking, turning and
   standing at the "beacon" viewpoints.

### Measurements
Recorded in `releases.md`: swaps per 100 units walked before and after;
the memory held during swaps; frame time while walking on the HD 620;
the recording and GPU cost per frame before and after each of GPU-driven
draws' steps (c);
the claim check and the transition-table audit (j).

## v0.2.17 — The moving sun
- Status: **CLOSED 2026-12-19** (criteria 1–3 pass; 4 judged by the
  owner: the moving sun looks good). This replaces the earlier v0.2.17
  plan, the sky and joining (owner, 2026-12-19). The choices and
  measurements are in `releases.md`.

### Scope
- **The moving sun** (`src/sun.h`; `render/shadows` for the sun as
  the one directional caster). The fixed light direction the renderer
  used since v0.1 becomes the sun's, set by the app each frame.
  - **World time:** seconds since the run began, or (`--fixed-clock`) the
    frame count at 60 a second. One clock for the terrain and the sun
    (one world per engine for now).
  - **The path,** in closed form from world time, so a frame's sun
    depends on the time alone: once round a circle on the sky each cycle,
    the sun's path at a latitude, tipped so its lowest point stands `low`
    above the northern horizon. It never sets and goes all the way round,
    east, south, west, north. Defaults: a 10-minute cycle, latitude 32.5°,
    `low` 5°, so it peaks 60° high over the south.
  - **Fixed,** it stands where the light always stood (about 60° high,
    south by a little west). Every scenario whose captures are compared
    fixes it, so no capture changes with time.
  - **Settings:** `render.sun` in a scenario (`mode` `"fixed"` or
    `"moving"`, `cycleMinutes`, `latitude`, `low`, each optional; unset,
    the sun moves). In the F3 Lighting tab: moving or fixed, the cycle,
    latitude and lowest point, and the sun's height and bearing. A change
    keeps the sun's place on its circle, so it doesn't jump.

### Out of scope
The sun's colour or strength changing with its height; the moon;
shadows (`render/shadows`).

### Acceptance criteria
Headless:
1. Build + `ctest` pass, Debug and Release, Clang, `-Werror`, zero
   warnings.
2. **The path** (unit tests): unit length; lowest 5° over the north and
   highest 60° over the south at the defaults; east before south before
   west; the same time gives the same direction; new settings don't move
   the sun; fixed, it never moves.
3. **Captures:** the terrain baseline (`tools/terrain_baseline.sh`) is
   identical to before the change.

Display-required:
4. The owner judges the moving sun.

## v0.2.18 — Operations: terrain inspectors and capture curation
- Status: **CLOSED 2026-12-20** (criteria 1–4 pass; 5 judged by the
  owner: the scene and captures good, the terrain tab good on the
  HD 620). The references are `baseline/captures-1`. The choices and
  measurements are in `releases.md`.
- **The aim** (owner, 2026-12-19): the reference captures exist to catch
  unexpected regressions in what the player sees, and are kept few,
  since they will grow again; the planner's state is readable live
  without adding telemetry cost.

### Scope
- **a. Capture curation** (`attic/test-scene.md`, decided
  2026-12-19).
  - **A 64³ test scene** (`scenarios/test-scene.json`), the whole chunk,
    every block type players see (not `probe`), in five districts: a
    gallery of the opaque blocks, a glass garden with water, a roofed
    lamp hall, noise hills, and a winding cave open through the chunk's
    south face (`scenarios/README.md`). "A microcosm of the game in its
    v0.2 state" (owner, 2026-12-20).
  - **Height variation, no workbench** (owner, 2026-12-20): the scene
    had flat ground and a box cave; hills of baked noise (fixed seed, not
    the engine's terrain generator, which is retuned often) and a cave of
    noisy blobs replace them. The workbench and the scripted placements
    capture are dropped: the captures are for rendering, and interaction
    has better tests when it needs them.
  - **At most ten stored lavapipe images**, each a lit view and one
    capture of one run (no stitching), each covering several features;
    seven are chosen (`scenarios/captures/`), three slots are spare. Intermediate buffers, developer
    overlays and `probe` are left out; they still run, unstored. The
    property comparisons (order invariance, the variant runs, merged
    against per-cell quads, the moved mesh) run at the stored views and
    don't count.
  - **A camera event** in scenario events, so one run can do the
    interactions at several places.
  - **References rebuilt, not stored** (GitHub's free-tier bandwidth): an
    annotated `baseline/captures-N` tag names the reference commit, its
    message the provenance (why it moved, the images that changed, the
    version, compiler and Mesa). `tools/capture_baseline.sh` builds the
    tag in Release in a worktree under `build-capture/` and runs the
    tag's own capture set into `build-capture/<tag>/`, rebuilding only if
    that is missing or the compiler or Mesa changed. The compared
    captures come from Release too. A rebaseline: the changed images
    reviewed, then a new tag.
- **b. Lightweight statistics in place of histograms**
  (`attic/stats.md`; owner, 2026-12-19: fixed now). The telemetry's
  log-linear histograms (`engine/telemetry`) don't meet the owner's
  original requirement: basic statistics (threshold counters, Welford's,
  EWMA, t-digest and the like) without the cost of bucketing samples for
  percentiles. Measured on `ocean-horizon`: 32 histograms of 99 metrics,
  10,292 buckets, 1,217 KiB for the registry, 44.3 µs a frame merging.
  The proposal decides what replaces them; the design entry, F1, the
  dumps and their readers follow it.
- **c. The terrain tab on F1** (owner, 2026-12-19).
  - **F1's tabs:** "GPU performance" renamed "render" (the headers are
    getting wide; `view.tabs` names follow), and a "terrain" tab, which
    also shows the `terrain.*` metrics already recorded (on no tab
    today).
  - **Memory, by tree and level:** column nodes per quadtree level, and
    cube nodes per cell size (1 to 16): count, record bytes, CPU mesh
    bytes and VRAM, the cube nodes' sub-cube meshes split fine and coarse,
    with the sub-cubes standing as probes. One line each for the tree's
    slabs and the Cartographer's key cache (roots keep no fields since
    v0.2.16). Worked out
    by walking the tree only while the tab is shown, at most twice a
    second.
  - **Cartographer requests:** time to run a `generate` call (not the
    wait, `terrain.request_to_made_us`). Today `worldgen.request.*`
    counts requests by kind (column, cube) and by node size, and times
    them by kind. Added: the time by size too, in the statistics b
    decides, and a count of requests answered "needs keys"; a reset on
    the tab.
  - **No hole count:** nothing cheap and noninvasive measures it (the
    seen samples see only drawn pixels; a test in the lighting pass is a
    shader cost; a count from the trees' states is 0 by the draw rule's
    invariants). The capture-based count of v0.2.16 j stays the way.
  - **Kept:** the `terrain.subcubes.*` gauges and their neighbours
    (switches, coarsenings, backoffs, probes seen) describe the current
    sub-cubes (`design/terrain-states.md`), not an older arrangement.

### Acceptance criteria
1. Build + `ctest` pass, Debug and Release, Clang, `-Werror`, zero
   warnings.
2. **The scene and captures** (a): `tools/headless_check.sh` passes
   with the new captures; `tools/capture_baseline.sh` builds
   `baseline/captures-1` and the comparison against it is identical.
3. **Statistics** (b): as `attic/stats.md` decides.
4. **The terrain tab** (c): a unit test checks the memory table against
   an independent walk of the trees; a headless run opens the tab by
   name.
5. The owner judges the captures (a) and the terrain tab on the HD 620
   (c).

### Out of scope
Moving the unit tests and the performance baseline off
`v0.1-scene.json` (once the new scene and its captures are settled,
owner 2026-12-19; v0.2.19); the GPU terrain captures
(`tools/terrain_baseline.sh`).

## v0.2.19 — Cleanup of arc 2
- Status: **CLOSED 2026-12-20** (criteria 1–4 pass; 4 measured by the
  owner on the HD 620). The choices and measurements are in
  `releases.md`.
- **The aim** (owner, 2026-12-20): no test coupled to a scene that
  changes for other reasons, so no later migration like this one. Planned
  for v0.2.18 by the owner but written out of its scope; moved here rather
  than reopening it (owner, 2026-12-20).
- **The split** (owner, 2026-12-20): a test or scenario that wants a
  realistic pocket of the game, a measurement or a view tolerant of
  content, uses `scenarios/test-scene.json`. It changes only at a
  reviewed `baseline/captures-N`. A test about one mechanism, material or
  characteristic gets a narrow scene of its own that nothing else edits:
  inline in the test when it is a few lines (`parseScenario` takes inline
  JSON), else in `tests/fixtures/*.json`, out of `scenarios/` so it isn't
  taken for a shipped scenario.

### Scope
- **a. To the test scene** (realistic):
  - `perf-1080p.json` (`--gpu-report` at 1920 × 1080 for 1,500 frames): a
    new performance baseline on the HD 620, not comparable with the
    v0.1.9 baseline's; `releases.md` records both, and the
    `baseline/captures-N` whose scene each baseline measured.
  - `views/all_views.json` (every screen and feature opened by name; not
    compared).
  - `measurements.cpp`: the bulk-fill report and `--time-meshers`'s
    "v0.1 scene" case become the test scene's, their numbers recorded
    fresh.
  - `testNoInterningAfterLoad` (`tests_states.cpp`): applies, meshes,
    raycasts and plans every tool in the test scene. Its aim, hard-coded
    at (16, 16, 15) today, comes from something that survives scene
    edits (a raycast down from above the scene, or a capture camera with
    a block in reach), not from a coordinate.
- **b. Tailored fixtures** (one mechanism each):
  - `testScenarioIncludeAndScene` (`tests_scenario.cpp`): `include`
    semantics and scene edits applied in order (later ones overwrite,
    rotations land), on inline fills and placements whose cells it
    checks (it keeps loading every shipped scenario).
    `headless/xghost.json`, used by nothing else, is deleted, and its
    exception in `scenarios/README.md` with it.
  - `testPinnedDigests` (`tests_states.cpp`): a small frozen fill inline,
    its digest pinned anew.
  - `testFrameBitsFromMasks` (`tests_meshing.cpp`): glass shapes only,
    beside the blob with holes it has: inner corners, colours touching,
    glass against opaque blocks.
  - `testBulkFill` (`tests_representation.cpp`): a fill sequence that
    leaves known dead entries, so the palette's size is checked exactly.
  - `soak-short.json` (the mesh pool soak in `headless_check.sh` and its
    upload-over-budget fault): a fixed scene of its own, sized so 100
    copies of its mesh still churn 1 MiB pool buffers as the v0.1 scene's
    did; the soak's criterion unchanged (`latency_fit_frames` max ≤ 1,
    no allocations).
  - `one-frame.json` (the missing-validation-layer test in ctest and
    `headless_check.sh`, and the timeline-wait fault): an empty world or
    one block, inline.
- **c. `v0.1-scene.json` deleted** once nothing uses it (owner,
  2026-12-20; git keeps it), and the references to it updated: the chunk
  world's missing-`camera.pos` error (`scenario.cpp`), its comment
  (`scenario.h`), `scene.h`'s header comment, `scenarios/README.md` and
  `context/engine-overview.md`.

### Acceptance criteria
1. Build + `ctest` pass, Debug and Release, Clang, `-Werror`, zero
   warnings.
2. Nothing in the tree includes or loads `v0.1-scene.json` (outside
   `attic/`, `releases.md` and this file's history), and no test in b
   reads `test-scene.json`.
3. `tools/headless_check.sh` passes, Debug and Release (the soak
   included); the stored captures are identical to `baseline/captures-1`
   (`tools/capture_baseline.sh`, `tools/compare_captures.sh`).
4. A new `perf-1080p` baseline measured on the HD 620 by the owner, and
   `--time-meshers` run, both recorded in `releases.md`.

### Out of scope
The GPU terrain captures (`tools/terrain_baseline.sh`); new captures in
the three spare slots.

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
  the octree v0.2.11–v0.2.17 established.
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
