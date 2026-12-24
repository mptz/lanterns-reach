# Checking a world at idle: one tree in depth, two trees for compatibility

Status: **built** (v0.2.23 a, 2026-12-21; `versions.md` records what it found); before that: **for review, placed** (drafted 2026-12-21 at the owner's
request, while planning v0.2.23; owner, the same day: after v0.2.23,
within arc 3; a tree walk when idle, not a record of every install; split
into checks of one tree too costly to run as we go, and comparisons
between two trees; nothing regenerated for them, so checks of the data
itself wait for nodes that keep it). Placed as v0.2.23's first step (owner, 2026-12-21:
it needs nothing of the worker, and makes the worker's refactor check a
comparison of worlds).

## Why

Verification asks exact equality only of each node's generated data, and
invariants and metrics of the rest (`sim/concurrency-model`, "Determinism
and verification"). Two gaps remain:

- **Within one run,** `Surveyor::validate` checks the invariants on
  request, cheap enough for the state tests to call after every update
  (and the app at the end of a `--goal-order` run; never in play). What a
  world should satisfy across its levels of detail and between neighbours
  (bounds, content against the surface, seams) is checked nowhere, though
  it is where visible faults come from.
- **Between two runs** (inline and lockstep, lockstep and N workers, two
  random orders), the trees differ, so digests can't be compared, and
  nothing says whether the runs built *the same world* at different detail
  or *different worlds*. The metrics can't see a wrong install that looks
  plausible: data for one box in another node, a stale result in a reused
  id, a race in a key cache.

## When: at idle, after the invariants

Both kinds run at the end of a run, once the terrain is idle and whole
(nothing in flight, nothing left to make; as `--goal-order` runs wait),
on the trees as they stand, walked in box order: not a history, so what a
run made and evicted on the way isn't part of its world. Each first runs
the full invariant check (`Surveyor::validate`); a failed one is reported,
the run exits non-zero, and nothing below is attempted: checks of an
invalid world mean nothing.

## 1. One tree in depth (`--check-world`)

Too costly to call after every step as the state tests call
`validate`; run once at idle, in tests, the terrain baselines and on
demand. Each check is a pass or a failure, or a
measurement reported with its distribution. Failures exit non-zero.

**From what nodes keep (metadata):**
- **Bounds across levels.** Every made node keeps its surface's range over
  its footprint (`SurfaceBounds`: low and high as its level sampled them,
  exact at spacing 1).
  - An exact parent: every made descendant's range within it, with no
    room; outside it, a failure.
  - A sampled parent: a finer level sees peaks and troughs between the
    parent's samples, so a descendant may reach past by a margin in the
    parent's sample spacings: the strata's
    (`Terrain::kStratumPadSpacings`, 3 spacings; the undersampling measured
    reached 2.6; v0.2.15 i ruled out bounds from the generator's formulas).
    Past it, a failure with its size in spacings (the margin too small, so
    the strata misplace nodes by the same error, or the data wrong);
    within it, the overshoots' distribution by level, so the margin is
    measured on every run rather than once.
  - Column nodes against the cube nodes over their footprint, the same way.
- **Content against the column's surface.** Invariant 7 has it for a node's
  own samples (a cube node wholly above its surface is air or water); here
  against the column node over it, with the margin. Below it, a chunk not
  solid has cave in it (the caves carve, v0.2.15 g; a coarse node's rock
  stays Mixed by design): counted, not checked.
- **Water and the declared limits:** no water node wholly above sea
  level; every node above the declared ceiling proven air.
- **Uniform parents against their children:** a proven parent's
  descendants share its content (a failure otherwise); an unproven
  uniform parent's children of another content are legal (uniform at its
  level only), counted by level: how much detail coarse levels hide.
- **Water boxes:** a node is a water box exactly when it is a certain
  water leaf at Full.
- **Meshes against their nodes:** every quad within its node's box; no
  quads on uniform air; none of a node's items empty where it has quads.

Some of these are cheap enough to become invariants in `validate`
(water boxes; the limits); which, is a decision when this is built.

**From the data, where nodes keep it: later, not regenerated** (owner,
2026-12-21: no regeneration at idle for checks). Nodes keep no samples
or Bricks today, so these wait for the nodes that will keep data: those
simulated or about to be (arc 5's Vicinities). Then, over the nodes that
have it:
- **Seams:** neighbours at one level agree exactly at shared boundary
  samples, and across a level step (2:1) within the margin; a disagreement
  is a visible crack.
- **Volume across levels:** a parent's solid fraction against its
  children's, within a tolerance, measured by level.
- **Occupancy:** the sweep's line-of-sight grid recomputed from the Brick
  equals the one the node keeps.

## 2. Two trees compared (`--write-world FILE`, `tools/compare_worlds.py`)

A node's generated data is a pure function of its request: dimension,
box and level of detail (`invariant/cartographer/pure-function`;
regenerating a node and refining one are the same request). So two runs
of the same world, on the same machine and binary, must agree on every
node both made, and may differ only in which nodes they made.

- **The record:** a header naming what must match for the rule to apply
  (the seed, the generator version, the binary's build id, the SIMD level:
  `invariant/cartographer/same-machine-determinism`), then a line a made
  node: its box, its level of detail (the request's `coarseBricks` and the
  node's rung), a digest of each part of its data (classification and the
  Cartographer's proof, surface bounds, the Brick, the grids), and its
  meshes' digest under a hash of the rules (meshing reads only a node's
  data and the mesh inputs; `SurveyorDraw` already hashes each node's
  meshes). Nodes keep no data, so each made node keeps its data digest as
  one more field, set at install behind the flag, never in play (8 bytes
  a node); the walk regenerates nothing. Tens of KiB a scenario.
- **The rule:**
  - same box, same level of detail, in both: every part present in both
    equal, or a **conflict**;
  - a node in one only: a difference of detail, **compatible**, reported
    as coverage (nodes by size only in A, only in B, in both);
  - a proven claim (`NodeData::certain`) in one, against a made
    descendant in the other: the descendant uniform with the same
    content, or a conflict. The tree's own certification from recorded
    extremes depends on what was made before: reported, not compared.
- **The merged tree:** where both have a box its data is equal, so the
  two trees merged are one world at the finer detail of each, and part
  1's metadata checks run over it too, across more levels than either
  run reached.
- **Keys:** a digest of each seed-key region a run used, compared, so an
  impure key provider or key cache shows directly, not only through the
  data it spoils.
- **Records with different headers** are compared only for coverage (a
  Mac run against a Linux one, say: the determinism rule promises nothing
  across machines).

## What they close and what they don't

- **Part 1 catches** nodes placed in the wrong stratum (and a margin too
  small), bounds and content contradicting each other across levels or
  against the surface and the sea, meshes outside their nodes; with nodes
  that keep data, later, cracks at seams and coarse terrain drifting from
  fine.
- **Part 2 catches** a result installed into the wrong node or a reused
  id (as long as it is still there at idle); a stale or torn result from a
  race; an impure key cache; a SIMD path or compiler setting that changes
  output; a request whose data depends on the route it took.
- **Neither:** holes while filling in, timing, what is drawn, frame times;
  those stay with the invariants and metrics.
- **Against sampled regeneration** (`design/cartographer.md`, "Checks"),
  which tests purity inside one run under varied context: part 2 sees
  where data landed and costs no regeneration.

## Cost and risks

- **Small,** about a day: the digest field, the walk, the writer, a Python
  comparer, the metadata checks over the walk.
- **A finding may be legitimate design:** a request built by two routes
  may differ by design (a coarse Brick built for an inner sibling that
  didn't need it), so the rule compares only the parts both have, and any
  remaining route-dependence is a finding to settle, by making the routes
  agree or by keying the level of detail more finely.

## Placement

v0.2.23's first step (owner, 2026-12-21), before the worker: two inline
runs, then inline against lockstep once the worker exists, on the
baselines and the walk; then every later step's configurations checked
the same way. Part 1's data checks with the first nodes that keep data (arc 5),
over those nodes.
