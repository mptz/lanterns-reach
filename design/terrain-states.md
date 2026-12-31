# world/terrain-states — The trees' states, invariants, transitions and draw rule

Three parts work on the quadtree (column nodes, the 2D) and the octree (cube
nodes, the 3D): `Terrain` holds the trees, the `Surveyor` decides what should
exist at what detail, and its draw (`SurveyorDraw`, the Surveyor's own part
since attic/surveyor-overhaul.md stage 5a) holds the meshes and decides what
is drawn; the GPU side only applies what it publishes. Their overlap, the 2D and the 3D's especially, has been a main source of
bugs. This file is the model the three share, so states,
transitions and the draw rule can be checked one by one.

**Status:** the state model of the world's spatial trees, whose purpose and
design are in `design/world-trees.md`. Built through v0.2.16. How each piece
works, and the numbers it uses, are in the code's comments; how the model came
to be is in `attic/terrain-states-history.md` and the overhaul's record in
`attic/`.

## Owners

The work will become multithreaded, so no field has two writers.
- **The Surveyor** owns each tree's shape and intent: it creates and removes
  the subdivisions and sets each node's detail.
- **A node's maker** owns its generated state: what calls the Cartographer for
  it writes the result into it (today the build; later the actors the Surveyor
  installs on nodes).
- **The view** owns the meshes and reports what happens to them: installed,
  drawn, and which parts of a 3D node were seen.

Anything else that would change a field asks its owner: a release goes to the
Surveyor (it changes shape), a request for a node to the maker's queue. The
draw pass only reads. An invariant that spans two owners' fields is checked
where they hand over.

**Names:** "request" is for what is asynchronous, answered later; a call that
does the work at once is a `make`. Where requests need telling apart, the name
says what is asked (`requestMake`, `requestMesh`). A flag names a status, a
transition an action. "Seen" means a sampled pixel showed it.

## The state of a node

A node's state is its **shape** (its parent, and its children if split), the
Surveyor's **intent**, and a few **flags**.

- **Intent:**
  - **detail:** the rung it is drawn at (Full, or 2-, 4-, 8- or 16-unit cells;
    16 is a cube root drawn whole), or None: not wanted, retiring, to be
    released.
  - **eager:** a priority, make it first. Today only the chunks around the
    viewpoint are eager.
  - **always fine:** its sub-cubes are drawn fine at once, never coarse first
    and never waiting to be seen. Kept apart from eager:
    eager is a scheduling priority, this a desired detail.
- **Flags:**
  - **classified:** its content (Mixed, Air, Water or Solid, as its own samples
    show at its level) and the surface's range over its footprint are known. A
    content is not a certainty: an Air node may still hold ground its samples
    missed.
  - **proven:** its content holds at full detail too, so nothing under it need
    be generated.
  - **meshed:** the view holds meshes for its current data.
  - **installed:** the renderer has a mesh for each of its items.
  - **drawn:** the view draws it.
  - Later, for its Brick: **kept** (held so it needn't be regenerated, memory
    against time) and **edited** (it can't be regenerated, so it is always
    kept, and saved).
- **Derived:**
  - **uniform:** classified, its content not Mixed; **certain:** uniform and
    proven.
  - a **draw node:** a cube node not split further at the size its rung draws
    as one mesh: a chunk (64) with 1-unit cells, 128 with 2, 256 with 4, 512
    with 8, a cube root (1,024) with 16. There is one octree: the same 512 node
    is split when the viewer is near and a draw node when far.
  - an **octant node:** each of a meshed cube node's 8 octants is a node of its
    own. A split node's octant nodes are its children; an unsplit node's live
    beside the tree, unseen by the plan. A sub-cube's state belongs to its
    octant node.
  - a **water box:** an unsplit cube node of uniform water at Full, drawn as a
    box of water.
  - **held:** drawn while its intent says it is being replaced (split, its
    children not yet drawn; or merged or retiring, its replacement not yet
    drawn).

## Sub-cubes

