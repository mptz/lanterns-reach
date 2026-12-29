# Beacon — engine overview

> Derived summary, written from commit `7712626` (2026-12-20). Not
> authoritative: the source docs win on any conflict, and where the docs
> disagree with each other or with the code this file says so (§17).
> Slugs (`group/slug`) resolve to headings in `TENETS.md` or `design/*.md`;
> invariants are named `invariant/<entity>/<name>`. Terms are defined in
> `GLOSSARY.md`. Entries are final unless tagged `(draft)`, `(proposal)`,
> `(trial)` or `(deferred)`. The game is summarized in
> `context/game-overview.md`.

## 1. What Beacon is, and what the game asks of it

Beacon is the engine of **Lantern's Reach**, a low-fantasy voxel survival
sandbox in the Minecraft / Dwarf Fortress line. C++20 and raw Vulkan 1.3,
Linux only for now (Windows likely next via `clang-cl`, macOS distant),
Clang only, `-Werror`, `-Wthread-safety`, `-ffp-contract=off`, frame
pointers everywhere (`engine/cpp-vulkan-linux`, `deps/toolchain`). Every
dependency is vendored; the build needs no network. One developer (the
owner), working with AI assistants; "AI-authorship economics" is a recorded
reason for several choices (raw Vulkan, boring widely-used libraries).

**Reference hardware** (`engine/reference-hardware`): about 2016. Minimum
Intel HD 530 (~0.4 TFLOPS, shared memory); comfortable GTX 1050 Mobile.
Development and measurement on a Dell Latitude 7480 (i7-7600U 2C/4T, Intel
HD 620, Debian 13). Measurements always name their machine; expensive work
is a budget tuned from measured frame time, not per-GPU tables. Neither
target GPU has mesh shaders, hence compute culling and indirect-count draws.

**Game requirements that shape the engine:**
- **Scale:** 1 unit = 1 cell ≈ 1 ft (`world/voxel-scale`), ~27× Minecraft's
  voxel density, the dominant cost multiplier. Cubic 64³ chunks with no
  vertical limit; positions bounded at ±10⁹ on every axis; view radius up to
  2¹⁷ units (~25 miles) against Minecraft's ~512 (Distant Horizons ~32k).
  Several dimensions, each a full-size space addressed (dimension, coord).
- **Decay toward generation** (`persist/diegetic-persistence`): a place
  changed and left reverts over months of world time unless a stabilization
  field holds it; fully reverted chunks are deleted and regenerate. Saves
  hold only what differs from generation, so exact regenerability from the
  seed is load-bearing.
- **Nothing simulated without presence:** only players and Observers decide
  what runs (`sim/residency-levels`); mobs never act unobserved; everything
  else catches up by closed form, never by stepping.
- **No surface assumed** (`worldgen/dimension-profiles`): structures, pathing
  and spawning work in full 3D, because spawning keys off the stabilization
  field and light is presentation only (`light/visibility-only`).
- **Tens to hundreds of live players** (`net/scale-premise`); always
  client-server, single-player included (`net/client-server-boundary`).
- **Scarce things never duplicate:** items, mobs, valuable blocks are
  ledgered and conserved; everything else is cheap soft simulation.

## 2. Engine tenets (`TENETS.md`)

- **`core/authority-derived-split`** — authoritative state (f64 positions,
  ULIDs, immutable objects, conservation) is conserved; everything fast (f32
  render data, a chunk's choice of representation, caches) is derived and
  disposable. Perception is rendering: no soul reads authoritative state;
  players get a rich render, mobs low-fidelity percepts. Scoped exception:
  mob pathing reads local geometry directly. "Cheats" are declared senses of
  a body, not code privileges.
- **`net/source-blind-client`** — client code reads, predicts and renders
  the same whether state is local or replicated; only the writer differs.
  Test: would this code behave differently if the state came from the
  network? If so, move the difference below the read API. Requires exposing
  no server-only data even in single-player.
- **`core/f32-origin-relative`** — f32 only relative to a nearby origin
  (absolute f32 at 10⁹ has a ULP of ~64 units); rebase by subtracting in f64,
  then downcasting. Enforced by types (`coords/typed-positions`).
- **`core/worldgen-integer-domain`** — worldgen seeding, RNG extraction and
  splitting are integer; a float never feeds back into a discrete generation
  decision. Recorded exception: SIMD noise may gate soft content (terrain
  shape, vegetation), with rare cross-machine flips tolerated under server
  authority; hard content (valuable ores, loot) is placed purely in the
  integer domain.
- **`worldgen/metered-information`** — worldgen meters authoritative
  information; no white-noise chunks. If a variation changes what the player
  can do, meter it; if only looks, hash it from coordinates (free, stored
  nowhere).
- **`core/opaque-chunk-queries`** — no public `getVoxel`; consumers ask
  semantic questions (`raycast`, `buildMesh`, `faceConnectivity`,
  `probeVolume(shape, question)`, `planEdit`, emitters). A public answer is
  O(1) or O(surface), never O(volume), from maintained summaries. Push
  computation into the chunk rather than open the array. Raw cell reads
  exist only behind a test-only access type. Today's `WorldQuery`:
  `raycast`, `probe(cell)` (bounded, standing in for `planEdit`),
  `editable`, `apply(edit set)`, `buildMesh`, `emitters`, a generation
  counter.
- **`deps/selection-principles`** — in order: don't cross an authority
  boundary; reproducibility gates anything feeding worldgen; a thin
  replaceable layer over a framework; permissive, maintained, CMake-native or
  single-header; boring beats clever.
- **`core/chunk-locality`** — chunks simulate independently; cross-chunk
  interaction is an explicit exchange, never a reach-in; effects travel at
  most one chunk per tick. Relaxed (eventually consistent): light across
  seams, stabilization percolation, flowing water. Tight: falling blocks,
  entities and structures crossing a seam, which are conserved transfers.
- **`core/soft-over-hard`** — soft first, then local hard, then global hard.
  Test: what does a divergence or duplicate cost a player? If it's hard, can
  it be local? The ledger is hard and the mint is the boundary.
- **`core/parallel-by-default`** — every subsystem answers "how does this
  parallelize?" (chunk-local, pure transform, or order-independent coupling
  at boundaries) before acceptance; serial sections are named, bounded
  exceptions (global consensus, portal links, commit ordering).
- **`core/isolation-first`** — explore isolated and pure designs fully before
  relaxing them, even at visible cost (seams, pop-in); relax narrowly,
  through the one soft mechanism, with the isolated version as fallback;
  beware back-door coupling from optimizations and test harnesses.
- **`core/fair-share`** — no consumer of simulation work starves another:
  weights, guaranteed minimums, token-bucket bursts, work-conserving; the
  world clock and player responsiveness are never traded; distant worldgen
  and decay sit below ordinary simulation; slowdown is per entity and
  visible.
- **`core/closed-form-first`** — anchor (state, t₀) and evaluate f(state,
  now − t₀); step only true dynamics (fluids, falling blocks, logic). Reads
  are pure; the anchor moves only at semantic events, so copies read at
  different moments have equal digests. Randomness is hashed on absolute
  time; coupled fields relax as v ← target + (v − target)·e^(−kΔ). An input
  change triggers evaluate-then-re-anchor (piecewise exact).
- **`core/level-triggered`** — designs converge from current state; soft
  simulation has no messages (published state read at checks; nudges may
  hasten or locate, never carry content). Pattern: timestamped level state,
  last-writer-wins instead of acks. Test: would the world converge if this
  signal were lost or duplicated?
- **`core/soft-state`** — coordination state (markers, proxies, hints,
  caches, hidden simulation state) carries a TTL set from the process it
  coordinates and expires lazily. Never soft: blocks, ledger, inventories,
  authored content, anchors. Test: what refreshes it, and what is its TTL?
- **`core/soft-thresholds`** — sigmoids for decisions on approximate or
  stale inputs; hard cutoffs only on exact authoritative inputs.
- **`core/diegetic-cost`** — expensive engine operations appear as in-world
  actions whose performance precondition the player supplies (sealing a
  machine permits compilation; stabilizing permits persistence).

## 3. Coordinates, time and identity

- **`coords/f64-authoritative`:** pure f64 world positions (ULP ~1.2×10⁻⁷ at
  ±10⁹). int+f32 rejected. Integer cell addressing is int32 with floor for
  negatives. World size drives no global costs.
- **`coords/typed-positions`:** `WorldPos` (f64) vs `RenderPos`/`LocalPos`
  (f32 with an origin); an absolute f32 world coordinate can't be
  constructed; the rebase in `src/coords.h` is the only downcast.
- **`coords/axis-convention`:** x east, y north, z up, right-handed (DF-style,
  not y-up); memory layout z outermost. One world→clip basis change (which
  flips winding, so `frontFace` is set to match); one y-up→z-up swap at asset
  ingest.
- **`coords/typed-time`:** `WorldTime` (real time minus pauses; decay,
  despawn, growth), `TickCount`, per-subsystem step counts, `WallTime`
  (presentation, timeouts, telemetry only; never converts to WorldTime), and
  `CalendarTime` (a 48-real-minute game day, ×30, by explicit conversion).
- **`data/stable-identity`:** ULIDs (128-bit: 48-bit ms timestamp + 80
  random bits, 26 Crockford base32 chars) on every definition; grammar
  nicknames resolve at parse; persisted data refers only to ULIDs and state
  hashes; every record schema-versioned; migrations total, pure, tested;
  derived data never persisted. Minting takes clock and randomness from the
  caller (the Vicinity passes world time and a seeded stream).
- **`world/block-states`** (`design/block-states.md`): a definition is a ULID
  with material, symmetry, collision, behaviour and variant properties;
  appearance is a separate binding. A state's identity is its **state hash**:
  BLAKE3 `derive_key` (versioned context, truncated to 128 bits) of the
  canonical text `<ULID>[name=value,…]` (sorted properties). Properties are
  optional (absent = nothing, so adding one changes no existing hash) or
  mandatory (adding one is a migration); none has a designated default.
  At most 2¹⁰ states per definition. The **state table** is process-wide,
  append-only, chunked, lock-free reads with a short interning lock; each
  entry holds hash, definition, properties, visibility class, collision and
  six appearance ids. **`StateId`** is 32-bit, process-scoped, never
  persisted; interned on first sight, resolved ahead of loops; overflow past
  2³² is fatal. Invariants: `canonical-states` (type), `unique-state-hash`
  (fatal at intern), `no-state-id-leaves-process` (type, review),
  `state-ids-never-overflow` (fatal). Coarse Bricks hold real states,
  including **superclasses** (placeholder blocks such as generic stone that
  refinement replaces; `invariant/world/superclasses-unobtainable`).
- **`data/content-digest`:** per chunk, per subsystem, digest = Σ W(c)·H(state_c)
  mod 2⁶¹−1, W a nonzero position weight from `mix64`, H the first 8 bytes of
  the state hash. Linear, so O(1) per edit, representation-independent,
  uniform chunks H(s)·K, octant drill-down for free; 8 bytes per chunk per
  subsystem. Digests only canonical state (block states plus
  last-materialized time), never caches, hidden state or markers. Uses:
  representation-swap invariance, equality across configurations, save/load
  round trips, worldgen reproducibility, sampled desync detection.
