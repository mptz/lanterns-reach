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
  `RELEASES.md` at the repo root (the per-release choices, results and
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
  accepted as is, or the criterion changed), and recorded in `RELEASES.md`.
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
  and differences that pass are listed in `RELEASES.md`, not investigated.
  Criteria of closed releases keep their wording (they were checked
  exactly). Comparisons that hold a property rather than catch change
  (order invariance at 1/255, the variant runs exactly, for determinism)
  keep their own tolerances. When a capture fails the check,
  investigate the cause far enough to say what it is and whether it shows,
  and record it in `RELEASES.md`; if it is the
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
   open number records it in `RELEASES.md`, naming the machine it was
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
    `RELEASES.md`.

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

The roadmap was renumbered into arcs on 2026-11-29. `RELEASES.md` and git
history use the old numbers: old v0.2.8–.11 are now .11–.14; old .12, .13
are .21, .22; old .14 is split into .17 (terrain) and .25 (goals); old
.15, .16 keep their numbers; old .17, .18 are .23, .24; old .19–.22 are
.31–.34; old .23–.26 are .41–.44; old .27–.30 are .51–.54; the final
review is .70 (arc 7, coarse blocks, added later the same day). Later
still, v0.2.12 was split in two, so arc 2's .13–.18 became .14–.19.

**Arc 1 — The chunk payload** (v0.2.0–v0.2.8, closed),
single-threaded; v0.2.0's groundwork was its preparation:
- **v0.2.0 Groundwork** (code done; below).
- **v0.2.1 One chunk:** chunk data as a full-detail Brick in the palette
  representation at one width; the v0.1 world placed in chunk (0,0,0). *Claim: v0.1 captures are
  identical with the world in a chunk.* (Detailed below.)
- **v0.2.2 Uniform, palette widths and the digest:** the representation
  pointer behind the chunk's interface, uniform, every storage width,
  promotion, growth, the reverse lookup and explicit compaction. *Claim: a change of representation or width is
  invisible to probes, digests and meshes.* `world/brick`,
  `world/chunk-representation`, `data/content-digest`. (Detailed below.)
- **v0.2.3 Greedy meshing per representation:** bitmask, `thread_local`
  working state, append-only output, whole-chunk remesh. *Claim: it covers
  the same faces as per-cell meshing.* `world/chunk-meshing`. (Detailed
  below.)
- **v0.2.4 Block definitions with ULIDs, and state hashes:** a ULID in
  every block definition, declared variant properties with closed domains
  (orientation formalised among them) and a per-definition state cap,
  state hashes (128-bit content hashes of the definition ULID and canonical
  property values), ids written as 26-character Crockford base32 with
  round-trip tests, the interned state table, and palette entries switching
  from `BlockState` to 32-bit state ids interned from state hashes, with the
  state table's six appearance ids per state (`render/block-textures`).
  Definitions stay JSON; the grammar-based loading arc comes later. *Claim: captures are identical, and every state round-trips
  through its definition ULID and named property values.* `world/block-states`,
  `data/stable-identity`, `world/block-orientation`. (Detailed below.)
  - **Also in v0.2.4: disposition the open items** (owner, 2026-11-27). Each
    item gets a decision: done in v0.2.4, scheduled to a named release, or
    dropped with the reason, recorded in `RELEASES.md`. Not every item needs
    resolving here; none may be left without a disposition.
    - *The owner's review of the Brick and chunk designs as they stand*
      (`design/brick.md`, `design/chunk.md`, the v0.2.1–v0.2.3 code), and
      the questions the owner set aside while v0.2.3 was built. Brick
      review, design side done (2026-11-27): units rather than feet in
      engine docs (glossary `unit`); the chunk or terrain node, not the
      Brick, is the abstraction boundary (`invariant/brick/owner-only`);
      superclasses are blocks (`invariant/world/superclasses-unobtainable`);
      no chunk-data type: `Chunk` is the actor and owns its Brick, and a
      full-detail terrain node is the other owner
      (`invariant/chunk/content-is-cells-and-time`, with costly summaries
      handed off). **Code in v0.2.4:** `ChunkData` becomes `Chunk` (the
      single-threaded stand-in for the actor, held by `ChunkWorld`);
      raycasting within the chunk and the emitter set move from
      `ChunkWorld` into it; engine comments speak in units.
    - *Mesher layering:* the bitmask mesher is `BlockState`-specific inside
      the palette representation; whether to make it entry-agnostic
      (class and appearance tables in, abstract quads out) before coarse
      Bricks reuse it (v0.2.12). → **Dropped:** palettes hold block states at
      every level, so the entry type is always `BlockState`.
    - *Cracks at T-junctions in greedy meshes:* isolated pixels on lavapipe,
      not perceptible to the owner interactively; enlarge merged quads
      only, enlarge every opaque quad, or leave them; and the `log_columns`
      tile flips at cell edges in merged quads (cause unconfirmed).
      → **Tile flips scheduled to v0.2.5** (the packed quads rewrite that
      shader path); **cracks deferred** until they show on GPU hardware
      (owner, 2026-11-27).
    - *Merge key and materials:* material id is `type + 1`, so different
      block types never merge and the orientation/material split counts are
      near-trivial until materials are decoupled from types; and no two
      distinct shipped states share a face payload, so that merge is tested
      only by construction. → **Deferred** until materials are their own
      definitions (open in `render/block-textures`; not yet scheduled).
    - *Reverse lookup:* the scalar scan (threshold 8) against a SIMD scan;
      16-bit table slots for palettes under 2¹⁶ entries. → **Dropped:** the
      scalar scan is accepted; revisit only if a profile shows edits.
    - *Sub-byte widths (1, 2, 4 bits):* keep or drop once worldgen shows
      where chunks sit (the owner expects 8 bits). → **Scheduled to v0.3.**
    - *Per-cell reads through a virtual call* (the per-cell mesher,
      raycasts, `probe`): 13–42% on per-cell meshing since v0.2.1.
      → **Dropped:** no hot path reads per cell any more.
    - *Discretionary compaction* stays in `world/chunk-representation` for chunk actors
      (v0.2.23): confirm, or remove it from the design. → **Decided:**
      compaction is never automatic; an explicit operation stays, unused
      (`world/brick`).
    - *Measurements on the second reference machine* (v0.2.1–v0.2.3), which
      the owner did not gate those releases on. → **Dropped:** measurements
      name the machine they ran on (`engine/reference-hardware`).
    - *Profiling:* flat `perf` profiles work; call graphs need
      `kernel.perf_event_mlock_kb` raised or a frame-pointer build.
      → **Done in v0.2.4:** frame pointers in every build.
