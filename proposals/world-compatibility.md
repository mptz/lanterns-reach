# Checking a world at idle: one tree in depth, two trees for compatibility

Status: **for review, placed** (drafted 2026-12-21 at the owner's
request, while planning v0.2.23; owner, the same day: after v0.2.23,
within arc 3; a tree walk when idle, not a record of every install; split
into checks of one tree too costly to run as we go, and comparisons
between two trees). Placed as v0.2.24's first step, before reclamation,
so QSBR's changes are checked by it.

## Why

Verification asks exact equality only of each node's generated data, and
invariants and metrics of the rest (`sim/concurrency-model`, "Determinism
and verification"). Two gaps remain:

- **Within one run,** `Surveyor::validate` checks what is cheap enough to
  run as we go. What a world should satisfy across its levels of detail
  and between neighbours (seams, bounds, content against the surface) is
  checked nowhere, though it is where visible faults come from.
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

Too costly to run every frame; run at idle in tests, the terrain
baselines and on demand. Each check is a pass or a failure, or a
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
- **Content against the column's surface, both ways.** Invariant 7 has
  one half (a cube node wholly above its surface is air or water). The
  other: a node wholly below the column's low, less the margin, is solid;
  not, a finding (the toy generator has no caves; caves will make it a
  measurement). It tests the strata's assumption directly.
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

**From the data (regenerated at idle):** nodes keep no samples or Bricks,
so these regenerate the made nodes they check, through goal actors on the
worker as any request (from v0.2.23 the frame thread can't call the
Cartographer), all of them or a sample when the count makes it costly.
- **Seams.** Siblings share their boundary samples, so surface heights at
  shared points agree exactly between neighbours at one level; across a
  level step (2:1) within the margin. A disagreement is a visible crack,
  the most valuable check here.
- **Volume across levels:** a parent's coarse Brick is sampled at its own
  spacing, not downsampled, so it needn't equal its children; its solid
  fraction against theirs, within a tolerance, is measured by level: how
  faithful coarse terrain is to fine.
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

- **Part 1 catches** cracks at seams, nodes placed in the wrong stratum
  (and a margin too small), content contradicting the surface or the sea,
  coarse terrain drifting from fine, meshes outside their nodes.
- **Part 2 catches** a result installed into the wrong node or a reused
  id (as long as it is still there at idle); a stale or torn result from a
  race; an impure key cache; a SIMD path or compiler setting that changes
  output; a request whose data depends on the route it took.
- **Neither:** holes while filling in, timing, what is drawn, frame times;
  those stay with the invariants and metrics.
- **Against sampled regeneration** (`design/cartographer.md`, "Checks"),
  which tests purity inside one run under varied context: part 2 sees
  where data landed and costs no regeneration; part 1's data checks are a
  regeneration of their own, so they test purity too where they compare a
  node's regenerated data with its kept digest.

## Cost and risks

- **Part 2 and part 1's metadata checks: small,** about a day: the digest
  field, the walk, the writer, a Python comparer, the checks over the walk.
- **Part 1's data checks: more,** a few days: regeneration through goal
  actors at idle, the seam comparison along shared edges, the volume
  measure.
- **A finding may be legitimate design:** a request built by two routes
  may differ by design (a coarse Brick built for an inner sibling that
  didn't need it), so the rule compares only the parts both have, and any
  remaining route-dependence is a finding to settle, by making the routes
  agree or by keying the level of detail more finely.

## Placement

v0.2.24's first step (owner, 2026-12-21: after v0.2.23, within arc 3),
before reclamation. Part 2 and part 1's metadata checks first (two lockstep
runs, and lockstep against inline, on the baselines and the walk); part 1's
data checks after, since they need the worker that v0.2.23 brings. Then
every later step's configurations are checked the same way.
