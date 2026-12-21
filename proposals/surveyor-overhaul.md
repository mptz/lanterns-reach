# The Surveyor overhaul: the trees private, one front door, invariants held on every change

Status: **for review** (drafted 2026-12-21 at the owner's request, after
v0.2.22 a). Not yet placed in `versions.md`; placement is the first open
question below. Authoritative design stays in `design/surveyor.md` and
`design/terrain-states.md` until decisions here move there.

## Why now

While v0.2.22 a was checked, the owner saw sky through holes in
`underground` while it filled in. Frames captured without the capture's
wait (`--fixed-clock`, every 2 frames, sky pixels above the HUD) showed it
in v0.2.21 too: holes from frame 30 to 58, peaking at 27,162 pixels at
frame 40; after a, from frame 30 to 68, peaking at 19,440 at frame 48.
Holes hold for several frames, so they aren't a one-frame handover; they
are places where nothing is drawn at all: no terrain, no probe.

A review of the code (below) finds a structural cause rather than one bug.
The Surveyor's rules are right when they run, but they run on a cadence
(a plan when the viewpoint moves 16 units or refinement is left after
0.5 s; the frontier probe mark after a plan or a build that made a node)
that doesn't include every change to their inputs. Between runs, the
trees are changed reactively by installs, releases, the view's reports and
the signals, from three places that each drive part of the loop: the
Surveyor's plan, the tree's build, and `TerrainView::update` and the
app's per-frame calls. It is open-loop control between plans: what one
reaction removes, nothing promptly replaces.

This gets worse with concurrency. v0.2.23 puts goal actors on a worker,
arc 4 runs many, and v0.2.30 is to decide whether planning moves off the
frame thread. Each of those widens the window between a change and the
rule that should answer it, and multiplies the places that change the
trees. The owner's position (2026-12-21): settle the Surveyor–terrain
relationship now rather than in arc 4.

## The goals

- **(a) The trees are private to the Surveyor.** The column quadtree and
  the cube octree are a data structure the Surveyor owns. Their API is
  tree operations (add, split, merge, remove, find, walk, generation-
  checked references) and per-node state, not terrain planning, building,
  signals or view feedback.
- **(b) One front door.** Everything that drives terrain goes through the
  Surveyor's API: viewpoints, signals (seen samples, probe sightings, sweep
  rays), budgets and the clock, the renderer's feedback (installed,
  drawn), and the outputs (what to mesh, show, hide and retire, for the
  GPU). Callers don't assume those calls happen on one thread: the
  Surveyor manages its own concurrency behind the API.
- **(c) Invariants hold whichever way the trees change.** A terrain
  invariant (a probe in front of every unmade leaf the viewer can see
  into; a held parent drawn until its children are) is kept after every
  change to the trees, whether a planning pass made it or a reaction did
  (an install, a release, a report, an expiry), not only at the next plan.
- **(d) Correctness by construction** (owner, 2026-12-21). The trees' API,
  though it carries no intent, does most of the enforcing: every mutation
  takes the trees from one valid state to another, so the Surveyor can
  concentrate on intent. Invariants are held by the types and the shape of
  the API, not only checked by tests, since concurrency is coming. The C++
  type system is welcome where its runtime cost is negligible.

## Today

From two independent reviews of the current code (2026-12-21); counts are
greps, line numbers as of `d4f2132`.

### Who drives the trees

`TerrainView` owns both the tree (`Terrain terrain_`) and the Surveyor
(`Surveyor surveyor_`, `terrain_view.h:406-407`). Three parties write the
trees or their wants:

- **The Surveyor** (`surveyor.cpp`), in `plan()`: roots, splits, merges,
  intent (`setIntent`), `certify`, `setProbeWanted`, and the build's focus
  (`setFocus`, a build setting called from the planner). It plans on what
  the view reported (`drawnAt`, `plannedAt`, `anyLeafMade`) and runs the
  Cartographer synchronously for heights (`heightAt`).
- **The tree itself**, in `build()`: since v0.2.22 a it chooses targets
  from the plan and the wants (`registerWanted`, `plan2D`, `plan3D`), so
  some planning lives in the tree; it installs results, releases retiring
  nodes, and keeps the wants (`requests_`), the swap set (`swapping_`) and
  the sweep's credit.
