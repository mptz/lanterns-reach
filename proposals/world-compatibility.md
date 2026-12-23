# Comparing two runs' terrain for compatibility

Status: **for review, placed** (drafted 2026-12-21 at the owner's
request, while planning v0.2.23; owner, the same day: after v0.2.23,
within arc 3, and a tree walk when idle, not a record of every install).
Placed as v0.2.24's first step, before reclamation, so QSBR's changes are
checked by it.

## Why

Verification now asks exact equality only of each node's generated data,
and invariants and metrics of the rest (`sim/concurrency-model`,
"Determinism and verification"). Between those two sits a gap: two runs
(inline and lockstep, lockstep and N workers, two random orders) end with
different trees, so their digests can't be compared, and nothing says
whether they built *the same world* at different detail or *different
worlds*. The metrics can't see a wrong install that looks plausible: data
for one box sitting in another node, a stale result in a reused id, a race
in a key cache.

## The idea

A node's generated data is a pure function of its request: dimension, box
and level of detail (`invariant/cartographer/pure-function`; regenerating
a node and refining one are the same request). So two runs of the same
world, on the same machine and binary, must agree on every node both made,
and may differ only in which nodes they made. That is the compatibility
rule:

- **Same box, same level of detail, in both runs: the data must be equal.**
  Different data is a **conflict**.
- **A node in one run only: a difference of detail,** compatible, and
  reported as coverage (nodes by size only in A, only in B, in both).
- **A proven claim against detail:** a node the Cartographer returned as
  proven uniform (air, water or solid at full detail, `NodeData::certain`)
  in one run, and a made descendant of it in the other, must agree: the
  descendant uniform with the same content. Otherwise a conflict. (The
  tree's own certification from recorded surface extremes depends on what
  was made before, so it is reported, as a warning, not compared.)

**Bounds across levels.** Every made node keeps its surface's range over
its footprint (`SurfaceBounds`: low and high as its level sampled them,
exact at spacing 1), and that is pure data too, so it can be checked
between a node and its made descendants, in the two runs' trees merged
(a box's data being equal in both where both have it):

- **An exact parent** (spacing 1): every descendant's range lies within
  it, with no room; outside it is a conflict.
- **A sampled parent:** a finer level sees peaks and troughs between the
  parent's samples, so a descendant may reach past the parent's range by
  a margin in the parent's sample spacings. The margin is the one the
  strata already rely on (`Terrain::kStratumPadSpacings`, 3 spacings: the
  undersampling measured reached 2.6; v0.2.15 i ruled out bounds from the
  generator's formulas). Past the margin, it is reported as a finding with
  its size in spacings: either the margin is too small, and the strata
  misplace nodes by the same error, or the data is wrong. Within it, the
  overshoots' distribution (in spacings, by level) is reported, so the
  margin is measured on every comparison rather than once.
- **Column nodes against cube nodes:** the same check between a column
  node's range and the cube nodes over its footprint (invariant 7's
  "nothing solid above the surface" with the margin), where the 3D's
  bounds come from the 2D's surface.

This part needs only one run: it is a check of a world's consistency
across its levels of detail, and two runs' trees merged make the same
check over more nodes.

Nothing else is compared: which nodes exist, their intent, what is drawn,
seen or wanted all follow what was seen and differ legitimately.

## The record: a walk of the trees when idle

- **What the question is:** did these two runs build compatible worlds?
  So the record is the trees as they stand once the run is idle (nothing
  in flight, nothing left to make), walked in box order, not a history:
  what a run made and evicted on the way isn't part of its world.
- **What the walk reads:** nodes keep only metadata between turns, not
  their data, so each made node keeps one more field, a digest of the data
  it was installed from (set at install, behind the same flag as
  `--digest-terrain`, never in play; 8 bytes a node). The digest covers
  each part of the data present: classification and the Cartographer's
  proof, surface bounds, the Brick, the grids, with the level of detail
  (the request's `coarseBricks` and the node's rung) as part of the key.
  The walk regenerates nothing.
- **Validated first:** the walk runs right after a full invariant check
  (`Surveyor::validate`: the trees, the indexes, the Surveyor's state and
  the draw's), so a record is only ever of a valid world. A failed check
  is written into the header with its lines, the run exits non-zero, and
  the comparer refuses the record: compatibility between invalid worlds
  means nothing.
- **Written:** `--write-world FILE` at the run's end, after waiting for the
  terrain to be whole as `--goal-order` runs do: a header naming what must
  match for the rule to apply (the seed, the generator version, the
  binary's build id, the SIMD level:
  `invariant/cartographer/same-machine-determinism`), then one line a made
  node (box, level of detail, digest, the Cartographer's proven content if
  any). Records with different headers are compared only for coverage.
- **The meshes too,** optionally: meshing a node reads only its data and
  the mesh inputs (`meshTerrainNode`, cells outside read as air), so a
  node's meshes are as pure as its data given the rules; their digest
  (`SurveyorDraw`'s mesh hashes, already per node) goes beside the data's,
  under a hash of the rules.
- **Size and the comparer:** a line per made node, a few thousand per
  scenario: tens of KiB. `tools/compare_worlds.py A B` prints the verdict
  (compatible, or each conflict with its box and part), the coverage, and
  exits non-zero on a conflict.

## What it closes and what it doesn't

- **Catches:** a result installed into the wrong node or a reused id, as
  long as it is still there when the run goes idle; a stale or torn result
  from a race; a key cache or key provider that isn't
  pure; a SIMD path or a compiler setting that changes output; a request
  that yields different data by the route it took (a root's request
  against a re-mesh, a mask with or without a sibling's coarse Brick).
- **Doesn't:** holes, timing, what is drawn, frame times. Those stay with
  the invariants and metrics. Nor does it compare across machines, which
  the determinism rule doesn't promise.
- **Against sampled regeneration** (`design/cartographer.md`, "Checks"):
  that checks purity inside one run by regenerating a sample under varied
  context. This checks a whole idle world against another run's, so it
  also sees where data landed, and it costs no regeneration. They
  complement each other.

## Cost and risks

- **Small:** a digest field per node set at install behind a flag (the
  mesh hashing already does the same in the draw), the walk and writer at
  the run's end, a Python comparer. Perhaps a day.
- **A conflict found by it may be legitimate design,** not a bug: if the
  same box at the same level can be produced by two routes that differ by
  design (a coarse Brick built for an inner sibling that didn't need it),
  the rule compares only the parts both runs have, and any remaining
  route-dependence becomes a finding to settle, either by making the
  routes agree or by keying the level of detail more finely.
- **Same machine only,** by the determinism rule; a Mac run against a
  Linux run can only be compared for coverage.

## Placement

v0.2.24's first step (owner, 2026-12-21: after v0.2.23, within arc 3),
before reclamation: two lockstep runs, and a lockstep run against an
inline one, compared at idle on the baselines and the walk, then every
later step's configurations compared the same way.
