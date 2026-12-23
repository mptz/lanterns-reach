# The Surveyor overhaul: the trees private, one front door, invariants held on every change

Status: **settled, in the attic** (2026-12-21, at the owner's word).
Stages 1 to 5 were built; the design as built is in `design/surveyor.md`
("Terrain: the trees, the turn and the draw"), the invariants, strata and
coverage in `design/terrain-states.md`, and the open items there. Kept for
its stages' records and measurements and the decisions as they were made;
not authoritative.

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
| **The trees** (`Terrain` today; the terrain tree and the octree, names below) | The quadtree (the terrain tree) and the octree: nodes, sibling sets, octant nodes, generations; per-node state grouped by owner (shape and intent; made state; output state); **the invariants**: every mutation is a transition from one valid state to another, and what an invariant implies (a probe owed, a parent held) is derived state the trees keep; **secondary indexes** of the states the Surveyor acts on, kept by the transitions (below) | Plan, build, keep wants, call the Cartographer, call back into anything; decide budgets, timing or priority |
| **The Surveyor** | The trees; intent (the plan: what is wanted, at what detail, how eagerly); when to plan (the replan score, below); acting on the trees' indexes under budgets, timing, priority and heuristics: goal actors' registration and withdrawal, installs, the outputs; the sweep's credit; its own threading | Meshes' GPU side, items, uploads; keeping invariants by hand; walking the trees to find work |
| **The view** (`TerrainView` today; the output side) | Render items, versions, uploads, held meshes off the GPU, the draw flags as they reach the renderer | Change the trees or the wants; decide what is made or drawn |

The owners in `design/terrain-states.md` ("no field has two writers")
stay: the Surveyor owns shape and intent, a node's maker owns its made
state, the output side owns meshes. What changes is that every write goes
through the Surveyor's turn, and every write to the trees is a transition
the trees check and complete: the Surveyor says what it wants, the trees
make the consequences hold.

**Names** (owner, 2026-12-21). The quadtree is the **terrain tree**: it
holds worldgen's surface state. The cube tree is the **octree**, not a
terrain structure: it will hold spatial subdivisions for worldgen,
player-altered chunks and simulation.

**Why the Surveyor and the view are separate layers.**

- *GPU state is the frame thread's.* Item ids, mesh versions, upload
  batches, held meshes off the GPU, the renderer's installed feedback and
  the item ids in the seen samples are tied to Vulkan and the renderer's
  frame. The Surveyor may plan on another thread, and its goal actors run
  on workers from v0.2.23; the boundary keeps it from touching anything
  the renderer owns, and is where the published deltas cross.
- *A Surveyor with no view.* `design/surveyor.md` has a server Surveyor
  planning for every viewpoint and rendering nothing, beside each client's
  own; headless tools and tests plan without a GPU.
- *Intent against presentation.* What should exist, at what detail, and
  what covers each point is a fact about the world and its viewers; which
  item, at which version, in which pool range is a fact about one
  renderer. Today they mix, which is how the view comes to write wants and
  run builds.

The weak point is the draw decision. Coverage, the invariant behind the
holes, is a property of what is drawn, which needs the trees' state and
the renderer's installs. Options:

- **A (proposed). The Surveyor decides what is drawn;** the view applies
  it and reports installs by item. Coverage lives wholly in the Surveyor,
  where it can be held by construction; the view is mechanical. The cost:
  a loop (publish a mesh, the view installs it and reports, the Surveyor
  shows it), the frame of latency the renderer's install already has, and
  an item-to-node map.
- **B. The view keeps the draw rule** over a snapshot of the mosaic the
  Surveyor publishes: a shorter loop, but coverage spans both layers and
  make before break is the view's, which is today's split and how the
  holes arose.
- **C. One layer:** the view's GPU bookkeeping a thin adapter inside the
  Surveyor's output side. Simpler, but it pulls frame-thread GPU state
  into the Surveyor, weakening the first two reasons.

*Decided: A* (owner, 2026-12-21: one component decides, surrounded by
passive ones, which simplifies the architecture), with RenderItems as the
GPU adapter: items, versions, uploads, held meshes, and translating
samples from items to nodes.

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
- **Validation:** `validate()`, the system's overall validity (see "What
  it does to the tests", below), for integration tests, Debug runs, the
  harness checks and tools.
- **Reads** for tools, tests and the F1 tabs: point queries (`plannedAt`,
  `drawnAt`, ray walks), digests, counts, answered on the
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
neighbours, and each tree operation updates membership for the nodes it
touched and their neighbours before it returns.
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

**Every invariant holds when a tree operation returns** (owner,
2026-12-21). The trees' API is semantic updates (`split`, `merge`,
`retire`, `want`, installing a result, a report that a node is drawn, a
swap), not changes to single fields. Inside a call the trees may pass
through intermediate states, in several steps, without transactions: no
one else can observe them, since only the Surveyor calls the trees. By
the time the call returns, every invariant holds, of one node and of a
neighbourhood alike (coverage, the probe owed, a held parent's octants),
and every secondary index is up to date. A logical change needing several
steps is one operation, not a composition of primitives that passes
through an invalid state between calls. What the Surveyor publishes (the
deltas for RenderItems) is gathered during its turn and published once at
the turn's end.

**The rules widened where they leave holes,** each measured first: a
probe judged against the column surface under the leaf's own footprint,
not the coarsest node containing it; held probes kept in step with their
children's wants; a probe for an eager leaf not yet made.

**Checked as a backstop.** The full `validate` and a coverage walk run
after every tree operation in the terrain tests and in Debug builds; a telemetry
count of uncovered leaves per frame makes holes measurable without
capturing frames (and without the GPU). These check that the construction
works; they aren't what keeps the invariants.

### Correctness by construction

The aim (owner, 2026-12-21): make invalid tree states unrepresentable,
not merely forbidden. Ownership ("who may write") matters less, since the
trees are encapsulated in the Surveyor. A measure of success is tests
removed, or at least none added: a configuration that can't be built
needs no test that it isn't. Mechanisms are taken only where their
runtime cost is negligible.

**Three tiers,** by invariant (numbers from `design/terrain-states.md`):

*Unrepresentable through the types* (cheap, mechanical; each replaces
several fields with fewer):

- **1 (drawn ⇒ installed ⇒ meshed ⇒ classified):** four bools today (12 of
  their 16 combinations invalid) become one ordered stage: Unmade,
  Classified, Meshed, Installed, Drawn.
- **2 (proven ⇒ uniform), and content only once classified:** content,
  proven, surface and occupancy are made state, held only by a node past
  Unmade; content's type has no proven-mixed value (Mixed; Air, Water,
  Solid, each proven or not).
