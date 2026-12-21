# Goals for worldgen: arcs 3 and 4 against today's terrain (proposal)

Status: **decided and closed with v0.2.20** (its decisions are in
`versions.md`'s arc 3 and 4 entries and specs, `design/goal-source.md`
("Clients"), `design/concurrency.md` ("Determinism and verification") and
`design/world-trees.md` ("Decisions")). Decided (owner, 2026-12-20: the recommendations hold well
enough to plan arcs 3 and 4; changes are expected in contact with the
code, and not over-planned). Step: v0.2.20 (`versions.md`), steps
a to e and g. When decided, the arc 3 and 4 entries are rewritten from it,
the decisions go to `design/goal-source.md`, `design/dispenser.md`,
`design/concurrency.md` and `design/world-trees.md`, and this file to
`attic/`.

The direction (owner, 2026-12-20): concurrency built for worldgen first.
Arc 3 validates the baton and the actor model between today's planning
and the Cartographer, single-threaded; arc 4 brings real workers. What is
purely for simulation goes to arc 5. Arc 3's infrastructure is expected to
cost a little; arc 4 competes with today's baseline.

## 1. What runs today (arc 2's code)

All on the frame thread, from `updateTerrain` (`src/app.cpp`) through
`TerrainView::update`:

1. **Release:** `Terrain::release` frees retiring nodes nothing holds
   (`merge`, `removeRoot`, `discard`); the evict visitor retires their
   render items (an empty mesh with a newer version).
2. **Plan** (when the viewpoint has moved 16 units, or 0.5 s after a plan
   that left refinement): `Surveyor::plan` marks roots, the 2D and the 3D,
   calling `Terrain::heightAt` (the Cartographer's `estimateSurface`)
   synchronously.
3. **Build:** `Terrain::build(4 ms)`: 2D steps, then 3D steps; each
   picks the best candidate at call time (eager first, then nearest to the
   viewpoint, the sweep last on a credit), then one request
   (`makeRoot`, `makeChildren` or `makeMesh`) through `Terrain::generate`
   (keys derived inline on "needs keys"), then `install`, which meshes in
   the view's visitor. The budget is checked before each request and a
   request is never cut short: requests take 25 to 70 ms on average, so the
   4 ms budget means **one request (and its meshing) a frame**.
4. **Probes, samples, sweep, draw flags:** the view reads the seen samples
   (up to 144, two or more frames late), adds wants (`Terrain::request`),
   switches sub-cubes fine and coarse, casts the sweep's rays, and works out
   what is drawn.

So choosing, generating, installing and meshing happen in one call: today
nothing is ever in flight, and "cancelling" is only not choosing again.

**The unit of work** is one request: a root; a sibling set's children,
masked at claim time to those leading to wanted leaves (up to 8, so a first
chunk under a root is a chain of up to 5 requests); or one node re-meshed.
Meshing is inside the request's call and isn't in `worldgen.request.*`.

**Writers:** the tree is written by the plan, the build and the view (the
view writes `seen`, `drawn`, `installed` back into nodes and adds wants;
the evict visitor writes the view's maps from inside the tree's merges).
There are no locks or atomics in the tree, the view or the Surveyor.

## 2. The baseline (v0.2.20 f)

**The record:** `tools/frame_baseline.sh` on the HD 620 (owner,
2026-12-20, Release; times in ms; each stat from frame 120):

| Case | Frames | Frame mean | Frame max | > 16.7 | > 33.3 | > 66.7 | > 100 | Terrain update mean / max | Cube requests: n, mean, max | Column requests: n, mean, max |
|---|---|---|---|---|---|---|---|---|---|---|
| walk | 640 | 16.7 | 86.3 | 299 | 11 | 4 | 0 | 1.0 / 84.8 | 13, 47.5, 78.9 | 0 |
| standing | 1,080 | 16.9 | 195.8 | 478 | 30 | 10 | 2 | 1.8 / 194.1 | 34, 54.2, 185.5 | 0 |
| jump | 1,080 | 17.9 | 158.8 | 521 | 42 | 22 | 8 | 3.8 / 157.2 | 60, 52.7, 141.4 | 39, 15.2, 18.4 |

- Each case's worst frame is its worst terrain update (86.3 against 84.8,
  195.8 against 194.1, 158.8 against 157.2): the tail is generation on the
  frame thread.
- The mean sits at the 60 Hz frame, so "over 16.7" is mostly pacing; the
  stalls are the frames over 33.3, 66.7 and 100 ms.