- **The view**, every frame, with no Surveyor involvement: `request` (four
  sites: probe sightings, 2D and 3D samples, the sweep),
  `expireRequests`, `accrueSweepCredit`, `setFocus`, `installCompleted`,
  `release`, `build`; the back channel `reportDraw` (4 sites),
  `reportUnmeshed`, `reportSeen`, `clearSeen` (3), and `octantsOf`, which
  creates nodes. It also decides when to plan (`kReplanDistance`,
  `kRefineWait`) and when to rerun the probe mark.

The app only reads (`const Terrain&` through `TerrainView::terrain()`).

### The tightest couplings

1. **The view's back channel into node state, and its callbacks.** The
   view writes `installed`, `drawn`, `meshed`, `seen`; the tree calls back
   into the view (`setReinstall`, `setMesher`, `setEvictVisitor`), and the
   evict visitor fires inside `merge` and `removeRoot`, so inside
   `Surveyor::plan`, mutating the view's items, held meshes and probes.
   The view's per-node maps are all keyed by `TerrainNodeId`.
2. **Reads of `TerrainNode` fields everywhere:** about 49 `node()` and
   `siblings()` sites in `terrain_view.cpp` (the draw rule walks the whole
   tree), 16 in `surveyor.cpp`, 189 and 58 in tests.
3. **Signals written from the view** (`request`, `firstAlong`,
   `firstVisibleAlong`, `expireRequests`), whose meaning depends on the
   plan (`plannedAt` must say Pending) and on the view's reports.
4. **Execution driven from the view each frame** (install, release,
   build, the gates on `idle()`, `requestCount()`, `sweepCredit()`).
5. **The Surveyor reaching into the tree** through `Terrain&` with 9
   mutating members, a public field setter (`setProbeWanted`), and
   synchronous Cartographer work inside planning.

### State that goes stale between runs

Recomputed in full when they run (level-triggered): the plan's marking,
`markFrontierProbes`, the build's wanted set and `swapping_`, the draw
rule. Cached decisions that go stale between runs: `probeWanted`,
`detail`, `eager` (by distance at the last plan), the view's `drawn`
flags (rewritten only when `drawDirty_`), frontier probe items, held
probes (made once, at an upgrade's drop), and `requests_`.

`markFrontierProbes` reads `drawn` flags, column surfaces
(`columnOver().surface.low`), releases and the viewpoint's distance, but
reruns only after a plan or a build that made a node. A column root's
install doesn't count as a node made, a release doesn't trigger it, and
nothing reruns it for a viewer standing still with refinement settled.

### How holes form

Each cited in the review; the first two look like the main source of
what was seen.

- **Break before make.** A probe or a held mesh goes at once; what should
  replace it arrives later. A frontier node made empty has its probe
  retired in the same frame (`sweepProbes`), while the probe for the leaf
  behind it, flagged in the same update, reaches the renderer only at the
  next update (`pending_` is flushed then) and then has to upload. In a
  cave each ring of air repeats this: sighting, request, build, install,
  mark, and only then the next probe. An upgrade's parent is hidden the
  pass its children count as covered, while the held-octant probes for
  its unmade children are queued the same way.
- **Rules that don't rerun when their inputs change:** the frontier mark
  (above); held probes made once (a child that becomes wanted again, or an
  octant whose held mesh had no quads, never gets one).
- **Leaves the rules exclude with nothing else to cover them:** a probe
  only for a leaf wholly below the finest column node's `surface.low`
  less a margin (on a slope, a coarse column's low point excludes leaves
  below the local ground), only if nothing is drawn at its centre, never
  for an eager leaf, never for a classified leaf that lost its meshes.

### What checks the invariants

`Terrain::validate` and `TerrainView::validate` run only in tests.
Invariant 17 says a probe must go when its node is installed or no longer
wanted; nothing states or checks the converse, that a visible unmade leaf
has a probe. The frontier rule (`design/terrain-states.md`, Probes) has no
number. `testFrontierProbes` checks the rule's soundness at sampled
moments after settling, not coverage at every frame. No check of
coverage exists at runtime in any form.

## The design

### Three layers

| Layer | Owns | Doesn't |
|---|---|---|
| **The trees** (`Terrain` today, renamed: `TerrainTrees`?) | The quadtree and octree: nodes, sibling sets, octant nodes, generations; per-node state grouped by owner (shape and intent; made state; output state); **the invariants**: every mutation is a transition from one valid state to another, and what an invariant implies (a probe owed, a parent held) is derived state the trees keep; **secondary indexes** of the states the Surveyor acts on, kept by the transitions (below) | Plan, build, keep wants, call the Cartographer, call back into anything; decide budgets, timing or priority |
| **The Surveyor** | The trees; intent (the plan: what is wanted, at what detail, how eagerly); when to plan (the replan score, below); acting on the trees' indexes under budgets, timing, priority and heuristics: goal actors' registration and withdrawal, installs, the outputs; the sweep's credit; its own threading | Meshes' GPU side, items, uploads; keeping invariants by hand; walking the trees to find work |
| **The view** (`TerrainView` today; the output side) | Render items, versions, uploads, held meshes off the GPU, the draw flags as they reach the renderer | Change the trees or the wants; decide what is made or drawn |

The owners in `design/terrain-states.md` ("no field has two writers")
stay: the Surveyor owns shape and intent, a node's maker owns its made
state, the output side owns meshes. What changes is that every write goes
through the Surveyor's turn, and every write to the trees is a transition
the trees check and complete: the Surveyor says what it wants, the trees
make the consequences hold.

### The Surveyor's API

Grouped by direction; names are placeholders.

- **Inputs** (callable from any thread; queued where needed):
  - `setViewpoint(viewpoint, time)`
  - `noteSamples(samples)`: seen samples, including probe sightings and
    2D and 3D ray samples, as the renderer reads them back (today's
    `noteSamples`, `requestFromSamples` and the sweep's rays move inside)
  - `reportInstalled(item, version)` and `reportDrawn(...)`: the renderer's
    feedback, by item (the Surveyor maps items to nodes; the trees never
    see item ids)
  - `setBudgets(...)`, `setRules(...)`, `setClock(fixed or wall)`
- **The step:** `advance(frame budget)`, the frame thread's call (today's
  `TerrainView::update`): installs what has landed, plans if the replan
  score says so, reads the trees' indexes (registering and
  withdrawing goal actors, publishing outputs), and runs inline work while
  the executor is inline. With workers, it never waits on them.
