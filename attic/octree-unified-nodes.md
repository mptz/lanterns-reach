# Octree: octants as nodes (one containment model)

Status: closed (2026-12-17): built in stages 1 to 4, stage 5 decided. The design
is in `design/terrain-states.md` and its open questions in
`proposals/octree-overhaul.md`; this records how it got there. It follows from the octree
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
fine mesh is the child's mesh before the child has data of its own: the child's
own coarse cells are the size of the parent's fine cells. The two models are
joined by bridges (`seenOctants`, `seenChild`, `swapWants`, the item-to-octant
map) and doubled mechanisms (a sub-cube probe and an unmade child's probe; held
sub-cubes and held nodes). The doubling has a cost beyond the code: a parent
whose children aren't made can't show its detail until it is split, and children
get made in a band (between a child's fine reach and its parent's split radius)
where they show only what the parent's fine octant already shows.

## The model

An octant is a node. Nothing else represents it. (Terms: a node's *mesh* is what
it draws, and its *data* is its own Brick. A node's mesh is built from its
*parent's* data until the node is sampled and has data of its own.)

- **A node has a mesh:** a fine and a coarse mesh of its own volume, built from
  its parent's Brick together with the parent's other children's (the 16 meshes
  made at one meshing, as now). It has one item, a mesh state (None, Probe,
  Coarse, Fine), and the seen, timeout and locked state the sub-cubes have today.
- **A node is sampled** (made) when it gets its own data, at half its parent's
  cell size. Sampling a node meshes its 8 children. This is the Cartographer
  request as now. "Made" today means the sampled node, and each child's mesh is
  today's sub-cube of its parent.
- **A drawn node need not be a leaf.** Any node with an installed mesh can be
  drawn, whether or not it is sampled, and whether or not it has children. The
  8 children of a sampled node exist as nodes with their meshes.
- **The draw rule is per node.** A node's mesh is drawn unless the node is
  *refined*: its own children's meshes are installed and cover it. A parent's
  mesh stays until its children's replace it, per node, so the swap is per
  octant. A parent's held meshes stay off the GPU for retreat, as now.
- **A sample names a node.** A seen sample on a node's mesh marks that node
  seen. A probe is a node's mesh state, so the upgrade probe and the sub-cube
  probe are one thing. Requesting a child is requesting that node's sampling.
- **A uniform node** (certain water, air) has no meshes; certain water draws one
  box of its size, as the water box does now.

### What goes away

`subCubes_` as an array per node, `itemOctant_`, `seenOctants` and
`reportSeen`, `seenChild` and `swapWants`, the separate upgrade probes
(`probes_` for unmade children, `addProbes`), and the whole-node "held" notion
at the tree level (a node's mesh is held until its children's cover it). The
Terrain flags change meaning: `classified` and `meshed` today are about the
sampled node. The node's mesh gets its own state (`meshed`), and "sampled" is the
data (`classified`).

## The plan: fewer distinct radii

Today the plan has four band radii (`realBlocks` 256, `rung2` 512, `handover`
1,024, `rung8` 2,048), a split radius per node size read from them, a fine
reach (`fineReach` × r / 2 of the node's own band), their hysteresis, and a
sub-cube hysteresis. They are one number in disguise: the band radii are
R × 2ⁿ for R = 256, and a fine mesh of cell size c is shown out to
`fineReach` × (R × c) / 2, which is R × c / √2 at the default `fineReach` of √2,
so 181, 362, 724 and 1,448 for cells 1, 2, 4 and 8.

With octants as nodes the plan has one input, **R** (256, the outer radius of
the finest cell size), and the design's fixed √2 (`fineReach`, the midpoint of a
band in on-screen size, still a quality knob from 1 to 2). A node's mesh is
the drawn representation while its nearest distance d lies in the range of its
fine mesh, (R × c / √2 / 2, R × c / √2]; and the node is refined into its
children when d falls below the lower bound. The parameters left are:

- **R**, 256 at the defaults. The 2D's level rule is the same kind of number
  (`levelK` 128, then d / 64√2 past the handover); whether the two should share
  one is a separate question, not proposed here.
- **The hysteresis**, to stop flapping at the boundary.
- **The lead**, a prefetch distance, so a node's own data is requested before the
  viewer reaches the distance where its detail is wanted. It exists because
  the request takes time (the sample, the queue, the meshing and the install),
  during which the viewer moves; without it the detail arrives late, which shows
  only as coarseness. Not the same as hysteresis. Set as the distance the
  player can move in a fixed time: `leadSeconds` (200 ms to start) × the
  movement mode's top speed, a constant per mode, not the measured velocity and
  not directional. At today's free-fly 4 units a second that is 0.8 units, so
  it matters once sprinting and flight arrive (arc 4). Check 200 ms against the
  request-to-made wait for signal requests, which can be longer: a request is
  20 to 180 ms of frame thread, one at a time.
