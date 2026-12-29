# Beacon — engine brief

> Derived summary, written from commit `7712626` (2026-12-20). Not
> authoritative: the source docs win on any conflict. Slugs (`group/slug`)
> resolve to headings in `TENETS.md` or `design/*.md`; terms are defined in
> `GLOSSARY.md`.

## What it is

Beacon is the engine of **Lantern's Reach**, a low-fantasy voxel survival
sandbox (Minecraft / Dwarf Fortress lineage) whose world is vast, decays
back toward its generated form unless the player stabilizes it, and spawns
hostiles where it is unstabilized. C++ and raw Vulkan 1.3, Linux first,
Clang only, `-Werror`, `-ffp-contract=off`, thread-safety analysis on
(`engine/cpp-vulkan-linux`, `deps/toolchain`). Every dependency is vendored
under `third_party/`; the build needs no network. Reference hardware is
about 2016: Intel HD 530 minimum, GTX 1050 Mobile comfortable
(`engine/reference-hardware`). One developer, the owner, plus AI
assistants.

## What the game asks of the engine

- **A world about 2¹⁷ units (~25 miles) in view radius,** 1 unit = 1 cell
  ≈ 1 ft, cubic 64³ chunks with no vertical limit (`world/cubic-chunks`),
  several dimensions, no surface assumed.
- **Decay and stabilization** (`persist/diegetic-persistence`): a place
  changed and left reverts toward its generated state over world time; a
  maintained stabilization field holds it. Saves store only what differs
  from generation, so size tracks investment, not travel.
- **Simulation only where someone is:** players and Observers decide what
  runs (`sim/residency-levels`); mobs are never simulated in their absence.
- **Tens to hundreds of live players,** not planet scale
  (`net/scale-premise`); client-server always, single-player included.

## Tenets that shape the architecture (`TENETS.md`)

- **`core/authority-derived-split`:** authoritative state is conserved;
  everything fast (meshes, light, caches) is a derived, rebuildable view.
- **`net/source-blind-client`:** one read path and one edit path, whether
  the state's writer is local simulation or replication.
- **`core/opaque-chunk-queries`:** chunks answer semantic queries (mesh,
  raycast, sweep, probeVolume, edit plans); no `getVoxel`; answers O(1) or
  O(surface), never O(volume).
- **`core/closed-form-first`:** anchor (state, t₀) and evaluate f(state,
  now − t₀); never step what can be evaluated. Decay, growth, torches and
  random ticks are closed forms on world time, evaluated lazily on load.
- **`core/level-triggered`, `core/soft-state`:** idempotent checks over
  queued notifications; nudges carry no content; coordination state expires
  unless refreshed. Test: would the world still converge if a signal were
  lost or duplicated?
- **`core/soft-over-hard`, `sim/exact-core`:** almost everything is **soft**
  simulation (published state, self-repairing, duplication or loss of
  plentiful content accepted). **Hard** simulation (conserved transfers,
  the ledger of scarce instances, the mint) is small, local, and modelled
  in TLA+ before it is built.
- **`core/chunk-locality`, `sim/speed-of-information`:** chunks simulate
  independently; effects reach at most one chunk per tick.
- **`core/parallel-by-default`, `core/isolation-first`, `core/fair-share`:**
  every subsystem answers "how does this parallelize?"; isolated, pure
  designs first; scheduling with QoS, no starvation.
- **`core/worldgen-integer-domain`:** worldgen randomness is integer and
  reproducible; the float boundary is one-way. Recorded exception: SIMD
  noise may gate soft content.
- **`core/f32-origin-relative`, `coords/f64-authoritative`:** authoritative
  positions are f64 in typed `WorldPos`; f32 only relative to an origin.
  Axes: x, y horizontal, z up, right-handed.
- **`deps/selection-principles`:** boring beats clever; thin replaceable
  layers; reproducibility gates anything feeding worldgen.

## Architecture in one pass

- **Terrain as a tree of levels** (`world/octave-pyramid`,
  `world/surveyor`): each level of detail adds finer noise octaves. The
  design composes each node's field from its parent's plus its own bin of
  octaves; since v0.2.15 every node instead samples its own grid directly
  with every octave coarse enough for its spacing. Two trees today: a
  **quadtree of column nodes** (2D height data) over the whole view, and an
  **octree of cube nodes** (3D) near the viewer, down to chunk-sized leaves
  holding a **Brick** (64³ cells, uniform or palette of block states,
  `world/brick`). The 3D is drawn over the 2D (a stencil
  decides), fine near and coarse far, and a split node's octants are replaced
  one by one as their children are ready (`design/world-trees.md`).
- **Cartographer** (`worldgen/cartographer`): the stateless, pure
  generation service; never reads the world, never waits; requests are
  (dimension, box, level). Seeds are UTF-8 strings hashed to a root; noise
  is keyed per key region and release tier so clients get only nearby keys
  (`worldgen/seed-keys`). The design names stock FastNoise2 (`deps/noise`);
  since v0.2.16 the Cartographer runs on in-house SIMD kernels ported from
  it (`src/noise`), which hash each lattice corner with its owning
  region's seed: one worldwide field, identical bits at every SIMD level
  (`attic/global-noise-field.md`).
- **Surveyor** (`world/surveyor`): the World's planner; from viewpoints it
  computes desired residency and issues the delta, level-triggered, with
  hysteresis; it alone decides membership.
