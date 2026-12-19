# world/terrain-states — The trees' states, invariants, transitions and draw rule

Three parts work on the quadtree (column nodes, the 2D) and the octree
(cube nodes, the 3D): `Terrain` holds the trees, the `Surveyor` decides
what should exist at what detail, and the `TerrainView` holds the meshes
and decides what is drawn. Their overlap, and the 2D and the 3D's
especially, has been a main source of bugs (owner, 2026-12-09). This file
sets out the model those parts are to share, so states, transitions and
the draw rule can be checked one by one (`versions.md` v0.2.16 step b).

**Status:** the state model of the world's spatial trees, whose purpose and
design are in `design/world-trees.md`. Built through v0.2.16: its step b,
the octree overhaul (marked "(octree)") and octants as nodes (marked
"(unified nodes)"). What the code was before, and how it changed, is in
`attic/terrain-states-history.md`; the overhaul's record in `attic/`
(`octree-overhaul-history.md`, `octree-overhaul.md`,
`octree-unified-nodes.md`).

## Owners

The work will become multithreaded, so no field has two writers (owner,
2026-12-09).
- **The Surveyor** owns each tree's shape and intent: it creates the
  subdivisions, may put metadata on them, and sets each node's detail.
- **A node's maker** owns its generated state: what calls the Cartographer
  for it writes the result into it (today the build, installing a
  request's results; later the actors the Surveyor installs on nodes).
- **The view** owns the meshes and reports what happens to them,
  including (octree) each 3D node's sub-cubes and which of them are seen.

Every other input is a request to the owner of what it changes:
- a **release** (a retiring subtree is no longer drawn) goes to the Surveyor,
  since it changes shape;
- a **request** (a sample's or the sweep's walk found a node to generate; `want` in the code
  today) goes to the maker's queue.

The draw pass only reads.

**Names** (owner, 2026-12-09): "request" is kept for what is asynchronous,
answered later; a call that does the work then and there is `make(…)`
(the Cartographer's call, done synchronously today, is a `make`). Where
requests need telling apart, the name says what is asked:
`requestMake`, `requestMesh`. A flag names a status, a transition an
action ("seen" means a sampled pixel showed the node, below). Invariants
that span two owners' fields are checked where they hand over.

## The state of a node

A node's state is its **shape** (its parent, and its children if it is
split), the Surveyor's **intent**, and a few **flags**.

- **Intent:**
  - **detail:** the rung it is drawn at (Full, or 2-, 4-, 8- or 16-unit
    cells; 16, `Coarse16`, is a cube root drawn whole), or None (not wanted:
    retiring, to be released);
  - **eager:** a priority, make it first (owner, 2026-12-09); any node may
    be eager, though today only the chunks around the viewpoint are. Their
    full detail comes separately, from the Surveyor splitting toward them.
  - **always fine** (octree; owner, 2026-12-12: kept apart from eager,
    which is a scheduling priority, while this is a desired detail): its
    sub-cubes are drawn fine at once, never coarse first and never waiting
    to be seen. Today the Surveyor sets it on the eager chunks.
- **Flags:**
  - **classified:** its **content** (Mixed, Air, Water or Solid, as its
    own samples show at its level) and the surface's range over its
    footprint are known, from its maker's request. A content is not a
    certainty (owner, 2026-12-09): an Air node may still hold ground its
    samples missed; the code's `Certainty` becomes `Content`;
  - **proven:** its content holds at full detail too, so nothing under it
    need be generated; a proven node is **certain**;
  - **meshed:** the view holds meshes for its current data;
  - **installed:** the renderer has those meshes at their latest version;
  - **drawn:** the view draws it;
  - later, two flags for its Brick (owner, 2026-12-09): **Brick kept**
    (held so it needn't be regenerated, a choice of memory against time)
    and **edited** (it can't be regenerated, so it is always kept, and
    saved).
- **Derived:**
  - **uniform:** classified, its content not Mixed;
  - **certain:** uniform and proven;
  - a **draw node:** a cube node not split further whose size is the one
    its rung draws as one mesh: a chunk (64) with 1-unit cells, 128 with
    2-unit cells, 256 with 4-unit, 512 with 8-unit, a cube root (1,024)
    with 16-unit. There is one octree: the same 512 node is split when the
    viewer is near and a draw node with 8-unit cells when far;
  - an **octant node** (unified nodes): each of a meshed cube node's 8
    octants is a node of its own (`Terrain::octantsOf`), in the Cartographer's
    child order (x, then y, then z: index x + 2y + 4z). A split node's
    octant nodes are its children (invariant 18); an unsplit node's live
    beside the tree, in no sibling set, so no walk of the plan sees them.
    The sub-cubes below are keyed by octant node;
  - a **water box:** an unsplit certain-water cube node at Full, drawn as
    a box of water;
  - **held:** drawn, but its intent says it is being replaced (split, with
    its children not all drawn; or about to be merged, or retiring, with
    its replacement not drawn). It stays drawn until the replacement is.

## Sub-cubes (octree)

A 3D node at its rung's size is drawn as its 8 octants, its **sub-cubes**,
each with two meshes: **fine**, at the node's cell size (32³ cells), and
**coarse**, at twice it (16³; the node's Brick downsampled by point sampling,
below). The rung (`detail`) names the fine cell size, so the coarse one
follows: Full draws 1 and 2, Coarse2 2 and 4, Coarse4 4 and 8, Coarse8 8 and
16, Coarse16 16 and 32. Each sub-cube's state belongs to its octant node: an
octant has one model, and a sub-cube is what the octant node draws from its
parent's data until it has data of its own.

The view holds, per sub-cube (keyed by octant node):
- both meshes, off the GPU until installed (owner, 2026-12-12: made
  together). Each node keeps its own coarse mesh (owner, 2026-12-17), though a
  node's coarse mesh covers what its parent's fine mesh does: a node often
  wants both (some sub-cubes coarse, some fine), so going coarse stays per
  sub-cube;
- **installed:** none, probe, coarse or fine (one at a time, under one item; a
  probe is a box in place of a mesh, until a seen sample lands on it, below);
- **seen:** when (seconds) a seen sample (a sampled pixel's item id,
  read back a frame or two late) last landed on it;
- its **timeout** (step 5b), and whether the **fine reach** locks it
  coarse;
- while its node's meshes are held (an upgrade done, the octant node unmade):
  the probe standing for the octant node (below).

It reports to the tree which octant nodes are **seen** (each octant node's
`seen` flag), the input for refining only what is seen. What was seen stays
seen while the node's data lasts (owner, 2026-12-19): through a hold, a
retreat and a merge, and an octant counts as seen if any part of the child
covering it was, so moving back toward terrain just seen makes it again rather
than standing probes over it. Water boxes stay one item. Column nodes don't change: one mesh each, as today.

- **Coarse first** (step 5): a node's sub-cubes install coarse, an always
  fine node's fine; the first seen sample on a coarse sub-cube switches it
  to fine, a new version of the same item, the coarse mesh drawn until the
  fine one is installed (a node is ready once each item has a mesh
  installed, so a switch never hides it).
- **Coarsening** (step 5b; owner, 2026-12-12: memory, and a lid on quads):
  a sub-cube is fine while it was seen within its timeout, is within its
  band's fine reach, and has a coarse mesh with quads; an always fine
  node's are fine regardless; the rest are coarse. Switches either way
  are new versions of the same item, as above.
  - *Timeout:* T seconds unseen, from 4; seen again within 2T of a timeout
    coarsening it, T doubles (to 60 at most), later, back to 4.
  - *Fine reach:* the band of cell size c reaches r = `rungRadius` × c
    (256 by default: 256, 512, 1,024, 2,048 and 4,096 for cells 1 to 16);
    beyond `fineReach` × r/2 (√2 by default: 181, 362, 724, 1,448 and 2,896
    feet) from the viewpoint, by its centre, a sub-cube is coarse, seen or
    not; locked past (1 + hysteresis) times that, unlocked inside it.
    Distance switches don't count toward the timeout's backoff.
  - *Splitting:* a node splits within its children's fine reach,
    `fineReach` / 2 of its own band's radius, times (1 + `splitLead`, 12.5%),
    never past its radius. A child's coarse mesh shows what the parent's fine
    one already does, so a child is made only where its own detail is wanted;
    until then the unsplit node draws the octant. A cube root takes the same
    rule, and unsplit is drawn whole at 16-unit cells.
  - The seen octants the tree hears don't change with either.
- **Downsampling** (owner, 2026-12-12: point sampling, for natural
  terrain): each 2×2×2 block takes its minimum corner's kind (air, water,
  solid), as a Brick's cell takes the sample at its minimum corner, so the
  coarse mesh nearly matches the next band's native one (under 2% of cells
  differ, without bias) and keeps the average height to within half a fine
  cell at any slope. A solid block's material is that of the corner's
  column's topmost solid cell in the block, so a top keeps its grass. It
  replaced "solid if any cell is", whose surface stood ½ to 2 fine cells
  high on slopes, the visible step up from fine to coarse. Thin features
  may vanish or stay by their alignment; player builds, often a block
  thick, may need another rule (owner, 2026-12-12: when terrain is
  editable).