- **`data/cheap-invariants`:** always-on release checks that cost O(1)
  (conservation totals, single location at save, canonical orientation);
  recomputing audits rejected.

## 4. World representation

- **`world/cubic-chunks`:** 64³ = 262,144 cells, the unit of simulation,
  storage and replication; 64 is the uint64 lane width, so one x-row is one
  word for bitwise culling and greedy merging.
- **The Brick** (`world/brick`, `design/brick.md`): the engine's one cell
  container, 64³ cells at cell size 2ᵏ, owned by a chunk or a terrain node
  (the owner decides growth, compaction and concurrent reads). Uniform or
  palette; palette index widths 1, 2, 4, 8, 16, 32 bits (never straddling a
  word); at most 2¹⁸ live states; layout index = x + 64y + 64²z. The palette
  is fixed at capacity; growth appends, doubles capacity, then widens;
  compaction (never automatic: at save, bulk fill or request) renumbers to
  ≤ 7/8 of capacity. Every change builds a new Brick and retires the old, so
  readers see consistent stale snapshots. Invariants: `owner-only` (type),
  `representation-invisible` (rep-swap tests), `index-in-palette` (fatal),
  `never-reallocated-in-place` (type plus grace-period free).
- **`world/chunk-representation`:** one interface over swappable
  representations chosen by content; edits only promote and widen;
  proactive widening at a 15/16 high-water mark; reverse lookup (state →
  index) owner-only. A derived query summary (6×6 face graph, solid and
  transparent masks, material histogram) is refreshed lazily and never
  digested. `invariant/chunk-representation/distinct-palette`,
  `…/edits-never-compact`.
- **`world/chunk-meshing`:** full-detail chunks only. Three layers: cell
  visibility classes (opaque, transparent, cutout, translucent with group);
  camera-independent faces (so sealed caves still mesh); camera-dependent
  occlusion later. **Meshing is isolated**: a pure function of one chunk,
  outside treated as air; seams conservative; pop-in acceptable. Uniform air
  emits nothing, uniform solid 6 quads, palette uses bitmask meshing
  (`row & ~(row>>1)`, 64×64 transposes) with greedy merging on equal
  appearance id (along the row, then across rows). **A quad is one 64-bit
  word** (min cell 6+6+6, extents 6+6, direction 3, 4 side bits, 4 corner
  bits, 23-bit appearance id); a mesh is three arrays (opaque, translucent,
  cutout). The per-cell mesher is the reference; rep-swap invariance is the
  key test.
- **`world/block-orientation`:** the 24-element proper rotation group, no
  mirrors (chiral pairs are two blocks); a block declares one of 11
  self-symmetry classes and stores the canonical coset representative;
  face-indexed data permutes through 24-entry tables; canonical text
  `orientation=+y+z`. The wrench turns 90° about the clicked face (≤ 3 clicks
  to any orientation).
- **`world/progressive-lod`:** information level of detail, not render LoD:
  distant chunks hold less information and refine through many thresholds,
  coarse to fine, each finer level a constrained subdivision of the coarser
  (a superclass resolves only into its members). The ladder, by visibility
  from afar: shape octaves; materials by superclass (stone → rock family →
  rock); placeholder large features; real trees; small vegetation; ore sites
  last. Every stage is a pure function of (seed, box, stage); generation is
  never skipped under load, only delayed. Edited chunks are the one place
  data flows up (their coarse view projected from content).
- **`world/chunk`** (draft, interface only): a chunk is an actor only inside a
  Vicinity; outside it is World state (a terrain node plus region tables), so
  thousands of visible chunks cost table entries, not actors. Stable across
  tenures: key, coordinate, content version, stage. Any-thread semantic reads
  (`raycast`, `sweep`, `probeVolume`, `planEdit`, `faceConnectivity`,
  `emitters`, `markers(face)`, `digest`, `contentVersion`, `stage`,
  `encoded(version)`); signals (`nudge(bits)`, `publishGhost`,
  `markVisibleUntil`); own-turn intents (install, load, consume mail, check,
  full check, mesh, hand over for save). Invariants:
  `invariant/chunk/content-is-cells-and-time` (authoritative content is the
  Brick plus last-materialized time; scarce instances referenced by ULID),
  `…/form-changes-synchronised` (the Brick changes owner only at join, exit
  or goal-result install), `…/no-content-change-outside-vicinity`. Terrain
  nodes are never authoritative: truth is the manifest, the blobs and the
  seed.

## 5. Terrain: the two trees

### Current model (supersessions noted)
- **Two trees** (v0.2.12, superseding surveyor.md's single tree with
  column→cube "convert"): a **quadtree of column nodes** (2D: fields plus the
  topmost-solid height per column) over the whole view, from fixed
  world-aligned 2¹⁷ roots (at most 3×3 loaded), and a separate **octree of
  cube nodes** laid out by geometry around the viewpoint, down to chunk-sized
  leaves holding Bricks. The Surveyor marks out structure; the tree builds it.
  `design/world-trees.md` (the octree overhaul, adopted 2026-12-12) puts cube roots on a
  2¹⁰ lattice; 2¹³ is only the Cartographer's cube ceiling (`kCubeCeilingLog2`).
- **Direct sampling** (v0.2.15 step f, superseding `world/octave-pyramid`'s
  recursion Pₖ = Iₖ(Pₖ₋₁) + bin): every node samples its own grid (N = 64 per
  axis plus a far edge and apron) with every octave whose wavelength is at
  least 4× its spacing; no parent data, no interpolation; a point query
  equals a grid sample. Neither approach is committed to long
  term; the intent is a per-level mix chosen for performance.
- **No formula bounds** (v0.2.15 step i): a declared surface range per
  generator (Terra ±8,192, clamped, nothing solid above the surface);
  classification from a node's own samples relative to its level (Air, Water,
  Solid or Mixed); **Certain Air** for boxes wholly above the exact
  full-detail surface maximum over their footprint (column extremes
  propagated up the quadtree). Only Certain Air and chunk-sized Solid stop
  splitting.
- **What nodes keep:** metadata plus a VRAM mesh; fields and Bricks exist only
  during the meshing turn. Since v0.2.16, column roots keep no data either.
  Near cube Bricks are not kept (~100 MB if they were) until edits arrive.
- **Levels and distance:** an octave of amplitude A ≈ λ/8 is drawn to
  ~125λ; the 2D level rule is d/128 within the handover and d/(64√2) beyond
  (octree step 6b). Distance is Euclidean to the nearest point of a box; a
  column node's to its square at z = 0, so the 2D plan depends on viewpoints
  alone.
- **Refinement swap:** the 2D swaps a node for its four children once all
  are installed, and only the quadtree is 2:1 balanced (`Surveyor::plan2D`).
  The 3D swaps per octant: each octant of a held parent is replaced when its
  child is ready; only seen children are made and unmade ones get probes; no
  balance. A split 3D node's meshes leave the GPU once its children cover it
  (held off it for a retreat); the 2D keeps a parent drawn until its children
  cover it. A request's children are a **sibling set** (one goal actor later).
  Roots keep no data. Detail: `design/world-trees.md`.
- **Hysteresis** (v0.2.16 a): `SurveyorRules::hysteresis` h = 1/8: a split
  node stays split until the viewer is (1 + h)× its split distance; round-trip
  churn on a 96-unit walk fell 34 → 10 for 3–12% more live nodes.

### Rungs and the draw (`render/terrain`)
Real 1-unit blocks near; coarse cube rungs doubling outward; simplified
surfaces beyond. As configured: `terrain.rungRadius` 256, so bands of 1, 2,
4, 8 and 16-unit cells to 256, 512, 1,024, 2,048 and 4,096; `reach3D` 2,048; the handover to 2D is about
1,000. A coarse block (2×2×2 cells) takes its minimum corner's kind (a solid
block, the topmost solid cell of that corner's column in the block). Rungs
cut columns drawn inside 1,000 units ~6× (3.1M → 0.5M). The real-block
radius is at least the **simulation distance** (128 / 256 default / 512).
Beyond the handover, column nodes are smooth-shaded triangle meshes
(right-triangle bisection with an exact error bound, tolerance
`terrain.farPixels` 4 px), with slope normals and **skirts** hanging from each
node's border to close cracks.

### Node states (`world/terrain-states`, draft, v0.2.16)
- **Owners, no field with two writers:** the Surveyor owns shape and intent;
  a node's maker its generated state; the view its meshes, sub-cubes and seen
  state. Cross-owner inputs are requests; the draw pass only reads. Naming:
  "request" is asynchronous, "make" synchronous.
- **State:** intent (detail Full / 2 / 4 / 8-unit / None, eager, always-fine);
  flags classified, proven, meshed, installed, drawn, seen on octant nodes
  (later Brick-kept, edited). A **draw node** is an unsplit cube at its rung's
  size (64, 128, 256, 512, or a cube root 1,024 drawn whole as `Coarse16`);
  a split node's children are its 8 **octant nodes** (`Terrain::octantsOf`);
  "held" means drawn while being replaced.
- **Sub-cubes** (octree overhaul): a draw node is drawn as 8 octants, each
  with a fine mesh (32³ at the node's cell size) and a coarse mesh (16³ at
  twice it). Coarse installs first; fine on the first **seen** sample (a GPU
  item-id readback); coarsening by a seen-timeout (4 s, doubling to 60 s) and
  a fine reach of √2 × r/2 (181, 362, 724, 1,448, 2,896 ft). Downsampling is
  point sampling (under 2% of cells differ from native). A node splits within
  its children's fine reach plus `splitLead` (12.5%), never past the radius.
- **Upgrade:** only seen children are made; each unmade child whose octant had
  quads gets a **probe** box, which requests its child when seen; the swap
  happens once every seen child is ready; one rung per plan.
- **Draw rule between trees** (octree step 6a, replacing b5's per-node
  "covered" rule): **both trees draw and a stencil decides**: the 3D draws
  first in each G-buffer pass and writes stencil 1; the 2D draws only where
  stencil is 0. Accepted artifacts: far 3D through an un-3D'd 2D hill, 3D
  walls showing through 2D ground, a thin 2D band over the 3D skyline.
- **Queries:** `plannedAt` (Drawn, Pending, Empty, NotRepresented,
  NotPlanned), `drawnAt`, `firstAlong(ray)` (first Pending cell or certain
  solid, 64 units a step).
- **Invariants** (18 numbered): e.g. drawn ⇒ installed ⇒ meshed ⇒
  classified; proven ⇒ uniform; a split node's octant nodes are its children; nothing solid
  above the surface; cube roots over loaded column roots; and the claim:
  during a swap every drawn point stays drawn, afterwards exactly once. Cheap
  ones are fatal O(1) at transitions in every build (`reportDraw`,
  `install`, `addChildren`, `setIntent`…); whole-tree walks
  (`Terrain::validate`, `Surveyor::validate`) run in tests. Cases 1–33
  under `beacon_tests --only-terrain-states` (ctest `terrain_states_1` and `_2`).