- **When to plan: a score, not either-or** (owner, 2026-12-21). Today the
  view replans when the viewpoint has moved 16 units, or, if refinement
  is left, when 0.5 s has passed. In its place, one score that time and
  movement both add to, the plan running when it crosses a threshold:
  for example s = d / D + t / T (d the distance moved since the last plan,
  t the time since it), a plan when s ≥ 1, so 8 units and 0.25 s together
  replan. Further terms if they earn their place (the view turning, which
  moves what the screen shows without moving the viewpoint; the planned
  work left), each with its own scale. Time is the run's clock, so the
  fixed clock keeps runs repeatable. The scales are the Surveyor's
  tuning, measured against how often today's rule plans on the walk and
  `jump.json`.
- **Outputs** (a delta stream, consumed by the output side):
  meshes to install (node meshes, probe boxes, water boxes) with their
  versions; items to show and hide; items to retire. The output side
  applies them and reports back; it never reads the trees.
- **Reads** for tools, tests and the F1 tabs: point queries (`plannedAt`,
  `drawnAt`, ray walks), digests, counts, `validate`, answered on the
  Surveyor's turn; or, for a reader on another thread (the dev overlays,
  the F1 tabs once planning leaves the frame thread), a snapshot the
  Surveyor publishes for that purpose.

### Concurrency inside the Surveyor

The API makes no promise about which thread runs what. For arc 3 the
Surveyor can run everything on the caller's thread, as now. From
v0.2.23 its goal actors' turns run on a worker; later its planning may
run on one too (v0.2.30's question, which becomes the Surveyor's internal
choice). What the boundary needs from the start:

- **Inputs are messages,** applied at the start of a Surveyor turn, so a
  sample can arrive from the frame thread while a plan runs elsewhere.
- **Outputs are published,** not read from shared state: the output side
  takes a batch of deltas, so it never sees a half-made change.