- **Seams** (owner, 2026-12-12: isotropic): across an octant plane of any
  orientation inside a node, between a coarse sub-cube and a fine one, a
  crack opens wherever one side's mesh has no face because the other
  side's other mesh was solid there. Each mesh carries the caps that fill
  the cracks beside the other kind and lie buried in solid beside its own:
  - a coarse mesh's, where its coarse cell is solid, the coarse cell
    across is solid and the fine cells across include air;
  - a fine mesh's, where its fine cell is solid, the fine cell across is
    solid and the coarse cell across is air (point sampling allows it).

  Node boundaries need none: their faces are drawn already (outside a
  node reads as air).
- **Seam lighting** (owner, 2026-12-12): slope normals, for both meshes
  and the caps, come from the fine Brick's occupancy (`slope::Field`): a
  coarse cell's from its 2×2×2 block's fine gradients, a cap's from its
  cell (fine) or block (coarse), so both sides of a seam light a slope
  alike.

| Sub-cube state | Installed | Drawn |
|---|---|---|
| Unmeshed | none | no |
| Coarse | coarse (first; unseen past its timeout; or beyond the fine reach) | yes, while its node is drawn |
| Fine | fine | yes, while its node is drawn |
| Empty | none (neither mesh has quads) | nothing to draw |
| Probe | a box over the sub-cube's fine-mesh bounds (a node made for no sighting), until a seen sample lands on it | yes: black, magenta with the seen-samples view on |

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
| Certain | uniform and proven | water: a water box if unsplit at Full (counted meshed whatever its size, so it may be installed: `meshAsWaterBox`, on proving, on a merge and at install); solid (a chunk): a draw node like any, meshed, its sub-cubes at probes until seen (octree step 6e) |
| Retiring | detail None, something under it drawn | no, except held |
| Eager | a chunk at Full, eager | yes once drawn; never released |