- `walk.json` moves by wall time (W held, `dt`): about 10 s of walking at
  60 fps here, two minutes at lavapipe's 5 fps, so here it covers about a
  tenth of the distance (13 cube requests against 147). A walk moved by
  frame (camera events along a fixed path) would compare across machines
  and arcs; see e.

`tools/frame_baseline.sh` on lavapipe (this machine; its frame times are
lavapipe's rendering, not meaningful), the CPU side only:

| Case | Terrain update a frame, mean / max (ms) | Cube requests: n, mean, max (ms) | Column requests: n, mean, max (ms) |
|---|---|---|---|
| walk | 17.6 / 454.0 | 147, 66.7, 428.1 | 4, 24.6, 31.9 |
| standing (after frame 120) | 3.2 / 143.4 | 107, 26.7, 118.4 | 0 |
| jump | 11.0 / 529.3 | 216, 43.6, 485.1 | 39, 27.5, 61.1 |

The terrain update's maximum is the frame thread's worst stall from
generation: about half a second here.

## 3. Decisions

Each with a recommendation; the owner decides.

### b. Where the Surveyor runs
1. **Planning stays on the frame thread;** generation and meshing become
   goal actors run by the worker. The view's visitor splits into a pure
   half (Brick to meshes, occupancy, column slabs: no tree reads) on the
   worker and an install half (fine or coarse, probes, items) on the frame
   thread, so the tree keeps one thread writing it. Needs: an in-flight
   mark (so the build doesn't choose a box twice), chains as dependencies,
   and a stale-target check at install (today `install` is fatal on a
   mismatch, and node and set ids are reused at once).
2. **Planning as a turn of its own on the worker;** the frame thread
   publishes the viewpoint, rules and seen samples, and installs, retires
   and flags meshes. The whole tree, view and Surveyor move; the shared
   surface is a mailbox each way. Exercises published state and
   level-triggered replanning against work in flight. Lengthens the
   feedback loop (samples to request to install to flags), and samples
   then need to carry an item's version.
3. **1, then 2.** 1's request, result, in-flight and stale-target protocol
   is what 2 reuses, and the visitor split is the seam for both.

*Recommendation: 3 — arc 3 builds 1; whether 2 comes in arc 4 is decided
then.*

### a. Who owns GoalSource without a World actor
System as the root actor (owner: not simulation-only) owns the one
GoalSource; the terrain (the Surveyor and tree as today, not an actor) is
its client, registering and withdrawing goal actors in the planning turn.
The design's `WorldTurn` passkey gets an arc 3 name. *Recommendation:
this; a World actor waits until something needs it.*

### c. The goal actor's unit, and cancelling
- **Unit:** one goal actor per request, as today (a root, a sibling set
  with its mask fixed at registration, one re-mesh), with meshing inside its
  turn (the pure half). A chain (root, then set, then set) becomes
  dependencies, so "coarse to fine falls out of the dependencies"
  (v0.2.21's claim) is tested directly. A separate mesh goal actor would
  need the Brick kept between turns (memory) for no gain yet.
- **Cancelling,** the Cartographer having none: withdraw **before a request
  starts** and **between a chain's links** (the main saving: up to 5
  requests to a first chunk); a request running is never cut short, and a
  **finished but unwanted result is checked at install and dropped** (its
  surface extremes recorded first: they are still true). Withdrawal comes
  from the **plan** (a merge, a retire, a leaf no longer wanted); wants
  from signals expire as today, since a probe still visible renews them.
- **Splitting a set's request** so withdrawal bites within it: measured
  first (how wide masks are; one 8-child request against eight 1-child
  ones), not assumed.

**Chains** (owner, 2026-12-20, as planned in v0.2.21): a chain's links are
dependency edges, mirroring the tree's top-down order (wants are found by
seeing coarser ancestors, `design/terrain-states.md`, so the chain stays);
a link's goal actor is retired only once nothing Pending depends on it,
since withdrawing it abandons its dependents. Installs get a budget a frame
(v0.2.22), so a burst of results doesn't move the stall.

### d. Retirement and reclamation
The GPU side already defers frees by timeline value (`ReleaseQueue`: pool
ranges, staging chains, host buffers). QSBR adds the CPU side, which
nothing protects today:

| Object | Freed in | Reader it must outlive |
|---|---|---|
| Node records, octant nodes (ids reused at once, no generation) | `freeNode`, `merge`, `removeRoot`, `unadopt`, `discard` | a goal actor holding the node's id; frame-thread walks |
| Sibling sets (a `std::vector`, ids reused) | `merge` | a goal actor holding the set |
| Render item ids (reused at once by `takeItem`) | `TerrainView::retire` | seen samples naming the item two or more frames later (stale even today, benign: a wrong seen flag) |
| Key-cache entries | never freed | bare pointers in requests; a grace period once keys are released |

*Recommendation:* generations on `TerrainNodeId`, `SiblingSetId` and item
ids (debug checks of every borrow) from v0.2.21, so stale targets are
caught before there is a worker; then v0.2.24's QSBR frees node records,
sets and item ids after a grace period, and its claim ("nothing freed
while borrowed") is tested on terrain's eviction.

### e. Determinism
There is no digest of the tree or the meshes today. Proposed: a **mosaic
digest** (the live nodes of both trees, in box order, with their detail,
classification and the drawn set; no ids, which depend on make order) and
a **mesh digest** (per node box and octant, the held fine and coarse
quads; the installed choice is time-dependent). Claims:
- **Lockstep on `--fixed-clock`** (arc 3): the same digests frame by frame
  run to run, and under a random order of runnable goal actors (not equal
  to today's direct calls: a node is now requested in one frame and
  installed in a later one); on the standing baselines and on a moving one scripted by camera
  events by frame (held keys use wall `dt`).
- **N workers once quiet** (arc 4; sweep off, as `seen.json`): the same
  mosaic and mesh digests. Weaker by nature: the made set depends on
  samples and the plan on make history.
- **Withdrawing everything** leaves the digest of what the tree keeps.

**Decided** (owner, 2026-12-20): tried, not a commitment. The digests are
a check run on demand (a test, a debug flag, the terrain baseline), never
in play. Lockstep's determinism is worth keeping as the reference for
replaying a bug. With real workers, execution isn't made deterministic
(no ordered commit), and if keeping the converged state equal costs more
than it's worth, the N-worker claim is narrowed or dropped rather than
maintained: long term, maintaining determinism is likely more trouble than
it's worth (owner).

### Smaller calls
- **Height probes** (`heightAt`, synchronous in the plan): stay in the
  planning turn in arc 3 (the worker marker admits it); function actors
  only if a later step needs them.
- **Halts:** one level (System halting the planning and its goal actors for
  shutdown and pause); the halts' TLA+ model before v0.2.23, where halts
  are first built, not before v0.2.31.
- **Later as they help:** delayed goal actors (fallback meshes), seed-key
  regions as goal actors and `requiredKeys` prefetch, function actors and
  their pools, `when()`.

## 4. The designs' mechanisms, sorted

ARC3: goal actors, registration with dependencies, the four states and the
withdrawn flag, `withdraw` and its cascade, `done()` as a query, the
withdraw-before-cleanup order, the Dispenser source and `pullBatch`, the
worker thread and its exit, header gating, the worker marker (replacing
`cartographer::EntryScope`), passkeys and `ActorOwned` (types only), System
as root with shutdown and pause, the lockstep baton, QSBR (the worker and
the frame thread), `retire` and cleanup actors, slab generations and
borrow checks, the pointer rules, retire as today's empty-mesh upload.

ARC4: the eventcount, wake-one and chain wake, GoalSource's mutex and
batched `withdraw`, `done()` as a condition with waiter lists, two-level
scheduling, priorities' propagation and ageing, the ticker source, worker
count, meshes written straight into staging, lock statistics, TSan stress.

LATER AS THEY HELP: function actors and `abandon()`, `when()`, delayed
goal actors, key regions as goal actors and prefetch, volume goal actors,
cross-world fairness, the World as an actor.

ARC5 (simulation): Vicinities and chunk actors, messages, nudges, chunk
records and the map, live storage and seqlocks, conserved objects,
persistence of simulated state, compute and I/O lanes, deeper halt trees
(the halting turn, tokens as passkeys), body intentions and trajectories.

## 5. Design text to correct when decided
- `design/surveyor.md` (sibling sets as goal actors computing grids by a
  chain request from the root; node data kept): today no chain, nodes keep
  metadata, requests are masked.
- `design/cartographer.md` ("each LoD stage its own request, natural yield
  points"): a request is one 20 to 500 ms call.
- `design/concurrency.md` and `design/surveyor.md` ("the Surveyor pushes a
  retire descriptor"; "meshes written straight into staging"): today the
  view retires by an empty-mesh upload, and meshes are copied into staging.
- The v0.2 stand-ins in `versions.md` that expire "until v0.2.23": in two
  steps now (the marker in arc 3, threads in arc 4).