- **Concurrency model** (`sim/concurrency-model`, `design/concurrency.md`):
  everything that runs on a worker is an **actor's turn**. Seven ownership
  and borrowing rules (one owner, immutable once published, borrows valid
  for one turn, frees after a grace period), checked fatally in release by
  `Borrow<T>`.
  - **Dispenser** (`engine/dispenser`): the one worker pool; no ready queue,
    all work pulled from sources; QSBR reclamation; halts with continuations;
    hierarchy System → World → Vicinity and Registrar; lockstep mode.
  - **GoalSource** (`engine/goal-source`): work with dependencies, one per
    World; replanning is registering and withdrawing goal actors.
  - **Vicinity** (`sim/vicinity`): a disjoint set of chunks run as one
    single-threaded actor; Vicinities merge when they would touch and cleave
    as viewpoints part. Chunks are actors only inside one; outside, a chunk
    is a terrain node. Movers are Vicinity-owned, settled things
    chunk-owned.
  - **Frame thread** (`engine/frame-thread`): outside the actor model;
    input to intentions, mesh installs, culling, submit; never waits on
    simulation. The network and audio threads likewise.
- **Persistence** (`data/entity-ledger`, `engine/world`): plentiful content
  in immutable chunk blobs; every scarce instance a ULID-keyed, versioned
  row; SQLite as the single commit point via the Registrar.
- **Rendering** (`design/render.md`): deferred (G-buffer → lighting → MBOIT
  translucency → water → TAA → tonemap); GPU-driven, resident pooled meshes,
  resident item table, a GPU-built distance-banded draw list with two-pass
  Hi-Z occlusion, per-frame CPU cost O(changes). Binary
  greedy meshing per chunk, a quad one packed 64-bit word
  (`world/chunk-meshing`). The octree's 3D (sub-cubes) draws 1-unit blocks near
  and coarser rungs (2, 4, 8 units, a 16-unit root) out to 2,048 units,
  winning by stencil over the quadtree's 2D, whose smooth-shaded triangles
  take over from about 1,000 units (`render/terrain`, `design/world-trees.md`). Dear ImGui is the developer UI.
- **Data** (`design/data.md`, `world/block-states`): ULIDs on every
  definition; block states identified by a BLAKE3 state hash, interned to
  32-bit `StateId`s in a process-wide table; cheap always-on invariants;
  per-chunk linear content digests.

## How work is done here

- **Docs are the record.** `GLOSSARY.md` first; `DESIGN.md` indexes every
  entry; invariants are named `invariant/<entity>/<name>` with how each is
  enforced (type, fatal check, debug audit, test, TLA+ model, review).
- **`versions.md` is authoritative for a release's scope:** build exactly
  that, don't expand from the broader design, don't relitigate settled
  choices; where something is left open, pick the simplest reversible
  option and record it in `releases.md`.
- **v0.2 release rules:** small; one claim with a falsifying test; one new
  structure or concurrency mechanism at a time, single-threaded first;
  stand-ins named with their expiry; every release ends healthy;
  measurements are deliverables, naming the machine.
- **Build and test** (`BUILD.md`): CMake + Ninja (`build-debug`,
  `build-release`), `ctest` (no display needed but for Release's
  `seen_check`, which skips without Xvfb and lavapipe), `beacon_tests`
  (in-house `CHECK`, no framework). Every run is a JSON **scenario**
  (`engine/scenarios`, `scenarios/README.md`); `tools/headless_check.sh`
  runs the headless suite on lavapipe under Xvfb (seven stored captures,
  property comparisons, soak, fault checks), at the end of an arc or by
  agreement; stored captures are compared with a `baseline/captures-N`
  tag's by `tools/compare_captures.sh`. Tracy for profiling.

## Status (2026-12-28)

- **Done (v0.1–v0.2.19; arcs 1 and 2 closed, arc 2 on 2026-12-20):** the
  v0.1 harness (hands, hotbars, tools, preview, containers stub); the chunk
  payload (Bricks, block states, meshing); the Cartographer API with a toy
  generator on a worldwide noise field; the two trees; the GPU's seen
  samples (visibility feedback); coarse 3D to 2,048 units; far surfaces with
  haze; motion (hysteresis, the trees' states and the draw rule between 2D
  and 3D, GPU-driven draws with culling); the moving sun (v0.2.17); the
  test scene, stored captures against `baseline/captures-N` tags, and F1's
  render and terrain tabs (v0.2.18); tests and perf scenarios off the v0.1
  scene (v0.2.19).
- **Arc 3 (v0.2.20–v0.2.26), goals and the Dispenser:** terrain requests
  as goal actors (v0.2.21) with replanning and withdrawal (v0.2.22); the
  Surveyor overhaul (it decides what is drawn; the draw is its output
  side); the Dispenser with one worker in lockstep, System's halts, the
  worker marker and role headers, world checks and a TLA+ halts model
  (v0.2.23); QSBR for goal actors' cleanups (v0.2.24); F1's goals tab
  (v0.2.25); the cleanup (v0.2.26: faster terrain tests, the lockstep
  audit, typed ids through the draw).
- **Arc 4 (v0.2.30–v0.2.36), concurrency:** free-running workers by
  default on an eventcount, the build registering and workers pulling,
  ThreadSanitizer on the threaded tests (v0.2.31); the Surveyor's turn off
  the frame thread, a mail actor on the Dispenser's urgent worker
  (v0.2.32); fullscreen (v0.2.33); fly speed (v0.2.34); the workers' duty
  cycles and the sweep filling spare workers (v0.2.35); the cleanup
  (v0.2.36). No frame over 33.3 ms on the HD 620 in walk, standing or jump
  since v0.2.32.
- **Next, arc 5 (v0.2.40+):** a worldgen increment, planned at its
  preparation (`versions.md`).
- **Not yet built:** a worldgen increment (arc 5,
  v0.2.40+: textures, stone and other surface variation), the Vicinity and
  edits on real chunk actors (v0.2.51+), simulation rates (v0.2.61+). Then
  real worldgen (v0.3) and hard simulation with the ledger (v0.4).