A 3D draw node is drawn as its 8 octants, its **sub-cubes**, each with two
meshes made together: **fine**, at the node's cell size, and **coarse**, at
twice it. A sub-cube shows one at a time, or a **probe** (a box standing in for
a mesh until a sample lands on it), under one item. Each node keeps its own
coarse mesh, though its parent's fine one covers the same ground: a node often wants both, some sub-cubes coarse and
some fine.

**Seen** is the tree's record, per octant node, of what samples showed: the
input for refining only what is seen and for which children an upgrade waits
for. What was seen stays seen while the node's data lasts: through a hold, a
retreat and a merge, and an octant counts as seen if any part of the child
covering it was. Moving back toward terrain just seen then makes it again
rather than standing probes over it.

- **Coarse first:** a node's sub-cubes install coarse (an always fine node's
  fine); a sample on a coarse sub-cube switches it to fine. A switch is a new
  version of the same item, the old mesh drawn until the new one installs, so a
  switch never hides the node.
- **Coarsening** (memory, and a lid on quads): a sub-cube is
  fine while it was seen recently and lies within its band's fine reach; the
  rest go coarse. "Recently" is a timeout that grows when a sub-cube is seen
  again soon after going coarse, so terrain looked at on and off stops
  switching. Past the fine reach a sub-cube is coarse whether seen or not, with
  hysteresis.
- **Splitting:** a node splits where its children's fine detail would be
  wanted, with a lead for the time a child takes to make (`design/world-trees.md`).
  Until a child is made, the unsplit node draws its octant.
- **Downsampling** (point sampling, for natural terrain):
  each 2×2×2 block takes its minimum corner's kind, as a Brick's cell takes the
  sample at its minimum corner, so the coarse mesh nearly matches the next
  band's own and keeps the average height. A solid block's material is its
  column's top one, so a top keeps its grass. "Solid if any cell is" stood the
  surface up to 2 fine cells high on slopes, the visible step from fine to
  coarse. Thin features may vanish or stay by their alignment; player builds may
  need another rule once terrain is editable.
- **Seams** (isotropic): between a coarse and a fine
  sub-cube, across an octant plane of any orientation, each mesh carries the
  caps that fill the cracks beside the other kind, buried in solid beside its
  own. Node boundaries need none: outside a node reads as air, so their faces
  are drawn.
- **Seam lighting:** slope normals for both meshes and the caps come from
  worldgen's per-cell normals (`worldgen/terrain-normals`), a coarse cell's
  the mean of its fine cells', so both sides of a seam light a slope alike.

| Sub-cube state | Shows | Drawn |
|---|---|---|
| Unmeshed | nothing | no |
| Probe | a box over its fine mesh's bounds, until a sample lands on it | yes: black, magenta with the seen-samples view on |
| Coarse | coarse mesh | yes, while its node is drawn |
| Fine | fine mesh | yes, while its node is drawn |
| Empty | nothing (neither mesh has quads) | nothing to draw |

## The states

The named states are combinations of shape, intent and flags.

**Cube nodes**

| State | Shape, intent, flags | Drawn |
|---|---|---|
| Planned | exists; not classified | no |
| Classified inner | split; classified | no |
| Classified draw node | a draw node; classified; not meshed | no; to mesh, or to regenerate if its data is gone |
| Meshed | a draw node; meshed; not installed | no |
| Drawn | a draw node; installed and drawn | yes |
| Held | drawn, being replaced | yes, until the replacement is drawn |
| Empty | classified Air, nothing to mesh | nothing to draw |
| Uniform | content Air, Water or Solid at its level, not proven | still splits by distance |
| Certain | uniform and proven | water: a water box if unsplit at Full; solid: a draw node like any, its sub-cubes at probes until seen |
| Retiring | detail None, something under it drawn | no, except held |
| Eager | a chunk at Full, eager | yes once drawn; never released |

**Column nodes**

