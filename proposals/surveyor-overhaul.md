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
| **The trees** (`Terrain` today, renamed: `TerrainTrees`?) | The quadtree and octree: nodes, sibling sets, octant nodes, generations; per-node state as plain fields grouped by owner (shape and intent; made state; output state) | Plan, build, keep wants, call the Cartographer, call back into anything |
| **The Surveyor** | The trees; the plan; the wants (signals, expiry); goal actors' registration, marks, install and drops; probes and coverage; the sweep's credit and the budgets; the outputs; its own threading | Meshes' GPU side, items, uploads |
| **The view** (`TerrainView` today; the output side) | Render items, versions, uploads, held meshes off the GPU, the draw flags as they reach the renderer | Change the trees or the wants; decide what is made or drawn |

The owners in `design/terrain-states.md` ("no field has two writers")
stay: the Surveyor owns shape and intent, a node's maker owns its made
state, the output side owns meshes. What changes is that every write goes
through the Surveyor, which is the one place that knows when an invariant
needs re-establishing.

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
  `TerrainView::update`): installs what has landed, re-establishes the
  invariants for what changed, plans if due, registers and withdraws goal
  actors, and runs inline work while the executor is inline. With
  workers, it never waits on them.
- **Outputs** (a delta stream, consumed by the output side):
  meshes to install (node meshes, probe boxes, water boxes) with their
  versions; items to show and hide; items to retire. The output side
  applies them and reports back; it never reads the trees.
- **Reads** for tools, tests and the F1 tabs: point queries (`plannedAt`,
  `drawnAt`, ray walks), digests, counts, `validate`.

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
- **The trees have one writer at a time:** the Surveyor's turn. Goal
  actors' turns read only their inputs (as now: the pure half of meshing
  reads nothing of the tree) and publish results the Surveyor installs.
- **Rules a goal turn reads** (today the mesher reads the Surveyor's
  rules through the view, unsynchronized) are copied into the goal actor
  at registration.

### Invariants on every change (c)

**Make before break.** Nothing that covers part of the view is removed
until what replaces it is drawn. A probe is retired when its node's meshes
are drawn, or when what is behind it is covered; an upgrade's parent is
hidden per octant only when that octant's child is drawn or covered by a
probe that is drawn. This needs the output side's feedback (drawn, by
item) to reach the Surveyor, which (b) provides.

**A coverage invariant, stated and checked.** Proposed for
`design/terrain-states.md`: within the 3D's reach, every point the plan
wants shown is covered by a drawn mesh, a drawn probe, a node known empty
(air or water, drawn as nothing or as a water box), or the 2D where the 2D
is shown. Its check walks the leaves: no wanted unmade leaf that the
viewer can see into (beside a made non-solid node, or within the near
rungs) lacks a drawn probe or a drawn ancestor.

**Re-established incrementally, after every change.** Each Surveyor
operation that changes the trees (split, merge, release, install, a
report that changes what is drawn, an expiry that drops a want) marks the
nodes it touched and their face neighbours dirty. The end of each
Surveyor turn re-evaluates the rules for the dirty set only: probe wants,
held probes, the swap's wants. The plan does the same for what it
changed. So the rule that today runs on a cadence runs on exactly the
nodes whose inputs changed, every turn, whatever changed them.

**The rules widened where they leave holes,** each measured first: a
probe judged against the column surface under the leaf's own footprint,
not the coarsest node containing it; held probes kept in step with their
children's wants; a probe for an eager leaf not yet made.

**Checked where it can be.** The coverage check runs after every turn in
the terrain tests (as `validate` does) and, cheaply, in Debug builds; a
telemetry count of uncovered leaves per frame makes holes measurable
without capturing frames (and without the GPU).

### What moves where

| Today | Becomes |
|---|---|
| `Terrain::request`, `expireRequests`, `requests_`, `firstAlong`, `firstVisibleAlong` | The Surveyor's signal handling; the ray walks stay tree reads it calls |
| `TerrainView::noteSamples`, `requestFromSamples`, `sweep` (and its RNG) | Surveyor inputs; the view passes samples through |
| `Terrain::build`, `registerWanted`, `plan2D`, `plan3D`, `makeToward`, goal actor bookkeeping (`inFlight_`, `settled_`, the marks), `installCompleted`, `release`, `setFocus`, the sweep's credit | The Surveyor's step; marks stay node fields it owns |
| `reportDraw`, `reportUnmeshed`, `reportSeen`, `clearSeen` | Surveyor inputs, by item |
| `setMesher`, `setReinstall`, `setEvictVisitor` callbacks | Gone: outputs are deltas; meshing's pure half is a goal actor's turn with its rules copied in |
| `markFrontierProbes`, `syncFrontierProbes`, `addProbes`, `sweepProbes` | One probe rule in the Surveyor, run on the dirty set; probe boxes as outputs |
| The view's replan cadence (`kReplanDistance`, `kRefineWait`) | The Surveyor's |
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
2. **Make before break, and the probe rule on every change,** inside
   today's structure: probes retired on drawn, not installed; held probes
   kept in step; the frontier rule rerun on releases, column installs and
   draw changes. Claim: the uncovered count falls to zero after the first
   frames on all three scenarios (or each remaining case explained).
3. **One front door.** Signals, budgets, the clock and the renderer's
   feedback go through the Surveyor; the view stops calling `Terrain`'s
   mutators; the view's replan cadence moves in. The Surveyor owns the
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

Stages 1 and 2 fix what was seen and need no restructuring. Stages 3 to 5
are the restructuring; each is a refactor with an identical-behaviour
claim, checked by the digests and captures on the HD 620.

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

## Decisions

(None yet.)