- **The trees and their indexes are private to the Surveyor** (owner,
  2026-12-21): nothing outside its turn reads or writes them, so they have
  one writer and one reader by construction and need no thread-safety of
  their own. Goal actors' turns read only their inputs (as now: the pure
  half of meshing reads nothing of the tree) and publish results the
  Surveyor installs.
- **What crosses a thread is built for its purpose:** the output deltas,
  goal actors' inputs and results, a snapshot for tools. Each is designed
  for its consumer (immutable once published and handed over by ownership
  where it can be; shared under QSBR only where a consumer needs to read
  it in place), never a view into the trees.
- **Rules a goal turn reads** (today the mesher reads the Surveyor's
  rules through the view, unsynchronized) are copied into the goal actor
  at registration.

### Invariants on every change (c), held by the trees (d)

**Make before break.** Nothing that covers part of the view is removed
until what replaces it is drawn. A probe is retired when its node's meshes
are drawn, or when what is behind it is covered; an upgrade's parent is
hidden per octant only when that octant's child is drawn or covered by a
probe that is drawn. In the trees this is a transition rule, not a policy
the Surveyor remembers: the only transition that ends a probe is the one
that records its replacement drawn.

**A coverage invariant, stated.** Proposed for
`design/terrain-states.md`: within the 3D's reach, every point the plan
wants shown is covered by a drawn mesh, a drawn probe, a node known empty
(air or water, drawn as nothing or as a water box), or the 2D where the 2D
is shown. Today's frontier rule (a probe for an unmade leaf beside a made
non-solid node) becomes one case of it.