| State | Shape, intent, flags | Drawn |
|---|---|---|
| Planned | exists; not classified | no |
| Meshed | classified; meshed; not installed | no |
| Drawn | installed, drawn | yes, if in view (where the 3D draws too, the stencil keeps it off the 3D's pixels) |
| Held | split; drawn until all its children are drawn | yes |
| Beyond the view radius | a leaf | no; counts as covered, so its parent can give way |
| Root | classified, never meshed | no |

Column nodes never retire: the Surveyor merges a column node's children into it
at once when the plan stops splitting it (it kept its mesh), and removes a
column root with its subtree once it leaves the wanted area and no cube root
lies over it.

**Kept per node, not worked out each frame** (the draw pass
at 60 fps stays cheap). Each node's drawn flag, and whether its area is covered,
are updated by the events that change them (an install, a retire, a split, a
merge); the draw pass checks flags rather than computing them.

**What the trees answer about a point, and along a ray**:
two questions, two queries, each defined by what it means, never by the
octree's shape, so nodes made below the one that answers don't change an
answer.
- **What the plan wants here** (`Terrain::plannedAt`): the node the plan means
  to draw at the point, and its state:

  | Answer | Meaning |
  |---|---|
  | Drawn | meshed: drawn, or its meshes installing |
  | Pending | not made, or classified without meshes (merged back) |
  | Empty | air or water by its classification, certain or not |
  | NotRepresented | the plan stops above draw size here, nothing uniform above |
  | NotPlanned | no wanted node holds the point |

- **What is drawn here now** (`Terrain::drawnAt`): the node drawn at the point,
  by the view's reports, whatever the plan wants: the plan's node, a held
  parent, a downgrade's replacement, or a retiring node still held.
- **Along a ray** (`Terrain::firstAlong`): the first cell on it the plan wants
  made, or a certain solid chunk that hides what is behind it, and whether the
  ray was clear up to it. Where the plan stops above draw size, or wants
  nothing, and nothing is drawn, the ray goes on but isn't clear *[not reached:
  asking the Surveyor for a split it hasn't planned]*. A request is made only
  where the plan's answer is Pending, for that node.

## Invariants

State combinations that must never exist (invalid states,
not the trees' structure). Cheap ones are fatal checks in every build at the
transition that could break them; whole-tree walks run in tests only, after
every update. Where a node's types can't hold the bad state, the invariant
needs neither (attic/surveyor-overhaul.md stage 2a): 1, the stage
(meshed, installed, drawn) held inside the made state; 2, content and proof
one value; 5, intent built only as wanted or retiring; 18, a cube node's
octant nodes and its children one set, split or not (stage 2b).

**Flags**
1. Meshed implies classified; installed implies meshed; drawn implies
   installed, for column nodes too. A node whose meshes go is reported neither
   installed nor drawn at once.
2. Proven implies uniform; edited implies Brick kept (once those flags exist).
3. A split node isn't chunk-sized. A split node may be certain (a valid state, not an error): nothing under it is made
   or drawn, and the next plan merges or retires its children. Tests check for invalid state, not for configurations
   the planning happens not to produce.

**Intent**

4. A node with detail None has only descendants with detail None.
5. Eager implies wanted; so does always fine. A node can't be first to make and
   on its way to release.
6. A drawn node is wanted or held.

**Terrain**

7. Nothing solid above the surface: a classified cube node
   wholly above its footprint's surface, as its own samples have it, is air or
   water. (Not "a node above Certain Air is Certain Air", which caves break.)
8. Cube roots lie over loaded column roots.

**Drawing**

9. A cube node is meshed only if it is a draw node, a water box, held, or
   retiring until its release. A certain leaf is a draw node at any size
   (v0.2.22): it never splits, and the plan gives it the rung at its
   centre, which may be finer than its size (Full on proven air near the
   viewer).
10. The 2D: no drawn column node has a drawn ancestor except a held one, and
    once nothing is held each root's area is covered by drawn column nodes
    exactly once.
11. The 3D: only draw nodes and water boxes are drawn, and held nodes while
    their replacement isn't.
12. Retired: no column node is hidden where the 3D draws; the stencil decides
    each pixel (the draw rule, below). The number is kept so the others keep
    theirs.
13. **The claim:** during a swap every point that was drawn stays drawn by some
    node, and once the swap is done by exactly one; for an upgrade, every point
    in a seen or eager child. A child seen only after the
    parent is dropped shows its probe until a sample on it pulls the child in.

**Sub-cubes**

14. A sub-cube shows a mesh only if its node is meshed; the node is installed
    once each of its non-empty sub-cubes has a mesh installed.
15. Seen octants only under a cube node with its data, and only where its
    sub-cubes have something to draw.
16. A sub-cube is fine only if it was seen, its node is always fine, or it has
    no coarse mesh.
17. A probe stands for a live node that is wanted, until what replaces it
    covers its box (attic/surveyor-overhaul.md stage 2e: make before
    break): an upgrade's for an unmade child whose octant drew something in
    the parent; a frontier one for a leaf that owes one (TreeIndex::OwesProbe:
    underground, open through any part of a face, within the 3D's reach,
    nothing drawn over it). A made node's goes once it is drawn; one made with
    nothing to draw, once every probe owed around it is installed; a split
    one's, once every child that owes a probe has one installed; one no
    longer owed while unmade, at once.
18. A split cube node that has octant nodes has them as its children.

**Coverage** (attic/surveyor-overhaul.md, stage 1, 2026-12-21)

19. Within the 3D's reach, a wanted draw leaf open to see-through space
    (some neighbour across a face, anywhere on it, is made and not solid,
    or known empty) is covered: drawn, under a drawn node, behind an
    installed probe, or known to have nothing to draw. Structural, not
    what one viewer sees: a leaf hidden from the viewer still counts. Not
    yet held (stage 1's measurement, `SurveyorDraw::Coverage`,
    `--count-uncovered`): the frontier rule tests a leaf's face centres
    only, so a leaf open through part of a face, its centre in rock, gets
    no probe (every sky pixel traced to a leaf with no probe, frames 30
    and 42 of `underground`); it excludes leaves not wholly below the
    ground with a margin; and a probe reaches the GPU an update after what
    it replaces is gone.

**Strata**. A cube box lies in one of three strata
against the 2D's surface (`Terrain::stratumOf`), from the finest classified
column node over its footprint, its sampled bounds widened by three of its
sample spacings: **underground**, wholly below the lowest sample, so not
intersecting the surface; **sky**, wholly above the highest, not
intersecting it; **surface**, otherwise, including when no column node over
it is classified yet. The invariants are to be stated by stratum, not by a
two-way "below the ground". Measured (stage 1, the uncovered count's
maxima: underground, surface, sky): `underground` 28, 19, 0; the walk 7,
59, 78; `jump.json` 4, 116, 69. Open, for the design: a sky leaf is air by
invariant 7, so not a hole (whether the stratum's padded bounds are trusted
as known empty, or only exact extremes as `certify` does today); cover by
the 2D is the surface stratum's question.

## Transitions

Each row is a change of state, by who makes it.

**Shape and intent (the Surveyor)**

| Transition | From → to |
|---|---|
| add a root | a column root for each wanted root square; a cube root over a loaded column root |
| remove a root | a column root out of the wanted area with no cube root over it, or a cube root no longer wanted with nothing made under it: its subtree freed at once |
| plan | a node created with its intent, or its intent changed |
| split (upgrade) | a draw node gets children, its octant nodes becoming them with what was seen of them; the node is held, drawn, until every seen child is drawn |
| merge, 2D | a column node the plan no longer splits: its children freed at once, the node drawn again from the mesh it kept |
| merge (downgrade), 3D | children no longer wanted: retired, held until their parent is drawn again, then freed; each is its parent's octant node again, seen if any of it was. With nothing made under them, merged at once |
| retire | a cube subtree to detail None; held while drawn and not yet replaced |
| release | a retiring cube subtree no longer drawn, at the view's report: its data and meshes freed |
| certify | uniform → certain, from the surface's recorded extremes (the maker's, which the Surveyor also asks for each plan) |
| frontier probe wanted | an unmade draw leaf at the frontier (Probes, below) marked for a probe; unmarked once it isn't |

**Generation (the maker)**

| Transition | From → to |
|---|---|
| request | a node asked for, from any source, with a reason (`Why`); renewed by asking again; expires unless renewed |
| classify | planned → classified, and proven if so |
| mesh | classified draw node → meshed; one merged back without its meshes is made again |
| water box | a certain-water leaf at Full → meshed with no Brick |
| discard | a node's data gone: unclassified, unmeshed, what was seen of it folded into its parent's octant |

**Meshes and drawing (the view)**

| Transition | From → to |
|---|---|
| mesh (sub-cubes) | a meshed node's sub-cubes: at probes if it was made for no sighting, else coarse (fine if always fine) |
| see | a sub-cube a sample landed on → seen, reported to the tree |
| see a probe | a sub-cube at probe → coarse; an unmade node's probe → the node requested |
| refine, coarsen | coarse → fine once seen; fine → coarse once unseen past its timeout, or past the fine reach |
| probe | an upgrade's unmade child, or a frontier leaf → a probe drawn; retired as invariant 17 says |
| hold | an upgrade done: the parent's meshes off the GPU, kept in the view for a retreat |
| reinstall | a downgrade's replacement whose meshes are held → installed from them as they were, nothing made again |
| install | meshed → installed |
| draw, undraw | installed → drawn and back, per octant while a split node is held |
| evict | a node freed or its data discarded → its meshes, probes and items gone, reported neither installed nor drawn |

The 2D keeps a split column node's mesh while its children are drawn: a merge then draws it again at once, for about a
third more than the drawn 2D. The 3D, where memory is watched more closely, takes a split node's meshes off the GPU
once its children cover it and keeps them in the view for a retreat.

## The upgrade: seen children and probes

An upgrade swaps finer meshes in for a coarser one without a seam, and doesn't
defeat the seen samples, which pull in what is seen. Making
every child of a split node stalls the frame and makes nodes that may never be
seen, so only the seen ones are made.
- **A seen child** is made for the upgrade: child k is octant k, and it is made
  if octant k was seen. Eager, probe, sample and sweep requests make others.
- **The swap, per octant:** a child that covers its octant by drawing is shown,
  and the held parent's sub-cube for that octant is not; the parent shows the
  octants not yet covered. Once every seen child is ready, the parent's meshes
  leave the GPU and probes take over the unmade children.
- **A probe** stands for each unmade child whose octant drew something in the
  parent: a box over that part of the parent's mesh. A sample on it requests the
  child; the probe goes once the child is installed.
- **One rung at a time:** a drawn node split by distance goes one level per plan.
- **Retreating:** a downgrade's replacement whose meshes are held reinstalls
  them, made again only if they are gone. (Once terrain is editable, remaking a
  child must discard its ancestors' held meshes.)
- **Made one per request,** nearest first, so a frame's budget spreads them.

## Probes

Whether a node has been seen decides what is on the GPU, whatever its content.
- **A solid chunk is made like any node:** its Brick and sub-cubes are made from
  what was sampled to classify it. Certain air and water have nothing to mesh
  and no probe; a uniform water Brick stays one item.
- **Which nodes start at a probe:** a node made for no sighting (only the sweep
  asked for it) starts its sub-cubes at probes, whatever its content, unless
  something is already drawn over it (a held parent's mesh: that area is on
  screen). Every other node was made because something was seen, or is wanted
  drawn, and installs coarse at once; an always fine node installs fine.
- **An unmade node keeps one probe for the node**, as an upgrade's unmade child
  does; once made, its sub-cubes replace it.
- **Frontier probes:** the Surveyor marks an unmade draw leaf in the handover
  that lies wholly below the ground and borders a made node that isn't solid
  (above the ground, the 2D shows through a hole instead). The view stands a
  probe over its box; a sample on it requests the node.
- **Detection is a class of its own:** the probe block's material says it is a
  probe, and each tile's seen samples keep a slot for probe pixels alone, so a
  tile with a probe in view yields a probe sample every frame, a lone sliver
  included. A probe is opaque while it stands, so it hides what is behind it
  (`design/world-trees.md`: invisible probes are the aim, not reached). A buried
  node's probe is hidden behind the surface; an exposed one shows until its mesh
  installs.
- **Not decided:** whether a coarse sub-cube goes back to a probe after a long
  unseen time, for GPU memory (no current need).

## The signals

What the signals are for is in `design/world-trees.md` ("What feeds the
trees"); here, what each does to the states. `Why` tags what made a node
(eager, swap, probe, 2D sample, 3D sample, sweep); untagged must never occur.

**The seen samples.** Each frame the lighting pass picks a few drawn pixels per
screen tile and reads back the item each shows and how far away it is. Each
pixel is offered to one class only: probe pixels; the 2D standing as a probe
for the missing 3D (the quadtree's finest column nodes in the 3D's reach); and
every other pixel.

| Item | Action |
|---|---|
| A probe | its node requested (`Why::Probe`); a sub-cube's coarse mesh installs |
| A sub-cube, coarse or fine | its octant seen; it refines, and an upgrade's seen children follow |
| The flagged 2D | the node containing the pixel's world point requested (`Why::Sample2D`): the 2D shows only where the 3D drew nothing |
| A 3D node, where the 2D over it is flagged | its ray walked from the camera to just before the point, and the first unmade cell requested (`Why::Sample3D`) |

**The background sweep** is the only source that asks for what no pixel has
shown: a few rays a frame from the viewpoint to the handover, weighted toward
the horizon and the motion. A ray asks for the first unmade node, and at a made
node needs a line of sight through it to go on. Its requests are built last,
only while nothing else is wanted, and fill spare workers: at most as many
of its chains out as leave the pool a worker for the plan's work (v0.2.35;
before workers, a credit of the frame thread's time).

**Intake and rate.** A request puts a node in the wanted set, re-resolved
against the plan and dropped unless renewed. The build makes the eager nodes
first, then what is wanted nearest the focus, within a budget a frame, the
sweep's last. Only the sweep has a share; the seen samples have no back-off,
so a signal gets a fast response.

## The draw rule

One function of the two trees' states answers "who draws this", tested case by
case.
- **3D:** a draw node or water box is drawn once installed, and a held node
  until its replacement is drawn.
- **2D:** from each root down, a node is drawn if it is installed and its
  children don't all cover its area; a node beyond the view radius counts as
  covered and isn't drawn; no 2D below the 2D's lowest top.
- **Between them**: both are drawn wherever they exist, and
  the renderer decides per pixel. The 3D is drawn first and marks the stencil
  where it draws; the 2D draws only where the stencil is clear, so it never lands
  on a pixel the 3D drew, whatever the depths.
  - A 3D draw node is always drawn: caves, overhangs, arches and later things
    floating above are the 3D's alone.
  - Nothing divides the ground between them on the CPU: no sinking, no coverage
    bookkeeping.
  - Accepted: far 3D behind a 2D hill whose own 3D isn't
    made shows through it until that 3D is made; a 3D node's boundary faces
    below the ground likewise show through the 2D ground in front of them until
    the 3D toward the camera is made; a thin band of 2D above the 3D's skyline
    where the 2D lies above it.
  - Where the 2D shows within the reach, its samples request the 3D there;
    samples on the 3D walk their rays for unmade cells in front.

## Cases to test

Each is a test of the behaviour wanted (`beacon_tests --only-terrain-states`;
cases 12 to 14 run with the tree's tests, `--only-terrain-tree`). One that
doesn't hold yet is an expected failure until the step that fixes it, and fails
the run if it starts to hold. All hold today. Since v0.2.26 most cases are
`case…` functions run in turn on a shared scene (`testStatesSettledScene`,
`testStatesFilledScene`), each checking what it relies on; the rest are
tests of their own.

| Case | Test |
|---|---|
| 1. With the 3D made over the ground within the handover, the ground drawn everywhere | `caseStatesTwoDAndThreeD` |
| 2. A column node over a footprint partly 3D: drawn, at its true height | `caseStatesBoth` |
| 3. The 3D never changes which 2D is drawn | `caseStatesTwoDAndThreeD` |
| 4. A 3D draw node and a 2D mesh drawing one volume: the 3D wins every pixel it draws | `caseStatesBoth`, and captures |
| 5. Below the 2D's lowest top, no 2D | `caseStatesBelow2D` |
| 6. An upgrade in the 3D leaves no gap: held the frame after the split; once swapped, the eager and seen children drawn, each unseen child with quads probed; the swap per octant | `caseStatesUpgradeDowngrade`, `caseStatesUpgradeCandidates`, `caseStatesSwapPerOctant` |
| 7. A downgrade in the 3D leaves no gap | `caseStatesUpgradeDowngrade` |
| 8. Merged back to its draw size, still classified | `caseStatesMergeBack` |
| 9 and 19. 3D near the viewpoint released by moving away: the ground it drew drawn at once, and back again | `caseStatesTileBack` |
| 10. Retiring across the 2D and 3D: no gap | `caseStatesRetiring` |
| 11. The two point queries: in a downgrade, the plan's answer the coarse node, the drawn one a retiring chunk; outside every root, neither | `caseStatesPointQuery` |
| 12. A solid chunk made like any node; a node made for no sighting at probes until seen, one made for a sighting coarse, an always fine one fine | `testSolidChunks`, `testUnseenProbes` |
| 13. Open sea's water box | `testWaterBoxes` |
| 14. A column leaf beyond the view radius | `testView` |
| 15. No node both eager and not wanted; detail None only under None | `caseStatesIntent` |
| 16. Nothing solid above Certain Air | `caseStatesAirAbove` |
| 17. Ground the 3D doesn't reach | `testStatesBeyondReach` |
| 18. A 3D object high above the ground: it and the ground under it drawn | `testStatesAboveGround` |
| 20. A child an upgrade left unmade, seen after the swap, pulled in by its probe | `caseStatesLeftToFeedback` |
| 21. Refinement one rung at a time | `caseStatesOneRung` |
| 22. Retired with the children's guesses | |
| 23. A seen sample marks the sub-cube it landed on, and the tree hears the node's seen octants | `caseStatesSeenOctants` |
| 24. Coarse first, the node drawn throughout | `caseStatesCoarseFirst` |
| 25. Retreating: a replacement reinstalled from held meshes as they were, nothing made again, what was seen kept | `caseStatesRetreat` |
| 26. Seam caps exactly where a crack would open, the same on every axis | `testSeamCaps` |
| 27. Coarsening by timeout; an always fine node's never coarsen | `caseStatesCoarsen` |
| 28. The timeout's backoff | `caseStatesBackoff` |
| 29. The fine reach: coarse past it whether seen or not, with hysteresis | `caseStatesFineReach` |
| 30. The downsample against native Bricks at twice the spacing: few cells differ, without bias, tops keep their material | `testDownsampleMatchesNative` |
| 31. Seam lighting: coarse normals agree with the fine ones, caps carry slope normals | `testSeamNormals` |
| 32. A seen sample on the 2D in the reach requests the 3D containing its point | `caseStatesSample2D` |
| 33. A seen sample on 3D walks its ray and requests the first unmade cell | `caseStatesSample3D` |
| 34. Seen survives a retreat: moving back makes the children seen before, with no probe over them | `caseStatesSeenAfterRetreat` |
| 35. Eviction: a held node, its probes and its items all go with it | `caseStatesEvictHeld` |
| 36. The octant nodes: made beside the tree, adopted on a split, given back on a merge | `caseStatesOctantNodes` |

The invariants are checked after every update of every test that runs the view
(the tree's and the view's own checks, and the rig's model of the renderer:
nothing retired keeps a mesh on the GPU), and `testFatalChecks` makes each
fatal check reachable through the tree's calls fire on the state it guards
against.

## Open

- Which invariants are cheap enough for a fatal check at every transition, and
  which run only in tests.
- The memory held while a held node and its replacement both exist.