- **v0.2.5 Packed quads, translucent merging and a cutout block:** a packed
  quad format (8 bytes per quad, positions pulled in the vertex shader
  from the quad's corner and size) replacing the four-vertex quad, with
  provisional payload bits and spare room for later attributes (ambient
  occlusion, light); translucent faces merged like opaque ones, with
  connected frames and positional tiles chosen per fragment, removing the
  repurposed vertex fields; tinted glass as the stand-in for water until
  fluids; and a test cutout block (alpha-tested in the opaque pass) with
  its culling rule (it never hides a neighbour; an opaque neighbour hides
  it; whether faces between two of one kind are culled is settled here).
  Ahead of the mesh pool, so the pool, its staging blocks and the upload
  budget are sized for the format they keep. *Claim: every mesh covers
  the same faces as before at about a tenth of the bytes, and translucent
  absorbance stays exact.* `world/chunk-meshing`, `render/block-textures`.
  (Detailed below.) The appearance id's width and contents are open here: the owner is open
  to wider ids that embed payload bits directly (2026-11-27) if that
  helps the packed quad or the shader; appearance ids are derived and
  never persisted, so nothing constrains their layout but this format.
  Also (from v0.2.4's dispositions): the `log_columns` tile flips at cell
  edges in merged quads (`attic/releases-v0.2.0-v0.2.7.md`, v0.2.3). The pinhole cracks at
  T-junctions stay deferred until they show on GPU hardware (owner,
  2026-11-27).
- **v0.2.6 The mesh pool:** device-local meshes, VMA virtual ranges, staging
  blocks, deferred release by timeline value, a record list rebuilt each
  frame. *Claim: meshes upload and retire without stalls, and the pool's
  health metric stays sound.* `sim/concurrency-model` ("Meshes and the GPU"). (Detailed below.)
- **v0.2.7 Operations: logging, counters, profiling and the dev UI's
  layout:** structured logging (levels, per-subsystem channels, rate
  limiting, an in-memory ring and a file); a registry of named counters,
  gauges and log-linear histograms (`engine/telemetry`: fixed size,
  percentiles to a bounded relative error, per-frame and rolling windows),
  accumulated per thread and merged once a frame;
  fatal-check reports (check, actor, turn) into the log; headless runs dump
  the registry and the log; Tracy zones and frame marks on the CPU and the
  GPU; the F1 dashboard over the registry, and the function keys'
  two tiers (F-keys select screens, Right Alt + a mnemonic toggles
  features; owner, 2026-11-27; `input/debug-keys`), with scenarios opening
  screens and features by name. *Claim:
  every named counter can be seen in the HUD and dumped headlessly, a fatal
  check leaves an attributable report, and with profiling compiled out the
  captures are unchanged.* `engine/telemetry`, `deps/profiling`,
  `input/debug-keys`, `render/dev-ui`.
  Also (carried from v0.2.6, owner, 2026-11-27): the placement A/B on the
  GTX 1050M, `soak-1080p.json` against `soak-1080p-host.json` (meshes in
  VRAM against host-visible memory), two alternating pairs, when the owner
  has access to it. (Detailed below.)
- **v0.2.8 Cleanup of arc 1** (owner; **CLOSED 2026-11-29**): the roadmap in arcs;
  `RELEASES.md` summarized, the detailed notes for v0.2.0–v0.2.7 moved to
  `attic/`; the design docs reconciled with the code (code wins); the
  engine named **Beacon** (the `beacon` binary, `BEACON_*` identifiers,
  `[beacon]` log lines), with the game and project still Lantern's Reach.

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

## v0.2.0 — Groundwork: scenario files, split main.cpp
- Status: **CLOSED 2026-11-13.** Code side done 2026-11-05; the
  concurrency model it waited on has been reviewed (`design/concurrency.md`
  and the entity docs), and is refined as later releases implement it.
  Criteria 1–5 pass, criterion 5 confirmed by the owner; also fixed
  Shift+click with items that have no secondary action
  (`input/per-hand-use`; `RELEASES.md`). SPECIFIED 2026-11-04, detailed 2026-11-05
  (after v0.1.9). Carry-over from v0.1 and preparation for the rest of v0.2
  (2026-11-04). v0.1.9 did neither item, so both are here.
- **Note (2026-11-10):** the concurrency model this release waits on is
  now `design/concurrency.md` plus the entity docs (`design/cartographer.md`,
  `design/vicinity.md`); the paragraph below predates it.
- **Purpose:** before chunks arrive, make the harness data-driven and break
  up the one large source file, so v0.2.1 can add worlds and tests without
  growing either.
- **Design work alongside the build:** the **v0.2 concurrency
  model** is written and reviewed with the owner in the design repo before
  v0.2.1's build starts. It is drafted as `sim/concurrency-model` in
  `design/concurrency.md` (2026-11-05); the requirements below were written
  before it and assumed snapshots and halos it has since dropped. It
  must say, for every piece of shared state, who writes it, who reads it, and
  how a read is made safe: chunk snapshots and copy-on-write, results
  installed by the main thread, and the simulation's halos (generation
  numbers, snapshot lifetime, when a step turn may read a neighbour's),
  per-pair outboxes and dependency counts. Meshing reads no other chunk, so it
  needs only the snapshot rules. It built on `sim/cpu-parallelism` and
  the since-removed step/reconcile plan. v0.2.0's build does
  not depend on it.

### Scope
- **Scenario files** (`attic/REVIEW-v0.1.md` Q7, Q8): a scenario is a JSON file
  under `scenarios/` that fully describes one run. `--scenario PATH` runs it;
  without `--capture` it opens interactively in that state, so the owner can
  start from any test setup. Field names below are indicative: the build
  agent picks the final schema, documents it in `scenarios/README.md`, and
  rejects unknown fields (as block definitions do). Numbers are typed by the
  JSON parser, which replaces Q8's unchecked `strtol`/`strtof` parsing.
  - **`world`:** for now `{ "grid": 32 }`, the v0.1 dense grid. (v0.2.1 adds
    generators and a chunk region here.)
  - **`scene`:** the placements, as data, applied in order as one edit set:
    `{ "fill": type, "from": [x,y,z], "to": [x,y,z] }` (inclusive box) and
    `{ "place": type, "at": [x,y,z], "rotation": r }` (`r` the rotation index,
    0–23), and whatever else the v0.1 scene needs, kept minimal. Missing
    block types are skipped with a warning, as today.
  - **`camera`:** `pos`, `look`.
  - **`window`:** initial `size`, and an optional `resize` `{ frame, size }`
    (was `--resize-at`).
  - **`view`:** the F2 buffer view, the overlays on at start (stats,
    wireframe, orientation, lighting, targeting, input, bounds, edit set),
    preview on or off.
  - **`render`:** anisotropy, variants on/off, glass frames on/off, OIT
    moment bias, translucent face order, OIT view, merged-quad test.
  - **`tools`:** container patch N, consume counts.
  - **`events`:** the timed input script: key presses, holds
    (`{ frame, hold, until }`), clicks (`left`/`right`), wheel steps
    (`up`/`down`, optional `shift`). An unknown key or button is an error.
  - **`frames`:** optional; by default 20 frames past the last event, or 60
    past a resize, or 60 if there are no events (v0.1.9's rule, now the
    engine's, not the script's).
  - **`checks`:** the `--check-absorbance` cases (ray, expected
    transmittance), which today hard-code scene coordinates in `main.cpp`;
    they move into the scenario that defines that scene (Q7).
- **Flags that remain:** `--scenario PATH`, `--capture PATH`,
  `--gpu-report`, `--check-blocks`, `--check-absorbance` (runs the
  scenario's `checks`), `--blocks DIR`. Every other flag (about 26 today) is
  removed and becomes a scenario field.
- **The v0.1 scene becomes data:** `scenarios/v0.1-scene.json` holds the
  scene `src/scene.cpp` builds today (the ground, logs, furnaces, lamps, the
  translucency scene, the mound, the walls). Each headless shot is a small
  scenario that names that scene (by including or referencing it: the agent's
  choice, documented) and adds camera, view and events. `src/scene.cpp`
  keeps only `lightsFromEmitters`.
- **`tools/headless_check.sh` becomes a list of scenarios** plus the
  comparisons it already does (determinism, order invariance, merged quad).
- **Split `src/main.cpp`** (1,413 lines; Q2) along the seams the review
  named: scenario loading (replacing option parsing), the dev overlays (F1–F10
  panels), the harness checks (absorbance, merged quad), input callbacks and
  capture, and the loop. `main()` only parses, loads and runs. No behavior
  change.
- **`src/renderer.cpp`** (1,004 lines) is at the threshold: split it if a
  seam is natural (for example pass setup versus per-frame recording), or
  justify keeping it whole in `RELEASES.md`.
  `tests/sandbox_tests.cpp` is split in v0.2.1 (T2), not here.
- **Deferred items from `attic/REVIEW-v0.1.md`, recorded so they aren't lost:**
  T2 split the tests by module (v0.2.1); D3 device-local meshes with a staging
  upload (v0.2.6); D10 pass timestamps only while F1 or `--gpu-report` is on,
  and P4 an in-run A/B timing mode (when performance work starts); P5 a
  per-cell tile lookup or a world-anchored noise texture (only if the variant
  hash measures); D1 tiled or clustered lighting (with more lights); D7 a
  relocatable asset path (with packaging).

### Acceptance criteria
Headless:
1. Build + `ctest` pass, Debug and Release, `-Werror`, zero warnings.
2. Every v0.1.9 headless capture is reproduced from a scenario file,
   pixel-identical except text in the F1 window and F7's "seconds ago" column
   (as in v0.1.9); the suite runs with zero validation errors;
   `--check-absorbance` passes from the scenario's `checks`.
3. Removed flags are rejected with a message naming the scenario field that
   replaced them; an unknown scenario field, key or button is an error.
4. No source file over ~1,000 lines except `tests/sandbox_tests.cpp` (v0.2.1)
   and anything justified in `RELEASES.md`; ~500 is a weak guideline
   (2026-11-04); `main()` only parses, loads and runs.

Display-required:
5. `--scenario scenarios/v0.1-scene.json` opens the v0.1 world interactively,
   and play is unchanged (owner spot-check).

---

## v0.2.1 — One chunk
- Status: **CLOSED 2026-11-26.** Criteria 1–5 pass; criterion 5 and the Clang
  captures confirmed by the owner. The meshing measurement was taken on one
  reference machine only (`RELEASES.md`); the owner did not gate the
  release on the second. Depends on v0.2.0.
- **Claim:** the world can live in a 64³ chunk without changing anything the
  game sees. **Falsifying test:** any v0.2.0 scenario capture differs.
- **Builds on:** v0.2.0; `world/cubic-chunks`, `world/brick` (the palette
  representation at one width only here), `world/chunk`,
  `core/opaque-chunk-queries`.

### Scope
- **Chunk data, a full-detail Brick** (`world/brick`): a 64³ cubic chunk addressed by
  `(dimension_id, chunk_coord)`, `dimension_id` always 0. `chunk_coord` is
  the 64-bit cell coordinate floor-divided by 64; local indices are 0–63 per
  axis. Floor division and the local index are implemented and unit-tested
  for negative coordinates now (cell −1 is chunk −1, local 63), even though
  this release uses only chunk (0,0,0).
- **One representation, the palette at one width:** 16-bit indices into a
  palette with a fixed capacity of 2¹⁶ entries (uniform, the other widths,
  growth and compaction are v0.2.2). Nothing outside the chunk code sees
  cells, indices or the palette. The Brick is generic over its palette
  entry type, instantiated here with today's `BlockState`.
- **Chunk data owns its Brick, through a pointer** (`world/brick`): edits
  go through the chunk's data, never straight to the Brick, and the Brick
  is never resized in place. This is the shape v0.2.2's copy-and-swap and
  representation pointer build on, so v0.2.2 adds behaviour without
  restructuring.
- **The reverse lookup is the chunk data's:** an edit finds its state's
  palette index by a linear scan of the palette, appending a new entry if
  the state is absent. The scan threshold and the table above it are
  v0.2.2's. Today's registry can't fill 2¹⁶ entries, so capacity is
  asserted, not handled.
- **The layout is `world/brick`'s,** chosen for bitmask meshing: cell index
  = x + 64·y + 64²·z (z up), a named constant behind the interface.
- **The chunk size is one named constant** (64), used everywhere it
  appears.
- **One chunk in the world:** the world is chunk (0,0,0), which holds cells
  0–63 and so contains the whole 32³ v0.1 world. Cells outside it read as
  air and reject edits (`editable` is false), as cells outside the grid did.
- **`DenseGrid` is removed,** replaced by the chunk (the "one world
  implementation" rule). The scenario's `world` field becomes
  `{ "generator": "empty" }`; `empty` fills the chunk with air, and the
  scenario's `scene` placements are applied as today. `world.grid` is
  rejected with a message naming its replacement.
- **The query API is unchanged for callers** (`raycast`, `probe`,
  `editable`, `apply`, `emitters`, `generation`). Meshing becomes
  chunk-granular: `dirtyChunks()` plus `buildMesh(coord)`, using the existing
  per-cell rule over the chunk, with everything outside it treated as air.
  The renderer keeps one mesh per chunk (one, here), host-visible as today.
- **Split `tests/sandbox_tests.cpp` by module** (`attic/REVIEW-v0.1.md` T2), with
  the chunk tests in their own file.
- **Switch the compiler to Clang** (`deps/toolchain`), before the chunk
  work, in two steps so a capture change has one cause:
  1. still on GCC, set `-ffp-contract=off`; every capture must stay
     identical;
  2. switch to Clang (libstdc++ kept, `-Werror` as before, with
     `-Wthread-safety` on); compare every capture against step 1's within a
     tolerance (`tools/imgdiff.py --max`), record the differences and their
     cause in `RELEASES.md`, and, once the owner has inspected them, take
     the Clang captures as the reference.
  The chunk work then starts from the Clang reference.

### Stand-ins
- **Frame-thread `apply`** writes the chunk directly: until v0.2.41.
- **Palette entries are today's `BlockState`** (registry index plus
  orientation): until v0.2.4, state hashes.
- **A single chunk as the whole world:** until v0.2.12, when octree terrain
  surrounds it and it becomes an edited leaf.

### Out of scope
Uniform, the other palette widths and digests (v0.2.2); state hashes as
palette entries (v0.2.4); greedy meshing
(v0.2.3); device-local meshes (v0.2.6); the Cartographer API and terrain
(v0.2.11 onwards); several chunks and seams (v0.2.42).

### Acceptance criteria
Headless:
1. Build + `ctest` pass, Debug and Release, `-Werror`, zero warnings.
2. Every v0.2.0 scenario capture is pixel-identical (same exceptions as
   v0.2.0) after the `-ffp-contract=off` step, and, after the Clang step,
   within the recorded tolerance and inspected; then identical to the
   Clang reference with the world in a chunk. `--check-absorbance` passes
   throughout.
3. Unit tests: floor division and local indices at negative, zero and
   boundary coordinates; probes and edits at every face and corner of the
   chunk; edits outside the chunk rejected; an edit to a state already in
   the palette reuses its entry, and a new state appends one.
4. `DenseGrid` no longer exists in the source; `world.grid` is rejected with
   the new field named.

Display-required:
5. The v0.1 world plays unchanged (owner spot-check).

### Measurements
- Time to mesh the full 64³ chunk with the per-cell rule (Release), on both
  reference machines (`engine/reference-hardware`): the first data point for
  per-chunk meshing cost, an open question in `sim/concurrency-model`.

## v0.2.2 — Uniform, palette widths and the digest
- Status: **CLOSED 2026-11-26.** Criteria 1–6 pass; criterion 6 confirmed
  by the owner. The palette's capacity is independent of its index width
  (`world/brick`). Measured on one reference machine only. Depends on v0.2.1.
- **Claim:** a chunk's representation and palette width are invisible:
  the same content, stored uniform or as a palette at any width, answers
  every probe and raycast, digests and meshes identically, through any
  sequence of edits. **Falsifying test:** the randomized equivalence test
  finds content or an edit sequence on which two representations differ.
- **Builds on:** v0.2.1; `world/brick` (representations, widths, growth and
  shrinking), `world/chunk-representation`, `data/content-digest`,
  `world/chunk-meshing` (rep-swap invariance), `core/opaque-chunk-queries`.
- **Prior work:** prototypes of the Brick, the digest and the reverse
  lookup, with tests and benchmarks, in `attic/prototypes/` (standalone,
  built from `attic/prototypes/CMakeLists.txt`). Its `NOTES.md` lists what is worth
  reusing (the randomised equivalence test, the digest, the reverse-lookup
  candidates, the benchmarks) and where `brick/brick.hpp` differs from the
  spec; the spec wins. `attic/prototypes/brick-research.md` has the research and
  its measurements.

### Scope
- **The representation pointer:** chunk data holds one pointer to its
  current representation object behind the chunk's interface, next to what
  doesn't change with representation (identity, the digest).
  Single-threaded here, so a change of representation builds the new object
  from the old, swaps the pointer and frees the old one directly; the
  seqlock window and retirement through a grace period arrive with validated
  reads (v0.2.42, `sim/concurrency-model`'s representation swapping).
- **Uniform:** one entry fills the Brick; probes answer it without
  per-cell storage; uniform air meshes to nothing; a uniform solid meshes
  through the per-cell rule like any other content (greedy fast paths are
  v0.2.3).
- **Palette at every storage width** (`world/brick`): 1, 2, 4, 8, 16 and
  32 bits, one instantiation per width, an access a shift and a mask.
- **Promotion and growth** (no per-entry counts):
  - a uniform chunk edited to a second state promotes to a palette at 1 bit;
  - a new state is appended within the palette's capacity, a fixed
    allocation independent of the index width (at least 16, a power of two,
    at most the width's range); when the palette is full, the chunk builds
    a new Brick with twice the capacity (the next width once the capacity
    reaches the width's range), copies into it and swaps its
    representation pointer, with no scan for dead entries; a Brick is
    never resized in place, and its palette is never a growing vector;
  - the reverse lookup, held by the chunk's data rather than the Brick
    (`world/chunk-representation`): a linear scan up to a threshold, then a table sized
    to the palette's capacity (at most about twice its entries), built
    lazily; an edit whose state has a dead entry reuses it;
  - edits only upgrade, and no edit compacts; a chunk becomes uniform or
    narrower only through a bulk fill or an explicit compaction (the test
    API here; at saves once persistence exists), which renumbers the live entries and picks
    uniform if one state is live, else the narrowest width under the
    low-water mark (`world/brick`).
- **The most compact representation after a bulk fill:** filling a chunk
  (the `empty` generator, a scenario's `scene` placements applied as one
  edit set) ends by choosing uniform if one state remains, else the palette
  at the smallest width.
- **The content digest** (`data/content-digest`), for block content:
  `digest = Σ W(c) · H(state_c) mod 2⁶¹ − 1`.
  - `W` is a function of the cell's local coordinates,
    `W(x, y, z) = 1 + (mix64(x | y << 6 | z << 12) mod (p − 1))` with
    `mix64` SplitMix64's finaliser, say: defined on coordinates rather than
    the storage layout (today the packing equals the layout index), and
    nonzero for every cell by construction (a test checks all 2¹⁸);
    `H(s)` is a defined 64-bit mix of the
    state's canonical encoding reduced mod p. Both are our own fixed
    functions, never `std::hash` (`deps/toolchain`), since digests are
    compared across processes later.
  - Lazy: computed on first request in one pass, then maintained per edit
    (`digest += W(c) · (H(b) − H(a))`); a uniform chunk's digest is
    `H(s) · K`, with `K = Σ W(c)` one constant for every chunk.
  - A change of representation or width carries the digest over unchanged.
  - Exposed as a chunk query, `digest()`.
- **Test-only APIs** (through the test access type, called out in
  `RELEASES.md`): force a representation and width, compact, inspect the
  representation, width, palette size and live entries.
- **The randomized equivalence test:** for many seeds, build contents from
  one state to as many distinct states as the registry allows (types times
  canonical orientations), store copies uniform where possible and as a
  palette at every width that holds them, apply the same random edit
  sequence to each, and after every edit compare probes at sampled cells and
  at every face and corner, a fixed set of raycasts, `digest()`, and the
  per-cell mesh (as a sorted list of quads). The edit sequences cross every
  width boundary (growth), fill a palette with dead entries so a new state
  grows it rather than reclaiming one, reuse dead entries by editing back
  to their states, and include explicit compactions down to narrower
  widths and to uniform.

### Stand-ins
- **Per-cell meshing:** until v0.2.3, greedy bitmask meshing.
- **`H(s)` over today's `BlockState` encoding** (registry index plus
  orientation, process-scoped): until v0.2.4, when it hashes the state hash,
  so digests become comparable across processes.
- **Direct representation swaps, no seqlock:** until v0.2.42, validated
  reads.

### Out of scope
Greedy and bitmask meshing (v0.2.3); state hashes (v0.2.4); seqlocks,
validated reads and retiring old representations through a grace period
(v0.2.42); digests of other subsystems;
compaction other than after bulk fills and through the test API (saves,
and so compaction at a save, come after v0.2; discretionary compaction
and proactive widening need the owner's later turns, so they arrive with
chunk actors, v0.2.41); here widening happens in the edit, the fallback
path; fixed generator palettes
(the v0.2.11 toy pyramid and v0.3 worldgen); persistence. Distinct-state counts beyond
what the registry can express are unreachable before v0.2.4, so widths
above what the registry needs are covered by forced widths, not by content.

### Acceptance criteria
Headless:
1. Build + `ctest` pass, Debug and Release, Clang, `-Werror`, zero
   warnings.
2. Every v0.2.1 capture is pixel-identical; `--check-absorbance` passes.
3. The randomized equivalence test passes for a fixed set of seeds in
   `ctest`, and a longer run (more seeds and longer edit sequences) passes
   once, recorded in `RELEASES.md`.
4. Digest unit tests: the incremental digest equals a full recomputation
   after random edits; a uniform chunk's digest equals `H(s) · K`;
   `W(c)` is nonzero for all 2¹⁸ cells;
   modular arithmetic is exact at the edges (values near p, products of
   values near p); a change of representation or width leaves `digest()`
   unchanged.
5. Representation unit tests: promotion at the first second state; growth
   at every width boundary, including a full palette with dead entries
   (it grows; nothing is reclaimed); an edit reusing a dead entry for its
   state; no edit compacting (asserted); compaction to the smallest width
   and to uniform; after the v0.1 scene's bulk fill, the chunk is a palette
   at the smallest width holding its states.

Display-required:
6. The v0.1 world plays unchanged (owner spot-check).

### Measurements
- Per-edit cost at each width (with the reverse lookup's scan and table on
  either side of its threshold), growth (repack) time at each boundary,
  and explicit compaction time (Release), on both reference machines.
- Full digest computation time for one chunk (computing W per cell; a
  precomputed 2 MiB W table is an alternative to measure against it, not
  assumed faster).
- Memory of a chunk at each width (indices, palette and reverse table).
- The v0.1 scene chunk's width, palette size and live entries.

## v0.2.3 — Greedy meshing per representation
- Status: **CLOSED 2026-11-27.** Criteria 1–11 pass; 10 and 11 confirmed by
  the owner. Cracks at T-junctions deferred by the owner and dispositioned
  in v0.2.4 (`attic/releases-v0.2.0-v0.2.7.md`). Measured on one reference machine only.
  Depends on v0.2.2.
- **Claim:** each representation meshes a chunk its own way, and the result
  covers exactly the faces the per-cell rule emits, each with the appearance
  the per-cell rule gives it, while merging coplanar faces of identical
  appearance into larger quads. **Falsifying test:** the randomized
  face-set equivalence test finds content, in any representation or width,
  whose greedy mesh, decomposed into unit faces, differs from the per-cell
  rule's faces in position, direction or vertex payload.
- **Builds on:** v0.2.2; `world/chunk-meshing` (the three layers, the face
  rule, isolated meshing, per-representation meshing, whole-chunk remesh,
  rep-swap invariance), `world/brick` (layout, widths, palette),
  `world/chunk-representation`, `core/opaque-chunk-queries` (meshing as a
  query; the bitmasks private to the representation),
  `world/block-orientation` (merging only where texture orientation
  matches), `render/block-textures` (variant tiles chosen per fragment),
  `render/transparency` (translucent cells emit their own boundary).

### Scope
- **`buildMesh(coord)` dispatches to the representation** behind the
  chunk's interface, as `world/chunk-meshing` requires; nothing outside the
  chunk code sees masks, indices or the palette:
  - *uniform air:* emits nothing and touches no working state;
  - *uniform opaque:* six quads of 64×64, one per side, each with the
    state's payload for that side; no masks are built;
  - *uniform translucent:* takes the palette path's translucent pass with
    its group mask set to all ones without reading cells (one quad per face,
    below), since a connected frame differs per cell and cannot be one quad
    in today's vertex format;
  - *palette, at every width:* the bitmask mesher below;
  - *the per-cell rule:* kept unchanged as the reference over any
    representation, reachable through the test access type and the
    `render.mesher` scenario field.
- **The merge key is the vertex payload, not the state.** Two unit faces
  may merge only if they share a direction and a slice and have equal
  payload: everything a `MeshVertex` carries except position (layer, turn,
  set kind, random tile count, material ID; the normal follows from the
  direction). The fragment shader reads nothing else besides position, so a
  merge is invisible by construction; any per-vertex attribute added later
  (ambient occlusion, baked light) joins the key. The key is the face's
  **appearance id** (`render/block-textures`): a process-wide 32-bit id per
  distinct payload, separate from block states, precomputed six per state
  (one per world face) when the state is interned. At the start of each
  mesh, one pass over the palette (never over cells) copies each entry's
  visibility class and six appearance ids into a small table indexed by
  palette index, with no hashing. Distinct entries whose faces look
  identical share an appearance id and merge.
- **Where the appearance rules make merging subtle** (each case is a unit
  test, below):
  - *Orientation:* a face's texture is the definition's layer for the
    local face `r⁻¹·w`, turned by the canonical transversal's turn plus the
    rotation's own (`world/block-orientation`). Two orientations of one
    block merge on a face only if both give the same layer and turn there;
    a log along x and a log along y differ in turn on their top faces, so
    they never merge, even though their states share a type. Canonical
    storage guarantees that orientations within one coset are one state, so
    no merge opportunity is lost to duplicate encodings.
  - *`random` and `matched` sets:* the tile is chosen per fragment from
    world position (`render/block-textures`), so opaque faces of these sets
    merge freely within equal payload. This rests on the shader hashing
    matched edge labels from world position alone; if matching ever
    consults the neighbour's type or orientation per face, those faces stop
    being mergeable and the key must grow.
  - *Material:* faces with identical textures but different material IDs
    never merge.
  - *Translucent faces* carry CPU-resolved tiles (`resolvePositional`) and
    connected-frame bits that differ per cell, so this release does not
    merge them (a stand-in, below).
- **The bitmask mesher** (palette representation; working set private to
  it, `core/opaque-chunk-queries`'s size rule):
  - *Masks from the layout:* with cell index = x + 64·y + 64²·z
    (`world/brick`), a row of 64 cells along x is one `uint64`. One pass
    over the cells, reading each index once and looking up its entry's
    class bits, builds the opaque mask `O[z][y]` and one mask per
    translucent group `G_g[z][y]` (group = block type, as in the per-cell
    rule), recording which groups actually occur. Palettes may hold dead
    entries (`world/brick`), so presence is taken from the cells, not the
    palette, and passes for groups that don't occur are skipped.
  - *Culling by word operations:* a face exists where a cell's class does
    not cover its neighbour's (`world/chunk-meshing`'s face rule).
    Along y and z the neighbour is the adjacent row word, so
    `O[z][y] & ~O[z][y+1]` gives +y faces and `O[z][y] & ~O[z+1][y]` +z
    faces, with no shift or transpose; along x the neighbour is the
    adjacent bit, `O & ~(O >> 1)` for +x and `O & ~(O << 1)` for −x
    ([cgerikj](https://github.com/cgerikj/binary-greedy-meshing) and
    [TanTan](https://github.com/TanTanDev/binary_greedy_mesher_demo) cull
    the same way). Opaque faces are hidden only by opaque neighbours;
    translucent faces of group g only by group g, so glass against stone
    keeps its face as the per-cell rule requires.
  - *Isolation falls out of the shifts:* a shift brings in a zero bit and
    a row past 63 is taken as zero, so cells outside the chunk read as air
    and every boundary face is emitted, with no padding. Published binary
    meshers mesh 62³ inside a padded 64³ to see one neighbour cell each way
    ([cgerikj](https://github.com/cgerikj/binary-greedy-meshing),
    [Inspirateur's port](https://github.com/Inspirateur/binary-greedy-meshing));
    isolated meshing lets the full 64³ use 64-bit words exactly. Seams that
    read neighbours would need 66 bits per row, which is the LoD design's
    concern, not this release's.
  - *Planes:* ±z faces form planes indexed by z with rows y and bits x,
    and ±y faces planes indexed by y with rows z and bits x, both read
    straight from the face masks. ±x faces need their planes turned so the
    slice is x: each z-layer of the ±x face masks (64 words over y, bits
    over x) is transposed as a 64×64 bit matrix, giving rows z and bits y
    per slice x. That is two directions × 64 transposes per mesh, by the
    recursive block-swap transpose (swap off-diagonal blocks of 32, then 16,
    down to 1; [Hacker's Delight §7-3](https://www.oreilly.com/library/view/hackers-delight/0201914654/0201914654_ch07lev1sec3.html),
    [Per Vognsen's notes](https://gist.github.com/pervognsen/983649888fa7c9075ae64e37c20f0ab3)),
    portable scalar code first.
  - *Greedy merge, one fixed rule:* for each direction in face order, each
    slice ascending, each row ascending: take the lowest set bit, extend
    the run along the bit axis while bits are set and the appearance id
    is equal (per-cell class lookups, as cgerikj compares voxel types while
    extending), then extend across following rows while the same bits are
    set and every cell of the run has that class, clearing the covered bits
    ([TanTan's `greedy_mesh_binary_plane`](https://github.com/TanTanDev/binary_greedy_mesher_demo/blob/main/src/greedy_mesher_optimized.rs)
    grows the same way over a per-key plane). The result is deterministic,
    not optimal; greedy meshing is a heuristic
    ([0fps](https://0fps.net/2012/06/30/meshing-in-a-minecraft-game/)).
    Quads are at most 64×64.
  - *Run masks of width 64:* a run covering the whole row must not be built
    as `(1 << 64) − 1`, which is undefined in C++; the mask helper handles
    it explicitly (TanTan's code uses a checked shift for the same reason).
  - *Translucent faces:* culled by the group masks as above, emitted one
    quad per face (no merge), in the per-cell rule's order (cell index,
    then face index), so translucent output is byte-identical to the
    per-cell rule and order-sensitive translucent captures cannot drift.
    Connected-frame bits are computed from masks, not by the per-cell
    rule's `frameBits`, so the two paths stay independent: a face carries
    the surface layer where its neighbour is air or a translucent group of
    higher type ID (mask `S_g`, never against opaque), and an in-plane edge
    is framed unless the neighbour across it is set in `S_g`. Positional
    tiles use the shared `faceTexture` and `resolvePositional`, which are
    appearance, not meshing.
- **`thread_local` working state:** one per-thread struct holds the masks,
  the face planes, the transpose buffer, the per-entry tables (visibility
  class and six appearance ids per palette entry) and merge scratch. It is
  allocated on a thread's first mesh, grown only when a palette has more
  entries or groups than before, never freed per call
  and never shared. No pointer into it outlives a call; `buildMesh` is not
  re-entrant on one thread (asserted). Masks are rebuilt every call, never
  cached between meshes (`world/chunk-meshing` allows either).
- **Append-only output:** the mesher appends quads to the output it is
  given and never reads back, rewrites, reorders or erases what is already
  there, so a later release can stream quads straight into a staging block
  (v0.2.6). The quad stays four `MeshVertex` and six indices, the F3 edge
  lines one outline per quad; packed quad formats are v0.2.5's.
- **`render.mesher` scenario field:** `greedy` (default), `unmerged` (the
  bitmask path with every face its own quad), or `per-cell` (the
  reference). `unmerged` separates culling bugs from merging bugs and gives
  a capture path that must match the reference pixel for pixel. Accepted
  in every build, not only tests, so meshers can be compared by eye.
- **The v0.1.8 merged-quad harness is removed:** `mergeTopFaces` edits a
  mesh in place, which append-only output no longer allows, and the stone
  floor is merged by the mesher now. The `quad_*` scenarios become
  comparisons of `per-cell` against `greedy` over the same view, with
  v0.1.8's tolerances (0 in the variant view, 1/255 lit);
  `render.mergedQuad` is rejected with a message naming `render.mesher`.
- **Test-only APIs** (through the test access type, called out in
  `RELEASES.md`): mesh one chunk with a chosen mesher; decompose a mesh
  into its sorted multiset of unit faces (cell, direction, payload); read
  a counter of working-state allocations on the current thread.
- **Named constants** for every new tuning value (none is expected beyond
  the chunk size and the mask word width).

### Stand-ins
- **Translucent faces are not merged** (one quad per face, tiles and frame
  bits resolved on the CPU): until connected frames and positional tiles
  are chosen per fragment for translucent faces as well, removing the
  repurposed vertex fields (`render/block-textures`): until v0.2.5.
- **Appearance ids are precomputed over today's registry** (every type
  times its canonical orientations, through the same accessor), since the
  state table doesn't exist yet: until v0.2.4, when the state table holds
  them (`world/block-states`, `render/block-textures`). Per-mesh interning is
  never written.
- **Meshing runs on the frame thread, synchronously,** as in v0.2.1:
  until v0.2.21 (goals on the inline executor), then v0.2.23 and v0.2.32
  (workers).
- **The four-vertex `MeshVertex` quad:** until v0.2.5's packed quad
  format.

### Out of scope
Merging translucent faces (v0.2.5); ambient occlusion and any per-vertex light (they
would split merges); occlusion culling (`world/chunk-meshing` layer 3);
seams, padding and any neighbour read (`world/chunk-meshing`, the LoD
design; v0.2.42 tests that a mesh does not depend on neighbours); the cutout
class (v0.2.5 adds a test cutout block); packed quads and vertex
pulling (v0.2.5);
device-local meshes and the mesh pool (v0.2.6); sub-chunk blocks,
incremental face patching and the patch-then-re-merge hybrid; node meshes at
coarser spacing (v0.2.12 reuses this mesher); caching masks between meshes;
SIMD-specific transposes; meshing on workers and TSan (v0.2.31 onwards).

### Acceptance criteria
Headless:
1. Build + `ctest` pass, Debug and Release, Clang, `-Werror`, zero
   warnings.
2. With `render.mesher` `per-cell` and `unmerged`, every v0.2.2 capture is
   pixel-identical (same exceptions as v0.2.0). With `greedy`, every capture
   is identical except lit pixels within 1/255 along triangle diagonals, as
   v0.1.8 measured for its merged quad, and the F3 outlines in the scenarios
   with the wireframe on (`overlays`, `resize`), which now outline merged
   quads; the differences are recorded in `RELEASES.md` and, once
   inspected, the `greedy` captures become the reference.
   `--check-absorbance` passes with every mesher.
3. The randomized face-set equivalence test passes for a fixed set of seeds
   in `ctest`, and a longer run passes once, recorded in `RELEASES.md`:
   content from sparse to full, every registry type and canonical
   orientation, variant-set blocks and several translucent groups, stored in
   every representation and width that holds it; the `greedy` and
   `unmerged` meshes, decomposed into unit faces, equal the per-cell rule's
   multiset exactly (an overlapping or missing quad shows as a mismatch).
4. Rep-swap invariance: the same content meshes to byte-identical output,
   order included, uniform and as a palette at every width, before and
   after the v0.2.2 edit sequences, including palettes holding dead
   entries and the same content with its entries in a different order (a
   compacted, renumbered copy).
5. Unit tests, each for opaque and for translucent where it applies: faces
   on every side, edge and corner of the chunk emitted against outside
   air; runs at bit 0, at bit 63 and of the full width 64; rows 0 and 63;
   a 64×64 plane meshing to one quad; a checkerboard meshing to one quad per
   face; two orientations with different turns not merging, and two states
   with identical payload on a face merging; equal textures with different
   material IDs not merging; `random` and `matched` faces merging; glass
   against stone keeping its face; connected-frame bits equal to the
   per-cell rule's on every translucent face of the v0.1 scene.
6. Uniform fast paths: uniform air emits no quads and allocates no working
   state; uniform opaque emits exactly six 64×64 quads; uniform translucent
   matches its palette form byte for byte.
7. Working state: after a thread's first mesh, further meshes of chunks no
   larger in palette size (dead entries included) or translucent groups
   allocate nothing (test counter); a mesh made on a
   second `std::thread` is byte-identical to the same mesh made on the
   first.
8. Append-only: meshing into a non-empty output leaves the existing prefix
   byte-identical.
9. `render.mergedQuad` is rejected with `render.mesher` named; the recast
   `quad_*` comparisons pass at 0 (variant view) and 1/255 (lit).

Display-required:
10. The v0.1 world plays unchanged; F3 shows merged quads over the floors
    and walls (owner spot-check).
11. No cracks or sparkles at T-junctions between merged quads, close up, at
    grazing angles and at distance (owner). If cracks show, opaque quads are
    enlarged slightly in the vertex shader (cheap and reversible);
    translucent quads are never enlarged (`world/chunk-meshing`).

### Measurements
- Mesh time per chunk for `greedy`, `unmerged` and `per-cell` (Release),
  on both reference machines (`engine/reference-hardware`), for: the v0.1
  scene chunk, a uniform solid, a heightmap-like surface, a checkerboard,
  and random content with many states; broken down into mask building,
  culling, transposes, merging and emission. This is the first data point
  for `world/chunk-meshing`'s "well under a millisecond".
- Quads, vertices and bytes per mesh for the same cases, and the merge
  ratio (unit faces per quad).
- The `thread_local` working set's size, in bytes, at its high-water mark
  in the suite.
- In the v0.1 scene, how many merges were split by orientation (equal layer,
  different turn) or by material, as a check on `world/block-orientation`'s
  expectation that rotated faces reduce merging only slightly.

### Sources
- [cgerikj, binary-greedy-meshing](https://github.com/cgerikj/binary-greedy-meshing):
  occupancy mask as 64×64 `uint64` columns, face masks by shifts and
  adjacent columns, greedy merge comparing voxel types, 62³ inside a padded
  64³, 8-byte quads, T-junction mitigation; the algorithm itself in
  [`src/mesher.h`](https://raw.githubusercontent.com/cgerikj/binary-greedy-meshing/master/src/mesher.h).
- [TanTan, binary_greedy_mesher_demo](https://github.com/TanTanDev/binary_greedy_mesher_demo)
  and its [video](https://www.youtube.com/watch?v=qnGoGq7DWMc): per-axis
  column masks, culling by `col & !(col >> 1)`, per-key binary planes,
  row-then-width plane merging with a checked shift.
- [Inspirateur, binary-greedy-meshing](https://github.com/Inspirateur/binary-greedy-meshing):
  a Rust port adding transparent blocks through separate opaque and
  transparent masks, quads grouped per face direction.
- [Mikola Lysenko, "Meshing in a Minecraft game" (0fps)](https://0fps.net/2012/06/30/meshing-in-a-minecraft-game/):
  greedy meshing as a heuristic, merging only faces of the same type.
- [Henry S. Warren, Hacker's Delight, §7-3 "Transposing a Bit Matrix"](https://www.oreilly.com/library/view/hackers-delight/0201914654/0201914654_ch07lev1sec3.html)
  and [Per Vognsen, transpose notes](https://gist.github.com/pervognsen/983649888fa7c9075ae64e37c20f0ab3):
  the recursive block-swap transpose.
- [voxel.wiki, vertex pulling](https://voxel.wiki/wiki/vertex-pulling/):
  packed quads drawn without per-vertex buffers.

## v0.2.4 — Block definitions with ULIDs, and state hashes
- Status: **CLOSED 2026-11-27.** Criteria 1–10 pass; criterion 10 confirmed
  by the owner. Properties are optional or mandatory, with no designated
  defaults (owner, during the build). Depends on v0.2.3.
- **Claim:** a block state's identity is its definition's ULID and its
  named property values, and nothing the game shows changes when palettes
  hold interned state ids instead of process-local encodings. **Falsifying
  tests:** a v0.2.3 capture differs; a state fails to round-trip through
  its definition ULID and named property values, or through its state hash;
  two distinct states share a state hash; a chunk's digest differs between
  two runs.
- **Builds on:** v0.2.3; `world/block-states` (palette entries, the state table,
  state ids, interning, the per-definition cap, retrieval ahead of time),
  `data/stable-identity` (ULIDs, the one identifier format, minting),
  `world/block-orientation` (orientation as a property),
  `render/block-textures` (appearance ids), `data/content-digest` (`H(s)`),
  `deps/hashing`, `world/chunk` (`Chunk` owns its Brick).
- **Also in this release:** the dispositions above, and the code they call
  for (`Chunk`, units in comments, frame pointers).

### Scope
- **The one identifier format** (`data/stable-identity`): a 128-bit `Ulid`
  value type and its 26-character Crockford base32 text, most significant
  bits first, upper case on output, case-insensitive on input; text with
  `I`, `L`, `O` or `U`, of the wrong length, or whose first character is
  above `7` is rejected. State hashes use the same type and text. The
  engine parses and prints; it mints nothing in this release.
- **A ULID in every block definition:** each JSON definition gains
  `"ulid"`. The loader rejects a definition with no ULID, a malformed one,
  or one another definition already has, naming the file. Air is a
  built-in definition with a fixed ULID in code (minted once with the
  tool), not a file.
- **The minting tool** (`tools/mint_ulid.py`, Python standard library
  only): prints new ULIDs (48-bit millisecond time from the real clock,
  80 random bits from the system, the random part incremented within a
  millisecond), and `--add FILE...` gives each definition that has no
  `"ulid"` one, inserting the field and leaving every other byte of the
  file unchanged; a file that has one is left alone. Authoring uses the
  real clock (`data/stable-identity`); simulation minting is not in this
  release.
- **Variant properties in definitions** (no value is a default, owner
  2026-11-27, `world/block-states`): `"properties"` declares named properties,
  each optional (absent, or one of its values) or mandatory (always one of
  its values): `"flag"` (optional, the one value `true`), a list of value
  names (an optional enumeration), or `{"values": [...], "mandatory":
  true}`. `"initial"` names the starting value of each mandatory property
  (behaviour, not identity), and is required for each one. Names and
  values are `[a-z0-9_]+`; `orientation` is reserved, its domain coming from the
  definition's `symmetry` (the cosets of its symmetry group,
  `world/block-orientation`). No shipped definition declares a property
  yet; test fixtures do. Integer and reference properties are later.
- **The per-definition cap:** the product of a definition's domain sizes
  (an optional property counts absence as a value), orientations
  included, is at most 2¹⁰; the loader rejects a definition
  over it, naming the file and the product.
- **The canonical text and the state hash** (`world/block-states`):
  `<ULID>[name=value,...]`, absent optional properties left out and
  mandatory ones always written, names sorted, the brackets left out when nothing is written. Orientation is
  written as `world/block-orientation` specifies (the images of +x and +z
  of the coset member that sorts first). The state hash is BLAKE3
  `derive_key` with the context string
  `"lanterns-reach 2026-11-27 block state v1"` over that text's UTF-8
  bytes, truncated to its first 16 bytes. The text also parses back to a
  definition and property values (unknown ULIDs and names, bad values, and
  a missing mandatory property are errors), so it is the reconstruction a
  saved state travels with.
- **BLAKE3** via `FetchContent`, pinned to a release commit, built portable
  (`deps/hashing`), checked against the library's published test vectors.
- **The state table:** process-wide, one row per interned state, indexed by
  `StateId` (32 bits, a distinct type; air is `StateId{0}`). A row holds the
  state hash, the definition, the property values (orientation as a
  rotation index), the visibility class, and six appearance ids, one per
  world face (`render/block-textures`). Appearance ids are interned over
  the face payload (layer, material, packed texture info) process-wide,
  replacing v0.2.3's table per world.
  - `intern(definition, property values) → StateId` canonicalises the
    values (orientation under the definition's symmetry), hashes, and
    returns the existing id for that hash or appends a row. Finding the
    hash with a different definition or values is fatal
    (`invariant/block-state/unique-state-hash`); interning past 2³² is fatal.
  - `find(StateHash) → StateId?`; `parse(text) → StateId?` and
    `text(StateId)`; and per definition a **dense index** of its states by
    property values (mixed radix over its domains, at most 2¹⁰ entries), so
    `withOrientation(id, r)` and `with(id, name, value)` are array lookups,
    never an intern.
  - **Every state of every definition is interned when definitions load**
    (about 100 today), in a fixed order: definitions as loaded, then their
    dense index order. The intern-on-first-sight path exists and is tested,
    but nothing else uses it yet.
  - Single-threaded here: rows live in storage that never moves, so the
    concurrent version (reads by id without a lock, a short lock to intern)
    changes the locking, not the layout.
- **Palette entries become `StateId`s:** `Brick<StateId>`. Everything that
  held `BlockState{type, orientation}` holds a `StateId` and asks the state
  table for what it needs: chunks, meshers, tools, placement, preview and
  ghosts, hands and hotbars, the scenario loader (scene operations keep
  their block names and rotation indices as input, resolved when the
  scenario loads), harness checks, and tests. `BlockState` is removed.
  Code resolves the ids it needs before the loop that uses them
  (`world/block-states`, retrieval ahead of time): a tool its states when it plans
  an action, the meshers one table row per palette entry; nothing per cell,
  per face or per frame interns or hashes.
- **The digest's `H(s)` becomes a function of the state hash:** the state
  hash's first 8 bytes, little-endian, reduced mod 2⁶¹ − 1. Digests then
  agree across processes and runs, so the v0.1 scene's digest and a uniform
  chunk's are pinned in tests. The reverse lookup hashes the `StateId`
  itself (in-process only).
- **`ChunkData` becomes `Chunk`** (`world/chunk`): the single-threaded
  stand-in for the chunk actor, held by `ChunkWorld`. Raycasting within the
  chunk and the emitter set move into `Chunk` from `ChunkWorld`, which keeps
  the world's duties: cells to chunks, edits outside the chunk rejected,
  the generation counter, dirtiness, the mesher setting.
- **Frame pointers in every build** (`-fno-omit-frame-pointer`), so
  `perf record --call-graph fp` gives call graphs with no system setting.
- **Engine comments speak in units** (the glossary's `unit`).

### Stand-ins
- **Every state interned at load:** until states also arrive at run time
  (chunk-blob loads with persistence, generator palettes in v0.2.11 and v0.3,
  player-created blocks later).
- **A single-threaded state table:** until states are interned off the
  frame thread (workers, v0.2.23 onwards).
- **Definitions in JSON:** until the grammar (`data/grammar`).
- **Materials per block type** (a face's material id is its type's): until
  materials are their own definitions (open in `render/block-textures`).

### Out of scope
Grammar loading; integer and reference properties and the world-level
records they name; superclass blocks and drop tables; player-created
definitions; persistence (saved chunk blobs carry states with their
reconstruction once saves exist); concurrent interning; minting outside the
tool; definitions whose appearance varies with a non-orientation property
(the fixtures' properties change identity, not looks).

### Acceptance criteria
Headless:
1. Build + `ctest` pass, Debug and Release, Clang, `-Werror`, zero
   warnings, with frame pointers.
2. Every v0.2.3 capture is pixel-identical (the `greedy` reference, the
   `quad_*` comparisons within their budget); `--check-absorbance` passes.
3. Identifier tests: `Ulid` text round-trips for 0, the maximum, and random
   values; lower case parses; `I`, `L`, `O`, `U`, wrong lengths and a first
   character above `7` are rejected; BLAKE3 matches its published vectors.
4. State-hash tests: pinned canonical texts and hashes for a fixture
   definition's states; adding an optional property to the fixture leaves
   every existing hash unchanged, and adding a mandatory one changes every
   hash; reordering a domain's values changes no hash; the initial values
   change no hash; every coset of every symmetry has a distinct
   orientation text that parses back to it; every interned state's hash is
   distinct.
5. Round trips, for every state of every shipped definition and fixture:
   `StateId` → (ULID, named property values) → `intern` → the same id;
   → state hash → `find` → the same id; → text → `parse` → the same id;
   and the dense index agrees with `intern`.
6. Loader: missing, malformed and duplicate ULIDs, an unknown or reserved
   property name, a bad domain, and a definition over 2¹⁰ states are each
   rejected naming the file (negative fixtures, as `tests/blocks_bad`).
7. Digests: the v0.1 scene's and a uniform chunk's digests equal pinned
   values; the v0.2.2 and v0.2.3 equivalence tests pass with `StateId`
   palette entries.
8. The minting tool (CTest): well-formed, distinct, monotonic ULIDs;
   `--add` gives a ULID only to definitions without one, is idempotent,
   and leaves the rest of each file byte-identical.
9. `ChunkData` and `BlockState` no longer exist in `src/`; raycasting and
   emitters are `Chunk`'s; the world tests pass unchanged in meaning.

Display-required:
10. The v0.1 world plays unchanged (owner spot-check).

### Measurements
- Intern cost per state (hash and table insert), and the time to load the
  definitions and intern every state.
- The state table's memory per state, and the number of states per
  shipped definition.
- Whether anything per cell or per frame interns (a counter, expected 0
  after load).

## v0.2.5 — Packed quads, translucent merging and a cutout block
- Status: **CLOSED 2026-11-27.** Criteria 1–10 pass; 9 and 10 confirmed by
  the owner. Built in steps a–e; step b (the fragment's cell from its quad)
  was tried and reverted, and `log_columns`' pixels were found to be
  texel-seam rounding. Cutout faces have a mesh array of their own.
  Captures are pixel-checked from here on (shared rules). Depends on
  v0.2.4.
- **Claim:** every mesh covers the same faces as before, each with the
  appearance the per-cell rule gives it, at about a tenth of the bytes;
  translucent faces merge like opaque ones and absorbance stays exact; a
  cutout block meshes and draws by its own culling rule. **Falsifying
  tests:** the face-set equivalence test finds a unit face, frame or tile
  that differs from the per-cell rule's; a mesh is not at most a tenth of
  its v0.2.4 bytes; `--check-absorbance` or an order-invariance comparison
  fails; a capture differs beyond what is listed below.
- **Builds on:** v0.2.4; `world/chunk-meshing` (the face rule, cutout,
  per-representation meshing), `render/block-textures` (appearance ids,
  variant sets chosen per fragment, connected frames),
  `render/transparency` (exact absorbance from closed boundaries; cutout
  in the G-buffer), `render/gpu-driven` and `sim/concurrency-model`'s
  "Meshes and the GPU" (vertex pulling, sized ahead of the mesh pool).
- **Also in this release** (v0.2.4's dispositions): the `log_columns`
  tile flips and the appearance id's width; inner corners of connected
  glass frames (owner, 2026-11-27). The pinhole cracks at T-junctions stay
  deferred (owner): nothing shows on GPU hardware.

### Scope
- **The packed quad: 8 bytes, pulled by the vertex shader** (provisional
  layout, a named struct with pack and unpack functions and one place that
  defines the bits; the shader mirrors it):

  | Bits | Field |
  |---|---|
  | 0–17 | x, y, z of the quad's minimum cell in the chunk, 6 bits each |
  | 18–23, 24–29 | width − 1 and height − 1 along the face's bit and row axes (1–64 each) |
  | 30–32 | face direction (`orient::Face`) |
  | 33–36 | translucent faces: which of the quad's four sides are framed (below); opaque and cutout: 0 |
  | 37–40 | translucent faces: which of the quad's four corners carry an inner-corner frame (below); otherwise 0 |
  | 41–63 | appearance id, 23 bits |

  The vertex shader takes the quad from `gl_VertexIndex / 4` and the corner
  from `gl_VertexIndex % 4`, in the unit cube's corner order scaled along
  the face's axes (so a 1×1 quad is exactly today's face); one static index
  buffer serves every mesh. Positions are integers relative to the chunk's
  origin, rebased on the CPU as today. A mesh is two arrays of `uint64_t`
  (opaque and cutout, translucent), read by the shaders as storage buffers
  (host-visible, as today; device-local is v0.2.6).
- **Appearance ids on the GPU:** the state table's appearance payloads
  (layer, material, packed texture info) are uploaded as one storage buffer
  indexed by appearance id, grown when the table grows; the shaders read the
  payload from it. **23 bits** of id (8 million payloads) are what is left
  beside the geometry and frame bits, and are enough for a long while (the
  shipped blocks have at most 252: 42 states × 6 faces); overflowing them is
  fatal, as state ids are. No bits are spare: ambient occlusion or
  per-vertex light needs about 8 bits per quad, so it brings a new layout or
  a second stream either way. The owner's offer of wider ids embedding
  payload bits is not taken: the payload (a 32-bit layer, a material and
  10 bits of texture info) doesn't fit beside the geometry in 8 bytes, and
  one lookup per vertex is cheap. Recorded so it can be revisited if the
  layout changes.
- **Every mesher emits packed quads:** the per-cell rule emits 1×1 quads in
  cell order, the bitmask mesher its merged (or, `unmerged`, 1×1) quads; the
  uniform paths likewise. `MeshVertex` and the four-vertex quad are gone
  from world meshes (the preview ghosts keep their own small vertex format:
  they are a few faces rebuilt per frame).
- **F3 outlines from the quads:** the wireframe pass pulls each quad's four
  edges from the same arrays (8 line vertices per quad), so meshes carry no
  outline list (`WorldMesh::edgeLines` goes). The `overlays` and `resize`
  captures keep drawing one outline per quad.
- **Translucent faces merge, with frames by quad side.** A connected frame
  marks each edge of a translucent face whose in-plane neighbour doesn't
  continue the surface (`render/block-textures`). Within a merged quad every
  interior edge continues, so only the quad's sides can be framed, but one
  side could mix framed and unframed edges, which no fixed-size quad can
  describe. So **translucent merging is constrained:** a quad grows only
  while each of its four sides stays uniformly framed or unframed (the
  in-plane neighbours along a side all continue the surface, or none
  does), and its four side bits then describe its frames exactly. The merge
  key is the appearance id plus whether the face shows the surface layer
  (against air, or a translucent group of higher type id; never against
  opaque, `render/block-textures`), which is the mesh's, not the state's.
  The fragment shader picks the connected tile from which of its cell's
  edges lie on a framed side (the edges at the quad's border, where the bit
  is set), so the per-cell rule's 1×1 quads carry exactly its frame bits,
  and the equivalence test compares them face by face. The constraint
  costs some quads on jagged outlines; the measurement says how many.
- **Inner corners of frames** (owner, 2026-11-27): at a concave corner of a
  glass region (the inside of an L) the corner cell's two edges both
  continue, so neither carries a band, but its diagonal neighbour doesn't,
  and the two bands meeting there stop a band's width short. A face's
  **corner bit** is set where both edges at a corner continue and the
  diagonal in-plane neighbour doesn't continue the surface; the fragment
  shader then draws that corner's square from the fully framed tile, over
  the face's edge tile, so the 16 edge tiles stay (no 47-tile set). A
  corner is one cell, so a quad carries its four corners' bits with no
  further constraint on merging; the per-cell rule computes the same bits,
  and the equivalence test compares them.
- **Positional tiles chosen per fragment for translucent faces too:**
  `random` and `matched` tiles come from world position in the shader, as
  for opaque faces; the CPU no longer resolves them for world meshes
  (`resolvePositional` stays for the ghosts).
- **The cell a fragment hashes comes from the quad, not the interpolated
  position:** the vertex shader passes the quad's minimum cell and extents
  flat, and the fragment shader takes the cell as that corner plus the
  floor of its position within the quad, clamped to the quad. This is the
  candidate fix for the `log_columns` flips (merged quads picking a
  neighbour's tile at cell edges); the captures say whether it suffices.
  **Outcome (v0.2.5b, owner, 2026-11-27):** it didn't, and was reverted for
  opaque faces: the `log_columns` pixels are texel-seam rounding inside
  merged quads, not tile flips, and the clamp made the meshers disagree at
  cell edges (`RELEASES.md`). Translucent faces keep the clamp, which their
  frames need.
- **Translucent faces merge, whatever their T-junctions do** (owner,
  2026-11-27): merging is the desired end state, so any specks of wrong
  absorbance at T-junctions are recorded, like the opaque pinholes, for
  later. No quad is enlarged: the opaque cracks stay deferred, and an
  enlarged translucent quad would count absorbance twice
  (`render/transparency`).
- **The cutout visibility class** (`world/chunk-meshing`): a definition
  marked `"cutout": true` is drawn in the G-buffer pass with an alpha test
  (texels below 0.5 discarded) and is opaque for every other purpose
  (lighting, shadows later). Its culling rule:
  - **a cutout cell never hides a neighbour:** an opaque or translucent
    face against it is emitted;
  - **an opaque neighbour hides a cutout face;**
  - **between two cutout cells of one block type the faces are culled**
    (decided here: one rule with translucent groups, fewer faces and less
    overdraw; foliage may revisit it once it exists), and between two
    different cutout types both faces are emitted.
  The bitmask mesher builds a cutout mask per cutout type present (like
  translucent groups), culls by word operations, and merges cutout quads
  like opaque ones (equal appearance id). **A test cutout block** ships: a
  grate (an iron lattice with transparent holes), its texture made by the
  texture generator from a recipe. It is not in the v0.1 scene, so the
  existing captures don't change; a new scenario shows it.
- **Tinted glass stands in for water** until fluids: no water block is added.
- **Test-only APIs:** pack and unpack a quad; decompose a mesh into unit
  faces with their payload and, for translucent faces, their frame bits.

### Stand-ins
- **Host-visible meshes:** until v0.2.6's mesh pool.
- **The quad layout is provisional:** the 23-bit appearance id and the
  frame bits are revisited when ambient occlusion or per-vertex light
  arrives.
- **Tinted glass as water:** until fluids.
- **Cutout culling between two of one type, single-sided and untinted
  cutout:** until foliage exists to judge it by; leaves will probably want
  two-sided cutout with a translucent interior and surface textures
  (owner, 2026-11-27; `render/transparency`).
- **Ghosts on their own vertex format:** until ghosts are drawn from packed
  quads, if ever (no release needs it).

### Out of scope
The mesh pool, device-local buffers and GPU culling (v0.2.6 onwards);
ambient occlusion and per-vertex light; the clear-glass fast path and water
(`render/transparency`); real foliage; materials decoupled from block types;
any change to the merge rule's shape beyond the translucent side constraint.

### Acceptance criteria
Headless:
1. Build + `ctest` pass, Debug and Release, Clang, `-Werror`, zero
   warnings.
2. With every mesher, every v0.2.4 capture is pixel-checked against its
   v0.2.4 reference for that mesher, except glass at inner corners, which
   now shows its corner frames; with `greedy`, translucent surfaces are
   also pixel-checked against the `per-cell` captures (merging is
   invisible). Exact differences are reported, and the visible ones (the
   corners) are inspected; then the new captures become the reference.
   `--check-absorbance` passes with every mesher, and the order-invariance
   comparisons pass.
3. The `quad_*` pairs are pixel-checked against each other (merging is
   invisible). `log_columns`, greedy against per-cell, is reported: the
   cell-from-quad change was tried and reverted (v0.2.5b in `RELEASES.md`),
   and its pixels are texel-seam rounding, not tile flips.
4. The face-set equivalence and rep-swap tests pass on packed quads, now
   including merged translucent faces: decomposed into unit faces, every
   mesher's output equals the per-cell rule's faces, payloads, frame bits
   and corner bits exactly, and every representation gives the same bytes.
5. Packed-format tests: pack and unpack round-trip at every field's
   extremes (cells 0 and 63, extents 1 and 64, every direction, side bits,
   appearance ids 0 and 2²⁴ − 1); the shader's unpacking agrees with the
   C++ (a compute or vertex readback of a pinned set of quads).
6. Translucent merging tests: a glass slab merges to one quad per side with
   its four sides framed; an L-shaped and a holed region merge into quads
   whose side bits reproduce the per-cell frame bits; the L's inner corner
   and the hole's four corners carry corner bits, and a convex corner
   doesn't; an interface between two tints is framed once; glass against
   stone is unframed and merges.
7. Cutout tests: the culling rule on every side and against each class;
   two of one cutout type cull, two types don't; cutout quads merge; a
   uniform cutout chunk meshes to its six sides; the new `cutout` scenario
   captures the grate in front of stone and glass, with zero validation
   errors.
8. Bytes: every mesh in the `--time-meshers` cases is at most a tenth of
   its v0.2.4 size (vertices, indices and outlines then; quads now).

Display-required:
9. The v0.1 world plays unchanged; glass shows merged quads in F3, with its
   frames unchanged except closed inner corners; the grate's holes show what
   is behind it (owner).
10. Translucent T-junctions: no specks of wrong tint visible close up, at
    grazing angles or at distance (owner; if any show, they are recorded
    and dispositioned, not fixed here).

### Measurements
- Bytes per mesh, v0.2.4 against v0.2.5, for the `--time-meshers` cases
  and the v0.1 scene.
- Mesh time per mesher (emission should fall with the bytes), and the
  translucent quad count: unmerged, merged without the side constraint
  (counted, not drawn) and with it.
- GPU frame time for `perf-1080p` on this machine's HD 620, v0.2.4 against
  v0.2.5 (`--gpu-report`): vertex pulling against vertex attributes.
- The appearance payload buffer's size, and the largest appearance id in use.

### Sources
- [voxel.wiki, vertex pulling](https://voxel.wiki/wiki/vertex-pulling/) and
  [cgerikj, binary-greedy-meshing](https://github.com/cgerikj/binary-greedy-meshing):
  8-byte quads pulled in the vertex shader, one index buffer for every mesh.

## v0.2.6 — The mesh pool
- Status: **CLOSED 2026-11-27.** Criteria 1–8 pass; 8 confirmed by the
  owner. Criterion 9 (the 1050M A/B) moved to v0.2.7 (owner: no access to
  that machine for now); its HD 620 half is done. Built in steps a–d. Depends on v0.2.5. To be built
  in steps a–d (below), each committed with its own checks.
- **Claim:** meshes live in device-local memory as ranges of a few large
  pool buffers, arrive through bounded staging within a per-frame upload
  budget, and are released when the GPU's timeline says nothing can read
  them, so meshes upload and retire without stalls and the pool's health
  metric stays sound under sustained churn. **Falsifying tests:** a capture
  fails its pixel check against v0.2.5; synchronisation validation reports
  an error; a staging block or pool range is reused before its timeline
  value completes (debug audit); in the soak test a frame waits on the GPU
  beyond its frames-in-flight wait, a frame's uploads exceed the budget, a
  mesh that fits the budget waits more than one frame, the mesh path
  allocates in steady state, or the health metric falls below its recorded
  floor.
- **Builds on:** v0.2.5 (packed quads pulled through buffer device
  addresses, which a pool range serves as well as a buffer);
  `sim/concurrency-model`, "Meshes and the GPU" (staging blocks and their
  lifecycle, the descriptor path, range management, the record list,
  deferred release, the invariants); `render/gpu-driven`;
  `engine/reference-hardware`; `deps` (VMA's virtual allocator).
- **What the step is** (owner, 2026-11-27): from a buffer per mesh, written
  by the CPU and read by the GPU wherever it lives, to a GPU-resident mesh
  store managed by the engine. Three concerns, kept apart: **addressing**
  (meshes are ranges in a few large buffers, so a draw, and later one
  culling pass, reaches any mesh by offset; the same on every GPU);
  **lifetime** (release by timeline value, uploads within a budget; the
  same on every GPU); **placement** (device-local memory, reached through a
  staging copy: on a discrete GPU, VRAM instead of system RAM across PCIe;
  on an integrated GPU one memory either way, so the copy buys nothing and
  costs little, since uploads are small next to what a frame reads).

### Scope
- **a. Timeline semaphore and deferred release.** One timeline semaphore
  counts submitted frames; a frame's submission signals its value, and the
  CPU waits on a value (the frame `kFramesInFlight` back) instead of a
  per-frame fence. Binary semaphores stay for acquire and present.
  Everything retired (a replaced mesh's buffers, readback buffers, later
  staging blocks and pool ranges) goes on a **release queue** tagged with
  the value of the last submission that could read it, and is freed once
  the semaphore reaches it; the frame-number bookkeeping (`retiredMeshes_`)
  goes. No visible change.
- **b. Placement: staging into device-local memory.**
  - **Staging blocks:** a pool of host-visible, sequential-write blocks of
    **64 KB** (a placeholder), created only by the frame thread through
    VMA, in a batch at startup and more between frames when the pool runs
    low, up to a **memory cap** (a placeholder, 16 MB). Free blocks are a
    mutex-guarded stack of indices (`std::vector` plus `std::mutex`,
    capacity reserved for the cap). A mesh is written into a **chain of
    blocks**, never sharing a block with another mesh. Each block carries
    its lifecycle state (free, filling, handed off, in flight, returned),
    checked on every transition in every build (built-in checks, below).
  - **Producer, single-threaded for now:** the mesher still writes its
    `WorldMesh` vectors (meshing straight into staging is v0.2.32's); the
    producer copies them into a block chain and hands a **descriptor**
    (render item, content version, chain, lengths, origin) to the frame
    thread through the mutex-guarded descriptor vector the design
    describes, swapped once per frame with `try_lock`. Latest version wins
    per render item (`invariant/concurrency/mesh-never-older`). A shortage
    of blocks leaves the mesh stale and retries next frame; nothing waits.
  - **Copies:** the frame thread records the copies at the start of the
    frame's command buffer (`vkCmdCopyBuffer` with one region per block),
    then a barrier from transfer writes to vertex and storage reads, so a
    mesh is drawn the frame it arrives; the blocks go in flight with the
    frame's timeline value and return after it.
  - **Device-local buffers, still one per mesh array** in this step, so the
    placement change is measured on its own. One path on every GPU
    (owner, 2026-11-27): a direct write on integrated GPUs is a later
    optimisation, at one point, if a measurement asks.
- **c. The pool and the record list.**
  - **Pool buffers:** device-local buffers of **64 MB** (a placeholder),
    created through VMA, with storage and device-address usage and the
    transfer destination; more are added when an allocation doesn't fit
    (up to a cap), never per mesh. A `VmaVirtualBlock` per buffer keeps
    its ranges (TLSF), owned by the frame thread alone. A mesh's three
    arrays (opaque, translucent, cutout) are one range, an 8-byte-aligned
    run of quads, with the array offsets in its record.
  - **Upload budget:** at most **4 MB** of copies per frame (a
    placeholder); a descriptor that doesn't fit waits for the next frame,
    oldest first. Allocation happens when the copy is recorded.
  - **The record list,** rebuilt every frame: one fixed-size entry per
    drawable render item (pool buffer and range, quad counts per array,
    origin relative to the camera, flags), written into a host-visible
    buffer, one per frame in flight
    (`invariant/concurrency/record-buffer-not-shared`). Until v0.2.17's
    GPU culling it is drawn by a CPU loop, **one draw per item and array**,
    with the range's device address and the origin in push constants; the
    G-buffer, cutout, translucency and F3 passes read the same list. Only
    completed uploads enter it.
  - **Deferred release:** a replaced or retired item's range is freed by
    timeline value, as in step a.
  - **The move primitive** (owner, 2026-11-27: mechanism, no policy): copy
    a live range to a newly allocated one on the GPU, within the upload
    budget, point the next frame's record at it, free the old by timeline
    value. Nothing calls it automatically; a test and the soak's
    compaction option (below) do.
  - **The health metric:** per pool buffer and overall, the largest free
    range over total free space, and occupancy (live over capacity), from
    `vmaCalculateVirtualBlockStatistics`; shown in F1 (counters are
    v0.2.7's) and printed by the soak.
  - **`VK_EXT_memory_budget`,** where present, is reported at startup and
    in F1, not yet used for sizing.
- **d. The soak test.** A scenario field, `render.soak`
  (`{"copies": n, "churn": per_second, "seed": s, "frames": f}`), makes the
  renderer hold n render items besides the world's: copies of the
  chunk's mesh, at seeded origins on a grid around it, each altered so
  sizes spread from a few KB to the full mesh and beyond (a seeded prefix
  of its quads, or the quads repeated with offsets, for a spread over a
  decade or two), replaced at the churn rate (a new size for the same
  item, or a retire and a new item), so ranges free and reallocate in
  mixed sizes for f frames. The scenario's world is the v0.1 scene. An
  option, `"compact": true`, moves the worst-placed ranges within the
  budget each frame when the metric falls below its floor, to show
  whether moving helps; off by default. At the end it prints frame-time
  percentiles, waits, budget overruns, upload latency (frames from
  descriptor to drawn), the metric over time, occupancy, allocations on
  the mesh path, and staging high-water.

### Built-in checks (owner, 2026-11-27)
Buffer lifetimes go wrong quietly, so the mesh path checks itself with
fatal checks (`FATAL_UNLESS`) in every build, each a compare or a counter
per event:
- **Staging block state:** one byte per block holds its lifecycle state,
  and every transition checks the state it leaves (a double return, reuse
  while in flight, a block in two chains).
  `invariant/concurrency/staging-block-one-owner` becomes this check.
- **Timeline values:** each submission's value is the previous plus one;
  the release queue's values never decrease; nothing is freed unless its
  value is at or below the semaphore's completed value (read once per
  frame).
- **Generations:** a pool range is named by (buffer, offset, generation),
  and the render table keeps the live generation; a record, move or free
  that doesn't match it is fatal (a double free, a stale reference).
- **Never older:** installing a descriptor checks its content version
  exceeds the installed one (`invariant/concurrency/mesh-never-older`
  becomes this check).
- **Budget and bounds:** a frame's recorded copy bytes fit the budget;
  every allocation lies inside its buffer; a mesh's quad counts × 8 equal
  its range's size.
- **Waits time out:** waiting on the timeline semaphore takes a timeout (2 s,
  a placeholder) and is fatal past it, reporting the awaited and completed
  values, so a missing signal is a report rather than a hang;
  `VK_ERROR_DEVICE_LOST` stays fatal.
- **VMA's own assertions in every build:** `VMA_ASSERT` is defined as the
  engine's fatal check, which covers the virtual allocator too;
  `VMA_HEAVY_ASSERT` stays off.

Spot checks, at most once a second (a placeholder), not per frame:
- **The record list:** every record names a live range of matching
  generation whose upload was recorded in this frame or earlier.
- **Conservation:** staging blocks by state sum to the total; bytes in
  live ranges equal the allocator's used bytes.

Not built: a GPU-side bounds check on quad reads (every shader would carry
it; buffer device addresses have no robust access to fall back on). Debug
only, later, if something points there.

### Stand-ins
- **One producer, the main thread:** until v0.2.31's workers and v0.2.32's
  concurrent meshing; the staging pool and descriptor vector are built for
  them already.
- **Copy from vectors into staging:** until meshing writes straight into
  staging (v0.2.32).
- **A CPU draw loop over the record list:** until v0.2.17's compute
  culling and indirect-count draws.
- **The placeholders:** 64 KB blocks, a 16 MB staging cap, 64 MB pool
  buffers, a 4 MB per-frame budget, the metric's floor; the soak sets the
  last.
- **Moving without a policy:** until the soak or real sessions show
  fragmentation building up.
- **One graphics queue:** a transfer queue only if uploads are shown to
  compete with rendering.

### Out of scope
GPU culling, indirect draws and the connectivity flood fill (v0.2.17);
concurrent meshing, real workers and meshing into staging (v0.2.31,
v0.2.32); render residency and priorities (v0.2.16, v0.2.33); a transfer
queue, staging in the BAR window, paging; a compaction policy; direct
writes on integrated GPUs; sizing from `VK_EXT_memory_budget`.

### Acceptance criteria
Headless:
1. Build + `ctest` pass, Debug and Release, Clang, `-Werror`, zero
   warnings.
2. After each step, every capture is pixel-checked against v0.2.5's with
   every mesher, `--check-absorbance` and `--check-quads` pass, and the
   order-invariance comparisons pass; synchronisation validation reports
   no error.
3. Staging: the block lifecycle's debug assertions hold through every
   headless run and the soak; a unit test drives a block through every
   state and checks each illegal transition is fatal; a shortage defers a
   mesh without waiting (a test with a tiny cap).
4. Pool: tests of allocation, free and move bookkeeping (a moved range's
   contents equal the original's after the copy, read back), freeing only
   after the timeline value, a new pool buffer when one is full, and the
   health metric on constructed layouts.
5. Soak, headless on lavapipe (a short run in `headless_check.sh`, a long
   one by hand): no frame waits on the GPU beyond its frames-in-flight
   wait; no frame's copies exceed the budget; every mesh that fits the
   budget is drawn the frame after its descriptor or sooner; no
   allocation on the mesh path in steady state
   (`invariant/concurrency/mesh-path-no-allocation`, a counter); staging
   stays under its cap; the health metric stays above its floor without
   compaction, or the run says how far it falls and whether `compact`
   recovers it (recorded either way).
6. The record list is written only to the buffer of a frame whose timeline
   value has completed (a debug audit).
7. Every built-in check fires: a test per check (Release and Debug) drives
   the mistake it guards against (a double return, a free before its
   value, a stale generation, an older descriptor, a copy over budget, a
   range outside its buffer, a wait on a value never signalled, a corrupted
   count for each spot check) and expects the fatal report.

Display-required:
8. The v0.1 world plays unchanged on the HD 620, edits and F3 included
   (owner).
9. The soak at scale on the GTX 1050M, v0.2.5 against v0.2.6 (owner,
   2026-11-27: one A/B run): GPU frame time with many copies, meshes in
   VRAM against meshes in host-visible memory, and the same on the HD 620.
   **Moved to v0.2.7** (owner, 2026-11-27); the HD 620 half was run here.

### Measurements
- Per step: `perf-1080p` GPU time on the HD 620 against v0.2.5; step b
  and c's on the 1050M with the soak (criterion 9).
- The soak: frame-time percentiles (p50, p99, max), upload latency,
  budget use per frame, staging high-water, pool occupancy, and the health
  metric over a long run, with and without `compact`.
- The cost of a mesh's trip: producer copy into staging, recording, GPU
  copy time (timestamps), for the v0.1 scene's mesh and the largest soak
  mesh.
- Memory heaps and types each machine reports, and where VMA placed
  staging, pool and record buffers.

## v0.2.7 — Operations: logging, counters, profiling and the developer views
- Status: **CLOSED 2026-11-29.** Criteria 1–11 pass; 9–11 confirmed by
  the owner (9 without an AltGr layout, owner). Built in steps 0 and a–d. Depends on v0.2.6. To be built
  in steps a–d (below), each committed with its own checks.
- **Claim:** everything the engine measures is a named counter, gauge or
  histogram in one registry, seen in the F1 dashboard and dumped by headless
  runs; every log line goes through one logger, which never blocks the frame
  for long; a fatal check leaves a report that says what failed and where;
  Tracy shows CPU and GPU zones when compiled in, and with it compiled out
  the captures are unchanged; every developer screen and feature is
  reachable by a function key or Right Alt + a mnemonic, and by name from a
  scenario. **Falsifying tests:** a measurement printed or shown anywhere
  that doesn't come from the registry; a headless dump missing a registered
  metric; a histogram's percentile off by more than its bucket's width; a
  fatal check whose report lacks the check, the frame or the thread; a
  capture that fails its pixel check against v0.2.6 with profiling compiled
  in or out; a feature with no mnemonic, or a scenario that can't open it.
- **Builds on:** v0.2.6 (its ad hoc statistics: frame and GPU pass times,
  mesh stats, upload statistics, the pool's health, staging, the allocation
  counter, the soak's report); `engine/telemetry` (logging, the registry,
  log-linear histograms, fatal-check reports, the developer UI's layout);
  `deps/profiling` (Tracy); `input/debug-keys` (the two tiers, owner,
  2026-11-27); `render/dev-ui`; `data/cheap-invariants`.
- **Also in this release:** the 1050M placement A/B carried from v0.2.6
  (owner, when the machine is available); `VK_EXT_device_fault` in the
  device-lost report where the driver has it; **step 0**, the third-party
  sources vendored under `third_party/` (owner, 2026-11-29;
  `deps/acquisition`).

### Scope
- **a. The logger and fatal-check reports.**
  - **Levels** (trace, debug, info, warn, error) and **channels** per
    subsystem (`engine`, `render`, `vulkan`, `mesh`, `world`, `input`,
    `scenario`, `assets`), each with a level threshold; a call below its
    channel's threshold costs a branch.
  - **Records** are fixed-size (time, frame, thread, level, channel, a
    message of up to 240 bytes, longer ones truncated and marked), written
    into an **in-memory ring** of 4,096 records (placeholders) under a short
    lock; nothing on the logging path allocates.
  - **Sinks:** stderr, as today (the headless scripts read it; the
    `[sandbox]` prefix stays), and a **file** (`--log FILE`; default none),
    written from the ring by the frame thread between frames, so a turn or
    a frame never waits on a disk.
  - **Rate limiting per call site:** a site that logs more than N lines a
    second (a placeholder, 20) is suppressed and reports how many it
    dropped once a second.
  - **Every `std::fprintf(stderr, ...)` in the engine** goes through it; the
    validation layer's messages go to the `vulkan` channel.
  - **Fatal-check reports:** `FATAL_UNLESS` logs the check's message, the
    source location, the frame, the thread (and the actor and turn once
    actors exist, v0.2.23), flushes the ring's tail to stderr and the file,
    then aborts. A device-lost error adds `VK_EXT_device_fault`'s
    description and fault addresses where the driver provides them.
- **b. The registry.**
  - **Metrics:** counters (monotonic), gauges (last value) and histograms
    (`engine/telemetry`'s log-linear scheme: each power of two split into S
    linear sub-buckets; integer inputs; fixed memory per metric; merging is
    adding counts). A metric is registered once by name
    (`render.gpu.gbuffer_ns`, `mesh.upload.bytes`, `pool.contiguity_min`,
    …), with a unit and, for histograms, a range and S.
  - **Per-thread accumulation, merged once a frame** by the frame thread;
    **windows:** this frame, the last second and the last minute, summed
    from a ring of 12 five-second histograms (owner, 2026-11-29: a
    per-second ring cost about 4 MB for the engine's metrics), so
    percentiles don't jump about.
  - **Everything v0.2.6 measured moves into it:** frame time, GPU pass
    times (the `--gpu-report` table becomes a registry readout), the mesh
    rebuild, uploads (bytes, copies, latency, waiting), staging (blocks by
    state, high-water), the pool (ranges, buffers, occupancy, contiguity,
    fragmentation refusals), waits, install time, the mesh path's
    allocations and growth; the soak's report is computed from the
    registry.
  - **Headless dump:** `--dump-telemetry FILE` writes every metric at exit
    as JSON (histograms as their counts, so percentiles can be recomputed
    exactly offline); `headless_check.sh` dumps for the soak and checks its
    criteria from the dump.
- **c. Tracy.**
  - The client, vendored (step 0), behind a CMake option
    (`SANDBOX_PROFILING`, off by default); with it off, every macro is
    empty and the client isn't built.
  - **CPU zones:** the frame loop's phases (input, simulation, meshing,
    staging, install, record list, recording, submit, present), the
    mesher's phases, and the logger's flush; **frame marks** once a frame.
  - **GPU zones:** each render-graph pass, from Tracy's Vulkan context
    (its own timestamp queries, beside the existing ones).
  - **Locks:** the staging pool's and the descriptor queue's mutexes as
    Tracy lockables, so contention shows once there are workers.
  - **Messages and plots:** log lines above `info` as Tracy messages; a few
    gauges plotted (frame time, upload bytes, pool occupancy).
  - **The viewer** is built separately from Tracy's tree at the pinned
    version (Debian 13 doesn't package it); `BUILD.md` says how.
- **d. The developer views** (`input/debug-keys`, two tiers, owner,
  2026-11-27).
  - **Screens on the function keys:** F1 the stats dashboard over the
    registry, tabs per subsystem (frame and GPU passes; meshes, uploads and
    the pool; world; input), each readout a registered metric with its
    current value and its p50, p90 and p99 over the last second; F2 the
    buffer view (as today); F3 tuning panels in tabs (lighting, the
    translucency panel that was F9); F4 the inspector under the crosshair
    (the targeting readout grown into a panel); F5 a launcher listing every
    screen and feature with its key, searchable; F6–F10 favourites (none
    bound by default in this release; the binding UI is the launcher's).
  - **Features on Right Alt + a mnemonic:** W wireframe, O orientation axes,
    L light gizmos, H the light-count heatmap, T targeting readout, I input
    readout, E edit-set preview, B bounds. Holding Right Alt alone draws the
    legend (each feature, its letter and whether it is on). Right Alt is
    read as a physical key, never through typed characters.
  - **Scenarios open screens and features by name** (`view.screens`,
    `view.features`; `view.overlays` is rejected with the names that
    replaced it, like v0.2.0's flags). The headless scenarios that open
    overlays today are converted.
  - **No text panels in the compared captures** (owner, 2026-11-29). A
    pixel comparison of ImGui text mostly shows that ImGui's text drawing
    hasn't changed, and masking its live values with rectangles in
    `compare_captures.sh` broke each time a panel moved or grew, or the
    window size changed.
    - The headless scenarios open no screens (F1 to F10) and no text
      features (the targeting and input readouts). `lit`, `lighting`,
      `resize` and `hotbar` drop theirs; `overlays` keeps only the
      world-space features (wireframe, bounds, orientation axes, light
      gizmos, the heatmap), which a scenario fixes as fully as the world.
    - Panels are checked without pixels: their values through the
      registry's dump (step b), and that every screen and feature opens
      by name through the UI's state (acceptance 8).
    - `compare_captures.sh` loses its table of mask rectangles; no script
      or test holds coordinates. `imgdiff.py --mask` stays for comparing
      one pair by hand.
    - A capture with panels, to look at by eye, may be written outside
      the comparison (not gated).

### Stand-ins
- **No actors yet:** fatal reports name the frame and thread; actor and
  turn come with the Dispenser (v0.2.23).
- **One thread produces metrics today:** the per-thread accumulation is
  built and tested with a second test thread, used by workers from v0.2.31.
- **Placeholders:** the ring's 4,096 records and 240-byte messages, the
  rate limit, S and ranges per histogram, the window lengths.
- **Favourites unbound by default:** until v0.2's terrain and goal views
  exist to fill them.

### Out of scope
Remote telemetry and crash upload; log rotation; a player-facing settings
screen for the keys; layouts beyond Dear ImGui's own ini file; Tracy's
memory profiling of the whole process (the mesh path's counter stays ours);
device-lost recovery (a report only).

### Acceptance criteria
Headless:
1. Build + `ctest` pass, Debug and Release, Clang, `-Werror`, zero
   warnings, with `SANDBOX_PROFILING` off and on.
2. Every capture pixel-checks against v0.2.6's with every mesher, profiling
   compiled out and in; the soak, absorbance, quad and fault checks pass.
3. Logger tests: levels and thresholds; records truncated at the limit,
   marked; the ring wraps and keeps the newest; rate limiting drops and
   reports; the file sink holds what stderr held; nothing on the logging
   path allocates (the v0.2.6 counter).
4. Histogram tests: every percentile of seeded distributions (uniform,
   exponential, bimodal, a single value) within one bucket's width of the
   exact one; merging two equals recording both; per-second and per-minute
   windows sum correctly across the ring's wrap; recording allocates
   nothing.
5. Registry tests: registering twice is fatal; two threads' increments
   merge to the total; a dump lists every metric with its counts, and
   reading a dump back gives the same percentiles.
6. Fatal reports: each `--inject-fault` run's report has the check, the
   source location, the frame and the thread, in stderr and in the log
   file.
7. Nothing prints outside the logger (a check of the engine's sources for
   direct writes to stderr or stdout, beside the logger itself).
8. Scenarios: every feature and screen opens by name; `view.overlays` is
   rejected with its replacement. No compared capture shows a text panel,
   and no script or test holds mask coordinates.

Display-required:
9. The two tiers on the HD 620 (owner): every F-key screen, every Right
   Alt feature, the legend; Right Alt with WASD held and with the mouse
   moving; an AltGr layout if one is at hand.
10. Tracy (owner and agent): a capture of the v0.1 world and of the 1080p
    soak shows the CPU zones, the GPU passes and frame marks.
11. The 1050M placement A/B (carried from v0.2.6, owner, when available).

### Measurements
- The cost of logging: a call below threshold, a record into the ring, a
  flushed line; the cost of recording into a histogram; the frame-thread
  merge per frame with every v0.2.6 metric registered.
- Frame time with `SANDBOX_PROFILING` on against off (`perf-1080p`, the HD
  620): Tracy's overhead.
- The registry's memory: per histogram, per thread, in all.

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
    printed by the dump tool and recorded in `RELEASES.md`.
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
    roots' fields (`RELEASES.md`).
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