**Derived state, kept by the trees.** What an invariant implies is state
the trees maintain as part of the transition that changes its inputs: a
leaf *owes a probe* (it is unmade, wanted, and something beside it lets
the viewer see into it); a parent *is held* (some child that should
replace it isn't drawn). Installing a node made empty makes the leaves
behind it owe probes in the same transition; the output side shows a probe
box for every leaf that owes one and has none drawn. The rule that today
runs on a cadence becomes a consequence of each change, whoever made it.

**States of interest as secondary indexes** (owner, 2026-12-21). Besides
keeping its invariants, the trees keep, for each state the Surveyor acts
on, the set of nodes currently in it: a secondary index over the trees,
maintained by the transitions, so nothing has to walk the trees to find
work. Membership is level-triggered (a node is a member exactly while the
state holds), not a log of what happened, so an index is never stale and
never cumulative. Candidates:

- **Wanted and unmade, with nothing making it** (a split's children, a
  merge back, a want renewed). Today found by the build walking every
  leaf each pass (`plan2D`, `plan3D`).
- **In flight but no longer wanted,** so its goal actor can be withdrawn
  (v0.2.22 b's input).
- **Owes a probe,** today found by `markFrontierProbes`' walk over every
  leaf; and **held** (a parent drawn until its children are).
- **Output out of date:** the node's drawable state (meshes, probe, shown
  or hidden) differs from the version last published to the output side.
  Publishing records the version and the node leaves the index. Today
  found by the draw rule's walk over the whole tree (`computeDrawFlags`).
- **Retiring and releasable.**

Each index is a **predicate**, defined once over a node and its face
neighbours, and the commit updates membership for the edit's dirty nodes.
The backstop check is then exact: evaluate the predicate over every node
and compare with the index.

**The structure:** a dense vector of node ids per index, with each node
holding its position in each index it is in. Adding appends and records
the position; removing moves the last member into the hole and updates
its position; both O(1). Iteration touches members only, contiguous, with
no duplicates by construction; membership is the node's own field. About
4 bytes per node per index. (A bitset over node slots iterates every slot;
an intrusive linked list chases pointers; an ordered set or heap puts
priority in the trees, which is the Surveyor's.) Indexes are unordered:
ranking is the Surveyor's, at consumption.

**What the Surveyor keeps** (owner, 2026-12-21: minimise authoritative
persistence there). Intent (what is wanted, at what detail, how eagerly)
is recorded on the nodes, through the Surveyor's transitions, so the
indexes can read it; the wants from signals and their expiry times
included. The Surveyor's own persistent state is timing (when it last
planned, the replan score's inputs) and caches built on the indexes (a
priority heap over "wanted and unmade", a budget's carry-over), each of
which can be dropped and rebuilt from the trees. Heuristics live there,
and only there: they read the indexes and the time a node entered one
(stored on the node), and decide.

*Sharing.* The indexes, like the trees, are private to the Surveyor, so
they are plain single-threaded structures. Anything another thread needs
from them is derived and published for that purpose (above): a batch
handed over by ownership, with generation-checked ids, needs no grace
period; a structure read in place by several threads is built QSBR-
friendly, for its use, and only where one is needed.

**Local invariants at once, neighbourhood invariants at commit.** An
invariant of one node (drawn ⇒ installed ⇒ meshed ⇒ classified; a split
node isn't chunk-sized; eager ⇒ wanted) is checked and completed inside
the operation. One that spans neighbours (coverage, the probe owed, a
held parent's octants) is completed when the edit it belongs to commits,
over the nodes the edit touched and their face neighbours (the dirty
set). Between the operations of one edit those may lag; no reader outside
the edit can see that state (below).

**The rules widened where they leave holes,** each measured first: a
probe judged against the column surface under the leaf's own footprint,
not the coarsest node containing it; held probes kept in step with their
children's wants; a probe for an eager leaf not yet made.

**Checked as a backstop.** The full `validate` and a coverage walk run
after every edit in the terrain tests and in Debug builds; a telemetry
count of uncovered leaves per frame makes holes measurable without
capturing frames (and without the GPU). These check that the construction
works; they aren't what keeps the invariants.

### Correctness by construction

The mechanisms, each with its runtime cost. All are standard C++ and
compile to what a hand-written check would, or to nothing.

| Mechanism | What it guarantees | Cost |
|---|---|---|
| **An edit, the only way to mutate** (`TreeEdit`, made only from the Surveyor's turn; the trees' mutators are its members) | No mutation outside an edit; an edit always ends by committing (its destructor commits, so an early return or an exception can't leave a half-done change) | The dirty set (a few node ids per operation) and its walk at commit |
| **One edit at a time** (the edit holds the trees exclusively: a move-only token, and in Debug an owner flag) | One writer by construction, before and after threads | None in Release (the token is an empty object passed by reference) |
| **Readers take a committed view** (`TreesRead`, a const view made only between edits, on the Surveyor's turn) | No reader sees a state mid-edit | None |
| **The trees and indexes private to the Surveyor** (constructed and held only by it; other threads get purpose-built published structures) | No cross-thread access to the trees, so no locks, atomics or grace periods inside them | None; the cost is in the published structures, sized for their consumers |
| **Passkeys per owner** (as `GoalTurn` and `ClientTurn` are today): `ShapeKey` for the Surveyor's intent, `MakerKey` for installing results, `OutputKey` for the renderer's reports | "No field has two writers" by type: a field group's setters take its owner's key, and only that owner can make it | None (empty types) |
| **Transitions as operations, not field setters** (`split`, `merge`, `install`, `reportDrawn`, `retire`; no public `setProbeWanted` or `meshed = false`) | Each operation checks its preconditions and completes its local postconditions; fields are read-only outside the trees | The checks that exist today as `FATAL_UNLESS`, moved into the operations |
| **Strong, generation-checked ids** (`NodeRef`, `SetRef`, as v0.2.21 e made them; distinct types for column and cube nodes, and for items) | A stored id can't name a freed or reused node unnoticed; a column id can't be passed where a cube id is meant | A generation compare at use (already paid) |
| **Typed results for state-dependent calls** (a lookup returns `std::optional<UnmadeLeaf>`, a thin handle, and `install` takes one) | An operation that needs a state can only be called with a handle proving it, checked once where the handle is made | A reference and an id; the check once, at the lookup |
| **Derived state updated inside the trees** (probe owed, held) | The Surveyor can't forget to recompute it | Proportional to the dirty set, against today's full walks per mark |
| **Secondary indexes kept by the transitions** (a predicate per state; a dense vector and a back-position per node) | Every node in a state of interest is in its index, and only those; no consumer needs a walk to find work | O(1) per membership change, about 4 bytes per node per index; replaces the walks of `plan2D`, `plan3D`, `markFrontierProbes` and the draw rule |

What the types can't hold, the edit's commit does (the neighbourhood
invariants), and what the commit can't cheaply prove the backstop checks
catch in tests and Debug.

**Concurrency.** The edit is the unit of change and the committed view the
unit of reading, both on the Surveyor's turn, so the trees and indexes stay
single-threaded whatever runs around them. The threading questions become
where the Surveyor's turn runs and what it publishes: in arc 3 its turn is
the frame thread's call; with workers, goal actors' turns never hold an
edit (they publish results, and the Surveyor's next edit installs them),
and everything another thread reads is a structure the Surveyor built and
published for it.

### What moves where

| Today | Becomes |
|---|---|
| `Terrain::request`, `expireRequests`, `requests_`, `firstAlong`, `firstVisibleAlong` | The Surveyor's signal handling; the ray walks stay tree reads it calls |
| `TerrainView::noteSamples`, `requestFromSamples`, `sweep` (and its RNG) | Surveyor inputs; the view passes samples through |
| `Terrain::build`, `registerWanted`, `plan2D`, `plan3D`, `makeToward`, goal actor bookkeeping (`inFlight_`, `settled_`, the marks), `installCompleted`, `release`, `setFocus`, the sweep's credit | The Surveyor's step; marks stay node fields it owns |
| `reportDraw`, `reportUnmeshed`, `reportSeen`, `clearSeen` | Surveyor inputs, by item |
| `setMesher`, `setReinstall`, `setEvictVisitor` callbacks | Gone: outputs are deltas; meshing's pure half is a goal actor's turn with its rules copied in |
| `markFrontierProbes`, `syncFrontierProbes`, `addProbes`, `sweepProbes` | One probe rule in the Surveyor, run on the dirty set; probe boxes as outputs |
| The view's replan cadence (`kReplanDistance`, `kRefineWait`) | The Surveyor's replan score |
| The build's walks for work (`plan2D`, `plan3D`), the probe mark's, the draw rule's | The trees' secondary indexes, read by the Surveyor |
| The wants table (`requests_`, with times) | Wants recorded on the nodes, through the Surveyor's transitions |
| `Terrain` node and tree operations | `TerrainTrees`, private to the Surveyor |
| The draw rule (`computeDrawFlags`, `cover`, `cover3`) | The Surveyor decides what is drawn; the output side applies it |

## Stages

Each stage leaves the engine working, its checks passing and its
measurements recorded, so the overhaul can pause between any two.

1. **Measure holes.** A per-frame count of uncovered leaves in telemetry
   (and the frame capture without its wait as a dev flag), on
   `underground`, the walk and `jump.json`. The coverage invariant written
   into `design/terrain-states.md` and checked in the terrain tests.
   Expected to fail where holes are seen; failures listed.
2. **The edit and the transitions,** around today's `Terrain`: mutation
   only through an edit that commits; owner passkeys on the field groups;
   operations in place of field setters; the probe owed and the held
   parent as derived state, completed at commit; make before break as a
   transition rule; the secondary indexes, kept by the operations, with
   the build and the probe mark reading them in place of their walks. Claim: the uncovered count falls to zero after the
   first frames on all three scenarios (or each remaining case explained),
   and `validate` and the coverage walk pass after every edit in the
   terrain tests.
3. **One front door.** Signals, budgets, the clock and the renderer's
   feedback go through the Surveyor; the view stops calling `Terrain`'s
   mutators; the view's replan cadence moves in as the replan score. The Surveyor owns the
   tree (`TerrainView` holds the Surveyor only). Claim: identical
   behaviour (digests and captures) on `--fixed-clock`.
4. **The trees private.** Building, goal actor bookkeeping and installs
   move from `Terrain` into the Surveyor; `Terrain` becomes
   `TerrainTrees` with tree operations only; the callbacks go. Claim:
   identical behaviour; the trees' header includes nothing of the
   Cartographer, GoalSource or the view.
5. **Outputs as deltas, inputs as messages.** The output side consumes a
   published batch and reports by item; inputs are queued for the
   Surveyor's turn; rules copied into goal actors. Claim: identical
   behaviour, and the Surveyor's step makes no call into the view.

Stages 1 and 2 fix what was seen and put the invariants into the trees'
API before anything moves, so the later stages move code that already
can't break them. Stages 3 to 5 are the restructuring; each is a refactor
with an identical-behaviour claim, checked by the digests and captures on
the HD 620.

## Placement against the roadmap

v0.2.22 a is built. Its remaining steps (b withdrawal and replacement, c
drops at install, d the install budget, e measurements) are all goal actor
bookkeeping and build control, which stage 4 moves. Options:

- **A. Pause v0.2.22 after a; the overhaul next** (its own version, or
  versions, before v0.2.22 b), then v0.2.22 b–e written against the
  Surveyor's API. Avoids building b–e in `Terrain` and moving them. Delays
  replanning.
- **B. Stages 1–2 now, inside v0.2.22** (they fix holes and are small);
  stages 3–5 as a version before v0.2.23, which puts the first worker
  under the terrain. b–e built in `Terrain` first and moved in stage 4.
- **C. Finish v0.2.22, then the overhaul before v0.2.23.**

*Recommendation: A.* b–e add exactly the state that stage 4 moves (the
replacement protocol, the install budget's controller), and the
withdrawal rule ("withdraw what no current want needs") is the
Surveyor's decision by (a) and (b). Stages 1–2 come first in any case, so
holes are measured and fixed before anything moves. v0.2.23's lockstep
worker then runs under a Surveyor that already owns the boundary.

## Open questions

- **Placement** (above).
- **Names:** `TerrainTrees` for the data structure; whether `TerrainView`
  keeps its name for the output side.
- **Who decides what is drawn:** the draw rule needs the renderer's
  installs and the trees' state. Proposed: the Surveyor decides, from
  installs the output side reports, and publishes show and hide; the
  output side only applies. Alternative: the output side keeps the draw
  rule over a published snapshot of the mosaic.
- **Item ids:** the GPU writes bare item ids into the seen samples
  (v0.2.21 e's reuse delay). Whether the Surveyor maps items to nodes, or
  the output side translates samples to nodes before passing them in.
- **The 2D:** whether the quadtree moves with the octree in every stage,
  or after it (it has no probes and fewer reactive paths).
- **The Surveyor in `design/surveyor.md`** is the World's component for
  the whole residency plan (chunks, Vicinities, membership). This
  overhaul covers its terrain part; the rest stays as designed.
- **Synchronous heights** (`heightAt` in planning): a goal actor's work,
  or kept synchronous inside the Surveyor's turn while it is on one thread.
- **What the dirty set costs** against today's full walks, measured in
  stage 2.
- **The replan score's terms and scales,** and whether planned work left
  (refinement pending) adds to it or only time and movement do.
- **Which indexes,** each with its predicate; whether "output out of date"
  is one index or one per kind of output.
- **Which published structures,** for whom: the output deltas, a
  snapshot for tools and overlays, the item-to-node mapping the seen
  samples need; which are handed over and which read in place (QSBR).
- **How far typed handles go:** which state-dependent operations take a
  handle (`UnmadeLeaf`, `MadeNode`, `HeldParent`) and which only check
  their precondition, where handles would multiply types without catching
  a real mistake.
- **Which invariants are local and which need the commit:** a list per
  invariant in `design/terrain-states.md`, drawn up in stage 2.

## Decisions

- **2026-12-21 (owner): correctness by construction.** The trees' API
  enforces the invariants: every mutation goes from one valid state to
  another, so the Surveyor focuses on intent; the type system is used
  where its runtime cost is negligible. Recorded as goal (d), with the
  mechanisms above; the API's details are still for review.
- **2026-12-21 (owner): a replan score.** Time and movement both add to
  one score, a plan running when it crosses a threshold, in place of
  today's either-or rule.
- **2026-12-21 (owner): states of interest as secondary indexes.** The
  trees keep, mechanically, the set of nodes in each state the Surveyor
  acts on, so no exhaustive walk is needed to find work. Membership is
  level-triggered, not cumulative. Persistent Surveyor structures are
  timing, planning and organisation on top of the indexes (caches, never
  authoritative); budgets, timing, priority and heuristics stay in the
  Surveyor.
- **2026-12-21 (owner): the trees and their indexes private to the
  Surveyor.** Nothing outside its turn reads them; anything another
  thread needs is derived and published for its purpose, QSBR-friendly
  where it must be read in place.