- **R3**, the outer reach of the 3D (2,048 today), and the eager chunks (3×3×3,
  always fine).

`realBlocks` today names the Full band's radius; it isn't an editable region (the
eager chunks are the only always-fine nodes). `handover` keeps its 2D-side
meanings (where the 2D's level rule changes, the cap spacing, the sweep's reach)
and leaves the 3D plan. The `rungs` scenario option would become R and R3.

The Surveyor marks, per node, whether it wants its mesh drawn, wants it
refined (its children wanted), or doesn't want it (retiring). It never needs
the children to be sampled: it knows a refined node's children are nodes that
may not be made, drawn from their parent's mesh until a seen sample
requests them. The sweep and the signals request sampling as now.

## What it does to behaviour

- **Sampling is requested later**, when a node's detail is wanted (its fine
  range, plus the lead), not when it is seen anywhere in its band. The measurement with
  `splitReach` (octree-overhaul's open question) gave the size: at 0.795, 10
  to 20% fewer chunks made standing, 7 to 30% fewer 3D items drawn, the GPU's
  total unchanged to 0.25 ms lower, and the picture looked right to the
  owner (that setting included a 12.5% lead). This proposal makes the rule
  part of the model, not a knob.
- **No black probe for an unmade child** when the parent has a mesh for it.
  Probes remain for nodes with no parent mesh (the sweep's nodes, the
  frontier).
- **The swap per octant** replaces the swap per node, with no new
  rules in the draw code.

## Costs and risks

- **Node count.** Every sampled node has 8 child nodes at once, whether or not
  the plan split it. A node is small (a few hundred bytes), and today an unmade
  child exists as a node after every split anyway.
- **Seams** between a parent's mesh beside a child's meshes (different
  cell sizes). The same case as coarse beside fine sub-cubes now; the caps
  already handle it inside a node; across nodes the band edges already show the
  behaviour. To check.
- **The outer edge.** Decided: the roots (1,024) are sampled nodes, so the
  outermost drawn meshes are the 512 octants' fine meshes at 16-unit cells (today
  the 512 nodes' coarse meshes). The Cartographer needs a rung at 16-unit cells
  (today's detail enum stops at `Coarse8`); to check that its requests support
  it.
- **Coarsening.** A fine mesh goes back to coarse by timeout, to bound
  quads and memory. In the new model a node's coarse mesh equals its
  parent's fine mesh (cell size 2c over the same volume). Whether to keep
  per-node coarse meshes (as now) or fall back to the parent's, by merging a
  whole sibling set, is an open choice; keep them first.
- **Tests.** The states tests (`terrain_states`, cases 6, 20, 22, 24 to 29),
  invariants 1, 9, 14, 15 and 17, and `testSeaDive`'s water box all assume the
  current meaning of meshed and drawn. The design doc's tables are rewritten
  first, as v0.2.16 b did.
- **Not changing:** the 2D quadtree, the Cartographer's requests, the mesher,
  the seen-sample machinery, the stencil, the draw lists.

## Stages

Each stage keeps behaviour except the last, and each is tested and measured
before the next. Before the first: a baseline, from `tools/terrain_baseline.sh`:
five scenarios (`scenarios/terrain/baseline/`: three standing views, the
ocean horizon and the underground one) run to 1,200 frames on one machine,
captured and their telemetry dumped. The captures repeat exactly run to run
(checked twice), so `tools/compare_captures.sh` says what a change moved; the
chunks made by each source vary by a few (the sweep's credit runs on the clock)
and are summarized, not compared. The stage 0 baseline is kept outside the
repo (`/tmp/baseline-stage0`, at the commit before stage 1).

1. **Identity.** Built. Octant nodes, kept beside the tree: a meshed cube
   node's 8 octants are real nodes (`Terrain::octantsOf`, made when its sub-cubes
   are, freed with it), in a side map and in no sibling set, so no walk of the
   tree sees them (the plan's `children` are unchanged; the chunk's octants are
   32-unit nodes, below the tree's minimum, and only they exist there). The
   view keys its sub-cube state (`subCubes_`, `held_`) by octant node; the
   `seenOctants` mask is each octant node's `seen` flag, and `itemOctant_` is
   gone (an item's octant is found among its node's 8). `nodes_` became a
   deque, so a node's address holds when octants are made during a build.
   The five baseline captures are identical to stage 0; both suites pass.
   The octant nodes became the plan's children in stage 2.
2. **Adoption.** Built. A split node's children are its octant nodes: when the
   plan splits a meshed node, `addChildren` takes its octant nodes as the
   children (fresh but for their identity and `seen`); when the plan splits a
   node that is meshed later, `octantsOf` flags the existing children as its
   octants. A merge puts an octant child back to a bare octant node (evicted and
   reset, `Terrain::unadopt`), not freed; a child that was never an octant is
   freed as before. `liveNodes()` still counts only planned nodes. `seenChild`
   is now the child's own `seen` flag, with no index search (the mask is gone);
   `swapWants` stays as a one-line wrapper. Invariant 18: a split node that has
   octant nodes has them as its children. The baseline captures are identical
   and both suites pass.
3. **The draw rule per octant (3a), and one probe (3b).**
   - **3a, built.** The swap per octant: a held node (an upgrade) shows its mesh
     only for the octants whose child doesn't yet cover its octant by drawing,
     and a child that does is shown, so children replace the held node one by one
     instead of together. `cover3` returns both `all` (covered, or left to the
     visibility feedback, as the swap counts it) and `real` (covered by drawing
     or by having nothing to draw); a child left to the feedback has nothing
     drawn, so only `real` hides the held mesh. The held node's items are still
     dropped together once every child covers (as before), so the drop, the held
     sub-cubes and the probes are unchanged. `testStatesSwapPerOctant`: of 31
     steps of an upgrade built a child at a time, 7 had some of the held node's
     items on and some off, with no ground point drawn by nobody (it fails
     without the change). Four of the five baseline captures are identical to
     stage 0 and one standing view differs in 457 pixels (a block 45 × 10 pixels,
     at frame 1,200, 98 sub-cube probes against 100 and 183,652 3D quads against
     183,978): a different end state from different transitions, not a hole.
   - **3b, built: the probes keyed by the node they stand for.** Since stage 1
     the sub-cube state is keyed by octant node, and since stage 2 an octant node
     is the child, so the re-keying of items planned as a first step was not
     needed. An upgrade's probe for unmade child k is now the held sub-cube of
     octant node k (`SubCube::probeItem`, with `probeSeen`), not a record of its
     own; a made node's probe is a sub-cube's Probe state, as before; only the
     frontier probe, which no held mesh stands behind, keeps a record
     (`frontierProbes_`). One draw path (every probe item in `probeChild_` is
     drawn while it stands), one retirement rule (`sweepProbes`, over frontier
     probes and held octants alike: the node gone, not wanted, re-parented, or
     made and installed), and a held mesh that leaves (reinstalled, meshed anew,
     evicted) takes its octants' probes with it. Invariant 17 is two checks, one
     a kind. The five captures are identical to stage 4's, the probe counts too
     (standing, seen and sub-cube probes), and both suites pass.
4. **The plan by one input.**
   - **4a, built: splitting where the children's detail is wanted.** A
     draw-size node (128 to 512) splits within its children's fine reach,
     `fineReach` / 2 of its size's radius, times (1 + `splitLead`), never past its
     own radius; the roots keep their whole radius. `splitLead` (12.5%, the
     setting looked at with `splitReach` 0.795; `terrain.splitLead`) replaces the
     `splitReach` knob, as a placeholder for the distance moved in a fixed time at
     the movement mode's top speed. At the five baseline views against stage 0:
     chunks made 146 → 128, 134 → 122, 166 → 144, 172 → 159, 102 → 96; 3D items
     drawn 180 → 132, 206 → 198, 295 → 213, 317 → 259, 414 → 374; 3D quads down
     except at far-field (+1%). The states tests keep the old radii
     (`stateRules`: `fineReach` 2, so the fraction is 1), and `testRungs` checks
     the new split radius. The fraction is capped at 1. With `fineReach` 2 and a
     lead the states tests broke invariant 17, which exposed an older bug (it
     happened at stage 1 too): a frontier probe's leaf that the plan split kept
     its `probeWanted` flag (`markFrontierProbes` only visited leaves) and its
     probe. Fixed: the flag is cleared on a split node and `syncFrontierProbes`
     retires a split node's probe; `testFrontierProbes` splits a flagged leaf
     and checks both (it fails without the fix), and the states tests pass
     uncapped. The stage 4 baseline is `/tmp/baseline-stage4`;
     two runs of it are identical but for ground-3d (343 pixels).
   - **4c, built: roots drawn whole.** A cube root (1,024) takes the split rule
     too, and unsplit it is a draw node, `Detail::Coarse16`, meshed from the Brick
     it is sampled at (16-unit cells; `makeRoot` asks for it), its band 2 × `rung8`
     so its sub-cubes are fine (16-unit) out to the 3D's edge. Its octants are then
     the 512 nodes' meshes until those are wanted, the same as any unsplit node's
     (with 4a, an unsplit node already stands for children not yet wanted). At
     the five views against the stage 4 baseline: chunks made within 3, 3D items
     drawn 132 → 124 and 213 → 190 at two views, the rest within 2; two captures
     identical, one with 23 pixels within 5/255, two with 2,215 and 6,225 pixels
     (the same terrain drawn by other nodes, no hole). Under `--check-seen`'s
     count, one and two roots were drawn whole at mountains and ground-3d, and the
     512 nodes made there were 11 and 6. The reduction is small: in these views the
     outer band was mostly not made as 3D before either (the 2D showed there).
   - **4b, built: the radii from one input.** `realBlocks`, `rung2` and `rung8`
     are gone: `SurveyorRules::rungRadius` (256) gives every band,
     `rungBand(c)` = `rungRadius` × 2^c for cell sizes 1 to 16, and the plan, the
     fine reach and the 2D's spacing inside the handover read it. `handover` stays
     on its own (the 2D's level rule and cap, the sweep's and frontier probes'
     reach) and `reach3D` (2,048) is the 3D's reach, the cube roots wanted. The
     scenario keys are `terrain.rungRadius`, `handover` and `reach3D` (replacing
     `terrain.rungs`); F3's Terrain tab has the three. At the defaults nothing
     changes. Tests that shrank the 1-unit band alone (`realBlocks` 96 or 200)
     now shrink every band (`rungRadius` 96), or, the states and upgrade cases,
     which were placed in the default bands, keep the default.
5. **Decided: per-node coarse meshes stay.** A node's coarse mesh could be its
   parent's fine mesh over the same volume, at the same cell size, already held
   for retreat; falling back to it would make a node go coarse as a whole (its
   sibling set merging back). Measured (Release, HD 620; the five baseline views
   and the three matrix walks, one run each): 43 to 67% of node-refreshes standing
   found a node with some sub-cubes coarse and some fine (44 to 48% in two walks,
   14% at far-field's), a third to a half of them with one locked coarse by the
   fine reach. So a node often wants both, and the per-sub-cube granularity is
   kept. The same runs found the coarse mesh 58 to 65% of all 3D meshing time
   (218 to 399 ms a run, against 98 to 183 for the fine mesh): building the coarse
   Brick from the downsampled cells 116 to 133 ms and meshing it 184 to 206 ms,
   caps and split 15 to 19. That is a meshing cost to reduce, not a reason to drop
   the meshes. The lead stays 12.5% (`splitLead`) until it becomes a distance in
   time at the movement mode's top speed.

   **The coarse meshing reduced** (2026-12-17, the same output). The coarse
   cells are the low 32³ of a 64³ array, the rest air, and every step after the
   downsample ran over all 64³. Now: `buildBrick` finds the palette by a table
   and writes the indices in one pass, and reads the corner alone
   (`buildBrick(cells, 32)`, the same Brick: 82 to 133 → 22 to 32 ms a run); the
   bitmask mesher takes an extent and reads and scans the corner alone for the
   opaque and cutout faces (`bitmaskMeshPalette(…, 32)`, the same quads: 35 to
   56 → 18 to 27 ms); and the coarse normals read the coarse occupancy over the
   corner alone and, for a block clear of the Brick's edges, sum its 8 fine
   gradients as one difference of summed box counts (integer, one division an
   axis), and an edge block whose whole reach is filled (a buried node's drawn
   wall) has no slope at all, found by one box query (121 to 149 → 53 to 76 ms a
   run; a code in about 2,000 to 3,000 differs by rounding). `testMeshExtent` checks the meshes and Bricks the same from the
   corner (37 coarse meshes, real terrain and water); `testSeamNormals` the
   block sums against the block code. The five captures are unchanged. Left:
   the other blocks at the Brick's edges (half to two thirds of the exposed
   coarse cells were edge blocks) keep the 8 clamped gradients. The corner's far side now counts as filled, as the
   Brick's edge does, so a boundary wall has no slope normal on all six sides (it
   lit the three far sides' walls only, from the air past the corner): about a
   quarter of the edge blocks' remaining cost (6 to 13 ms a run); 645 pixels
   change at far-field, 7 at mountains and underground. The rest, real surface
   near a node's edge (18 to 28 ms a run), needs a halo of neighbour cells for
   `slope::Field`, from a Cartographer apron one sample deeper (3): not built. A whole-Brick table of the 2×2×2 sums, and keeping them as computed, were
   tried and measured no faster.

The design is written up in `design/terrain-states.md`; `octree-overhaul.md`
points here.

## Open questions

- The hysteresis, and whether 200 ms is the right lead (against the signal requests' wait).
- Whether R should be shared with the 2D's level rule.