### Terrain signals (`design/world-trees.md`, "What feeds the trees"; mechanics in `design/terrain-states.md`; built)
What decides what should exist (the Surveyor's plan, every 16 units or 0.5 s;
eager 3×3×3 chunks), what is missing in view and how detailed (the seen
samples: 8 × 6 tiles, three slots, 144 a frame; sub-cube, upgrade and frontier
probes; Sample2D and Sample3D requests), what no pixel has shown (a four-ray
background sweep on a 10% credit) and what may be released. One request queue
(3 s expiry, cap 256, 4 ms a frame), classes as an ordering with only the sweep
sharing; no back-off on the samples. The survey and its measurements are in
`attic/terrain-signals.md`.

### The Surveyor (`world/surveyor`, draft, partly superseded)
The World's planning component (turn-only state in the World actor; also on
the client without authority): from viewpoints it computes desired residency
and issues the delta, level-triggered, for two tiers: terrain nodes and the
running world (Vicinities). It never looks inside chunks, plays no part in simulation,
holds the records of full-detail chunks and alone writes the chunk map,
allocates the simulation budget, decides Vicinity membership, and publishes
a perception index (regions → viewpoints by sense). API:
`publishViewpoints` (latest wins), `nudge`, `find`, `plan(WorldTurn&,
GoalSource&)`; a viewpoint is {WorldPos, facing, velocity, SenseRanges,
SimulationDemand}. Portals power up diegetically while the destination is
made ready; fast movers stall at
the Vicinity edge, never the frame. **Simulation rate taper:** ÷8 per
distance doubling beyond a core (∝ 1/r³), so total work is logarithmic in
distance; moving bodies keep a 20 Hz floor. Draft invariants include
one-record-per-chunk, asking-never-loads (type), ancestors-first,
levels-from-completions, one-membership-writer.

## 6. Worldgen

### The Cartographer (`worldgen/cartographer`, `design/cartographer.md`)
A stateless, player-independent generation library: input (dimension, box,
level), output owned baseline content (const node grids at coarse levels, a
move-only Brick at full detail, with a digest). Called only from goal and
function actors' turns, never a stateful actor's. It hides the whole noise
schedule. Bricks hold the generator's own **worldgen materials**; a
translation step outside (`src/worldgen_translation.*`) maps them to interned
StateIds, so the Cartographer never sees the state table.
- `requiredKeys(request) → KeySet` is pure and cheap; keys are cached until
  restart; a missing declared key returns "needs keys" without waiting; **a
  needed key outside the declared set is fatal in every build**.
- Invariants (`invariant/cartographer/…`): `no-players-or-vicinities` and
  `never-reads-world` (build boundary: the `beacon_cartographer` target can't
  see engine headers, CTest `include_boundary`), `pure-function` and
  `invisible-cache` (sampled regeneration on a cold cache, another thread,
  another order), `worker-turns-only` (fatal entry guard),
  **`same-machine-determinism`** (same machine, binary and SIMD level; more
  is a bonus), `never-waits`, `transfers-ownership`, `declared-reach`,
  `no-conservation-effects`, `secrets-on-server`, `exact-representation`,
  `no-cancellation` (each stage a yield point).
- Cross-chunk features: ordinary trees stamped from roots within the box plus
  a halo (`worldgen/tree-generation`); huge trees and post-generation growth
  emit continuation records at the face (`worldgen/feature-continuations`,
  commutative idempotent merge, soft simulation in the receiver);
  strongholds are integer-domain plans (`worldgen/structure-plans`).

### Fields and shaping
- **Universal form** (`worldgen/dimension-profiles`): density = bias + Σ
  noise, solid above a threshold; a dimension is its bias profile, field set
  and response curves. Terra: d = surface − z, a negative ramp above,
  a kink to a strong crust just below (cave mouths only where noise beats
  it), back toward zero deeper. Sky islands, the endless cliff, no-sky are
  bias choices. No system may require "surface".
- **Local generation** (`worldgen/local-generation`): each cell is decided
  from fields at that cell, no column or neighbour probing (grass within 1
  unit of `surface`, dirt to a soil depth, stone below); every LoD runs the
  same rule. Rivers and lakes will be a future non-local exception.
- **No official biomes** (`worldgen/field-driven-features`): features are soft
  ANDs (products of sigmoids) over fields; rarity tuned from histograms;
  discrete outcomes through the integer gate. Interpolation's only ban is
  linearly blending categorical ids.
- **Design intent** (`worldgen/noise-fields`): every field conceptually 3D;
  per-field octave ranges (surface 32k → 2–4, caves 256 → 2–4, regional
  64k → 4–8k…); non-aligned lattices with rotations. **As built (v0.2.15
  toy, tuned by eye):** lacunarity exactly 2, no offsets, one rotation per
  region and field (none in the worldwide field); fields landmass (one
  17-octave series 262,144 → 4), mountains (ridged, two triggers), terraces,
  erosion, trigger, landStyle, ridgeStyle, caves (the only 3D field, near
  tier only). Per-octave shaping in our own code (`worldgen/terrain-shaping`,
  1.07–1.17× plain fBm). Landmasses ~15–30 miles across, land mostly under
  3,000 ft, mountains 5–6k, clamp ±8,192. **The crust is impenetrable today,
  so there is no true 3D terrain yet** beyond carve-only caves; uplift,
  overhang and weirdness are off.
- **Caves:** noise only, no carvers: spaghetti (thin shells near an iso-value,
  ANDed) and cheese (high threshold); cost controlled by LoD deferral and
  masking.
- Regional gameplay fields (weirdness, alignment, yield, liminality, savagery,
  habitation, antiquity), provinces, poles and Poisson site sets are game
  design in `design/regions.md`; `danger` is a derived field spawning reads.

### Seeds, keys and the worldwide noise field
- **The seed** (`worldgen/seed-keys`) is a UTF-8 string canonicalised (RFC
  8265 OpaqueString, NFC, pinned to Unicode 18 via utf8proc) and hashed by
  BLAKE3 to a 256-bit root, never used as RNG state. One-way sub-keys
  derived by label (never by slicing, never chained) let clients generate
  near terrain without the seed, so x-ray stays local and distant structures
  can't be searched for. Server-only branches hold ore resolution, structure
  plans, per-world recipes and Enigma's secrets.
- **Release tiers as built (v0.2.15 h):** near (octaves 512 → 4, release
  2¹⁴, key spacing 2¹³) and far (262,144 → 1,024, release = the view radius,
  spacing 2²⁰). Two key grids per tier: cells for 3D fields (3×3×3) and
  columns for 2D fields (3×3). A box may be no larger than the key spacing of
  the coarsest tier it holds. A continental global tier was tried and failed
  f32 precision far from the origin.
- **Worldwide noise field** (`attic/global-noise-field.md`, decided
  2026-12-11; built v0.2.16 d in `src/noise`, superseding seed-keys.md's
  weighted blending): per octave, the lattice cell base is found in f64 once
  per box and added as int32 indices in SIMD, so floats stay in [0, 1); **each
  lattice corner is hashed with the seed of the axis-aligned key region that
  owns it**, giving one continuous field with no blending, bands or rotations.
  Ownership by exact integer tests (3D 6x = 5i − j − k; 2D a rational skew).
  Kernels Simplex 2D, SuperSimplex 2D and Simplex 3D, ported from
  FastNoise2 into our own FastSIMD dispatch (`BeaconNoiseSIMD`: SSE2, SSE4.1,
  AVX2, AVX-512, strict FP), same bits at every level. Octave seeds from
  BLAKE3 keyed by the region key. Preparation ~1.85× stock FastNoise2
  weighted on AVX2; generation per place fell ~40% (ground-3d 4,502 → 2,708
  ms). Stock FastNoise2 remains only as a test reference.

## 7. Rendering (`design/render.md`)

Everything here is presentation: nothing authoritative reads it, so it may
vary by platform or quality. Desktop GPUs only.
- **`render/deferred-pipeline`:** G-buffer (opaque with no `discard`, then
  alpha-tested cutout; emission straight into HDR) → (later SSAO, SSR) →
  lighting (ambient + directional + many point lights, PBR) → MBOIT
  translucency (two passes) → a single water layer → resolve (haze, TAA,
  tonemap, AgX). As built v0.2.15: haze in the present pass; **TAA not
  built**. Forward+ rejected; a visibility buffer kept as a later upgrade.
- **`render/gpu-driven`** (built v0.2.16 c): all meshes resident in a few
  large pooled device-local buffers (a `VmaVirtualBlock` per 64–256 MB
  buffer), read by buffer device address with one static quad index buffer
  and no per-mesh descriptors (`bufferDeviceAddress` and timeline semaphores
  required). A resident item table (160 bytes per item) and a compute pass
  build the draw list on the GPU, with frustum culling and two-pass
  occlusion against a Hi-Z pyramid (~0.6–0.9 ms on the HD 620; almost nothing
  is occluded from ground views), compacted into distance bands; one
  indirect-count draw per pass. Per-frame CPU cost O(changes). No render
  thread split unless profiling demands it.
- **`render/gbuffer-layout`:** the old ~18 B/px plus GB3's two extra bytes and the stencil: D32F+S8 reverse-Z
  with infinite far plane (stencil bit 0: the 3D drew here); GB0 RGBA8 sRGB albedo + AO; GB1 RG16 octahedral normal; GB2 RGBA8
  roughness, metallic, reflectance, shading-model bits; GB3 R32UI material
  id (low 15 bits; bit 15 flags a 2D standing as a probe) and item id + 1 (high 16, read by the seen samples); velocity RG16F (moving entities only); HDR (now R11G11B10F). A bindless
  material table keyed by material id (glTF metallic-roughness), so
  user-authored materials extend the table, not the targets.
- **`render/transparency`:** no sorting or peeling: cutout in the G-buffer,
  MBOIT (Münstermann 2018) for general translucency, one water layer, a
  coarse sorted fallback; no refraction. Absorbance is an exact boundary
  integral (front faces −σr, back faces +σr, r the eye distance, clamped to
  opaque depth), so Beer–Lambert is exact at any thickness; same-group faces
  cancel. Moment bias 5e-4. Cost: absorbance ~1 ms on the HD 530 test scene;
  near water dominates the coast view (13.4 of 23.8 ms on the HD 620).
- **`render/haze`** (built v0.2.15): h = (1 − e^(−r/L))/(1 − e^(−F/L)), F =
  1.25 × the view radius, L = 100,000; mix toward a dual-Kawase blur, then the
  sky colour; ~0.7 ms on the HD 620. Far-terrain contrast (1 − d/R)², floored
  at 5%. The view radius is adjustable only downward, with haze scaled to
  keep the fade at the draw limit.
- **`render/block-textures`:** real 12×12 textures (PBR maps too; 16×16 until v0.2.40),
  anti-aliased nearest near, mipmaps and anisotropy far; variants chosen in
  the shader from cell and face (`random`, `matched` Wang edges, `connected`
  glass frames), never in block state. **Appearance ids:** a process-wide
  23-bit id per distinct face payload (overflow fatal), six per state, the
  greedy merge key.
