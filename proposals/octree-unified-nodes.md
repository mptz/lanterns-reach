# Octree: octants as nodes (one containment model)

Status: proposal, for review. Nothing built. It follows from the octree
overhaul (`proposals/octree-overhaul.md`; history in
`attic/octree-overhaul-history.md`) and replaces the experiment knob
`terrain.splitReach`, which this makes unnecessary.

## The problem

The code models "a cube split into 8 cubes" twice.

- **The tree:** a node's children are a sibling set of 8 nodes. Child k covers
  octant k.
- **The view:** a node also has 8 *sub-cubes*, an array in `TerrainView`
  (`subCubes_`, `held_`), one per octant: fine and coarse meshes, a mesh state
  (None, Coarse, Fine, Probe), an item, and seen, timeout and locked state. The
  tree sees only an 8-bit `seenOctants` mask.

Sub-cube k of a node and its child k cover the same volume, and a sub-cube's
fine mesh is the child's stand-in: the child's own coarse cells are the size of
the parent's fine cells. The two models are joined by bridges (`seenOctants`,
`seenChild`, `swapWants`, the item-to-octant map) and doubled mechanisms (a
sub-cube probe and an unmade child's probe; held sub-cubes and held nodes).
The doubling has a cost beyond the code: a parent whose children aren't made
can't show its detail until it is split, and children get made in a band
(between a child's fine reach and its parent's split radius) where they show
only what the parent's fine octant already shows.

## The model

An octant is a node. Nothing else represents it.

- **A node has a stand-in:** a fine and a coarse mesh of its own volume,
  built from its parent's Brick together with the parent's other children's
  (the 16 meshes made at one meshing, as now). It has one item, a mesh state
  (None, Probe, Coarse, Fine), and the seen, timeout and locked state the
  sub-cubes have today.
- **A node is sampled** (made) when it gets its own Brick, at half its
  parent's cell size. Sampling a node meshes the stand-ins of its 8 children.
  This is the Cartographer request as now. "Made" today means the sampled
  node, and each stand-in is today's sub-cube of its parent.
- **A drawn node need not be a leaf.** Any node with an installed stand-in can
  be drawn, whether or not it is sampled, and whether or not it has children.
  The 8 children of a sampled node exist as nodes with their stand-ins.
- **The draw rule is per node.** A node's stand-in is drawn unless the node
  is *refined*: its own children's stand-ins are installed and cover it. A
  parent's stand-in stays until its children's replace it, per node, so the
  swap is per octant. A parent's held meshes stay off the GPU for retreat, as
  now.
- **A sample names a node.** A seen sample on a stand-in marks that node seen.
  A probe is a node's mesh state, so the upgrade probe and the sub-cube probe
  are one thing. Requesting a child is requesting that node's sampling.
- **A uniform node** (certain water, air) has no stand-in meshes; certain water
  draws one box of its size, as the water box does now.

### What goes away

`subCubes_` as an array per node, `itemOctant_`, `seenOctants` and
`reportSeen`, `seenChild` and `swapWants`, the separate upgrade probes
(`probes_` for unmade children, `addProbes`), and the whole-node "held" notion
at the tree level (a node's stand-in is held until its children's cover it).
The Terrain flags change meaning: `classified` and `meshed` today are about the
sampled node. A stand-in has its own `standIn` state, and "sampled" is the data.

## The plan: fewer distinct radii

Today the plan has four band radii (`realBlocks` 256, `rung2` 512, `handover`
1,024, `rung8` 2,048), a split radius per node size read from them, a fine
reach (`fineReach` × r / 2 of the node's own band), their hysteresis, and a
sub-cube hysteresis. They are one number in disguise. A fine mesh of cell size
c is shown out to √2 × (band radius) / 2, which is 181 × c for every band
(181, 362, 724, 1,448 for cells 1, 2, 4, 8). The band radii are 256 × 2ⁿ, a
geometric series.

With octants as nodes the rule is one ratio, q (181 at the defaults): a node's
stand-in is the drawn representation while its nearest distance d satisfies
q × (its cell size / 2) < d ≤ q × (its cell size), the fine mesh's range, and
the node is refined into its children when d falls below the lower bound
(plus a lead, so the children are sampled before they are needed). The
parameters left are:

- **q**, the distance in cells at which a fine mesh stops being fine (angular
  density). The 2D's level rule is the same kind of number (`levelK` 128, then
  d / 64√2 past the handover); whether the two should share one is a separate
  question, not proposed here.
- **The lead**, a separate setting from the hysteresis, set from the
  request-to-made wait (`terrain.request_to_made_us`, split by source).
- **The hysteresis**, to stop flapping.
- **R3**, the outer reach of the 3D (2,048 today), and the eager chunks (3×3×3,
  always fine).

`realBlocks` today means the Full rung's radius, not editable real blocks;
real blocks are the eager chunks. If an edit radius is wanted it is its own
setting. `handover` keeps its 2D-side meanings (where the 2D's level rule
changes, the cap spacing, the sweep's reach) and leaves the 3D plan. The
`rungs` scenario option would become q and R3.

The Surveyor marks, per node, whether it wants its stand-in drawn, wants it
refined (its children wanted), or doesn't want it (retiring). It never needs
the children to be sampled: it knows a refined node's children are nodes that
may not be made, drawn from their parent's stand-ins until a seen sample
requests them. The sweep and the signals request sampling as now.

## What it does to behaviour

- **Sampling is requested later**, when a node's detail is wanted (q plus the
  lead), not when it is seen anywhere in its band. The measurement with
  `splitReach` (octree-overhaul's open question) gave the size: at 0.795, 10
  to 20% fewer chunks made standing, 7 to 30% fewer 3D items drawn, the GPU's
  total unchanged to 0.25 ms lower, and the picture looked right to the
  owner. This proposal makes that choice the rule, not a knob.
- **No black probe for an unmade child** when the parent has a stand-in for it.
  Probes remain for nodes with no parent stand-in (the sweep's nodes, the
  frontier).
- **The swap per octant** replaces the swap per node, with no new
  rules in the draw code.

## Costs and risks

- **Node count.** Every sampled node has 8 child nodes at once, whether or not
  the plan split it. A node is small (a few hundred bytes), and today an unmade
  child exists as a node after every split anyway.
- **Seams** between a parent's stand-in beside a child's stand-ins (different
  cell sizes). The same case as coarse beside fine sub-cubes now; the caps
  already handle it inside a node; across nodes the band edges already show the
  behaviour. To check.
- **The outer edge.** The outermost stand-ins today are the 512 nodes' coarse
  meshes (16-unit cells) out to 2,048. Roots (1,024) are not sampled. Either
  roots become sampled nodes at 16-unit cells, or the outermost level keeps its
  coarse stand-ins as the drawn representation. Decide at that stage.
- **Coarsening.** A fine stand-in goes back to coarse by timeout, to bound
  quads and memory. In the new model a node's coarse stand-in equals its
  parent's fine stand-in (cell size 2c over the same volume). Whether to keep
  per-node coarse meshes (as now) or fall back to the parent's, by merging a
  whole sibling set, is an open choice; keep them first.
- **Edits.** Remaking a node must discard its ancestors' held meshes, as
  already planned; stand-ins make the dependency explicit (a Brick edit
  invalidates its children's stand-ins).
- **Tests.** The states tests (`terrain_states`, cases 6, 20, 22, 24 to 29),
  invariants 1, 9, 14, 15 and 17, and `testSeaDive`'s water box all assume the
  current meaning of meshed and drawn. The design doc's tables are rewritten
  first, as v0.2.16 b did.
- **Not changing:** the 2D quadtree, the Cartographer's requests, the mesher,
  the seen-sample machinery, the stencil, the draw lists.

## Stages

Each stage keeps behaviour except the last, and each is tested and measured
before the next. Before the first: a baseline of the matrix and its captures
(as in the splitReach measurement).

1. **Identity.** Create the 8 child nodes of every sampled node, and key the
   sub-cube state by the child's node id. Remove the `seenOctants` mask and the
   item-to-octant map. No behaviour change: the captures match exactly.
2. **One probe.** Merge the sub-cube probe and the unmade-child probe, and
   drop `seenChild` and `swapWants`.
3. **The draw rule per node.** The swap per octant, with the held state moved
   from the node to its stand-in.
4. **The plan by one ratio.** Replace the band radii, split radii, fine reach
   and `splitReach` with q, the lead and R3, with defaults that reproduce
   today's fine reaches. Then compare against the baseline: chunks made, 3D
   items, GPU time and the captures.
5. **Decide:** the outer edge, and per-node coarse meshes.

Then update `design/terrain-states.md` and `octree-overhaul.md`.

## Open questions

- The lead and the hysteresis: how large, and whether the lead scales with speed.
- Whether q should be shared with the 2D's level rule.
- Roots as sampled nodes, or the outermost level at coarse.
- Per-node coarse meshes, or merging a sibling set.
- Whether an edit radius is wanted, and what it is called.
