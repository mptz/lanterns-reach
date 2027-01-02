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
6. **Every release ends healthy:** playable, the automated suite (ctest,
   Release and Debug) green, and the terrain references accounted for:
   what moved and why, or nothing (see "Closing a release" below; the
   lavapipe headless check is an arc's, not every release's).
7. **Measurements are deliverables:** a release that can first measure an
   open number records it in `releases.md`, naming the machine it was
   measured on (`engine/reference-hardware`).
8. **Detail just in time:** only the next one or two releases are fully
   specified; the rest are one line (claim and slugs) and are detailed when
   the release before them starts building. The same holds for the design
   docs: each arc's preparation reviews the entries the arc builds against
   the code, and decides only what the arc builds; detail for later arcs
   stays direction, and may change or go when its time comes.

**Closing a release.** A point release and an arc close differently:
- **A point release:** ctest in Release and Debug; the terrain baselines
  and walk and jump on the GPU (`tools/terrain_baseline.sh`, on the
  reference laptop's own GPU), with what moved and why, or nothing; the
  release notes, the version's status here and `project(... VERSION)` in
  `CMakeLists.txt`; the tag, with the owner's say-so. The stored captures
  only if the release changes what the test scene shows (textures, the
  meshers, lighting), and then by agreement: a capture run to see whether
  they moved, and if they did, the owner's review and a new
  `baseline/captures-N`.
- **An arc:** the same, plus the headless check on lavapipe in Release and
  in Debug (`tools/headless_check.sh`, one at a time: they share an Xvfb
  display), and the stored captures reviewed by the owner and re-tagged
  (`BUILD.md`, "Headless checks").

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
- **Terra's generator** (`terra`, `terra_toy` until 2026-12-31, behind the
  Cartographer API, with stub keys): **no longer a stand-in** (owner,
  2026-12-31): it is the real generator, evolving, rather than a toy v0.3
  replaces. Since v0.2.16 d it samples one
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
- **Synchronous height estimates** (`TerrainSource::heightAt`, the worker
  marker's one named exception, `worker::HeightEstimate`): the Surveyor's
  inside its turn, and where the player stands; no expiry set. (Expired in
  arc 4: sampled regeneration single-threaded, v0.2.31; replanning on the
  frame thread, v0.2.32.)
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

**Arc 4 — Concurrency** (v0.2.30–v0.2.36, closed 2026-12-28), real
workers, parallelising step by step. The full specifications and the
roadmap's arc 4 entries are history in `attic/versions-v0.2-arc4.md`; what
later releases keep is in the design docs.

| Version | Delivered |
|---|---|
| v0.2.30 | preparation: arc 4's designs reviewed against the code, the eventcount's TLA+ model, the frame baseline measured |
| v0.2.31 | free-running workers by default: the eventcount, the build registering and workers pulling, an install budget, ThreadSanitizer; lockstep as the one-worker pool (`--lockstep`) |
| v0.2.32 | the Surveyor off the frame thread: its turn a mail actor on the Dispenser's urgent worker, the frame taking the last output; pool workers at nice 5 |
| v0.2.33 | fullscreen (`window.fullscreen`, `--fullscreen`, `--fullscreen-mode`, F11); concurrent meshing dropped |
| v0.2.34 | fly speed (F3's movement tab); priorities and ageing dropped; `madeForDraw` |
| v0.2.35 | the workers' duty cycles; the sweep filling spare workers in place of its credit |
| v0.2.36 | cleanup: names, options, dead code, limits that scale with the workers, lockstep audited again, the end-of-arc headless check |

**Arc 5 — A worldgen increment** (v0.2.40–): once
there is concurrency (arc 4) and before simulation and Vicinities (arcs 6
and 7). It will include texture updates and stone and other variations on
the surface. Designed as it goes, release by release (it is driven by how
the world looks rather than planned ahead): v0.2.40 takes the textures to
12×12 (detailed below), then grass and a few others. It goes before the
Vicinity's chunk actors so that the terrain they take over from leaf nodes
is the richer one. Still open: whether the terrain tests move onto a
synthetic source (raised at v0.2.26), decided when a worldgen change first
moves the scenes they search seeds for (generation is most of their time).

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

## v0.2.40 — 12×12 textures
- Status: **CLOSED 2026-12-28** (tagged `v0.2.40`; notes in `releases.md`). Arc 5 is designed as it goes,
  release by release (aesthetic work rather than systems engineering); this
  first release only changes the texture size, so the world renders at
  12×12 before the textures themselves are reworked (grass's sides first,
  with edge matching, in the next).

### Built
- **a.** Textures sized by `kTextureSize` throughout; the mip chain's odd
  sides an area average (12 → 6 → 3 → 1: the 3 → 1 step averages all nine
  texels), so the far surfaces' colour, the 1×1 level, stays the face's
  mean. Nothing moved at 16.
- **b.** Every texture regenerated at 12×12 by `tools/gen_block_texture.py`
  (its recipes scale with the size; at 16 they reproduce the old textures
  exactly; gravel's pebbles keep their size); icons the same 48 points.
  The terrain's digests are unchanged; every textured capture differs.

- **c.** The world looked at on the HD 620 (fine for this step); the
  stored captures rebaselined after review (`baseline/captures-2`).

---

## v0.2.41 — Grasses, soils and stone
- Status: **CLOSED 2026-12-29** (tagged `v0.2.41`; notes in `releases.md`). Procedural assets organised
  by material family (`tools/textures/`: shared code, then a generator per
  family, each documenting its blocks), the families in their own
  directories under `assets/blocks/`.

### Built
- **Grass:** eight kinds of ground cover (`grass_meadow`, the default,
  `grass_sward`, `_prairie`, `_steppe`, `_savanna`, `_desert`, `_tundra`,
  `_moor`), each block grass through (symmetry `column`): a speckled top
  and bottom, sides of vertical streaks matched at top and bottom and
  staggered side to side. Their conditions, the catalogue's grasses they
  stand for and their looks are in `tools/textures/grass.py`.
- **Soils:** five topsoils (`soil_loam`, the default, `soil_black_earth`,
  `soil_podzol`, `soil_peat`, `soil_desert`) and five subsoils
  (`subsoil_clay`, `_laterite`, `_rust`, `_gley`, `_caliche`), with their
  profiles, in `tools/textures/soil.py`; soils that follow the rock or a
  locality are for chunk palettes. `dirt` is `soil_loam`.
- **Stone:** eight appearance superclasses for the worldgen palette
  (`stone_white`, `_cream`, `_tan`, `_red`, `stone_grey`, the default,
  `_charcoal`, `_olive`, `_rose`), the coarse-LOD stand-ins for the
  specific rocks to come (`geology/no-generic-stone`), with the rocks each
  stands for in `tools/textures/stone.py`; `stone` is `stone_grey`. Rock
  is independent of present climate (`geology/generation-sketch`); the
  geology fields that choose it come later in the arc.
- **Gravel, sand and clay:** gravel follows the rock (one per stone
  superclass, `gravel_white` … `gravel_rose`, and `gravel_mixed`, the
  default, `gravel` before, for rivers and shingle; pebbles crossing edges,
  `matched` nsew); sand follows the minerals that survive (`sand_quartz`,
  the default, `_red`, `_grey`, `_black`, `_carbonate`); clay follows
  weathering (`clay_red`, `_kaolin`, `_grey`), each family's generator
  documenting why (`tools/textures/gravel.py`, `sand.py`, `clay.py`).
  The global palette's natural materials: 43 (8 grasses, 10 soils, 8
  stones, 9 gravels, 5 sands, 3 clays), with water about 49; rarer kinds
  are for chunk palettes.
- **The loader** reads subdirectories; the layer budget is 2048
  (`render/block-textures`).
- **References moved and accepted (2026-12-29):** the trees' digests
  unchanged; the meshes' and the captures moved with the grass and soil
  blocks. Walk `trees 73832304eeb7e83e meshes 83a79e3d01ad9178`, jump
  `trees b0accc0c68d96941 meshes 1038ff0376e3d306`; two runs repeat.

- **References moved and accepted at the close (2026-12-29):** the trees'
  digests unchanged; walk `trees 73832304eeb7e83e meshes 746b668e3c06987e`,
  jump `trees b0accc0c68d96941 meshes ecba8315c1fdc461`; the stored
  captures `baseline/captures-3`.

## v0.2.42 — Stony peaks and cliffs
- Status: **CLOSED 2026-12-31** (tagged `v0.2.42`; notes in `releases.md`;
  design in `design/crust.md`). Built from 2026-12-29. Soil thickness by slope and
  elevation, so steep ground and the highest peaks are bare stone, the 2D
  matching the 3D; normals and a depth-along-the-normal field in worldgen
  over the 2D surface; less 3D sampling from it. The design, its decisions
  and its stages: `attic/surface-fields.md` (its design in `design/crust.md`). No scree in this release.
  The crust measured along the normal, one depth with the soil (C2);
  natural openings where steep ground thins it (O2) as stage f if it fits.
  Reopened 2026-12-30: the crust's 3D information, options side by side
  (the built face rule, the bitmask sweep, a bounded crust field, the
  diffusion kernel); the owner's direction the bounded crust field (stage
  g, before f), once the rewritten proposal is reviewed.
- **a. The caves' safe band (built):** the caves sampled only where they
  can cut (at least `terra::safeDepth`, about 20 units, under the
  surface); digests identical; a chunk across the ground 26% faster.
- **b. The surface fields (built):** `surface`'s gradient in every node's
  fields; the 2D's normals from worldgen (`ColumnTop::slopeX`) in place of
  both 2D meshers' own differences; digests and captures identical.
- **c. Layering and the crust (built):** soil by slope (30° to 40°) and
  the stone line (3,000 ± 300 by a new `stoneLine` field), grass, loam,
  `subsoil_clay`, stone, along the normal, with the crust; the 2D by the
  same rule; a face beside a cell within 1 column (4 from e′). References moved with it and repeat.
- **d. Whole-node decisions: dropped** (measured: stage a had taken their
  saving). In their place **the run fill (built):** the cells layer by
  layer in the Brick's own order, per-column data gathered first (the face
  rule's neighbours too); identical digests; the content pass halved.
- **e. Natural terrain normals from worldgen (built):** the coarse 3D's
  surface from the surface fields, cave walls from the density's gradient
  over the apron, water flat; the mesher no longer computes them
  (`slope::Field` kept for edits). Meshes and captures moved and repeat.
- **e′. The wider 2D apron (built):** 5 samples for the 2D grids, 2 kept
  for the caves; the face rule reaches 4 columns at full detail (from 1);
  its faces gathered nearest first, so no time measured against before.
  Meshes moved and repeat, captures identical.
- **g1. Layers and slope bands (built):** soil, subsoil and gravel, each
  its own thickness and slope band (25° to 47° in all), grass on the
  soil's top cell, bare stone past every band; `gravel_grey` on land,
  under the sea and in the hotbar (the v0.2.41 note); the 2D's sides
  show the profile; `terrain.layers`. Trees unchanged, meshes and
  captures moved and repeat.
- **g2. Tier 2 (built):** each cell's block from the surface point
  nearest it (anisotropic, `terrain.taper`) and that point's normal and
  soil, so cliff faces are bare and lips pinch out, in place of the face
  rule; scree at the feet of steep ground (`terrain.scree`). Trees
  unchanged, meshes and captures moved and repeat.
- **g3. The crust replaces the bias (built):** the crust's strength from
  the distance to the nearest surface and the blended normal's steepness
  with openness (`erosion`), so on steep, rugged ground caves come within
  about 2 units of the surface (O2; no mouths: entrances to be carved
  deliberately later, O3); the safe band per column; sea floors sealed; the caves'
  abundance (`terrain.caveAbundance`). Block selection takes the blended
  normal too. Trees unchanged, meshes and captures moved and repeat;
  about a third slower across the ground, accepted.
- **g4. Presence and edge noise: skipped** (owner): the slope-based
  layers look good without it; noise fields saved for stone types.

---

## v0.2.43 — Rock in play
- Status: **CLOSED 2026-12-31** (tagged `v0.2.43`; notes in `releases.md`). The eight stone superclasses
  and their gravels placed by geology: whole ridges of one rock, sharp
  contacts, the same at every level of detail; the soil and grass layers
  as in v0.2.42.
- **Claim:** rock chosen per cell from slow fields on a coarse lattice
  agrees across nodes and levels while showing all eight superclasses at
  measurable shares. Falsified by rock differing between a node and its
  neighbour or its children at the same place, or a superclass absent.
- **Builds on:** v0.2.42; `geology/rock-selection`,
  `geology/generation-sketch`, `worldgen/noise-fields` (sample spacing and
  interpolation), `worldgen/soil-layers`, `worldgen/crust-levels-of-detail`.
- **Scope (build choices):**
  - a lattice sampler: a field sampled at world-aligned points of its own
    spacing (64 units to start) and interpolated trilinearly per cell; the
    seed keys covering a box's lattice points; shared among a request's
    boxes, not stored;
  - the geology fields: one or two slow 3D fields (8,192 units and longer
    to start, the far tier) and the cover's base, a slow 2D elevation of
    its own (warped, higher in mountain belts), independent of the
    terrain's surface, so the layers intersect the surface;
  - the scores and the selection (`geology/rock-selection`), offsets as
    named placeholders;
  - stone cells by rock; the gravel layer and scree by the rock beneath,
    the sea floor's gravel `gravel_mixed`; the 2D's tops and sides by the
    rock at the surface point; all eight `stone_*` and `gravel_*` (and
    `gravel_mixed`) in the worldgen palette.
- **Stand-ins:** the superclasses stand in for specific rocks (until the
  rock list, `geology/rock-blocks`).
- **Out of scope:** rock-specific landforms; strata, folds, intrusions,
  veins and ores; soils by parent rock (soil and subsoil unchanged).
- **Acceptance:** ctest Release and Debug; a test that rock agrees across
  neighbouring nodes and between levels at the same place; the terrain
  baselines' trees unchanged, meshes moved and repeating; the owner's
  look for variety.
- **Measurements:** each superclass's share of the surface and of cave
  walls; the typical size of a one-rock region; how often a tall ridge
  shows a contact; the cost per chunk and per column node.

### Built
- **a.** The geology fields sampled and carried, not read: digests
  identical to v0.2.42.
- **b.** The rock: all four inputs on the lattice (spacing four times the
  node's, 64 to 2,048), `Geology` (terrain.cpp) deciding each lattice
  cell once where its corners agree; stone, the gravel layer and scree by
  rock, the sea floor's gravel `gravel_mixed`; the 2D's tops and sides by
  the rock at their surface points; all eight stones and gravels and
  `gravel_mixed` in the worldgen palette; `rockAt` for tests. Placeholders
  set by the shares measured: the cover's base 150 ± 2,500 (its noise)
  + 4,000 in the belts; charcoal's offset −0.2, grey's +0.2, rose's −0.25
  (tuned with the owner: grey above 10% at the surface, the other basement
  rocks held, the cover's carbonates and sandstone a little less). Found on the way: the 2D
  lattice grids' apron is the 2D's (5), so their blocks are cut from their
  own origin (a fatal check now that a node's geology grids share one
  lattice); the lattice at the node's own spacing above 64 made coarse
  nodes slow (roots 17 → 36–51 ms, 2^13 cubes 10 → 35–71), so four times
  it.
- **Measured** (the composition test, over column nodes of 2^12 across
  ±2^17): rock agrees at 524 points across nodes and levels; shares at the
  surface (land) and in the deep: grey 10.7%/28.6%, white 13.2%/6.8%,
  cream 24.1%/10.9%, tan 24.5%/11.6%, red 14.8%/6.8%, charcoal
  6.2%/23.3%, olive 3.8%/3.4%, rose 2.8%/8.6% (basement about 23.5% of
  the land surface; Earth's about a quarter); a run of one rock along the
  surface 3,382 units on average; 57 of 78 nodes with over 1,000 units of
  relief show a contact. Time: underground 8 chunks 365–383 → 410–417 ms
  (each stone cell's rock), the rest within noise of v0.2.42.
- **Checked:** ctest 41/41 Release and Debug; trees unchanged; meshes and
  captures moved (each view's rock: the mountains and underground red, the
  far field tan, whole views one rock) and repeat (walk `trees
  73832304eeb7e83e meshes 1fa33a049b002983`, jump `trees b0accc0c68d96941 meshes 9845abdc8d5dca9a`).

---

## v0.2.44 — Specific rocks
- Status: **CLOSED 2026-12-31** (tagged `v0.2.44`; notes in `releases.md`). The superclasses
  resolve into the specific rocks up close: a volcanic tier, shale in the
  cover, and each chunk's few rocks chosen with no cutoffs at chunk faces.
  The rocks' blocks and textures are built (`tools/textures/rock.py`,
  38 raw rocks; bedded and foliated rocks `column` blocks whose sides match
  east–west, the `ew` set added for them).
- **Claim:** a specific rock per cell, chosen within its superclass from
  each chunk's set, agrees across chunk faces and between 2× and 1×, keeps
  most chunks to a few rocks and costs little. Falsified by a rock
  differing across a face at the same place, a 1× chunk showing a rock its
  2× parent lacks, or the cost underground rising by more than a few
  percent.
- **Builds on:** v0.2.43; `geology/rock-selection` (the volcanic tier,
  realism bounded by cost), `geology/rock-superclasses`,
  `proposals/chunk-variety.md` ("Rocks"), `worldgen/noise-fields`.
- **Stages:**
  - **a. The volcanic tier:** its base, an elevation of its own (far
    above the terrain outside provinces, below the surface inside them);
    the provinces: arcs from the belts' weight, rifts and hotspots from a
    new slow 2D field on the lattice; a third score table (basalt
    charcoal, andesite grey, rhyolite red, tuff cream, pumice white,
    trachyte rose). Shares re-measured.
  - **b. Shale in the cover** (gap 1): grey competes in the cover's
    clastic branch, from tan and red. Shares re-measured, tuned with the
    owner as in v0.2.43.
  - **c. Specific rocks:** the 38 rocks as worldgen materials (gravels
    stay per superclass; bedded rocks placed with their axis vertical);
    the candidates per tier and superclass; each rock's preference
    (belt, setting, composition, height above the cover's base, province,
    metamorphic grade) and one new slow 3D variety field (1,000 units to
    start); each chunk's set
    (top 2 per tier and superclass at its centre; 1× within its 2×
    parent's), the corners' intersections, presence and its penalty, the
    base members' floor; (superclass, rock) decided together per lattice
    cell. 1× and 2×; 4× and coarser keep the superclasses.
  - **d. Measure and look:** each rock's share within its superclass;
    rocks per chunk; how often the fallback is used; chunks over 256
    entries; the cost per chunk and per column node; the contacts on the
    GPU with the owner (staircases along the chunk grid).
- **Stand-ins:** kimberlite, carbonatite and chert not placed (features,
  with the minerals work); bedded rocks horizontal (no dip field); the
  preferences' weights, the penalty, *k* and the variety field's
  wavelength placeholders, set by what is measured.
- **Out of scope:** trees and brush in chunk sets (the proposal's other
  half, when vegetation comes); rock-specific landforms (cones, domes,
  towers); strata, folds, dips, intrusions, veins and ores; soils by parent
  rock; cracked, polished and brick variants.
- **Acceptance:** ctest Release and Debug; tests that rock agrees across
  chunk faces and between levels, that a 1× chunk's rocks are within its
  parent's set, and that the corners' lists are within every adjacent
  chunk's set; the terrain baselines' trees unchanged, meshes moved and
  repeating; the owner's look.

### Built
- **Before a:** the 38 rocks' block definitions (unplaced) moved the meshes'
  digests only, by renumbering (trees and captures identical; repeat):
  walk `meshes a4c62dfa02c560f9`, jump `adc72c714f06c1df`.
- **a. The volcanic tier (built):** `volcanic`, a 2D field on the
  lattice's columns (16,384 and 8,192); each column's province
  (`terra::volcanicAt`): rifts and hotspots where the field rises from 0.75
  to 1.05, arcs on the belts' flanks (4b(1 − b)) where it falls from 0.1 to
  −0.15; the tier's base −400 + 1,200 (1 − p)/p, capped above any terrain;
  a third score table (basalt charcoal, andesite grey, rhyolite red, tuff
  cream, pumice white, trachyte rose) with a `rift` input. A lattice cell
  is decided once only where its corners agree on tier and rock (one
  colour can come from two tiers). Measured: the land surface basement
  21.0%, cover 66.5%, volcanic 12.5% (within it charcoal 60.6%, grey
  19.4%, cream 6.5%, rose 6.5%, red 5.0%, white 2.0%); superclass shares
  at the surface grey 11.6%, white 12.3%, cream 21.5%, tan 22.1%, red
  14.1%, charcoal 12.9%, olive 2.6%, rose 3.0%; cost
  within noise (underground 8 chunks 421–423 ms, 417 before). Trees
  unchanged, meshes moved and repeat (walk `trees 73832304eeb7e83e meshes
  edde00274d889c60`, jump `trees b0accc0c68d96941 meshes
  426c10e4cc6229ba`); captures: small patches in ocean-horizon and
  standing-mountains only.
- **b. Shale in the cover (built):** grey competes in the cover's clastic
  branch where the setting field is high (red where it is low, tan
  between; offset −0.3). Measured at the surface (land): grey 11.6% →
  21.0%, tan 22.1% → 13.9%, cream 21.5% → 20.2%, red 14.1% (unchanged:
  red and grey sit at opposite ends of the setting field), the rest
  unchanged; in the deep grey 33.9%. Cost unchanged (one more score).
  Trees unchanged, meshes moved and repeat (walk `trees 73832304eeb7e83e
  meshes 3a41541423851d18`, jump `trees b0accc0c68d96941 meshes
  dd8806c50a75f73c`); captures: standing-ground-3d's cliff grey (tan
  before), small patches in ocean-horizon.
- **b′. Longer superclass wavelengths (built; owner: mountains read as a
  patchwork):** measured first: above 1,000 units along the surface, 1,623
  contacts within a tier against 715 between tiers, so the patchwork was
  the 3D fields' own variation, not the volcanic tier. The 3D geology
  fields from 16,384 and 8,192 to 32,768 and 16,384: contacts within a
  tier 902, a run of one rock above 1,000 units 2,605 → 3,719 (3,811
  along all of the surface, 2,692 before). Offsets retuned to hold the
  shares and lift the rarest (owner: too rare): white −0.6 → −0.45, grey
  in the cover −0.3 → −0.35, olive −1.0 → −0.6, rose −0.25 → −0.1. At the
  surface grey 23.9%, white 9.8%, cream 16.3%, tan 19.3%, red 12.3%,
  charcoal 10.7%, olive 3.7%, rose 4.0%; within the volcanic tier tuff
  1.7% and pumice 0.2% (fewer high-setting patches sampled). The test
  reports the contacts above 1,000 units by kind. Trees unchanged, meshes
  moved and repeat (walk `trees 73832304eeb7e83e meshes
  e3fe7aba8c3ab554`, jump `trees b0accc0c68d96941 meshes
  5cc114eccd6ba129`).
- **b″. Tuff and pumice lifted (built; owner):** within the volcanic tier
  tuff (ash sheets, most in arcs) 1.7% → 7.9%, its composition term
  dropped and its offset −0.4 → 0.3; pumice 0.2% → 0.7% (offset −1.2 →
  −0.95); rhyolite held (7.1% → 7.8%, offset −0.3 → −0.25); andesite
  18.7% → 14.4%, basalt 63.7% → 60.9%, trachyte 8.6% → 8.3%. Superclass
  shares at the surface within 0.5 points of b′. Trees unchanged, meshes
  moved and repeat (walk `trees 73832304eeb7e83e meshes
  f4cc1eaa86bceecd`, jump `trees b0accc0c68d96941 meshes
  55d8552c00548f52`).
- **c. Specific rocks (built):** 35 rocks as worldgen materials 27–61
  (`terra::Member`, in groups by tier and superclass, base first); each
  rock's preference linear in belt, setting, composition, rift, grade
  (depth below the cover's base over 4,000, clamped at the lattice's
  points) and `variety` (a 3D lattice field, 1,024 far and 512 near,
  sampled for cube nodes at 1× and 2× only), scaled within its group to a
  spread of 2; each chunk's set (the top 2 of each group at its centre; a
  1× chunk's within its 2× parent's), the corners' intersections,
  presence trilinear over the chunk, a penalty of 10 × (1 − presence),
  the base member's floor 0.25 (penalty × floor above the spread, so a
  member with no presence never wins and faces agree); (tier, superclass,
  rock) decided together per lattice cell. 1× and 2×; coarser levels
  the superclasses (the downsample test compares by superclass). Measured
  (578 1× chunks, at the surface and 300 below it): faces agree at 5,202
  points, sets within parents, corners within sets; 1.24 rocks a chunk
  (449 with one, 120 two, 9 three), 2 fall back, none wider than 8 bits;
  within superclass (placeholders): grey basement granite 25%,
  granodiorite 30%, diorite 8%, schist 4%, gneiss 34% (slate and phyllite
  not sampled: they need the belts' cores); gabbro 62%, amphibolite 38%;
  serpentinite 38%, peridotite 44%, greenstone 18%; pink, orange granite,
  syenite 36/38/27%; limestone 66%, dolostone 34%; sandstone 69%, arkose
  11%, conglomerate 1%, siltstone 19%; red sandstone 53%, red mudstone
  47%; basalt 92%, obsidian 8%; marble 100% (2 chunks sampled). Cost
  within noise (underground 8 chunks 402–423 ms). Trees unchanged, meshes
  moved and repeat (walk `trees 73832304eeb7e83e meshes
  ef6c56a0ce432319`, jump `trees b0accc0c68d96941 meshes
  d701cb3d005d9fe3`); captures: near rock in its textures (standing-
  mountains' foreground arkose and sandstone; underground).
- **d. Measured and looked at (built):** the owner's look on the GPU: no
  staircases along the chunk grid. A targeted sample in the belts' cores
  (the highest belt weight in each column node of 2^12 over ±2^17, where
  at least 0.9: 28 sites, 1× chunks 40 to 2,000 below the surface) found
  the belts' basement all white and olive: their scores' belt terms beat
  grey and charcoal everywhere there. White and olive now also read the
  setting field in the belts (white belt 1.5, setting +1; olive belt 1.0,
  setting −1, offset −0.7), and gneiss the belt too (belt 0.5, grade 2,
  offset −1.1; schist −0.7): the cores show slate 459, phyllite 3,584,
  schist 3,375, gneiss 6,354, marble 9,319, quartzite 1,433, amphibolite
  2,048, peridotite 16,318, greenstone 5,925, serpentinite 3,260 points.
  Shares at the land surface grey 24.2%, white 9.6%, cream 17.1%, tan
  19.3%, red 12.3%, charcoal 10.3%, olive 3.1%, rose 3.9%. 1.24 rocks a
  chunk, 2 of 578 fall back, none wider than 8 bits. Cost within noise
  (underground 8 chunks 429–430 ms). Trees unchanged, meshes moved and
  repeat (walk `trees 73832304eeb7e83e meshes dfde175ac17962c0`, jump
  `trees b0accc0c68d96941 meshes 26a0f6ba31e4d39f`); captures: a few
  pixels in ocean-horizon. `world.generator` "toy" became "terra"
  (owner). Seen once: `seen_check` failed in Release while the Debug
  build compiled beside it, then passed four times alone and in a full
  run; noted, not chased.

---

## v0.2.45 — Voxel ambient occlusion
- Status: **CLOSED 2026-12-31** (tagged `v0.2.45`; notes in `releases.md`). Corner AO computed per
  fragment from per-node occupancy bits (`render/voxel-ao`), so worldgen's
  shapes read better under alpha-quality lighting without baking AO into
  meshes. Poles and temperature follow in v0.2.46 (`proposals/poles.md`).
- **Claim:** per-fragment voxel AO equals per-vertex baked AO on every cell,
  merged quads included, and is continuous across node borders at 1× and
  2×, for a small cost. Falsified by a cell whose AO differs from the
  reference, a seam at a border between nodes of one size, or frame time
  on the HD 620 rising by more than about a millisecond.
- **Builds on:** v0.2.44; `render/voxel-ao`, `render/gbuffer-layout`
  (GB0's material AO), `world/chunk-meshing`, `render/gpu-driven` (draw
  items).
- **Scope (build choices):**
  - occupancy bits per drawn 3D node at 1× and 2× and per chunk-world mesh,
    built with the mesh, freed with it; their address in the draw item;
  - a GPU table by node box for neighbours' bits at borders (missing or
    another size: empty);
  - the corner AO in the G-buffer pass (shared GLSL and C++), written to
    GB0's alpha; faded out with distance before the 4× band;
  - the lighting pass: ambient × AO, direct diffuse × mix(1, AO,
    strength), the strength a runtime setting (0.5 to start);
  - an F-key or dev-UI toggle for AO, for comparing by eye.
- **Stand-ins:** the strength's 0.5 (toward 0 as sky light and shadows
  improve); the fade distances (placeholders).
- **Out of scope:** AO beyond one cell, sky visibility and screen-space AO;
  AO on coarser nodes and the 2D surface; the occupancy clipmap (a later
  option, `render/voxel-ao`).
- **Acceptance:** ctest Release and Debug; the AO test against a per-vertex
  reference (merged quads, node borders); the terrain baselines' trees and
  meshes unchanged (AO is in shading only), captures moved and repeating;
  the stored captures moved (the test scene is lit), so a capture run and
  the owner's review of the images and a new `baseline/captures-N`; the
  owner's look on the GPU.
- **Measurements:** frame time on the HD 620 with AO on and off (walk and
  jump); the occupancy's memory at a typical view.

### Built
- **Voxel AO (built; the owner reviewed the captures: `baseline/captures-4`):**
  - **As built, not as planned:** a mask byte per cell of each opaque quad
    (which of the 8 cells around the one it faces occlude), made with the
    mesh, in place of per-fragment occupancy bits: the bits, read 3 to 8
    times a fragment, cost about 2 ms on the HD 620 (the G-buffer pass 4.9
    → 7.0–8.6 ms at 1280×720); the masks, one load a fragment (none on an
    unoccluded quad), 0.5–1.1 ms. Cells across a node's faces from the
    Cartographer (`shellSolidity`, the neighbour's own rule), so no GPU
    table of neighbours. A bug on the way: the G-buffer pass's push had no
    item table address (0), which crashed lavapipe in `seen_check`.
  - **Shading:** GB0's alpha; ambient × AO, direct diffuse × mix(1, AO,
    0.9) (the owner's after a look: 0.5 was subtle); faded out 320 → 448
    units; `render.ao`, `--no-ao`, and the tuning screen's checkbox and
    slider.
  - **Checked:** ctest 41/41 Release and Debug; the fragment's AO equals
    each cell's corner AO from the world's cells at 17,904 points on a
    greedy mesh; the shell agrees with the neighbours' own cells at
    304,224 cells (faces, edges, corners; 1× and 2×); the terrain
    baselines' and walk/jump digests unchanged (AO is shading only); the
    terrain captures moved and repeat; the headless check (Release) passes,
    and the stored captures moved (all seven), reviewed by the owner and
    re-tagged `baseline/captures-4`.
- **Closed with a doc pass:** the rendering and lighting docs brought up to
  date with voxel AO (`render/voxel-ao` as built, the G-buffer layout, the
  lighting pass, the glossary). There was no lighting proposal to retire:
  the design went straight into `render/voxel-ao`.
  - **Measured** (`--gpu-report`, HD 620, 1280×720, AO on / off): the
    G-buffer pass standing-ground-3d 5.4–5.7 / 4.9–5.0 ms, underground
    8.3 / 7.2, standing-mountains 7.6 / 6.9.

---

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
  (`core/worldgen-integer-domain`); growing Terra's generator (the toy
  generator of v0.2, the real one since 2026-12-31) behind the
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
