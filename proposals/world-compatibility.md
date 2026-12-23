# Comparing two runs' terrain for compatibility

Status: **for review** (drafted 2026-12-21 at the owner's request, while
planning v0.2.23). Not a roadmap step yet; if taken, it fits v0.2.23's
acceptance criterion 3 and every later comparison between configurations.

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

Nothing else is compared: which nodes exist, their intent, what is drawn,
seen or wanted all follow what was seen and differ legitimately.

## The record

- **Written at install, not at the end:** nodes keep only metadata, and a
  walk evicts nodes it made, so each run records every node data it
  installs, as it installs it (behind a flag, as `--digest-terrain` is,
  never in play): the box, the level of detail (the request's
  `coarseBricks` and the node's rung), and a digest of each part of the
  data present (classification and the Cartographer's proof, surface
  bounds, the Brick, the grids). A box installed twice in one run with
  different data is already a conflict inside the run.
- **A header** naming what must match for the rule to apply: the seed, the
  generator version, the binary's build id and the SIMD level
  (`invariant/cartographer/same-machine-determinism`). Records with
  different headers are compared only for coverage.
- **The meshes too,** optionally: meshing a node reads only its data and
  the mesh inputs (`meshTerrainNode`, cells outside read as air), so a
  node's meshes are as pure as its data given the rules; their digest
  (`SurveyorDraw`'s mesh hashes) goes beside the data's, under a hash of
  the rules.
- **Size:** a few hashes per node, a few thousand nodes per scenario: tens
  of KiB. A run writes it with `--write-world FILE`; `tools/compare_worlds.py
  A B` prints the verdict (compatible, or each conflict with its box and
  part), the coverage, and exits non-zero on a conflict.

## What it closes and what it doesn't

- **Catches:** a result installed into the wrong node or a reused id; a
  stale or torn result from a race; a key cache or key provider that isn't
  pure; a SIMD path or a compiler setting that changes output; a request
  that yields different data by the route it took (a root's request
  against a re-mesh, a mask with or without a sibling's coarse Brick).
- **Doesn't:** holes, timing, what is drawn, frame times. Those stay with
  the invariants and metrics. Nor does it compare across machines, which
  the determinism rule doesn't promise.
- **Against sampled regeneration** (`design/cartographer.md`, "Checks"):
  that checks purity inside one run by regenerating a sample under varied
  context. This checks a whole run's installs against another run's, so
  it also sees where data landed, and it costs no regeneration. They
  complement each other; v0.2.23's "a sample of made nodes regenerated"
  check could be this instead.

## Cost and risks

- **Small:** a digest per installed node behind a flag (the mesh hashing
  already does this), a writer at the run's end, a Python comparer. Perhaps
  a day.
- **A conflict found by it may be legitimate design,** not a bug: if the
  same box at the same level can be produced by two routes that differ by
  design (a coarse Brick built for an inner sibling that didn't need it),
  the rule compares only the parts both runs have, and any remaining
  route-dependence becomes a finding to settle, either by making the
  routes agree or by keying the level of detail more finely.
- **Same machine only,** by the determinism rule; a Mac run against a
  Linux run can only be compared for coverage.

## Decision asked

Whether to build it, and where: as part of v0.2.23 (in place of the
sampled-regeneration check in criterion 3, and as the comparison for the
refactor check where digests don't repeat), or as its own small step
before it.