- **`render/shadows`** (working direction, not built): four light classes per
  block (emissive, baked adjacent glow, shadowed point lights, propagated
  volume later); cascaded sun maps with far cascades from LoD meshes; sky
  exposure from worldgen; a fixed per-frame budget of cube-map faces
  scheduled by priority and staleness, plus a seventh FOV face for handheld
  lights.
- **`render/anti-aliasing`:** TAA (depth reprojection, velocity only from
  movers, reactive mask, f64 rebase of the previous-frame matrix); SMAA 1x
  fallback; MSAA rejected. Not scheduled in v0.2.
- **`render/dev-ui`:** Dear ImGui is the permanent developer UI, shipped in
  release (creative mode), one pass after tonemap; player UI will be MSDF +
  HarfBuzz + FreeType.
- **`engine/vulkan-abstraction`:** Vulkan 1.3 dynamic rendering, descriptor
  indexing, VMA, vk-bootstrap, Vulkan-Hpp RAII, wrapped at the level of
  engine operations; a minimal in-house render graph derives sync2 barriers
  for the render half only. Device selection ours: discrete > integrated >
  virtual > CPU, `BEACON_GPU` by name substring. Shaders compiled offline by
  glslc and embedded as SPIR-V includes.

## 8. The concurrency model (`sim/concurrency-model`, draft, `design/concurrency.md`)

### Approach, in seven claims
1. Parallelism comes from isolation, not locks: **actors** run one turn at a
   time on a shared worker pool, and no state belongs to a thread.
2. All work is **pulled** by priority from sources; no ready queue, no thread
   per subsystem.
3. Actors read each other directly through synchronous, zero-copy,
   validated semantic queries, and write each other only through **hard
   messages**.
4. Soft effects across chunks are published state, prompted by content-free
   **nudges**.
5. Hard simulation is correct by construction; everything with hard
   consequences across a seam happens inside one Vicinity.
6. Memory safety comes from seven ownership rules, checked fatally in release
   at about one load and compare per dereference.
7. Three threads sit outside the model (frame, audio callback, network), and
   no thread waits behind another's work. Verification: equal node data
   across configurations, invariants, ThreadSanitizer on free-running
   workers, TLA+; lockstep for repeatable refactor checks.