- **5 (eager or always fine ⇒ wanted):** intent a small value type whose
  only constructors are `retiring()` and `wanted(detail, priority)`, so
  "None and eager" can't be built.
- **15 (seen octants only on a node with its data):** the seen mask held
  in the meshed state, gone when it is.
- **18 (a split node's octant nodes are its children):** the octree's
  unified nodes (`attic/octree-unified-nodes.md`, stages 1 and 2) made
  octants real nodes and a split node's children its octant nodes. What
  stage 1 left is where they live before a split: an unsplit meshed node's
  octant nodes sit in a side map (`octants_`), in no sibling set, flagged
  `octant`, so that no walk saw them; a split adopts them into the
  sibling set and a merge unadopts them. Finishing that: a cube node's
  eight octant nodes kept in one place, its child array, whether or not
  the plan has split it, "split" becoming a planned state of the node
  rather than where its children live. The side map, adoption and
  unadoption, the `octant` flag, `octantIndex` (an octant's place in its
  parent's array) and invariant 18 go. The cost: walks that read "has
  children" as "split" (`isLeaf()` and its callers) read the planned
  state instead.
- **Column and cube nodes as distinct id types,** so neither can stand for
  the other (and invariant 8's link is typed).
- **The in-flight mark** part of the unmade (or re-meshing) state, so a
  freed node can't keep one.

*By construction* (one operation is the only way to reach the state, and
it checks its precondition there; the API offers no other way):

- **3 (a split node isn't chunk-sized):** `split` refuses a chunk (a type
  per size would cost more than it saves).
- **4 (None only under None):** `retire(node)` retires its subtree;
  `want(node)` needs a wanted parent. No single-node `setIntent(None)`.
- **8 (cube roots over column roots):** a cube root holds its column
  root's id; removing a column root with cube roots over it isn't an
  operation.
- **10 (the 2D covers each root once):** with `split` and `merge` the only
  quadtree operations, the leaves always partition the root.
- **17 (probes) and the other derived states:** a probe exists while its
  node is in the "owes a probe" index, and the output side draws from the
  index, so a probe for an installed node can't exist: nothing stores a
  probe on its own. The indexes are kept by the transitions, with their
  predicates as the exact check.

*Checked where outside data enters, or left to behavioural tests:*

- **7 (nothing solid above the surface)** relates the Cartographer's
  content to its own surface samples: a check at install.
- **9, 11, 13 (what is meshed and drawn; the swap's claim)** are the draw
  rule's behaviour: tests, helped by derived state (no stored copy to
  disagree).
- **14, 16 (sub-cubes)** belong to the meshes' state: one state enum per
  sub-cube, as for nodes.

**Where to stop.** Compile-time typestate on nodes doesn't fit: a node's
state changes at runtime in a slab. A typed handle (`UnmadeLeaf`) proves
a state only when made, so it is used for the few operations that need
one, valid only until the next tree operation, so it can't outlive a
change. Types
indexed by size or shape are where complication would start. A
`std::variant` payload is fine where visitation is rare; a tag enum with
optional payloads otherwise.

**What it does to the tests.** Those that show a bad state can't arise go
with the states: `testFatalChecks`' cases for invariants 1, 4, 5 and 15,
and `Terrain::validate`'s flag, seen-octant and octant checks. What stays
tests behaviour, in two kinds (owner, 2026-12-21):

- **Tree unit tests:** the trees in isolation, with no Surveyor,
  Cartographer or GPU. Each operation rejects the transitions it must
  (a split of a chunk, a merge of a root, a want under a retiring
  parent), and holds its postconditions; each secondary index equals its
  predicate after every operation, over hand-built cases and random
  sequences of operations; the terrain tree's leaves partition each root.
  States that can't be represented need no test; transitions that are
  refused do.
- **Integration tests through the Surveyor:** the system driven by the
  Surveyor's inputs (viewpoints, samples, installs and drawn reports, the
  clock), each turn followed by a request to the Surveyor to validate
  (`Surveyor::validate`, below), and the behaviour read through the
  Surveyor's queries and its published outputs: the plan's choices, the
  draw rule, the swap's claim, coverage. No integration test reaches into
  the trees.

`Surveyor::validate` is the one way to ask for the system's overall
validity: the trees' own checks (every predicate over every node), the
coverage invariant, the Surveyor's own state against the trees (marks
and goal actors, wants), and what it has published against what it
holds. RenderItems checks its side against the deltas it applied. The
same call serves the tests, Debug runs, the harness checks
(`harness_checks.cpp`) and the dev tools; with the Surveyor's turn off
the frame thread, it is an input like any other, answered on its turn.
No new invariant adds a test.

**Complete transitions** hold the rest: each tree operation leaves every
invariant and index right before it returns, so there is no valid-state
boundary other than the API's own. Backstop checks in tests and Debug
(every predicate over every node, after every operation) confirm the
construction; they don't keep the invariants.

| Mechanism | Cost |
|---|---|
| Stage, content and intent as enums and small value types | None; smaller nodes (four bools and a content and proven pair become two enums) |
| One child array holding the octant nodes before and after a split | Less: a map, adoption and two fields go; walks read the planned state for "split" |
| Distinct column and cube id types | None |
| Operations in place of field setters, preconditions checked once | Today's `FATAL_UNLESS` checks, moved |
| Neighbourhood invariants and indexes completed in each operation | A constant per operation (the node, its face neighbours, parent and children), against today's full walks; a bulk operation may batch inside itself |
| Secondary indexes with their predicates | O(1) per membership change, about 4 bytes per node per index |
| Typed handles, for a few operations | A reference and an id |

**Concurrency.** A tree operation is the unit of change, and only the
Surveyor's turn calls them, so the trees and indexes stay single-threaded
whatever runs around them. The threading questions become where the
Surveyor's turn runs and what it publishes: in arc 3 its turn is the
frame thread's call; with workers, goal actors' turns never call the
trees (they publish results, and the Surveyor's next turn installs them),
and everything another thread reads is a structure the Surveyor built and
published for it, once per turn.

### What moves where

| Today | Becomes |
|---|---|
| `Terrain::request`, `expireRequests`, `requests_`, `firstAlong`, `firstVisibleAlong` | The Surveyor's signal handling; the ray walks stay tree reads it calls |
| `TerrainView::noteSamples`, `requestFromSamples`, `sweep` (and its RNG) | Surveyor inputs; the view passes samples through |
| `Terrain::build`, `registerWanted`, `plan2D`, `plan3D`, `makeToward`, goal actor bookkeeping (`inFlight_`, `settled_`, the marks), `installCompleted`, `release`, `setFocus`, the sweep's credit | The Surveyor's step; marks stay node fields it owns |
| `reportDraw`, `reportUnmeshed`, `reportSeen`, `clearSeen` | Surveyor inputs, by item |
| `setMesher`, `setReinstall`, `setEvictVisitor` callbacks | Gone: outputs are deltas; meshing's pure half is a goal actor's turn with its rules copied in |
| `markFrontierProbes`, `syncFrontierProbes`, `addProbes`, `sweepProbes` | The "owes a probe" index, kept by the trees' operations; probe boxes published by the Surveyor |
| The view's replan cadence (`kReplanDistance`, `kRefineWait`) | The Surveyor's replan score |
| The build's walks for work (`plan2D`, `plan3D`), the probe mark's, the draw rule's | The trees' secondary indexes, read by the Surveyor |
| The wants table (`requests_`, with times) | Wants recorded on the nodes, through the Surveyor's transitions |
| `Terrain` node and tree operations | The terrain tree (the quadtree) and the octree, private to the Surveyor |
| The draw rule (`computeDrawFlags`, `cover`, `cover3`) | The Surveyor decides what is drawn; the output side applies it |

## Stages

Each stage leaves the engine working, its checks passing and its
measurements recorded, so the overhaul can pause between any two.

1. **Measure holes.** A per-frame count of uncovered leaves in telemetry
   (and the frame capture without its wait as a dev flag), on
   `underground`, the walk and `jump.json`. The coverage invariant written
   into `design/terrain-states.md` and checked in the terrain tests.
   Expected to fail where holes are seen; failures listed.
2. **Complete transitions,** around today's `Terrain`: semantic
   operations in place of field setters, each leaving every invariant and
   index right when it returns; the node's state as the stage, made-state
   and intent types, and the octants as the children, so the flag
   invariants can't be represented; the probe owed and the held parent as
   derived state; make before break as a transition rule; the secondary
   indexes, with the build and the probe mark reading them in place of
   their walks. Claim: the uncovered count falls to zero after the first
   frames on all three scenarios (or each remaining case explained);
   `validate` and the coverage walk pass after every tree operation in
   the terrain tests; the tests for unrepresentable states removed, and
   listed.
3. **One front door.** Signals, budgets, the clock and the renderer's
   feedback go through the Surveyor; the view stops calling `Terrain`'s
   mutators; the view's replan cadence moves in as the replan score.
   Integration tests drive the Surveyor's inputs and call
   `Surveyor::validate` in place of reaching into `Terrain`. The Surveyor owns the
   tree (`TerrainView` holds the Surveyor only). Claim: identical
   behaviour (digests and captures) on `--fixed-clock`.
4. **The trees private.** Building, goal actor bookkeeping and installs
   move from `Terrain` into the Surveyor; `Terrain` becomes
   the terrain tree and the octree, with tree operations only; the callbacks go.
   The tests that exercise tree operations become the trees' unit tests;
   the rest go through the Surveyor. Claim:
   identical behaviour; the trees' header includes nothing of the
   Cartographer, GoalSource or the view.
5. **Outputs as deltas, inputs as messages.** The output side consumes a
   published batch and reports by item; inputs are queued for the
   Surveyor's turn; rules copied into goal actors. Claim: identical
   behaviour, and the Surveyor's step makes no call into the view.

### Stage 1, measured (2026-12-21)

- **Built:** invariant 19 (coverage) in `design/terrain-states.md`; the
  count (`TerrainView::Coverage`, `--count-uncovered`: now, the maximum,
  leaf-updates, updates with any, split below the ground and at Full),
  logged at the end and as `terrain.uncovered.*` gauges; `--capture-now`
  (a capture at the scenario's last frame, not waiting for the terrain);
  `testCoverage`, an expected failure until stage 2 (in the cave, every
  install at once: 12 leaves uncovered once settled, 3 below the ground).
- **What the holes are** (`underground` on the HD 620, `--fixed-clock`,
  every pixel ray of frames 30 and 42 walked to its first point neither
  drawn nor known empty, joined with the capture's sky pixels):
  - Every sky ray ending at a leaf with no probe (frame 30: all 50; frame
    42: 162 of 244) ends at a wanted 128-unit draw leaf, within reach,
    wholly below the ground, unflagged, which the face-centre test calls
    closed and a 4 × 4 grid on its faces calls open: open to the viewer
    through part of a face, its six face centres in rock. The probe rule
    tests face centres only. The commonest hole.
  - The rest of frame 42's (82 rays, at the bottom sky band's left end
    and a small patch at the left) end at a leaf whose frontier probe is
    installed, so a black box should be in front: a second mechanism, not
    yet explained (the probe's draw flag, or the renderer's side).
- **The count, with exposure anywhere on a face** (each face's 64-unit
  cells): `underground` at most 40 uncovered (28 below the ground), 13 to
  25 through frames 18 to 90, including leaves open to see-through space
  but hidden from this viewer (a structural count, by design); the walk at
  most 129 (9 below); `jump.json` 171 (4 below).
- **Three strata, not above and below** (owner, 2026-12-21):
  `Terrain::stratumOf` classifies a cube box against the 2D's surface, its
  sampled bounds widened by three sample spacings: underground (can't
  intersect it), surface (may), sky (can't). The count by stratum (maxima:
  underground, surface, sky): `underground` 28, 19, 0; the walk 7, 59, 78;
  `jump.json` 4, 116, 69; the cave test, every install at once, 3, 12, 0.
  Underground is where the holes seen are, and where probes belong. Sky is
  air by invariant 7, so not a hole: whether the padded bounds are trusted
  as known empty (and a sky leaf needs no request), or only exact
  extremes, is for the design, with the risk of a peak the samples missed
  by more than the padding. Surface is where cover by the 2D is decided,
  left for the design (owner), as is the second mechanism.

### Stage 2a, built (2026-12-21): node state as types

- `TerrainNode`'s state behind const accessors (`classified()`,
  `meshed()`, `content()`, `detail()` and so on), written only through
  transitions the tree calls (`classify`, `certifyAs`, `setMeshed`,
  `report`, `unclassify`, `setOccupancy`).
- **Made state:** an optional `Made` holding content and proof as one
  value (so proven mixed can't be stored: invariant 2, refused where the
  Cartographer's data enters, in `classify`), the surface, the occupancy,
  and the stage past Classified (Meshed, Installed, Drawn; invariant 1).
  Unmade, the readers give today's defaults. A column root is classified
  and not meshed, a valid state the encoding keeps.
- **Intent:** a value type built only as `Intent::retiring()` or
  `Intent::wanted(detail, eager, alwaysFine)` (invariant 5).
  `Terrain::setIntent` keeps its signature and checks until 2c.
- **Removed:** `Terrain::validate`'s checks of invariants 1, 2 and 5 (they
  can't fail). The fatal-check test's cases for 1 and 5 stay: they show a
  refused transition (a bad report; `setIntent` with None and eager), which
  2c turns into operations.
- **Kept, named:** `testSeaDive` sets up a valid state the API reaches only
  live (classified water, unproven, split and unmeshed) through
  `TerrainNodeTestAccess`, a test-only friend, in place of writing fields.
- **Checked:** every terrain baseline's digest and capture identical to
  v0.2.22 a's on the HD 620; Release and Debug ctest 37/37.

### Stage 2b, built (2026-12-21): octants as the children

- A cube node's eight octant nodes and its children are one sibling set,
  split or not: the node holds the set and whether the plan has split it;
  `children()` gives the set only while split, so the plan's walks see
  what they did, and `isLeaf()` is "not split". Gone: the octants side
  map, the `octant` flag and `octantIndex` (`Terrain::isOctant`, from the
  parent's set; `octantIndexOf`, from the box), and invariant 18's check.
- A set records whether its nodes carry sub-cube state (`octants`: its
  parent was meshed), a lifecycle bit, not a second home: it keeps
  `octantsIfAny` and the digests as they were. A set of planned children
  only is freed by a merge; a set of octants stays with its parent, its
  generation moved on, so a request out for the planned children is
  dropped (as a freed and reused set's was).
- Sets are a deque and hold their ids in place (`ChildIds`, up to eight),
  so `octantsIfAny`'s pointers are as stable as the map's were.
- **Checked:** every terrain baseline's digest and capture identical to
  v0.2.22 a's on the HD 620; Release and Debug ctest 37/37.

### Stage 2c, built (2026-12-21): children in the node; want and retire

- **No sibling-set object** (owner, 2026-12-21: "children" is what they
  are): a node holds its children's ids in place (`ChildIds`, up to
  eight), whether it is split, whether they are octants (carrying
  sub-cube state), the children request's in-flight mark, and a split
  generation that moves on at each split and merge. A children request
  names its parent and that generation (`Terrain::splitAlive`), in place
  of a set reference. Gone: the set slab, `SiblingSetId`, `SetRef`,
  `siblings()`, `allocSet`; `liveSets()` is `splitNodes()`;
  `addChildren` returns the children; `n.children()` is the planned
  children themselves (empty unsplit).
- **Intent by operation:** `Terrain::want(id, detail, eager, alwaysFine)`
  (its parent wanted: invariant 4) and `Terrain::retire(id)` (the node and
  its subtree, as the Surveyor's walk did) in place of `setIntent`.
  Invariant 5's fatal-check cases removed: "retiring but eager" can't be
  said.
- The reports were transitions already (2a); `setProbeWanted` stays until
  2e makes the probe owed derived state.
- **Checked:** every terrain baseline's digest and capture identical to
  v0.2.22 a's on the HD 620; Release and Debug ctest 37/37.

### Stage 2d, built (2026-12-21): secondary indexes

- **The order made explicit first:** the build registered work in its
  walks' order where rank and distance tied; it now sorts by eager,
  distance, then box (the 2D's sets by box). Every terrain baseline
  identical: the walk order decided nothing.
- **The mechanism:** `TreeIndex` (Make3D, Replace3D, Make2D), each a
  predicate over the node's own state (`Terrain::inIndex`); a dense
  vector per index and a back-position per node, kept by `touch`, which
  every operation that changes a predicate's input calls on the nodes it
  changed (roots added, split, merge, free, reset, want, retire, install,
  meshing and unmeshing, discard, certify). `Terrain::validate` checks
  each index exactly against its predicate over every node.
- **The build reads them:** `plan3D` takes its candidates from Make3D and
  Replace3D, `plan2D` its parents from Make2D, in place of walking the
  trees; the conditions on ancestors (no certain ancestor, the column root
  made, a held node above, the 2D's made chain) are checked per candidate
  by walking up.
- **Tree unit test:** `testIndexes`, 1,200 random splits, merges, wants
  and retires on a terrain tree and an octree, valid with every index
  equal to its predicate after each.
- Not yet: in-flight-but-unwanted (v0.2.22 b's), owes-a-probe and held,
  which come with 2e's derived state.
- **Checked:** every terrain baseline's digest and capture identical to
  v0.2.22 a's on the HD 620; Release and Debug ctest 37/37.

### Stage 2e, built (2026-12-21): the probe owed, make before break

- **The probe owed is the trees':** `TreeIndex::OwesProbe`, a cube leaf at
  its draw size, wanted, not eager, unmade, underground (`stratumOf`), open
  through any part of a face (`Terrain::exposed`, each face's 64-unit
  cells). Its inputs include neighbours and the 2D, so operations note the
  regions they changed (a cube node's box widened by a unit, a column
  node's footprint), and the outermost operation re-evaluates the leaves
  there as it returns (`Terrain::Op`, `settle`): the index holds at every
  return. Gone: `TerrainNode::probeWanted`, `setProbeWanted`,
  `Surveyor::markFrontierProbes` and `kProbeMarginSpacings`.
- **The view reads it every update** (`TerrainView::probeOwed`: the index,
  within reach, nothing drawn over the centre: the viewer's part), not
  only after a plan or a node made; a new probe goes out with that
  update's meshes, not an update later.
- **Make before break** (invariant 17 rewritten): a made node's probe goes
  once the node is drawn (swept again after the draw reports, so in the
  same frame); one made with nothing to draw, once every probe owed around
  it is installed; a split node's, once each child owing a probe has one
  installed.
- **Measured** (HD 620, `--fixed-clock`): `underground`'s underground
  holes only in updates 5 to 20 (the world first being made), none from
  21 to 1,200, 223 leaf-updates against 5,219; sky pixels in the frames of
  the fill-in (30 to 66) all zero, against up to 15,498. The walk and
  `jump.json`: underground at most 5 and 4, leaf-updates 148 (from 354)
  and 12 (from 24). `testCoverage` checks the underground stratum (the
  surface stratum stays an expected failure, for cover by the 2D).
- **Baselines:** four digests and captures identical; `standing-mountains`
  differs in digest, its capture identical: one more node made by a probe
  (2 against 1), 317 3D items drawn against 315. `underground` holds 67
  probes against 63 at the end, the same picture.
- Release and Debug ctest 37/37.

### Stage 3a, built (2026-12-21): ownership

- The Surveyor owns the trees (`Surveyor(seed, rules)`, `trees()`; a
  tree has one Surveyor, so the rung test's re-plan with other rules now
  re-plans the same Surveyor). `TerrainView` is `RenderItems`
  (`src/render_items.*`), owned by the app beside the Surveyor and holding
  a reference to it (owner, 2026-12-21: side by side; the rename here).
  Until 3b and 3c, RenderItems still drives the step and writes the trees
  through `trees()`.
- **Checked:** every terrain baseline's digest and capture identical to
  2e's on the HD 620; Release and Debug ctest 37/37.

### Stage 3b, built (2026-12-21): the step

- `Surveyor::advance(viewpoint, budgetMs, budget3DMs, now)`: expiry,
  install, release, when to plan (`kReplanDistance`, `kRefineWait` and the
  last plan's viewpoint and time, now the Surveyor's), the sweep's credit,
  the build's focus and the build; `StepStats` back. `settled()` and
  `replanSoon()` are the Surveyor's.
- **The narrow interface:** `SurveyorOutput::planned()`, called between
  the plan and the build, where RenderItems drops the fine meshes the plan
  no longer keeps fine (as it did there before); stage 5 replaces it with
  published deltas. RenderItems sets itself as the output and clears it
  when destroyed.
- `RenderItems::update` keeps the output side: uploads, the probe sync,
  water boxes, the dirty flags.
- **Checked:** every terrain baseline's digest and capture identical to
  2e's on the HD 620; Release and Debug ctest 37/37.

### Stage 3c, built (2026-12-21): signals and feedback through the Surveyor

- **Inputs:** `want` (a point wanted made, for a reason), `probeSeen`,
  `octantSeen`, `reportDraw`, `reportUnmeshed`, `clearSeen`, `octantsOf`,
  `makeLeaf`, `setFixedRequestMs`, with `takeMadeWaits` and `heightAt`.
  RenderItems translates samples from items to nodes (it owns the items)
  and calls these; its reference to the trees is `const`, so the compiler
  holds it. Left until stage 4: RenderItems registers the trees'
  callbacks (reinstall, mesher, evict) through `trees()` in its
  constructor.
- **The sweep is the Surveyor's** whole: its rays, its direction sequence
  and its velocity smoothing (`Surveyor::sweep`, `sweepDirection`).
- **Checked:** every terrain baseline's digest and capture identical to
  2e's on the HD 620 (the sweep's counts too); Release and Debug ctest
  37/37.

- **Wants on the nodes** (2026-12-21): the wants table (`requests_`, by
  box) is gone; a want (`TerrainWant`: why, last renewed, the point asked
  for, first asked) is on the node the plan has at its point, listed by
  the Wanted index. A want whose node is freed or reset waits, by that
  node's box, until the next resolution places it at its point
  (`orphanWants_`; a want for a box is on its node or there, never both),
  as the table kept it. Every terrain baseline, the walk and `jump.json`
  give identical digests (the walk and the jump against the previous
  commit, built again).

### Stage 3d, built (2026-12-21): validation and the tests

- `Surveyor::validate`: the trees' invariants and indexes, the Surveyor's
  own state (its wants on live cube nodes), and the output side's checks
  (`SurveyorOutput::validate`, RenderItems' invariants 14, 15 and 17). The
  states rig and the integration tests call it in place of the tree's and
  the view's validators.
- The tests' 16 `const_cast`s of the trees are gone: requests, expiry,
  builds within budgets, the sweep's credit and heights go through
  Surveyor inputs (`want`, `expire`, `build`, `accrueSweepCredit`,
  `heightAt`); the few that set up a tree shape on purpose (split, merge,
  certify) use the Surveyor's writable `trees()`, marked "tree-level
  setup", for stage 4. Tests still read the trees (decided: until stage 4).
- **Checked:** every terrain baseline's digest and capture identical to
  2e's on the HD 620 (one run of `standing-far-field` disturbed on the
  owner's screen and run again, identical); Release and Debug ctest 37/37.

### Stage 3e, built (2026-12-21): the replan score

- `Surveyor::replanScore`: the distance moved since the last plan over
  `kReplanDistance` (16), plus, while refinement is held back, the time
  since it over `kRefineWait` (0.5 s; owner: only then, a settled scene
  stays quiet); a plan at 1. Without a clock, as tests run, held
  refinement replans at once, as before.
- **Measured** (HD 620, `--fixed-clock`): the walk 31 plans and
  `jump.json` 2, as before, with identical digests, requests and made-by
  counts; every terrain baseline identical (one plan each). None of them
  moves while refinement is held, so the combined case shows only in
  `testReplanScore`: held back, half the distance and half the wait score
  1.00 (each alone 0.50); settled, half the distance after 1,000 s 0.50.
- Release and Debug ctest 37/37. Stage 3 done; the design docs' mentions
  of `TerrainView` renamed.

### Stage 3f, built (2026-12-21): idle exact, idle_ gone

- `idle_` was a cached "the last build found nothing", cleared only by
  roots, splits and requests, so work that appeared otherwise (a swap's
  child seen, a node merged back to re-mesh, a downgrade's replacement
  once its children are drawn) waited for an unrelated wake-up. In its
  place `Terrain::idle()` is a query, computed when asked: nothing in
  flight or runnable, the wants resolved, and no candidate the build would
  register (the sweep's alone only while its credit isn't owing). The
  build and idle() share one finder (`candidates2D`, `candidates3D`) so
  they can't drift. A new index wasn't needed: the finders read the
  indexes since 2d, so the query is cheap.
- **Settled** also needs a plan since the last reset (`planViewpoint_`):
  exact, the trees are idle before any plan too.
- **Measured** (HD 620, `--fixed-clock`): every terrain baseline and
  `jump.json` identical; the walk's final mosaic identical, one node made
  eagerly rather than by the sweep (eager 57 against 56, sweep 66 against
  67, 234 cube requests against 233), the most holes 130 against 129. The
  terrain update's cost the same within run-to-run noise (walk, two runs
  each: 10.4 and 10.3 ms a frame against 10.4 and 10.5).
- Release and Debug ctest 37/37.

### Stage 4a, built (2026-12-21): the terrain's source

- `TerrainSource` (`src/terrain_source.*`): the Cartographer and the key
  provider for a seed, generation and heights, owned by the Surveyor; the
  trees hold a reference for their goal actors' turns until 4b. Planning's
  and the player's heights are the Surveyor's (`Surveyor::heightAt`).
- **Checked:** baselines, the walk and `jump.json` identical to 3f's on
  the HD 620; Release and Debug ctest 37/37.

### Stage 4b, built (2026-12-21): the build is the Surveyor's

- `TerrainBuilder` (`src/terrain_build.*`), owned by the Surveyor: the
  goal actors (`TerrainRequest`, GoalSource, the in-flight and settled
  lists, registration, ranking, the inline executor), the budgets, the
  sweep's credit, the focus and the fixed clock; the wants' policy (caps,
  expiry, resolution); installs' bookkeeping (made-by counts, waits,
  remade, the reason a node was made); `idle()` and the candidate finders.
- The trees keep the state and its mechanics: the in-flight marks as
  opaque handles (`setMark`, `setChildrenMark`, `splitGeneration`), the
  want slots and orphans, and the install transition
  (`Terrain::install`: classified, meshed, occupancy, invariants 2 and 7,
  the surface's extremes, certify, a water box, the wants under a node
  found certain dropped), `installColumnRoot`, `setMeshed`, `setUnseen`.
- Tests and tools reach the build through the Surveyor (`build`, `idle`,
  `madeBy`, `setVisitor`...); the five standalone trees in tests are
  Surveyors' until 4e.
- **Checked:** baselines, the walk and `jump.json` identical to 3f's on
  the HD 620; Release and Debug ctest 37/37.

### Stage 4c, built (2026-12-21): the callbacks are output calls

- `SurveyorOutput` (`src/surveyor_output.h`) gains `meshInputs`,
  `installMeshes`, `reinstall` and `evicted`; RenderItems implements them,
  and registers nothing on the trees or the builder.
- **The mesher is a value:** each request copies the mesh inputs (the
  block registry, states and translation, and the Surveyor's rules by
  value) when it is made, and its turn meshes with `meshTerrainNode`
  (pure), so nothing a turn reads changes while it is out: the review's
  unsynchronized read of the rules through the view is gone.
- **Evictions:** the trees' evict hook is set by the Surveyor, which
  forwards to its output before the id is free for reuse; stage 5 makes
  them generation-tagged deltas.
- `SurveyorRules` has its own header (`src/surveyor_rules.h`), so the pure
  half of meshing reads the rules without the Surveyor.
- **Checked:** baselines, the walk and `jump.json` identical to 3f's on
  the HD 620; Release and Debug ctest 37/37.

### Stage 4d, built (2026-12-21): the trees private

- `Surveyor::trees()` is const: nothing outside the Surveyor writes the
  trees. Tests that set up a shape on purpose (12 sites, marked
  "tree-level setup") use `SurveyorTestAccess`, a test-only friend.
- The trees' header includes only the Cartographer's data types
  (`cartographer/grid.h`: boxes, content, surfaces, node data), not the
  Cartographer, GoalSource or the view; its description rewritten for
  what the trees are now.
- Not yet: the split into a terrain tree and an octree (below).
- **Checked:** baselines, the walk and `jump.json` identical to 3f's on
  the HD 620; Release and Debug ctest 37/37.

### Stage 4e, built (2026-12-21): the tests split

- **Tree unit tests** build a bare `Terrain`, with no Surveyor,
  Cartographer or GPU: `testIndexes` (random operations, every index its
  predicate) and `testFatalChecks` (refused transitions; the column root
  made by the trees' own `installColumnRoot`).
- **Integration tests** drive the Surveyor and read the trees through its
  const `trees()` (decided, 2026-12-21: a read-only view for state-shape
  assertions); the 12 that set up a shape on purpose are marked
  "tree-level setup" and use `SurveyorTestAccess`.
- **Checked:** baselines, the walk and `jump.json` identical to 3f's on
  the HD 620; Release and Debug ctest 37/37.

### Stage 4f, built (2026-12-21): two trees, one store

- **Decided (owner, 2026-12-21): option A,** separate identities, one
  backend. `TerrainTree` (the quadtree) and `Octree` hold their trees'
  operations and roots over the store `Terrain` owns; `Terrain` keeps what
  is generic or spans both (nodes, split and merge, intent, release, the
  indexes, strata and exposure, validation).
- **Typed ids:** `ColumnId` and `CubeId` (`KindId<NodeKind>`), made only
  by the trees, so neither stands for the other; each converts to the
  plain `TerrainNodeId` for what both share (maps keyed by node, walks); a
  plain id becomes a typed one only through `Terrain::column` or
  `Terrain::cube`, fatal on the wrong kind. The kind-specific operations
  take typed ids (`Octree::retire`, `certify`, `octantsOf`, `reportSeen`,
  `TerrainTree::removeRoot`...); the roots are typed.
- The check caught one mix-up as it went in: the view's `subCubes(id)`
  query and its validator, asked about any node, now answer for a column
  node rather than take it as a cube.
- Not done: typed children (`children()` gives plain ids) and typed ids
  through the view's and the builder's maps, which would be churn for
  little gain while both key by node.
- **Checked:** baselines, the walk and `jump.json` identical to 3f's on
  the HD 620; Release and Debug ctest 37/37.

### Stage 5a, built (2026-12-21): the draw is the Surveyor's

Stage 5's published structures (owner, 2026-12-21: the agent's default):
per-turn deltas for the GPU side, a read-only snapshot for tools and
overlays, and the item-to-node map kept in the Surveyor. Handing them to
other threads (QSBR) waits for v0.2.30.

- What decides a node's meshes, items and draw state (the former
  `RenderItems`: sub-cubes, held meshes, probes, water boxes, the draw
  rule, coverage and digests) is now `SurveyorDraw`
  (`src/surveyor_draw.{h,cpp}`), owned by the Surveyor and made once by
  `Surveyor::enableDrawing(registry, firstItem)`. The app and the tests
  reach it through the Surveyor; nothing outside constructs one.
- `SurveyorOutput` is gone: the step and the build call the draw directly
  (planned, mesh inputs, installs, held meshes reinstalled, evictions),
  and `Surveyor::validate` includes its checks.
- What stays outside is the passive part: the app moves the uploads, draw
  flags, chunk flags and terrain kinds into the renderer and reads back
  installs and samples. Steps 5b and 5c make those one batch out and
  queued messages in.
- **Checked:** baselines, the walk and `jump.json` identical to 3f's on
  the HD 620; Release and Debug ctest 37/37.

### Stage 5b, built (2026-12-21): the signals as messages

- A frame's read-back of seen samples and its sweep are messages
  (`SurveyorDraw::seen`, `sweepFrom`, each with its `now`), queued and
  handled in order at the start of the next update, the Surveyor's turn,
  before anything else in it. They used to run at the end of the frame
  that read them back; nothing between there and the next turn reads what
  they change (the chunk flags and terrain kinds don't depend on them, and
  their uploads were handed out at the next update already).
- The samples' and the sweep's timings are recorded after the turn that
  handled them (`samplesHandled`, `swept`), so they land a frame later in
  telemetry. `--check-seen` reads the state a frame behind the signals.
- The draw's per-frame inputs that stay direct calls: the installs
  (`drawFlags`' query of the renderer, read at the draw pass) and the shown
  trees (dev features). Both are the GPU side's state, read where it is
  current.
- **Checked:** baselines (digests and captures), the walk and `jump.json`
  identical to 3f's on the HD 620; Release and Debug ctest 37/37.

### Stage 5c, built (2026-12-21): the draw pass as one batch

- `SurveyorDraw::drawPass(installed)` publishes the frame's draw changes as
  one `DrawDelta`: the items whose drawn state changed, then the chunk
  flags and terrain kinds where they changed. The app applies it as given;
  the turn's batch is `update`'s uploads. Each frame is now two published
  batches out (the turn's uploads, the draw pass's changes) and messages
  in (the seen samples, the sweep), with the installs read by item.
- Evictions reach the GPU side as an item's newer version with an empty
  mesh, and a retired id is reused only `kItemReuseUpdates` turns later,
  past the seen samples' lag: the version is the item's generation, and
  the wait stands in for one on the GPU's bare ids (v0.2.21 e). Nothing
  further was needed for stage 5.
- The tools' snapshot is the draw's and the trees' const API (the F1
  tabs, the node overlay, the harness checks, the tests), read in place
  between turns on the one thread; QSBR hand-over waits for v0.2.30.
- **Stage 5's claims:** identical behaviour, and the Surveyor's step makes
  no call into a view (there is none left: the draw is the Surveyor's, and
  what is outside only applies batches and sends messages).
- **Checked:** baselines (digests and captures), the walk and `jump.json`
  identical to 3f's on the HD 620; Release and Debug ctest 37/37.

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

*Decided: A* (owner, 2026-12-21). b–e add exactly the state that stage 4 moves (the
replacement protocol, the install budget's controller), and the
withdrawal rule ("withdraw what no current want needs") is the
Surveyor's decision by (a) and (b). Stages 1–2 come first in any case, so
holes are measured and fixed before anything moves. v0.2.23's lockstep
worker then runs under a Surveyor that already owns the boundary.

## Open questions

Settled in the stages, by measurement or by drawing up the details:

- **Stage 2:** the tier of each invariant, confirmed against the code,
  with the tests each removes; which secondary indexes, each with its
  predicate, and whether "output out of date" is one index or one per
  kind of output; how far typed handles go (`UnmadeLeaf`, `MadeNode`,
  `HeldParent`); what complete transitions cost in a large plan, against
  today's full walks.
- **Stage 3:** the replan score's terms and scales, and whether planned
  work left adds to it, tuned against how often today's rule plans on the
  walk and `jump.json`.
- **Stage 5:** which published structures, for whom (the output deltas, a
  snapshot for tools and overlays, the item-to-node map), and which are
  handed over and which read in place (QSBR).
- **Synchronous heights** (`heightAt` in planning): kept synchronous while
  the Surveyor's turn is on one thread; v0.2.30's question when it moves.

**Scope:** the Surveyor of `design/surveyor.md` is the World's component
for the whole residency plan (chunks, Vicinities, membership); this
overhaul covers its terrain part, and the rest stays as designed.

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
- **2026-12-21 (owner): finish the octree's unified nodes.** Leaving the
  octant nodes in a side map before a split was an error: by the octree's
  tenet, the tree's structure isn't significant for planning decisions,
  and two ways of representing a node's eight children in one structure
  is one too many. A cube node's octant nodes are its children whether or
  not the plan has split it (stage 2).
- **2026-12-21 (owner): names.** The quadtree is the terrain tree; the
  cube tree is the octree (worldgen, player-altered chunks, simulation).
  The frame and GPU side is `RenderItems` (the design docs' term for what
  it holds; render residency stays the Surveyor's decision), replacing
  "the view".
- **2026-12-21 (owner): complete transitions, no edit objects.** The trees'
  API is semantic updates. Every invariant, and every secondary index,
  holds when a call returns; inside a call the mutation may be multi-step
  and non-transactional, which is safe because only the Surveyor calls
  the trees. Publishing to RenderItems is per Surveyor turn. (Replaces an
  earlier draft's edit objects, commits and dirty set.)
- **2026-12-21 (owner): two kinds of test.** Tree unit tests exercise the
  trees in isolation (refused transitions, postconditions, indexes equal
  to their predicates); integration tests check the system's overall
  validity through the Surveyor's API, which performs the validation when
  asked, and never reach into the trees.
- **2026-12-21 (owner): three strata drive the invariants:** underground
  (below the 2D's surface, definitely not intersecting it), surface (may
  intersect it, by the 2D's bounds plus padding), sky (above it, definitely
  not intersecting it), in place of a two-way above and below. Cover by
  the 2D and the second hole mechanism wait for the new design.
- **2026-12-21 (owner): placement.** Now, departing from `versions.md`'s
  sequence: v0.2.22 pauses after a; the overhaul's stages drive the work;
  v0.2.22 b to e follow against the Surveyor's API.
- **2026-12-21 (owner): the Surveyor decides what is drawn** (option A);
  RenderItems applies and reports.
- **2026-12-21 (owner): the terrain tree and the octree move together,**
  in every stage, for the coupling between them (cube roots over column
  roots; the 3D's bounds from the 2D's surface; the draw rule across
  both).
- **2026-12-21 (owner): item ids translated by RenderItems:** seen samples
  reach the Surveyor naming nodes.
- **2026-12-21 (owner): unrepresentable over permitted.** The type-system
  work aims at making invalid tree states unrepresentable, measured by
  tests removed or not added; ownership enforcement matters less, the
  trees being encapsulated in the Surveyor.
- **2026-12-21 (owner, after stage 5): option A holds, with the GPU
  adapter folded into the frame loop.** Stage 5a moved the whole of the
  former `RenderItems` into the Surveyor as `SurveyorDraw`, including what
  option A had given the adapter (item ids, versions, uploads, held
  meshes, translating samples from items to nodes); the passive GPU side
  is the app's frame loop, applying the published batches, with no class
  of its own. Weighed afterwards and kept:
  - *For a separate adapter:* item ids, versions and the renderer's
    install feedback are one renderer's facts, not the world's; a smaller
    component that only decides; the frame thread's state left behind if
    the Surveyor's turn moves off it.
  - *Against, and decisive:* the draw decisions read item-level facts (a
    node is ready once every item of it is installed, a sample lands on
    an item and maps to its octant, a probe is an item), so a split would
    put a node-to-item map on both sides and spread the draw state over
    two layers again, which is how the holes arose; make before break and
    coverage are held by construction only where one component sees the
    trees and the installs. What an adapter would keep is bookkeeping the
    frame loop already applies; a server Surveyor or a test runs without
    a draw (`enableDrawing` is optional).
  - *Left for v0.2.30:* the installed query (`drawPass` reads the
    renderer's installed versions directly, a frame-thread call) becomes a
    message by item, like the samples, if v0.2.30 moves the Surveyor off
    the frame thread.