**Column nodes**

| State | Shape, intent, flags | Drawn |
|---|---|---|
| Planned | exists; not classified | no |
| Meshed | classified; meshed; not installed | no |
| Drawn | installed, drawn | yes, if in view, not hidden by the developer features (where the 3D draws too, the stencil keeps it off the 3D's pixels) |
| Held | split; drawn until all its children are drawn | yes |
| Beyond the view radius | a leaf | no; counts as covered, so its parent can give way |
| Root | classified, never meshed | no |

Column nodes never take detail None (fatal in `setIntent`): the Surveyor merges a column node's
children into it at once when the plan stops splitting it (the parent kept its
mesh), and removes a column root, with its subtree, once it leaves the wanted
area and no cube root lies over it. Since octree step 6a nothing hides a
column node where the 3D draws: the stencil keeps the 2D off the 3D's pixels
(the draw rule, below).

**Kept per node, not worked out each frame** (owner, 2026-12-09: the draw
pass at 60 fps stays cheap). Each node's drawn flag, and whether its area
is covered, are updated by the events that change them: an install, a
retire, a split, a merge. The
draw pass still runs every frame, making the draw list (and installing
whatever has arrived), but it checks flags rather than computing them.

**What the trees answer about a point, and along a ray** (owner,
2026-12-09: two questions, two queries, each defined by what it means,
never by the octree's shape: nodes below the one that answers, made earlier
or by the Surveyor ahead of need, don't change an answer):
- **What the plan wants here** (`Terrain::plannedAt`): the node the current
  plan means to draw at the point, followed down the wanted path (detail
  not None) to the first node at its rung's size (a draw node, or a
  downgrade's replacement) or uniform at its level, and its state:

  | Answer | Meaning |
  |---|---|
  | Drawn | meshed: drawn, or its meshes installing |
  | Pending | not made, or classified without meshes (merged back) |
  | Empty | air or water by its classification, certain or not |
  | NotRepresented | the plan stops above draw size here, nothing uniform above |
  | NotPlanned | no wanted node holds the point (outside every root, or not wanted) |

- **What is drawn here now** (`Terrain::drawnAt`): the node drawn at the
  point, if any, by the view's reports, whatever the plan wants: the
  plan's node, a held parent, a downgrade's replacement, or a retiring
  node still held. Retiring is no answer of its own: it is the plan
  wanting nothing (or another node) where something is still drawn.
- **Along a ray** (`Terrain::firstAlong`, for Sample3D's walks; callers pass
  the ray, owner 2026-12-09): the first cell on it the plan wants made
  (Pending), or a certain solid chunk (Blocked: it hides what is behind it),
  and whether the ray was clear up to it. A cell keeps the ray clear if the plan's answer is Empty or Drawn,
  or something is drawn there (a pick's ray saw nothing, so what is drawn
  there holds nothing on the ray); NotPlanned and NotRepresented with
  nothing drawn are passed but leave the ray not clear (asking the
  Surveyor for a split it hasn't planned is for later). Built on the two
  point queries, a 64-unit cell at a time; a traversal of the octree's
  nodes can replace it if its cost shows, without changing callers.
- **Callers:** a request is made only where the plan's answer is Pending,
  for that node. (A
  chunk's boundary face was signalled where its neighbour was Pending until
  octree step 6d removed the face picks.)

## Invariants

State combinations that must never exist (owner, 2026-12-09: invalid
combinations of state, not the trees' structure, which is checked only
where nodes move between parents). Cheap ones are fatal checks in every
build, Debug and Release alike, at the transition that could break them;
whole-tree walks run in tests only (no expensive checks in Debug). Since
b8: fatal at their transitions, 1 (`reportDraw`), 2 (`install`),
3's chunk-sized half (`addChildren`), 4 and 5 (`setIntent`,
`addChildren`), 7 (`install`) and 8 (`addCubeRoot`, `removeRoot`); the
tests walk both trees after every update for 1 to 9 (`checkInvariants`),
and 10 to 13 are their own cases. (Octree step 3) The walks are the
tree's and the view's own, `Terrain::validate` (1 to 9, 15) and
`TerrainView::validate` (14, 15's second half, 17); 15's first half is
also fatal at `Terrain::reportSeen`.

**Flags**
1. Meshed implies classified; installed implies meshed; drawn implies
   installed. For column nodes too: a column node is meshed when its data
   goes to the view (v0.2.16 b8). The view writes installed and drawn, so
   a node whose meshes go is reported neither at once.
2. Proven implies uniform (a discard clears both); edited implies Brick
   kept (once those flags exist). (Revealed implied a chunk-sized leaf;
   the flag went in octree step 6e.)
3. A split node isn't chunk-sized. A split node may be certain (owner,
   2026-12-09: a valid, consistent state, not an error): the build may
   find it so; nothing under it is made or drawn, the point query answers
   from it, and the next plan, whenever it comes (a move, or refinement
   left), merges its children or retires them. Tests check for invalid
   state, not for configurations the planning happens not to produce.

**Intent**

4. A node with detail None has only descendants with detail None.
5. Eager implies wanted (its detail isn't None); so does always fine
   (octree). Eager is a priority,
   "make this first" (owner, 2026-12-09), not a shape or a detail: any node
   may be eager, though today only the chunks around the viewpoint are; a
   node can't be first to make and on its way to release.
6. A drawn node is wanted (its detail isn't None) or held.

**Terrain**

7. Nothing solid above the surface (owner, 2026-12-09;
   `kNothingSolidAboveSurface`): a classified cube node wholly above its
   footprint's surface, as its own samples have it, is air or water.
   (First written as "a node above Certain Air is Certain Air", which caves
   break: a chunk wholly inside a cave is Certain Air with rock above it.)
8. Cube roots lie over loaded column roots.

**Drawing**

9. A cube node is meshed only if it is a draw node, a water box, held
   (split, an upgrade waiting for its children; or a downgrade's
   replacement), or retiring (until its release).
10. The 2D: no drawn column node has a drawn ancestor except a held one,
    and each root's area is covered by drawn column nodes exactly once
    once nothing is held.
11. The 3D: only draw nodes and water boxes are drawn, and held nodes
    while their replacement isn't.
12. Retired in octree step 6a: no column node is hidden where the 3D draws;
    both trees are drawn and the stencil decides each pixel (the draw rule,
    below). The number is kept so the others keep theirs.
13. **The claim:** during a swap every point that was drawn stays drawn by
    some node, and once the swap is done, by exactly one; for an upgrade,
    every point in a seen or eager child (below; owner, 2026-12-09).
    Elsewhere a child seen once the parent is dropped shows its probe until
    a sample on it pulls the child in.

**Sub-cubes (octree)**

14. A sub-cube is installed (coarse or fine) only if its node is meshed;
    the node is installed when each of its non-empty sub-cubes has a mesh
    installed (its first version or later: a switch between coarse and fine
    never makes it uninstalled).
15. Seen octant nodes only under a cube node with its data (classified); a
    node's seen octants are among its non-empty sub-cubes.
16. From plan step 5: a sub-cube is installed fine only if it is seen or
    its node is always fine (and, with coarsening in the next step, seen
    recently enough by its hysteresis).
17. From plan step 5: a probe stands for a live node. An upgrade's is on
    a held sub-cube with quads whose octant node is a live, unmade child of
    the held node; a frontier one is for a live leaf the Surveyor wants one
    for (or made and awaiting its meshes). Each is gone once its node's
    meshes are installed, the node is not wanted, or the held mesh leaves.
18. (Unified nodes) A split cube node that has octant nodes has them as its
    children, one node covering each octant.

## Transitions

Each row is a change of state the code makes, by who makes it. Where the
view and the tree both write a flag, the row names the one that decides.

**Shape and intent (the Surveyor, through `Terrain`)**

| Transition | Owner | From → to |
|---|---|---|
| add a root | Surveyor | a column root for each wanted root square (`addColumnRoot`); a cube root over a loaded column root (`addCubeRoot`) |
| remove a root | Surveyor | a column root out of the wanted area with no cube root over it, or a cube root no longer wanted with nothing made under it: its subtree merged and freed at once (`removeRoot`) |
| plan | Surveyor | a node created with its intent; or its intent changed (detail, eager, always fine) |
| split (upgrade) | Surveyor | a draw node gets children; its octant nodes become those children, keeping their `seen` (`addChildren`); the node is held, drawn, until every seen child (below) is drawn |
| merge, 2D | Surveyor | a column node the plan no longer splits: its children freed at once, the node drawn again from the mesh it kept |
| merge (downgrade), 3D | Surveyor | children no longer wanted: retired, held until their parent is drawn as a draw node (reinstalled from held meshes, meshed again only if they are gone), then freed; octant children go back beside the tree (`unadopt`), not freed, each seen if any of it was. With nothing made under them, merged at once |
| retire | Surveyor | a cube subtree to detail None (eager cleared); held while drawn and not yet replaced |
| release | Surveyor, at the view's report | a retiring cube subtree no longer drawn: a leaf's data discarded (`discard`), its box kept until its parent merges; an inner node's children merged; a root removed; a coarse node whose retiring children are all released merged |
| certify | maker; the Surveyor also asks, each plan, for every cube node | uniform → certain, from the surface's recorded extremes |
| frontier probe wanted | Surveyor (`markFrontierProbes`) | an unmade draw leaf meeting the frontier rule (Probes, below) → `probeWanted`; cleared once it no longer does, or splits |

**Generation (the maker, `Terrain`'s build)**

| Transition | Owner | From → to |
|---|---|---|
| request | any source, to the maker | a node put in the wanted set by its point and `Why`, or renewed; a sweep request taken over by a signal's; at most 256, 32 the sweep's |
| expire, resolve | maker | a request not renewed for 3 s dropped; after a plan, each re-resolved to the node the plan has there, dropped if no longer Pending |
| classify | maker | planned → classified (and proven, if so); its own request, and any under a node now certain, dropped |
| mesh | maker, on handing the node to the view | classified draw node → meshed (`install`; the view builds the meshes, below); a classified draw node without meshes (merged back) requested again and meshed |
| water box | maker | a certain-water leaf at Full → meshed with no Brick (`meshAsWaterBox`: on proving, on a merge and at install) |
| discard | maker | a node's data gone: unclassified, unmeshed, its seen octants folded into its own `seen` (as its parent's octant) and cleared, the view told (eviction) |

**Meshes and drawing (the view)**

| Transition | Owner | From → to |
|---|---|---|
| mesh (sub-cubes) | view | a meshed cube node's 8 sub-cubes, fine and coarse made together; each with quads installed at a probe if the node was made for no sighting and nothing is drawn over its centre, else fine if always fine or its coarse mesh is empty, else coarse; one with no quads has no item. A uniform water Brick is one item, no sub-cubes |
| see | view, from the seen samples | a sub-cube a sample landed on → seen (when), its octant node `seen` reported to the tree; on a split node still held, the child octant's (an upgrade's seen children) |
| see a probe | view, from the seen samples | a sub-cube at probe → coarse (fine if its coarse mesh is empty); an upgrade's or a frontier probe → its node requested (`Why::Probe`) |
| refine a sub-cube | view | coarse → fine once seen within its timeout and inside the fine reach; at once for an always fine node |
| coarsen a sub-cube | view | fine → coarse once unseen past its timeout (the backoff), or locked by distance past the fine reach (not counted toward the backoff) |
| lock, unlock | view | a sub-cube locked coarse past (1 + hysteresis) × the fine reach, unlocked inside it |
| upgrade probe | view | an upgrade's unmade child whose octant had quads → a probe on the held sub-cube; retired once the child's meshes are installed (or it has none), it is no longer live or wanted, or the held mesh leaves |
| frontier probe | view | a `probeWanted` leaf → a probe over its box; retired once its meshes are installed, at once if it has none, or when it is no longer wanted or no longer a leaf |
| hold (an upgrade done) | view | a split node whose seen children all draw → its items dropped, its sub-cube meshes held off the GPU, unmeshed reported to the tree |
| reinstall | the tree decides, the view acts | a downgrade's replacement with held sub-cube meshes → installed from them, each sub-cube at the state it was held in, its seen octants kept, its probes retired, no request; meshed again only if nothing is held |
| install | view, from the renderer | meshed → installed, once each item has a mesh installed |
| draw, undraw | view | installed → drawn, and back; per octant while a split node is held; reported to the tree |
| water boxes | view | an item for each meshed water box, dropped when the node stops being one |
| evict | view, from the tree | a node freed or discarded → its sub-cubes, held meshes, probes and items gone; neither installed nor drawn reported |
| retire an item | view | an item no longer wanted → an empty mesh sent to the renderer, its id free for reuse |

The 2D already behaves like this: a column node stays drawn until all its
children are drawn. And it keeps its mesh while they are (owner,
2026-12-09: kept): a merge then draws it again at once, and the cost is
about a third more than the drawn 2D (a column node's grid is the same at
every size, and a quadtree has about one inner node for three leaves),
for a computation already done; memory is watched far more closely in the
3D, which takes a split node's meshes off the GPU once its children cover
it, holding them in the view for a retreat.

## The upgrade: seen children and probes (octree)

An upgrade swaps finer meshes in for a coarser one without a seam; it
doesn't defeat the seen samples, which pull in what is seen (owner,
2026-12-09). Making every child of a split node stalls the frame and makes
nodes that may never be seen, so only the seen ones are made (octree plan
step 5, owner 2026-12-12):
- **A seen child:** child k of a node is its octant k (the Cartographer's
  child order, x then y then z, is the octant index), and it is made for
  the upgrade if its parent reports octant k seen. Eager, probe, sample and
  sweep requests make others, as before.
- **The swap, per octant** (unified nodes): a child that covers its octant
  by drawing (its items installed, or nothing to draw) is shown, and the
  held parent's sub-cube for that octant is not; the parent shows its mesh
  for the octants not yet covered. Once every seen child is ready, the
  parent's items are dropped and the probes take over the unmade ones. The
  parent's sub-cube meshes stay in the view, off the GPU, for retreating.
- **A probe:** each unmade child whose octant had quads in the parent gets
  one: a box over the parent's mesh bounds in that octant, quantized to
  the parent's cells, drawn as an ordinary item. It is the held sub-cube's
  (keyed by the child's octant node, `SubCube::probeItem`), not a record of
  its own; a held mesh that leaves takes its probes with it. It is drawn opaque,
  black, and magenta with the seen-samples view on. A seen sample on it requests its
  child (`Why::Probe`); the probe is retired once the child's meshes are
  installed. An octant with no quads (all air or all solid at the parent's
  resolution) gets none.
- **One rung at a time:** a drawn node split by distance goes one level
  per plan (owner, 2026-12-09); other mechanisms, the eager chunks among
  them, aren't refinement.
- **Retreating:** a downgrade's replacement whose sub-cube meshes are held
  reinstalls them, unmeshed again only if they are gone. (Once terrain is
  editable, remaking a child must discard its ancestors' held meshes;
  owner, 2026-12-12.)
- **Made one per request,** nearest first, so a frame's budget spreads
  them.

## Probes (octree step 6e)

Whether a node has been *seen* decides what is on the GPU, whatever its
content.
- **A solid chunk is made like any node:** classified, its Brick built
  from the grids already sampled for the classification (one more pass
  over them for the cells, no new sampling), its 8 sub-cubes' fine and
  coarse meshes made together and held in the view, and its occupancy
  grid kept (all bits set where it is solid). Certain Air and Water are as
  before: nothing to mesh, no probe. A uniform water Brick stays one item.
- **A sub-cube has a fourth state, `Probe`:** its item holds a small box
  (its fine mesh's bounds, as an upgrade's probe does) in place of a mesh.
  The states of a sub-cube are probe, coarse and fine, entered in that
  order by a seen sample landing on its item (the same path as coarse to
  fine: `noteSamples`, its octant node's `seen`). Only the seen sub-cubes
  install.
- **Which nodes start at a probe (the rule, by reason):** a node made for
  no sighting, that is, one only the sweep's rays asked for
  (`TerrainNode::unseen`, set in `install` from the request's `Why`), starts
  its sub-cubes at probes, whatever its content. Every other node was made
  because something was seen (a sample, a probe, a swap) or is
  wanted drawn (a replacement meshed again), and installs coarse at once.
  An always fine node (the Surveyor's, next to the viewpoint) installs fine
  at once. The sweep is the only case where nothing has shown the node. One
  exception: a sweep's node with something already drawn over its centre (a
  held parent's mesh, in an upgrade) installs coarse, since that area is on
  screen and a probe would replace visible terrain.
- **An unmade node keeps one probe for the node** (as an upgrade's unmade
  child does); once it is made, its sub-cubes' items replace it.
- **Frontier probes (step 3):** the Surveyor sets `TerrainNode::probeWanted`
  (`Surveyor::markFrontierProbes`, after a plan and after nodes are made) on
  an unmade draw leaf that is not eager, lies within the handover, lies
  wholly below the ground (its top at or below `surface.low` of the finest
  classified column node over its footprint, less 3 of that node's spacings:
  above it the 2D shows through a hole), and is beside a made node that is
  not certain solid (the plan's answer Drawn, or Empty from a classified
  uniform node, at a point just outside each of its six faces). The view
  stands a probe for it over the node's whole box, the same block and slot as
  any probe; a sample on it requests the node (`Why::Probe`), and the probe
  is retired once the node's meshes are installed, or at once if it has none.
  The Surveyor reads the 2D's bounds from the column quadtree
  (`Terrain::columnOver`); the cube work already waits for the column root, and
  an ancestor's looser bounds are conservative.
- **Detection is a candidate class:** the probe block's
  material has a property (`"probe": true` in its JSON, bit 1 of the
  material table's shading-model value, `pbr.w`), which the lighting pass
  reads for each drawn pixel (GB3's material id). Slot 0 of each tile's
  seen samples takes probe pixels alone, slot 1 the 2D standing as a probe
  (a quadtree column node of 512 units or less, flagged in GB3 bit 15), and
  slot 2 every other drawn pixel, so no pixel is offered to more than one. A tile with a probe in view then yields a
  probe sample every frame, a lone sliver included; only the probes in the
  tile compete for it. The cost: the uniform slot is one per tile for
  everything else (coarse to fine), and tiles with no probe or flagged 2D
  leave slots 0 and 1 idle. Sample3D requests only where the 2D-probe flag
  is set over the sample's cell. The sample reaches the CPU as any other
  (`noteSamples`); a probe is drawn into the item-ID target, so it is opaque
  while it stands: black, magenta with the seen-samples view on (Right Alt+S; the
  lighting pass shades the probe material). A buried node's probe is hidden behind the
  surface; an exposed one shows until its mesh installs. A sample on a
  probe-state sub-cube also walks for unmade cells in front, like any 3D
  sample.
- **Not decided:** whether a coarse sub-cube goes back to a probe after a
  long unseen time, for GPU memory (no current need).
- **Debugging:** in the seen-samples view, each readback's seen samples are painted
  at their pixels, for that readback only, whatever they led to: the probe
  sample (slot 0) yellow, the 2D-probe sample (slot 1) green and the uniform
  sample (slot 2) cyan.

## The signals' mechanics (octree steps 6d and 6e)

What the signals are for, and the four questions they answer, is in
`design/world-trees.md` ("What feeds the trees"); this is how they work.
`Why` tags what made a node: `Eager, Swap, Probe, Sample2D,
Sample3D, Sweep` (`Untagged` must never occur).

**The seen samples** (`seen_samples.h`, the lighting pass). The screen is a
fixed 8 × 6 grid of tiles; per tile and frame three keys are kept by
`atomicMax` (144 samples a frame, read back a frame or two late). A key is
random bits, the pixel's log view distance, its index in the tile and its item
id + 1. Each pixel is offered to one slot only:
- slot 0, probe pixels (the probe material's `"probe": true`, bit 1 of
  `pbr.w`), so a tile with a probe in view yields one every frame;
- slot 1, the 2D standing as a probe: the quadtree's finest column nodes
  (spacing at most `Surveyor::capSpacing()`, 512 units with the 3D on), flagged
  `kTerrain2DProbe` by `TerrainView::terrainKind` and carried to GB3 bit 15;
- slot 2, every other drawn pixel: the uniform sample that feeds refinement
  (the octant nodes' `seen`) and Sample3D.

What the CPU does with a sample follows from its item:

| Item | Action |
|---|---|
| A probe (an unmade node's, a sub-cube at probe) | The node is requested (`Why::Probe`); a sub-cube's coarse mesh installs |
| A sub-cube, coarse or fine | Its octant node marked seen; it refines to fine, and an upgrade's seen children follow |
| The flagged 2D (Sample2D) | The pixel's world position is rebuilt from its screen position and distance, and the node containing it is requested (`Why::Sample2D`): the 2D shows only where the 3D drew nothing |
| A 3D node (Sample3D), only where the 2D over its cell is flagged | `Terrain::firstAlong` walks the ray from the camera to just before the point, cell by cell, and requests the first unmade cell (`Why::Sample3D`); at most 16 walks a readback |

The seen-samples view (Right Alt+S) paints each readback's samples as dots at
their pixels for that readback: slot 0 yellow, slot 1 green, slot 2 cyan.

**The background sweep** is the only source that asks for what no pixel has
shown. Four CPU rays a frame from the viewpoint, to the handover, directions
from a seeded sequence weighted toward the horizon and, while moving, toward
the motion. A ray walks `Terrain::firstVisibleAlong`: it asks for the first
unmade node, and at a made node needs line of sight to the exit through the
node's occupancy grid, else it ends there. Requests are `Why::Sweep`, built
last and charged to a credit of 10% of the frame thread
(`terrain.sweepBuildShare`, capped at 50 ms), at most 32 outstanding.
Unthrottled it made 460 to 630 chunks in 20 s and frame p99 reached 145 to
235 ms.

**Intake and rate.** `Terrain::request` puts a node in the wanted set (stored
as the point and re-resolved against the plan; expires after 3 s unless
renewed; at most 256). The build makes the eager nodes first, then the wanted
node nearest the focus, within a 4 ms budget a frame; the sweep's last.
Request classes are an ordering (Eager, Screen, Transition, Sweep) and only the
sweep has a share, its credit. The seen samples have no back-off, so signals
get a fast response; the sweep's rate is fixed; probes and swaps are driven
by the build.

## The draw rule

One function of the two trees' states answers "who draws this", in place
of rules spread through the view, and is tested case by case.
- **3D:** a draw node or water box is drawn once installed, and a held
  node until its replacement is drawn.
- **2D:** from each root down, a node is drawn if it is installed and
  its children don't all cover its area; a node beyond the view radius
  counts as covered and isn't drawn; no 2D below the 2D's lowest top.
- **Between them** (octree step 6a; owner, 2026-12-12; the octree
  proposal's "2D vs 3D"): both are drawn wherever they exist, and the
  renderer decides per pixel. Each G-buffer pass draws the 3D strictly
  before the 2D; the 3D writes the stencil where it draws, and the 2D
  draws only where the stencil is clear, so it never lands on a
  pixel the 3D drew, whatever the depths. The 2D within the 3D's reach
  (a column node whose footprint meets a cube root's) is drawn only in
  the second pass, so the occlusion pyramid holds none of it.
  - A 3D draw node is always drawn: caves, overhangs, arches and later
    things floating above are the 3D's alone.
  - Nothing divides the ground between them on the CPU: no sinking, no
    coverage bookkeeping.
  - Accepted: far 3D behind a 2D hill whose own 3D isn't made shows
    through it until that 3D is made (owner, 2026-12-12); a 3D node's
    boundary faces below the ground likewise show through the 2D ground
    in front of them, until the 3D toward the camera is made (by the
    samples and the sweep); a thin band of 2D above the 3D's skyline where
    the 2D lies above it.
  - Where the 2D shows within the reach, its seen samples request the 3D
    there (the node containing each sample's point); samples on the 3D
    walk their rays for unmade cells in front.

## Naming

A **draw node** is a cube node at the size its rung draws as one mesh
(`atDrawSize()` for a leaf; `atRungSize()` for a downgrade's replacement too),
whatever its content: a uniform one can be drawn (a water box, a certain
solid chunk). "Request" is kept for what is asynchronous; `make` for what
isn't (Owners, above).

## Cases to test

Each is a test of the behaviour wanted (`beacon_tests
--only-terrain-states`, ctest `terrain_states`; cases 12 to 14 run with the
tree's tests, `--only-terrain-tree`); one that doesn't hold yet
is an expected failure until the sub-step that fixes it, and fails the run
if it starts to hold, so it is made a plain check there.

| Case | Test | Today |
|---|---|---|
| 1. With the 3D made over the ground within the handover, the ground drawn everywhere | `testStatesTwoDAndThreeD` | holds (octree 6a: 5,776 points within 900, none drawn by nobody) |
| 2. A column node over a footprint partly 3D: drawn, at its true height | `testStatesBoth` | holds (octree 6a: 4 partly covered, drawn; b5: drawn sunk by its error) |
| 3. The 3D never changes which 2D is drawn (the stencil keeps the 2D off the 3D's pixels) | `testStatesTwoDAndThreeD` | holds (octree 6a: 348 column nodes drawn, the same with the 3D hidden; b5: none drawn whose whole footprint the 3D covered) |
| 4. A 3D draw node and a 2D mesh drawing one volume: the 3D wins every pixel it draws (the 2D in the reach, drawn after the 3D where the stencil is clear) | `testStatesBoth`, and captures | holds (octree 6a: 4,620 points drawn by both, every column node there the in-reach 2D; on captures, no pixel the 3D draws changed by the 2D but at its edges, the haze's blur) |
| 5. Below the 2D's lowest top, no 2D | `testStatesBelow2D` | holds |
| 6. An upgrade in the 3D leaves no gap: held the frame after the split; once swapped, every ground point in its eager children and seen children drawn by the 3D, and each unseen child with quads in its parent's octant probed | `testStatesUpgradeDowngrade`, `testStatesUpgradeCandidates` | holds (b4: before, all 225 points of the node drawn by nobody the frame after the split; b6: 4 of 8 children made, the candidates, 1,024 points in them all drawn; octree step 5: 7 seen of 8 made, 768 points all drawn, the unseen one probed) |
| 7. A downgrade in the 3D leaves no gap | `testStatesUpgradeDowngrade` | holds (b4; before, likewise) |
| 8. Merged back to its draw size, still classified | `testStatesMergeBack` | holds (b4) |
| 9 and 19. 3D near the viewpoint released by moving away: the ground it drew drawn at once, and back again | `testStatesTileBack` | holds (octree 6a: 480 points, none undrawn at once, away or back; b4: tiles given back) |
| 10. Retiring across the 2D and 3D: no gap | `testStatesRetiring` | holds (b4; before, 336 of 676 points drawn by nobody the frame after moving) |
| 11. The two point queries: in a downgrade, the plan's answer the coarse node, the drawn one a retiring chunk; outside every root, neither | `testStatesPointQuery` | holds (b7: 225 of 225 ground points; before, a retiring node and a point outside every root both answered Outside) |
| 12. (Octree step 6e) A certain solid chunk is made like any node (a Brick, an occupancy, the plan's answer Drawn). A node made for no sighting (the sweep's) has its sub-cubes at probes until a seen sample lands on one, which installs that sub-cube alone; a node made for a sighting installs coarse, an always fine one fine | `testSolidChunks`, `testUnseenProbes` | holds (49 solid chunks, all with a Brick and an occupancy; 27 nodes made for the sweep at 215 probes, 119 for a sighting installed, 216 always fine at fine) |
| 13. Open sea's water box | `testWaterBoxes` | holds |
| 14. A column leaf beyond the view radius | `testView` | holds |
| 15. No node both eager and not wanted; detail None only under None | `testStatesIntent` | holds |
| 16. Nothing solid above Certain Air | `testStatesAirAbove` | holds (4 pairs checked) |
| 17. Ground the 3D doesn't reach (outside every cube root) | `testStatesBeyondReach` | holds (octree 6a: 3,216 points among mountains, the reach cut to the handover, all drawn; b5; before, drawn by nobody in 3D tiles) |
| 18. A 3D object high above the ground: it and the ground under it drawn | `testStatesAboveGround` | holds (b5; nothing floats today, so a cliff's chunks: 199 chunk columns with a drawn 3D node above their ground, every ground drawn) |
| 20. A child an upgrade left unmade, seen after the swap, is pulled in by its probe | `testStatesLeftToFeedback` | holds (b6: 256 ground points not drawn by the 3D until a gap's request, all after; octree step 5: its probe seen, the child made by the probe's request, the probe retired) |
| 21. Refinement one rung at a time: a drawn node split by distance goes one level per plan | `testStatesOneRung` | holds (b6: no child split by distance in the first plan, 4 in the next) |
| 22. A cube node above chunk size, made, holds its children's guesses | `testStatesGuesses` | retired in octree step 5 (the guesses gone; b6: 141 nodes, all guessed; of 9 made children guessed air or water, 9 are; of 20 guessed buried, none air) |
| 23. (Octree) a seen sample marks the sub-cube whose item it landed on, and the tree hears the node's seen octants | `testStatesSeenOctants` | holds (step 3: 6 of 6 made-up samples marked their octant, none another; step 4: an item per octant with quads, 18 of 18 nodes) |
| 24. (Octree) coarse first: a node's sub-cubes coarse, an always fine node's fine; a seen one switched to fine, its node drawn throughout | `testStatesCoarseFirst` | holds (step 5: 8 coarse in the made node, 140 fine in always fine chunks) |
| 25. (Octree) retreating: a downgrade's replacement reinstalled from held meshes, no request | `testStatesRetreat` | holds (step 5: 1 node reinstalled, drawn) |
| 26. (Octree) seam caps exactly where a coarse cell is solid beside fine air across an octant plane, and where a fine cell is solid beside coarse air, the same on every axis | `testSeamCaps` | holds (step 5: 64 caps with the step along x, y and z alike; step 5b: under a roof at an odd height, 128 fine caps on each axis, all at its lowest fine layer, no coarse ones) |
| 27. (Octree) a fine sub-cube unseen past its timeout goes coarse; a sample before it keeps it fine; an always fine node's never do | `testStatesCoarsen` | holds (step 5b: fine just under the timeout and after a sighting resets it, coarse past it with a new version; 140 always fine sub-cubes, none coarse after 10 minutes unseen) |
| 28. (Octree) the backoff: seen again within 2T of a timeout, T doubles (capped at 60 s); seen again later, T back at 4 | `testStatesBackoff` | holds (step 5b: seen 1 s after each timeout, T 8, 16, 32, 60, 60, 60 s; seen 121 s after one, back to 4) |
| 29. (Octree) the fine reach: a seen sub-cube beyond fineReach × r/2 stays coarse, inside it switches to fine; the lock keeps to (1 + h) × the reach; no backoff counted | `testStatesFineReach` | holds (step 5b: a sub-cube 322 units out locked, held in the hysteresis band both ways, fine inside; no timeout or backoff counted) |
| 30. (Octree) the downsample against native Bricks at twice the spacing: under 3% of cells differ in kind, without bias, and tops keep their material | `testDownsampleMatchesNative` (tests_cartographer.cpp) | holds (step 5b: parents of 128 to 1,024, 0.22% to 1.99% differ, solid in each alone within 47:53; no top differs in material; the old rule's 0.99% to 5.46%, 98% solid in the downsample alone) |
| 31. (Octree) seam lighting: coarse normals from the fine Brick agree with the fine ones, and caps carry slope normals | `testSeamNormals` (tests_terrain_tree.cpp) | holds (step 5b: mean angle to the fine normals, before and after, rolling 5.2° and 2.0°, steep 9.4° and 5.1°, rugged 16.0° and 6.1°; every cap with a slope normal) |
| 32. (Octree) a seen sample on the 2D in the reach requests the 3D node containing its point | `testStatesSample2D` | holds (6a stage 2: 4 of 4 points with their 3D unmade requested and made) |
| 33. (Octree) a seen sample on 3D walks its ray to before its point and requests the first unmade cell | `testStatesSample3D` | holds (6a stage 2: 3 of 3 samples on far 3D with unmade cells before them requested) |

## Open

- Which invariants are cheap enough for a fatal check at every
  transition, and which run only in tests.
- The memory held while a held node and its replacement both exist.