### Actors and the hierarchy
- **Kinds:** chunk (generation, load, mail, checks, meshing, save handover;
  only inside a Vicinity); **Vicinity** (movers, assemblies, hard-message
  queues, saves); **System** (one per process, the Dispenser's root, the only
  actor reachable from outside); **World** (one per loaded world: global
  records, residency via its Surveyor component, source for work outside
  every Vicinity); **Registrar** (the World's persistence actor; I/O turns);
  client-side the client Vicinity and the audio **Listener**. **Function
  actors** run one turn with no dependencies (the mip filter); **goal actors**
  are everything with dependencies (generation, refinement, meshing outside
  Vicinities, blob writes and commit, blob reads), a terrain sibling set
  being one.
- **Hierarchy:** System → World → {Vicinities, Registrar}. Desired state
  flows down (an any-thread setter plus a nudge; the child's turn
  converges); observed state flows up as published state; a child never
  messages its parent. From outside, only intentions to System (shut down,
  load, pause, resume a world), with its published state polled.
- **Actor convention, three contracts at zero cost:** (1) any-thread public
  methods, each internally safe; (2) Dispenser-source methods (`pullBatch`,
  `returnRemainder`) by private inheritance from `DispenserSource`; (3) the
  own turn, `runTurn(XTurn&)`, with a passkey only the Dispenser constructs;
  turn-only state is `ActorOwned<T, XTurn>`, whose `get` needs the passkey
  and inlines to a member access.
- **Chunks are idle actors** (Orleans-like): at most one turn at a time; a
  nudge's idle → scheduled CAS enqueues one; a turn clears the mask, consumes
  mail, works, then returns to idle or re-enqueues. Chunks have no mailboxes:
  mail is a per-chunk queue in the Vicinity, signalled by a mail bit.

### Interactions
- **Messages vs nudges vs published state:** messages are exactly-once
  commands (conserved transfers with move semantics, edits, assembly
  commits), never dropped, captured by saves; nudges are content-free with an
  optional location hint; soft simulation has no messages.
- **Edits** carry the expected old state per cell (per-cell CAS); each cell
  applies only if unchanged; replies are facts (applied or rejected), never
  retry requests. All-or-nothing multi-chunk edits are Vicinity transactions.
- **Movers** (the player's body included) are Vicinity-owned; moving one is
  only reads (sweeps), generating no message traffic.
- **Chunk records and the map:** the record (identity, version, stage, actor
  pointer while one exists) is the Surveyor's, outlives content, and exists
  only for full-detail chunks. The map is a sharded hash map (dimension,
  coord) → record, written only by the Surveyor; a pointer read from it is
  valid until the caller's next quiescent point, so records aren't
  reference-counted.
- **Nudge mask:** `atomic<uint32_t>`, bits 0–25 the 26 neighbour
  directions, 26 general, 27 mail. `fetch_or`; if it was 0 and the chunk is
  idle, CAS to scheduled. A nudge to a chunk with no actor is dropped, which
  is safe because load and starting to run set the full mask and nudge every
  neighbour (level-triggered).

### Read rules
- **Seqlock** per palette-form chunk (per-subchunk only if retries demand
  it): the writer makes the counter odd, writes an edit set in one window,
  makes it even; readers read counter, cells, counter, and retry on odd or
  changed. Readers never write shared memory. Multi-chunk reads are TL2-style
  read-only transactions. Uniform chunks are one atomic word; air costs
  nothing.
- **Structural changes** (uniform → palette, widening) swap the
  representation in situ: the owner's turn builds a new object (`old.export →
  New::build`, no N×N converters), stores the pointer atomically in a seqlock
  window and retires the old. Dispatch by a small type tag beside the
  pointer (a switch, not a virtual call).
- **QSBR protects lifetime; the API protects meaning.** No thread holds a
  chunk or representation pointer across its quiescent point; the frame
  thread holds ids, not pointers. No history and no tick-addressed reads.

### The seven ownership and borrowing rules (all fatal in release)

| Invariant (`invariant/concurrency/…`) | Rule | Enforced by |
|---|---|---|
| `one-owner` | exactly one owner via `unique_ptr`; moves by `std::move` | type |
| `immutable-once-published` | `const` from publication (release store / acquire load) | type |
| `live-storage-single-writer` | the one exception: live chunk storage, written in place by its owner's turn, read only through the read API with relaxed loads, validated or within a declared tolerance; pointer-free, never reallocated in place | type, review, TSan |
| `free-after-grace-period` | freed only by a cleanup actor registered with `retire` after unlinking | type (private destructors), fatal `Borrow<T>` generation check, TLA+ `QSBR` `NoUseAfterFree` |
| `borrow-one-turn` | borrowed pointers come from a shared index inside a turn and are never stored; longer use holds a key | fatal `Borrow<T>` turn-serial check, type |
| `owner-pointers-end-at-retire` | an owner may hold pointers to what it owns across its turns, none surviving the retire | fatal generation check |
| `dependency-pointers` | a goal actor's `DepPtr<T>` is set at registration and dereferenced only in its own turn, after all dependencies completed; a dependency is freed only after `GoalSource::withdraw` | passkey, fatal generation compare, assert withdrawn at cleanup, TLA+ GoalSource |

The one imposed cost is **type-stable memory**: slabs are never unmapped and
freeing bumps a generation. A failed check logs the check, the actor and
the turn, then terminates; only scans are debug-only.

### Locking and waiting
The frame thread never waits behind work (it may only block behind someone
leaving a nanosecond critical section, and uses `try_lock`). No nested locks.
Standard primitives (`std::atomic` wait/notify, `std::mutex` for short
exclusion) over custom lock-free structures; the audio SPSC ring is the named
exception. Every lock the frame thread touches moves only indices and
pointers with pre-reserved capacity.

### The Dispenser (`engine/dispenser`)
- One per process: the worker pool and actor scheduler, in house (TBB,
  Taskflow and work-stealing rejected, `deps/parallelism`). **No ready
  queue:** all work comes from registered pull sources (`pullBatch(Budget)`,
  non-blocking and authoritative; `returnRemainder`; lock-free
  `advertise(urgent, best)`). Two-level scheduling: the Dispenser picks
  among sources by advertised priority on one global scale with ageing; each
  source orders its own items. Every work item is one actor's turn, at most
  one per actor. It stores no work and holds no world state. Explicit
  `start(config)` / `destroy()`; access gated by headers
  (`dispenser_lifecycle.h`, `dispenser_source.h`; turn code sees neither).
- **Waking:** an eventcount (C++20 `atomic::wait`, futex): wake exactly one,
  no lost wakeups, chain wake (a worker that still sees work wakes one more);
  a sleeper count skips the syscall. The only timed wait is the last
  sleeper's while cleanups are pending.
- **Work items:** workers never block; generation ~1 ms+ per chunk; cheap
  items batched toward ~1 ms; partial completion returns the remainder.
  Function actors' results are read through `const T& result()` or claimed
  once by `T claimResult()`. Compute vs I/O items by duty cycle (an I/O item
  adds a thread for its duration). Outside waiters poll `fired()`; workers
  chain with non-blocking `when(conditions…, actor)` through embedded waiter
  nodes (nothing allocated). `abandon()` is cooperative at yield points and
  ripples to waiters. Function actors are pooled per type; TerrainNodes live
  in slabs.
- **Reclamation, global QSBR** (liburcu's QSBR flavour, written in house): a
  64-bit global G; one word per participant (workers, frame thread, network
  thread), 0 = offline. Quiescent points at the end of a turn, frame or
  network pass; offline before sleeping or waiting. `retire(CleanupActor&)`
  after the unlink, tagged G + 1, runs once every online thread has passed a
  quiescent point; opportunistic grace periods advance G in `nextBatch`; a
  lowest-ranked **ticker** source, woken by the one timed wait, keeps grace
  periods moving when idle. A stuck turn holds everything back (grace-period
  age is watched). The audio callback never participates.
- **Halts:** `HaltToken<Child> halt(ParentTurn&, span<Child*>, Continuation
  then)` and `resume(HaltToken&&)`. A parent halts only its direct children
  (`ParentOf<Vicinity>` = `World`, checked at compile time), so waits form no
  cycles. The token is also the passkey to the halted child's turn-only API
  (how the World merges and cleaves). Per node the Dispenser keeps a halt
  flag and a subtree in-flight count; **quiet** = halted with count 0, which
  is absorbing; the continuation runs once as the caller's turn. A node with
  actor children gets a halting turn to halt them in the order it needs
  (bottom-up). Three levels: Vicinity (merges, cleaves, frozen saves), World
  (pause, shutdown), System (process shutdown). Mail and nudges still mark
  halted nodes pending.
- **Lockstep mode:** one worker takes turns with the frame thread or a test
  driver through a baton, a counted share per handoff, for repeatable
  refactor checks and reading bugs; not a reference, nothing promised
  (audit, v0.2.26); tests run in one mode each. Default worker count: hardware threads − 2
  below 6, − 3 from 6, at least one.
- **Invariants** (`invariant/dispenser/…`): `invisible-pool`, `no-submit`,
  `stores-no-work`, `waits-only-at-acquisition`, `no-lost-wakeup`,
  `non-blocking-signalling`, `sources-never-block`, `every-source-served`,
  `thread-count-between-items`, `batch-completed-once`, `worker-marker`,
  `work-only-through-sources`, `no-dispatch-under-halt`,
  `holder-releases-halt`, `continuation-once`, `bottom-up-halts`,
  `function-actor-one-turn`, `grace-period`.

### GoalSource (`engine/goal-source`, draft)
The Dispenser source for work with dependencies, one per World. **It
sequences; it doesn't own:** clients (the World's planning, the Registrar)
allocate goal actors, link them into their own structures, register them with
their dependencies (`registerGoal`), withdraw and free them. One mutex, an
intrusive record, a fixed transition table; no batching (each pull hands out
one goal, started at once). States Pending(n unmet) / Running / Completed /
Abandoned plus a withdrawn flag. `withdraw(span)` abandons every Pending
dependent recursively in the same critical section (Running dependents are
untouched) and must precede the cleanup that frees a goal actor (asserted).
Effective priority = max(own, Pending dependents'), so no inversion. `done()`
fires once at the terminal transition, outside the mutex. Clients: terrain
meshes (on sibling sets), refinement (on the parent's set), seed keys,
joining (a chunk becoming an actor, on its blob), saves (commit on all blob
writes), structure plans. Invariants (`invariant/goal-source/…`):
`registered-once`, `bookkeeping-under-mutex`, `unmet-count`, `claim-ready`,
`no-dead-dependency`, `terminal-states`, `completed-ran-unwithdrawn`,
`done-once`, `dep-ptr-in-turn`, `freed-after-withdrawal`,
`read-when-completed`, `turns-outside-mutex`, `dependency-dag`, `liveness`.

### TLA+ models (`model/`, TLC 2.19)
- **`QSBR.tla`** checks reclamation and the pointer rules (not
  dependency pointers), plus the frame thread's `nothing-outlives-frame`:
  `NoUseAfterFree`, `NoHoldRunnable`, `HolderBelowTag`, `CleanupsRun`,
  `NoStall`; passes up to 3 workers (22M states). Expected failures confirmed
  (tag t = G, reading G before unlink, `pullBatch` resolving before online,
  no ticker ⇒ no liveness). The network thread is not modelled.
- **`GoalSource.tla`** checks states, the cascade, withdraw-then-cleanup and
  `done()` on chain, sibling, diamond and cross-client shapes with 2 workers:
  safety A1–A7, B1–B5, C1–C6, liveness F1–F4 (up to 46M states). Finding:
  the claim-time withdrawn check is a backstop that prevents use-after-free
  when another guard breaks, hence fatal in every build.
- **`Eventcount.tla`** (v0.2.30) checks the workers' waking (an epoch with
  `atomic::wait`, wake-one, chain wake, exit at `destroy()`); **`Halts.tla`**
  (v0.2.23) one level of halts with N workers.
- Planned: the first hard-simulation model (`sim/exact-core`) before v0.4.

## 9. Simulation (`design/sim.md`, `design/physics.md`)

- **`sim/exact-core`:** hard simulation is small, local and modelled in TLA+
  before it is built: conserved transfers in a Vicinity (receivers resolve,
  never reject), assemblies, merges and cleaves, per-Vicinity saves, chunk
  lifecycle with custody, the mint, valuable blocks, canonical digests. A
  mechanism enters hard simulation only if it can't be made idempotent,
  level-triggered and soft. The first model (3 chunks in a line, then 2×2,
  crash and reload as environment actions) is not written.
- **`sim/cpu-parallelism`:** a pull pool of actor turns; memory layout (SoA,
  pointer-free) is the real lever; **servers are assumed GPU-less**;
  authoritative worldgen stays on CPU integers (GPU field sampling shelved).
- **`sim/speed-of-information`:** effects reach at most 64 cells (one chunk)
  per tick, so every effect lands within the 26 neighbours (20 Hz ≈ 390 m/s).
  A ceiling: cellular effects are clamped; movers may exceed it, since the
  Vicinity steps them serially.
- **`sim/residency-levels`:**

  | Level | Simulated | Readable by neighbours | Initiates effects |
  |---|---|---|---|
  | Unloaded | no | no | no |
  | Held (World terrain node) | no | no (rendered, replicated) | no |
  | Frozen (Vicinity member, not running) | no | yes, nothing writes it | no |
  | Running | yes | yes | yes |

  Only viewpoints decide, so effects can't cascade loads. Simulation is a
  budgeted service over demand (every sense; Observer artifacts), clamped
  per server; no backlog on load, only closed-form evaluation.
- **`sim/subsystem-rate-degradation`:** under load, subsystems run less often
  (never generation, never conserved transfers; the fast tier and world clock
  never skip); debt retired by default; sealed machines slow as a whole.
- **`sim/order-independence`:** no inline or recursive follow-ons (no
  update suppression or quasi-connectivity); results independent of visit
  order and thread count; quantities merge by integer addition; discrete
  conflicts go to the highest `hash(seed, tick, cell, candidate)`. Open: the
  read rule inside a chunk's own turn.
- **`sim/block-metadata`** (draft): a cell is exactly its 32-bit state, no
  side table. Timing and variety are closed forms of (simulation key, state,
  coordinates, world time); events are memoryless hashed Poisson streams, so
  a chunk stores one last-materialized time. Hidden simulation state
  (schedules, timing wheels, scent) is private, never persisted, digested or
  replicated. Rare rich content (a book) is a world-level record named by a
  state's reference property. No inter-block references; cross-chunk growth
  goes through face-layer **markers** (sparse, soft, last-writer-wins,
  rebuilt on load). The face layer gets ~2× check boost to equalize seam
  latency.
- **`sim/random-ticks`:** a hashed per-cell Poisson process on absolute time;
  fixed time blocks with hierarchical binomial splits count events over any
  interval in O(log Δ) (~30 steps a year); per-block keys derive from the
  parent's under a server-only key; clients hold only current and next
  blocks' keys. Checks only materialize; λ is a latency knob, not a gameplay
  rate. Fits: growth, decay, weathering, slow fields, scent, spoilage, needs,
  spawning checks. Doesn't: pistons, seams, edits, motion, sealed logic.
- **`sim/process-kernels`:** generic kernels declared per block in the
  grammar (counter, hazard, relaxation field, decaying trace, extension,
  timed container), verified per kernel; TTLs derived by the kernel; no
  bespoke per-block code.
- **`sim/execution-use-cases`:** U1–U20 (water across a seam, contention,
  collapse, explosions as shockwaves, pistons with push limit < 64, tall
  falling columns, save during simulation, the U20 reed growing across a
  seam…), to be re-walked against Vicinities.
- **`sim/multi-rate`:** tiers ~60 Hz (input latency), ~20 Hz (entity
  physics), ~5 Hz, background; the base tick aligned with the frame rate, the
  others its divisors. Turns are coarse (one owner's whole step for a tier),
  scheduled earliest-deadline-first within fair shares. Closed-form motion
  per check interval: constants per second, never per tick, so speed is the
  same at any rate. A 20 Hz floor for anything predictable. **Distance may
  change how often things are checked, never what they do.** Player-body rate
  is open (lean: base tick).
- **`sim/motion-segments`** (draft): every input acts through physics; limited
  control authority bounds client/authority divergence by ½·a_control·L²;
  one pure `stepBody` on both sides; segments (t₀, p₀, v₀, q₀, ω) to the
  renderer and wire; server wins, measured as total visible rubberbanding;
  telegraphed impulses (lead ≥ latency) need no correction.
- **`sim/swept-collision`:** Amanatides–Woo generalized to a box's leading
  faces, so nothing tunnels; across a seam, the neighbour's thread-safe sweep.
- **`sim/fluids`** (draft): soft, CPU, not conserved, derived flowing water
  stored with the chunk; an infinite-source rule keeps surfaces clean; GPU
  speculative solver rejected.
- **`sim/logic-machines`:** capability-confined, Turing-complete by intent,
  declining CPU budget; sealing compiles and sets the clock; evaluation over a
  topology-normalized form.

## 10. The Vicinity, conservation and persistence

### The Vicinity (`sim/vicinity`, `design/vicinity.md`)
- A disjoint set of chunks run as **one single-threaded actor**; the pull
  source for its own and its members' turns; owns unsettled conserved
  objects, hard-message queues and assemblies; **never persisted**. The
  Surveyor decides membership; the Vicinity simulates.
- **A running chunk never touches the border:** all 26 neighbours (and portal
  links) are members, so running chunks are complete by construction and
  every read outside the running set is of something immutable. Running
  pockets need not be contiguous (a telescope's target).
- **No two running Vicinities touch;** touching merges them (one `absorb`s
  the other at a halt of both; only absorbed actors move). Cleave divides one
  into running parts separated by frozen parts that save and shut down (two
  players walking apart make three Vicinities: two running and a frozen
  bridge, width k with hysteresis). Running waits for frozen. Joins happen as
  frozen, while the chunk is idle, with no halt.
- **Ownership split:** settled things are chunk-owned; movers are
  Vicinity-owned, in motion or "ready for chunk C"; a mover transfers at most
  twice; movers are simulated serially (a named exception to
  `core/parallel-by-default`; islands are the escape route). Assemblies
  commit in the Vicinity's turn. **Receivers resolve, never reject** (place,
  physics, displace to free space, or a declared sink).
- **Physics proxies:** chunks see movers only through opt-in soft
  projections (bounds, velocity, owner, TTL) plus a nudge on entry, so a
  pressure plate reacts to a body it doesn't own. Pickup is initiated by the
  chunk owning the item.
- **Hard sends** go only through a per-turn Vicinity handle (copy and move
  deleted; only running chunks get `send`). Queues per running chunk plus one
  for the Vicinity: exactly once, in order per sender.
- Invariants (`invariant/vicinity/…`): `one-vicinity-per-chunk-actor`,
  `complete-by-construction`, `freeze-at-edge`, `one-owner-per-conserved-object`
  (fatal via running totals and the save audit), `no-dead-letters`,
  `handles-within-turn`, `saves-never-duplicate`, `running-or-frozen`,
  `running-vicinities-apart`, `running-waits-for-frozen`,
  `running-chunk-off-border`, and others.
- **Build staging:** first one Vicinity per world with no merge or cleave
  (v0.2.51); conserved objects arrive with hard simulation (v0.4). Open: the
  turn budget of a serial Vicinity with many movers (lean: per-mover rates
  first, islands when needed).

### Scarce vs plentiful (`data/entity-ledger`)
- **Scarce:** items, mobs, pets, vehicles, minted valuable blocks. Each has a
  random 128-bit ULID and one row in the **scarce table** (kind, state,
  location, version; indexed by anchor chunk). Rows are never deleted at
  runtime: consuming moves a row to **equity**, naming the sink. Chunk
  content refers to scarce instances by ULID, never holds them. A crash may
  roll an instance back, never duplicate or lose it.
- **Plentiful:** everything else (terrain, ordinary blocks, soft state),
  saved in chunk blobs; loss or duplication by a bug is accepted.
- Invariants: `invariant/concurrency/vicinity-writes-owned-rows` (fatal save
  audit), `…/versions-rise` (every change raises a row's version; the
  Registrar applies only newer; equal version with a different digest is
  fatal), `…/scarce-by-ulid`, `…/identity-survives-state-changes`
  (transformations give outputs new ULIDs and move inputs to equity in the
  same transaction). Loading reconciles toward the table; the irreconcilable
  goes to **limbo**. Twelve duplication routes are enumerated with what closes
  each; route 7 (shape-rewriting processes such as decay and reality bombs
  touching owned entities) is open.

### The save path (one per Vicinity)
1. Write dirty chunks' blobs (plentiful only) as pure I/O goal actors:
   immutable, write-once, unreferenced until commit, so unordered.
2. Capture scarce rows in memory (members' and the Vicinity's own).
3. Commit **one SQLite transaction** through the Registrar: switch the
   manifest to the new blobs, apply rows only if newer, world records.

A crash before commit leaves the old state current and orphans the new blobs;
no two-phase commit. A frozen Vicinity's save always commits; a running one
saves optimistically against a transformation counter (changed only by mint,
consume or transformation, never by a move) and halts briefly to save frozen
after repeated abandons. Shrinking is by cleave, so the save path runs
constantly. The SQLite store holds the chunk manifest (no row = generated
baseline, so unedited chunks are never stored), the scarce table and world
records (portals, dimensions, players); blobs live in a non-transactional
store keyed (chunk, version) (LMDB, region files or plain files; not
LevelDB). Offline at startup: balance the books (live + equity = minted, per
kind) and GC unreferenced blobs.

### The World and its Registrar (`engine/world`, draft)
The World (one per loaded world; single-player runs a server World and a
client World; a server may host several, e.g. a race) initiates all work
outside Vicinities as goal actors, does Surveyor planning, holds global
records and publishes roster, world time, weather, the paused flag and a
sequenced chat/join log. The **Registrar** owns SQLite and the blob store,
is SQLite's single writer, commits (several Vicinities' saves may share a
transaction and `fsync`), handles loads and offline GC; requests arrive as
hard messages, results return as mail.
`invariant/registrar/newer-rows-only`, enforced by a version-conditioned
upsert and a reordered-commit test. Pause = halt without deregistration;
shutdown halts Vicinities (they save frozen), then the Registrar.

### Persistence policy (`persist/diegetic-persistence`)
The chunk owns the policy (what to persist, in what form) under a contract:
at load, given elapsed world time and the current generator, it must
reconstruct the as-altered state, produce the decay-blended state toward its
as-generated baseline, and report full reversion; the engine owns the
mechanism. Decay is lazy (evaluated on load, a pure read) and a fixed
pseudorandom-threshold crossfade, so it is load-frequency independent and
monotonic; thresholds come from the integer hash path, so two machines decay
alike. A major generator version bump re-derives baselines.

## 11. Threads outside the actor model, networking and audio

### The frame thread (`engine/frame-thread`, draft)
The main thread (GLFW): owns all GPU state and every Vulkan call; writes no
chunk and sends no hard message (an edit is something the body does, sent by
its Vicinity, the same path as a mob's action); never predicts, only
evaluates published curves. Per frame: poll input into tick-tagged
intentions and a bounded sequence-numbered event ring in the player's
**input slot** (triple buffer, latest wins); apply mouse look as an
authoritative instantaneous offset on the body's view frame (movement is
intention, look is not); publish viewpoints; `try_lock`-swap the mesh
descriptor vector and install within an upload budget; evaluate trajectories
(segments, never slerped; remote bodies a small delay in the past); cull and
write `visibleUntil`; record and submit; release by timeline value; present
and pace (the only intended wait); quiescent point. Targeting is the body's,
so the frame thread reads no chunk storage. Pause is a World halt via System
that shows a still frame; focus loss doesn't pause. Invariants
(`invariant/frame-thread/…`): `never-waits-behind-work`, `writes-no-chunk`,
`sole-vulkan-thread`, `nothing-outlives-frame`, `only-completed-uploads-drawn`,
`source-blind-view`, `no-simulation-rules`.

### The mesh path to the GPU
- **Who decides:** the chunk knows whether its mesh is stale; urgency comes
  from render priority classes (occupied > visible > soon visible > near >
  not render-resident), a per-record hint; the frame thread writes
  `visibleUntil = frame + 16`. Occupied or visible chunks mesh in the same
  turn; others mark stale and advertise a coalescing meshing item. A headless
  server never meshes (`NoOpMesher`).
- **Staging:** one shared pool of ~64 KB host blocks, one mesh per chain;
  block lifecycle free → filling → handed off → in flight → returned, checked
  per transition in every build; only the frame thread allocates GPU memory;
  a shortage defers the mesh. Delivery through a mutex-guarded descriptor
  vector (chunk, content version, blocks, bounds, face connectivity);
  latest version wins, within a per-frame upload budget. Device pool of
  64–256 MB buffers with `VmaVirtualBlock` (TLSF); compaction exists as a
  primitive with no policy. Deferred release by timeline semaphore; the only
  CPU wait is frame pacing (2 s timeout, fatal).
- Invariants, fatal in every build and exercised with `--inject-fault`:
  `invariant/concurrency/staging-block-one-owner`, `…/mesh-never-older`,
  `…/mesh-path-no-allocation` (allocation counter after warm-up),
  `…/mesh-path-never-waits` (review), `…/staging-bounded`,
  `…/record-buffer-not-shared`.

### Networking (`design/net.md`, `design/network-thread.md`)
- **`net/client-server-boundary`:** always client-server, a boundary not a
  deployment; single-player co-locates them over an in-memory transport (no
  duplicated world: the client reads authoritative chunks through the
  client-facing read API, which exposes only what a multiplayer client could
  know). Intentions go up, derived deltas come down. Client edits apply to
  "the client's chunk": the authority in single-player, a tentative
  reversible delta on the replica in multiplayer, then confirmed or rolled
  back. The server is pure f64 and non-rendering; the client is f32 in local
  frames; the wire carries chunk coordinates plus quantized offsets. Test: if
  it keeps working during a network interruption it was client-predictable.
- **Player body latency** (worked example): one pure `stepBody` on both
  sides; inputs tagged with their base tick; a ~1 s client ring of (tick,
  input, state); the authority steps at tick n; beyond tolerance, take the
  authoritative state and replay inputs, smoothing over 1–2 frames.
- **`net/replication`** (proposal): distant terrain per box (keys, or
  composed fields for edited areas); don't send what the client can generate;
  send anchors, not results; deltas between per-chunk content versions
  against the last acknowledged (Quake 3 style); sampled digest drift checks.
- **The network thread** (draft): a "many-headed frame thread", one async
  event loop (epoll/io_uring, IOCP, kqueue) and one UDP socket serving every
  remote client; clients are plain records, not actors; outbound walks each
  client's interest, sending versions newer than acknowledged from
  encode-once caches, plus lossy per-region transient events and an
  append-only global log. A QSBR participant. Library open.
  Estimate: 200 clients at 20 sends/s under 10% of a core.

### Audio (`engine/audio`, draft)
Presentation only, absent on servers. Acoustic analysis (32–64 listener rays
for reverb, occlusion rays, ambience) and voice management run as the
client **Listener** actor's turns at 5–10 Hz; mixing and DSP on the OS audio
callback (48 kHz, no locks, allocation or waiting), fed by triple-buffered
parameter snapshots and one SPSC ring. Viewpoints carry per-sense ranges
(view, hearing) whose union decides what is perceptible; the Surveyor
publishes a perception index for event routing. miniaudio proposed.

## 12. Data, content and identity beyond the engine core (`design/data.md`)

- **`data/grammar`:** a custom declarative DSL (LR/LALR parser, not JSON),
  binding capabilities and process kernels; not Turing-complete by role.
  Block definitions are JSON (nlohmann/json) until it exists.
- **`data/authored-content`, `data/content-bundles`:** player-authored content
  is immutable and content-addressed (hash = identity); curated, versioned,
  content-addressed bundles are the trust and coherence unit. Global scale is
  their distribution, not simulation.
- **`data/dimension-gc`:** Aether pockets are reclaimed by ordinary decay
  once their container is gone, contents through the decay sink; ownership
  edges form a DAG (no nesting, so depth one); other dimensions by async
  sweep.
- **`data/immutability`:** ULIDs and immutable objects at object granularity;
  voxels use mutable or copy-on-write storage.

## 13. Dependencies and toolchain (`design/deps.md`)

Vendored under `third_party/` by `tools/vendor.py` from full commit SHAs
(never tags; manifest `third_party/vendor.json`), pruned to the files the
build uses, no local patches; upgrades are their own commits.

| Library | Use |
|---|---|
| GLFW 3.5.1 | window, input, Vulkan surface (X11, Wayland), behind our `Input` |
| Vulkan 1.3, VMA v3.5.0, vk-bootstrap v1.3.275, Vulkan-Hpp | rendering; vk-bootstrap pinned to match Ubuntu 24.04's headers |
| GLM 1.0.3 | derived f32 math only |
| FastNoise2 v1.1.1 + FastSIMD | the stock reference for `src/noise`'s ported kernels (tests); FastSIMD-style dispatch |
| BLAKE3 1.8.8 | state hashes, key derivation (`derive_key`, versioned contexts, 128 bits) |
| utf8proc v2.12.0 | seed canonicalisation; its Unicode version is part of the seed format |
| stb_image | PNG block textures |
| nlohmann/json v3.12.0 | block definitions and scenarios, until the grammar |
| Dear ImGui v1.93.0 | developer UI |
| Tracy v0.14.0 | profiling, compiled out when off, localhost only |
| (planned) SQLite; miniaudio (proposal) | saves; audio device layer |

Also: no test framework (in-house `CHECK`, CTest, Python checks; Catch2 v3
only if outgrown); TLA+/TLC outside the build; `std::hash` in memory only,
no unordered iteration where determinism matters, no hash value leaving the
process (`mix64`/SplitMix64 in `src/hash.h`).

## 14. Working in the repository

### The record and its rules
- `GLOSSARY.md` first; `DESIGN.md` indexes every entry; design entries are
  specs, not devlogs (git keeps history); when a term changes meaning, the
  glossary changes in the same commit.
- **`versions.md` is authoritative for a release's scope:** build exactly
  that; don't expand from the design docs; don't relitigate settled
  decisions; where something is genuinely open, pick the simplest reversible
  option, build it and record it in `releases.md` without blocking.
- **v0.2 release rules:** small (one build session plus refinement); one
  claim with the test that would falsify it; one new structure or concurrency
  mechanism at a time, structure single-threaded first; specs reference the
  design and state only build choices; stand-ins named with their expiry;
  every release ends healthy (playable, suite green, prior captures
  identical); measurements are deliverables naming the machine; detail just
  in time (only the next one or two releases fully specified). Template:
  Claim · Builds on · Scope · Stand-ins · Out of scope · Acceptance ·
  Measurements. Every new tuning value is a named constant with an
  explanation; any new test-only API is called out.
- **Image criteria** are judged by cost and benefit with the owner: bring the
  weighing (what differs, whether it shows, what a fix costs) rather than
  starting a fix. Exactness that matters is held by its own test (face sets,
  digests, absorbance), not pixels.
- **Tagging:** an annotated `vX.Y.Z` on the closing commit, which sets
  `project(beacon VERSION X.Y.Z)` in `CMakeLists.txt` (currently 0.2.19);
  tags pushed only on the owner's word. Closed arcs' notes move to `attic/`.
- In this repo, commits go directly on `main` when the owner asks; pushing is
  a separate request.

### Build, run, test (`BUILD.md`)
- Requirements: Clang (configuration fails otherwise), CMake ≥ 3.25, Ninja,
  Python 3, Vulkan 1.3 loader and headers, the Khronos validation layer
  (Debug refuses to run without it), glslc; Xvfb and Mesa lavapipe for
  headless runs.
- `cmake -S . -B build-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug`, likewise
  `build-release`; `build-release-prof` with `-DBEACON_PROFILING=ON`.
  `cmake --build build-debug`; `ctest --test-dir build-debug -j8` (no display
  needed except Release's `seen_check`, which runs under Xvfb on lavapipe and
  skips without them; 37/37 in both builds as of v0.2.17). The Cartographer, noise and some meshers are
  compiled at -O2 even in Debug to keep Debug playable.
- **Every run is a scenario** (`engine/scenarios`, `scenarios/README.md`):
  JSON with world, scene, camera, window, views, render and terrain settings,
  tools, a timed input script (`events` through the intention layer),
  `frames` and checks; unknown fields are errors naming their path; `include`
  composes (up to 8 deep). Flags only choose what to do with a run:
  `--scenario`, `--capture PNG`, `--gpu-report`, `--log FILE`,
  `--dump-telemetry FILE`, `--dump-terrain DIR`, `--inject-fault NAME`,
  `--check-absorbance|quads|seen|blocks`, `--count-fragments`. `beacon`
  alone runs `scenarios/start.json` (random seed and start, both logged).
  Esc quits; Tab toggles mouse capture.
- **Environment:** `BEACON_GPU=<name part>`, `BEACON_GLFW_PLATFORM=x11|wayland`,
  `BEACON_NOISE_SIMD=sse2|sse41|avx2|avx512` (every level the same bits).
- **Scenarios shipped:** `start.json`, `test-scene.json` (the 64³ capture
  scene) with its seven stored `captures/*.json` and 22 unstored
  `headless/*.json` runs at them, `perf-1080p.json` (the test scene), `one-frame.json`,
  soaks (`soak-short`, its own scene; `soak-long`, `soak-1080p[-host]`),
  `views/all_views.json`, and terrain places near
  ±10⁹ with their own seeds: `far-field`, `coast`, `ocean-horizon`,
  `mountains`, `seen`, `ground-3d`, `underground`, `walk` (W held ~550
  units, for `--dump-telemetry`), and `terrain/baseline/` (five scenarios
  for `tools/terrain_baseline.sh`).
- **Headless checks:** `tools/headless_check.sh build-release [out] [mesher]`
  on lavapipe under Xvfb display :97 (default out `build-debug/headless`):
  the seven stored captures, the comparison runs (order invariance, variant
  runs, merged against per-cell quads, the moved mesh), buffer views and
  overlays (run, not stored), the absorbance check, `views/all_views.json`
  `views/terrain_tab.json` and `views/goals_tab.json`, the soak, fault
  checks and, in Debug, the missing-validation-layer check: 51 checks in Release, 52 in Debug.
  Streamlined in v0.2.18 (it was 57–78 captures); about 7 to 8 minutes a
  run on the reference laptop (v0.2.26).
  **Run it at the end of an arc, or when owner and agent agree**; otherwise
  ctest plus captures of the affected scenarios compared with
  `tools/imgdiff.py` is enough. Reference captures aren't stored:
  `tools/capture_baseline.sh` builds the newest annotated
  `baseline/captures-N` tag in Release into `build-capture/<tag>/` (cached by
  commit, compiler and Mesa), and `tools/compare_captures.sh REF NEW`
  compares. A rebaseline is reviewed images, then a new tag whose message
  records why, which images changed, version, compiler and Mesa.
  `tools/terrain_baseline.sh OUT_DIR` runs the five terrain baselines on
  `--fixed-clock`, `--lockstep` and `--no-mouse` (the real mouse ignored; every tool's
  scripted run passes it) for changes that should move nothing.
- **Measurements:** `beacon_tests --time-*` routines on Release builds
  (states, meshers, chunk, cartographer, 3d, far-field, swaps, draw-pass,
  held, noise, replan…) and `--only-*` selectors; `perf-1080p` (the test
  scene; baseline 10.16 ms on the HD 620 since v0.2.19, in releases.md, not
  comparable with earlier ones) and soaks with
  `--gpu-report` on a display (vsync caps frame time; alternate runs when
  comparing near noise).
- **Profiling:** Tracy (CPU zones, a GPU zone per pass, mesh-path locks,
  plots), tools built by `tools/build_tracy_tools.sh` from a clone at the
  pinned commit; `perf record --call-graph fp` or `tools/sample_stacks.sh`
  for slow tests.
- **Telemetry** (`engine/telemetry`, mostly built v0.2.7): structured
  logging (levels, channels, rate-limited per call site, a ring written to
  `--log` between frames; no direct stdout/stderr outside `log.cpp`, checked
  by CTest), a counter registry whose stats are exact summaries (count,
  sum, min, max, sum of squares; opt-in threshold counts; no percentiles;
  v0.2.18 b), fatal-check reports
  naming check, location, frame and thread.
- **Developer views** (`input/debug-keys`): F1 stats (tabs frame, render, meshes & pool,
  world, terrain, goals, input; the render tab has the GPU times), F2 buffer views, F3 tuning, F4 inspector, F5 launcher, F6–F10
  favourites; Right Alt + a letter toggles features (W wireframe, B bounds, N
  terrain nodes, G gap candidates, 2 hides 2D, 3 hides 3D…); scenarios open
  them by name.

## 15. Roadmap and status (as of 2026-12-28)

### Arcs
Arcs start at multiples of ten; each opens with a Preparation release and
ends with Operations and Cleanup.
- **v0.1** (closed 2026-11-04): a throwaway harness: lit block and f64/f32
  rebase, textures, ImGui, orientation and JSON blocks, PBR with point lights
  and AgX, intentions and hotbars, MBOIT, preview and edit sets with tools and
  containers, 16×16 textures and variants.
- **Arc 1, the chunk payload** (v0.2.0–.8, closed 2026-11-29): scenario files,
  the palette Brick and all representations with the digest, the bitmask
  greedy mesher, ULIDs, state hashes and the state table, packed 8-byte quads
  and cutout, the mesh pool and staging, logging, telemetry, Tracy and dev
  views, the Beacon name.
- **Arc 2, terrain coarse to fine** (v0.2.10–.19, single-threaded; closed
  2026-12-20, tags v0.2.17–v0.2.19 and `baseline/captures-1`; specs and notes
  in `attic/versions-v0.2-arc2.md` and `attic/releases-v0.2-arc2.md`):
  - .10 preparation (design only); .11 the Cartographer API and toy
    pyramid (composition bit-identical to the root recursion; include
    boundary); .12 two trees (quadtree plus octree, reverse-Z); .13
    visibility feedback (eager seed, GPU gap picks, CPU frustum culling,
    `--check-seen`); .14 coarse 3D to the handover (2-, 4-, 8-unit rungs,
    water); .15 far surfaces (haze, triangle far field, FastNoise2 terrain,
    direct sampling, ridged mountains and terraces, no formula bounds; on the
    HD 620 GPU totals ~9–11 ms on land views, 23.8 ms at the coast).
  - **.16 Motion** (closed 2026-12-19), aim: no mesh swapping, gaps or half-applied
    swaps while moving; lag shows as coarser terrain, never a hole.
    - Built: **a** hysteresis; **b1–b8** the trees' states, holding, the draw
      rule, point and ray queries, invariants as fatal checks; **c1–c4b**
      GPU-driven draws (indirect draws, resident item table, GPU-built list,
      frustum culling, Hi-Z and two-pass occlusion; also exact mesh bounds,
      the F1 GPU tab, column roots keeping no data); **d** the worldwide
      noise field. Through the octree overhaul (`design/world-trees.md`) (per git log, ahead
      of releases.md): sub-cube meshing with seen-driven refinement and
      timeout coarsening (steps 1–5b), the stencil between trees (6a), the
      far 2D level rule, R11G11B10F targets, distance bands and skirts (6b),
      a lighting survey (6c).
    - Moved out or dropped: near water's cost (13.4 ms of 23.8 at the coast
      on the HD 620; waits for the water's appearance, noted in
      `versions.md`); the Cartographer's material selection (dropped). The
      claim check and the transition-table audit (j) are done.
  - **.17 the moving sun** (`src/sun.h`; replaced the planned sky and
    joining): the sun moves round the sky with world time, in closed form, or
    stands fixed (`render.sun`); every compared scenario fixes it.
  - **.18 operations:** F1's tabs renamed (render, terrain added), telemetry
    summaries in place of histograms, the 64³ test scene, seven stored
    captures, `baseline/captures-N` tags with `tools/capture_baseline.sh`,
    the streamlined headless check.
  - **.19 cleanup:** tests and perf scenarios off the deleted v0.1 scene
    (the test scene for realistic tests, narrow fixtures for one mechanism),
    the new `perf-1080p` baseline. A `beacon_util` library, root data in
    its own cache and the material selection were dropped.
- **Arc 3, goals and the Dispenser** (v0.2.20–.26, single-threaded, then
  turns in lockstep; closed 2026-12-26, tags v0.2.20–v0.2.26; specs and
  notes in `attic/versions-v0.2-arc3.md` and `attic/releases-v0.2-arc3.md`):
  - .20 preparation (the arcs re-aimed, the frame baseline); .21 goal
    actors for the terrain on an inline executor; the Surveyor overhaul
    (`attic/surveyor-overhaul.md`: the Surveyor decides what is drawn, the
    draw is its output side, typed tree ids, coverage and strata); .22
    replanning and cancelling (withdrawals, in-flight marks on the nodes a
    request makes, results dropped at install, `--goal-order`); .23 the
    Dispenser with one worker in lockstep (world checks first: `--check-world`,
    `--write-world`, `tools/compare_worlds.py`; the halts model in TLA+;
    passkeys and the worker marker; pause and shutdown; role headers; TSan);
    .24 QSBR, a light pass, goal actors' cleanups its first users; .25 F1's
    goals tab (counts by state, wasted work, reclamation's age) and
    `--no-mouse`.
  - .26 cleanup: ctest's time cut (cases sharing built scenes, the terrain
    entries split for `-j`); the lockstep audit (no determinism promise;
    lockstep kept as reduced concurrency for refactor checks); the
    worldgen increment as arc 5 (later arcs renumbered); the design's
    status (intentions at the time, adapted by discussion); typed ids
    through the draw; arc 3's open items dispositioned.
- **Arc 4, concurrency** (v0.2.30–.36; closed 2026-12-28, tags
  v0.2.30–v0.2.36; specs and notes in `attic/versions-v0.2-arc4.md` and
  `attic/releases-v0.2-arc4.md`):
  - .30 preparation (arc 4's designs reviewed against the code; the
    eventcount's TLA+ model); .31 free-running workers by default (the
    eventcount, wake-one and chain wake; the build registers, workers pull;
    an install budget; TSan on free-running tests; lockstep as the
    one-worker pool, `--lockstep`); .32 the Surveyor off the frame thread
    (its turn as mail to an actor on the Dispenser's urgent worker, the
    frame taking the last output and posting the next; pool workers at
    nice 5); .33 fullscreen (F11, `--fullscreen`, `--fullscreen-mode`;
    concurrent meshing dropped: staging was small and the slow frames were
    presentation); .34 fly speed (F3's movement tab; priorities and ageing
    dropped as overtaken; `madeForDraw` for a coarse mesh stuck in fast
    flight); .35 the workers' duty cycles, and the sweep filling spare
    workers in place of its credit (new lockstep references).
  - .36 cleanup: misnomers renamed, options removed (`--windowed`, the
    migration errors) or renamed (`--dump-seed`, `--dump-at`), dead code,
    limits that scale with the workers (install budget, sweep rays,
    staging), lockstep audited again (kept; its blind spot, the
    free-running scheduling, named).
- **Arc 5, a worldgen increment** (v0.2.40–): once
  there is concurrency and before simulation and Vicinities; texture updates
  and stone and other variations on the surface; detailed when it starts.
- **Arc 6, chunks in a Vicinity** (v0.2.50–.56): .51 a single Vicinity and
  edits (chunk actors from leaf Bricks; claim: the frame thread writes no
  chunk); .52 many chunks, seams, seqlock-validated reads; .53 world time and
  hashed event streams; .54 the reed (a closed form materialized by random
  ticks); .55–.56.
- **Arc 7, soft simulation at rate** (v0.2.60–.65): multi-rate divisors with
  the ÷8 distance taper; running and frozen; cross-chunk growth via markers
  and nudges; telemetry.
- **Arc 8** (v0.2.70–.75, optional, possibly after v0.3): coarse blocks
  beyond the handover, height-field ray-marching. **v0.2.80** closes v0.2.
- Out of scope for all of v0.2: real worldgen, hard simulation, inventory,
  persistence, the body, fluids, mobs, multiple dimensions, multiplayer.
- **Beyond v0.2** (direction only): **v0.3** worldgen (field-driven features,
  soft content gated by noise, hard content in the integer domain, the stage
  ladder for materials and features, a decision on the 1/2/4-bit Brick
  widths); **v0.4** hard simulation, TLA+ model first, then the ledger with
  harvest minting, the real inventory, valuable blocks; **v0.5** (tentative)
  global hard simulation. The v0.4/v0.5 wording predates the Vicinity model
  and will be rewritten.

### Stand-ins still live (with stated expiry)
Frame-thread application of edits (until v0.2.51); the toy generator (until
v0.3); the Cartographer's entry guard and sampled regeneration single-threaded
(v0.2.23); Terra's 3D extent |z| ≤ 2¹⁶; terrain goal actors run inline on the
frame thread within a frame budget (until the worker, v0.2.23); no Bricks kept and no edits in
terrain, simulation distance a constant 256 (arc 6); edited chunks held at
full detail and never coarsened (until override grids); a tool user standing
in for the body; edit latency of 2–4 frames accepted from v0.2.31.

## 16. Source map

### CMake targets
- `beacon_cartographer` (`src/cartographer/`): generation; links glm, blake3,
  `beacon_uid`, log, telemetry, `beacon_noise`, utf8proc; **not**
  `beacon_core`; include boundary enforced (`tools/check_includes.py`).
- `beacon_noise` (`src/noise/lattice.cpp`) and `BeaconNoiseSIMD`
  (`lattice_simd.inl` per SIMD level, strict FP).
- `beacon_core` (CPU only, no Vulkan): orientation, worldgen translation,
  terrain tree, Surveyor, terrain and surface meshes, sub-cubes, blocks, state
  table, chunk, meshers, placement, hands, intentions, bindings, dev views,
  translucency, staging, scenario, tools, camera.
- `beacon` (executable): main, app, game, renderer, render graph, G-buffer,
  Vulkan context, textures, dev UI and overlays, harness checks, soak, plus
  `beacon_core`, ImGui, vk-bootstrap, VMA, `mesh_pool`.
- `beacon_tests` (executable): `tests/*.cpp`, linking `beacon_core`,
  `beacon_noise`, stock FastNoise2 (reference only).
- Small libraries: `mesh_pool`, `beacon_log`, `beacon_telemetry`,
  `beacon_uid`, `thirdparty_impl`, `stb_impl`, `tracy_client`; `shaders`
  compiles GLSL to embedded `*.spv.inc`.

### `src/`
- **v0.1 game layer:** `main.cpp` (flags), `app.*` (interactive loop),
  `app_input.*` (GLFW callbacks), `bindings.cpp` (the key table),
  `intentions.*` (input → intentions through a context stack), `hands.*`,
  `game.*` (glue: WorldQuery, tools, edits), `tools.*` (tools as pure
  `planEdit` functions), `placement.*`, `orientation.*` (24 rotations, 11
  symmetry types), `camera.*` (f64), `coords.h`, `scene.*`, `scenario.*`,
  `cube.*`.
- **World data:** `world_query.h` (the semantic API), `chunk.*` (the
  single-threaded chunk stand-in owning a Brick), `chunk_world.*`,
  `chunk_coord.h`, `brick.h`, `reverse_lookup.h`, `digest.h`, `blocks.*` (JSON
  definitions), `state_table.*`, `uid.*` (ULIDs, BLAKE3 derivation),
  `hash.h`, `worldgen_translation.*`, `fatal.h`, `alloc_count.*`.
- **Meshing and terrain:** `chunk_mesh.*` (shared face rule; per-cell
  reference mesher), `bitmask_mesh.*`, `mesher.h`, `block_mesh.*`,
  `packed_quad.h`, `appearance.h`, `slope_normal.*`, `terrain_mesh.*`,
  `surface_mesh.*` (far triangles), `far_tolerance.*` (pixel tolerance, level
  rule), `terrain_tree.*` (both trees in one store), `surveyor.*` (the
  planner, rungs, hysteresis), `render_items.*` (meshes as render items, the
  draw rule and flags), `sub_cubes.*`, `chunk_walk.h` (Amanatides–Woo),
  `seen_samples.h`, `terrain_dump.*`.
- **`src/cartographer/`:** `cartographer.*` (API, requests), `request.h`,
  `seed_keys.*` (seed, tier keys, `requiredKeys`, octave seeds),
  `key_cache.*`, `grid.h`, `compose.*` (field sampling, coarsest band first),
  `terrain.*` (density, surface range, classification, height field, cube
  Bricks), `terra_toy.*` (Terra's toy spec: fields, shaping, materials,
  water), `worldgen_material.h`, `scratch.h`.
- **`src/noise/`:** `lattice.*` (one worldwide field per octave: anchors,
  offsets, ownership, splitting), `lattice_kernels.h`, `lattice_simd.inl`
  (Simplex 2D, SuperSimplex 2D, Simplex 3D).
- **Rendering:** `vk_context.*`, `gpu_buffer.h`, `render_graph.*`,
  `gbuffer.*` (G-buffer, HDR, haze, Hi-Z targets), `renderer.*`,
  `renderer_setup.cpp` (pipelines, material table), `renderer_internal.h`,
  `mesh_pool.*`, `staging.*`, `release_queue.h`, `texture.*`,
  `translucency.*`, `frustum.h`, `haze_settings.h`, `png_write.*`,
  `quad_check.*`, `harness_checks.*`, `soak.*`, `profiling*.h`.
- **Dev UI and telemetry:** `dev_ui.*`, `dev_views.*` (the one table of
  screens and features), `dev_overlays.*`, `log.*`, `telemetry.*`.

### `tests/`, `tools/`, `shaders/`, `model/`
- `tests/`: `beacon_tests.cpp` (runner), `check.h` (`CHECK`, `EXPECT_UNTIL`
  for expected failures that fail once they hold), `test_support.*`,
  `measurements.cpp` (`--time-*`), per-module `tests_*.cpp` (largest:
  terrain tree with Surveyor, states and motion; cartographer), Python checks
  (seen under Xvfb, dump terrain, no direct output, validation missing,
  ULIDs, textures, imgdiff self-test), fixtures (`blocks_bad/` 12 negative
  definitions, `include_fixture/`).
- `tools/`: capture checking (`headless_check.sh`, `compare_captures.sh`,
  `capture_baseline.sh`, `terrain_baseline.sh`, `imgdiff.py`), `check_includes.py`, `vendor.py`, `build_tracy_tools.sh`,
  `sample_stacks.sh`, `telemetry_dump.py`, `mint_ulid.py`,
  `gen_block_texture.py`; `fungi_check.py` and `plants_check.py` check the
  flora catalogues (game content).
- `shaders/`: G-buffer (`gbuffer.vert` pulls packed quads), far surfaces,
  lighting (`lighting.frag`, PBR, brute-force point lights), translucency
  (`absorbance.frag`, `translucent.*`, `oit.glsl` shared with C++), present
  and haze (`present.frag`, Kawase blur), compute (`draw_list.comp`,
  `occlusion.comp`, `hiz.comp`), texturing (`variants.glsl` shared with the
  mesher), debug lines and ghosts.
- `model/`: `QSBR.tla`, `GoalSource.tla`, configurations, results files,
  run scripts.
- `attic/`: superseded history (v0.1 specs and build notes, arc 1 release
  notes, prototypes); not authority.

## 17. Where the docs lag the code or disagree

Check the code and `releases.md` before relying on these:
- **Noise:** the design docs (`design/seed-keys.md`, `design/worldgen.md`,
  `DESIGN.md`'s index) were revised on 2026-12-20 to describe the worldwide
  per-corner-keyed field in `src/noise` (our own kernels; FastNoise2 is
  vendored as a reference only); check them against `src/noise` and
  `attic/versions-v0.2-arc2.md` if a detail matters. The toy-generator
  stand-in and the v0.3 roadmap may still mention blended key regions.
- **Composition:** `world/octave-pyramid`'s recursive composition (and
  glossary terms such as "composed field") describe the v0.2.11 design;
  v0.2.15 f switched to direct sampling.
- **Releases:** releases.md keeps a short summary of arc 2; the octree
  overhaul's record is in `attic/octree-overhaul.md` (branch tag
  `archive/octree`). `design/world-trees.md` and `design/terrain-states.md`
  are current.
- **Entity locations:** `data/entity-ledger` and the Vicinity invariants
  enumerate an entity's possible locations differently.
- **QSBR participants:** the model covers workers and the frame thread, not
  the network thread the Dispenser doc adds.
