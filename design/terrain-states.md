# world/terrain-states (draft) — The terrain trees' states, invariants, transitions and draw rule

Three parts work on the quadtree (column nodes, the 2D) and the octree
(cube nodes, the 3D): `Terrain` holds the trees, the `Surveyor` decides
what should exist at what detail, and the `TerrainView` holds the meshes
and decides what is drawn. Their overlap, and the 2D and the 3D's
especially, has been a main source of bugs (owner, 2026-12-09). This file
sets out the model those parts are to share, so states, transitions and
the draw rule can be checked one by one (`versions.md` v0.2.16 step b).

**Status:** a working draft for v0.2.16, for the owner's review. The first
part is the proposal; "Today, and what changes" compares it with the code
at step a. Nothing has changed in the code yet. Design docs record intent,
not implementation (owner, 2026-12-09): before v0.2.16 closes, this file is
cut down to the design, and the implementation detail moves into the
code's own comments.

## Owners

The work will become multithreaded, so no field has two writers (owner,
2026-12-09).
- **The Surveyor** owns each tree's shape and intent: it creates the
  subdivisions, may put metadata on them, and sets each node's detail.
- **A node's maker** owns its generated state: what calls the Cartographer
  for it writes the result into it (today the build, installing a
  request's results; later the actors the Surveyor installs on nodes).
- **The view** owns the meshes and reports what happens to them.

Every other input is a request to the owner of what it changes:
- a release (a retiring subtree is no longer drawn) goes to the Surveyor,
  since it changes shape;
- a reveal (a ray saw a node classified solid) goes to the node's maker,
  to make it again;
- a want (a gap walk found a node to generate) goes to the maker's queue.

The draw pass only reads. Invariants that span two owners' fields are
checked where they hand over.

## The state of a node

A node's state is its **shape** (its parent, and its children if it is
split), the Surveyor's **intent**, and a few **flags**.

- **Intent:**
  - **detail:** the rung it is drawn at (Full, or 2-, 4- or 8-unit cells),
    or None (not wanted: retiring, or a column node inside a 3D tile);
  - **eager:** wanted as soon as possible and released last (the chunks
    around the viewpoint's).
- **Flags:**
  - **classified:** its certainty (Mixed, Air, Water, Solid) and the
    surface's range over its footprint are known, from its maker's
    request;
  - **proven:** the certainty holds at full detail (so nothing under it
    need be generated);
  - **meshed:** the view holds meshes for its current data;
  - **installed:** the renderer has those meshes at their latest version;
  - **drawn:** the view draws it;
  - **seen:** classified solid, but a ray saw it, so it is to be drawn;
  - later, **data kept:** its Brick is kept as live chunk storage (an
    edited chunk).
- **Derived:**
  - **uniform:** classified and not Mixed;
  - **certain:** uniform and proven;
  - a **draw node:** a cube node not split further whose size is the one
    its rung draws as one mesh: a chunk (64) with 1-unit cells, 128 with
    2-unit cells, 256 with 4-unit, 512 with 8-unit. There is one octree:
    the same 512 node is split when the viewer is near and a draw node
    with 8-unit cells when far;
  - a **water box:** an unsplit certain-water cube node at Full, drawn as
    a box of water;
  - **held:** drawn, but its intent says it is being replaced (split, with
    its children not all drawn; or about to be merged, or retiring, with
    its replacement not drawn). It stays drawn until the replacement is.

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
| Uniform | classified Air, Water or Solid at its level, not proven | still splits by distance |
| Certain | uniform and proven | water: a water box if unsplit at Full; solid: not drawn unless seen |
| Seen | a certain solid chunk a ray saw | regenerated with its Brick, drawn as a draw node |
| Retiring | detail None, something under it drawn | no, except held |
| Eager | a chunk at Full, eager | yes once drawn; never released |

**Column nodes**

| State | Shape, intent, flags | Drawn |
|---|---|---|
| Planned | exists; not classified | no |
| Meshed | classified; meshed; not installed | no |
| Drawn | installed, drawn | yes, if in view, not inside a 3D tile, not hidden by the developer features |
| Held | split; drawn until all its children are drawn | yes |
| Inside a 3D tile | detail None | no |
| Beyond the view radius | a leaf | no; counts as covered, so its parent can give way |
| Root | classified, never meshed | no |

**Kept per node, not worked out each frame** (owner, 2026-12-09: the draw
pass at 60 fps stays cheap). Each node's drawn flag, and whether its area
is covered, are updated by the events that change them: an install, a
retire, a split, a merge, a tile flipping. The draw pass then only reads
the flags, or does nothing when nothing changed.

**What a point query answers** (`leafAt`, for the gap walks, the signals
and reveal), one state per meaning:

| Answer | Meaning | A gap walk |
|---|---|---|
| Empty | classified air or water at its level, certain or not | passes |
| Drawn | a drawn draw node | passes |
| Solid | certain solid, not seen | stops; reveals it if the ray was clear |
| Pending | planned at a drawn rung, not drawn yet | wants it |
| Retiring | detail None, being released | passes; not "clear" |
| NotPlanned | outside every root, or inside a 2D tile where the 3D isn't planned | passes; not "clear" |
| NotRepresented | a node above its draw size not split here, not uniform | asks the Surveyor (a split it hasn't planned) |

## Invariants

State combinations that must never exist (owner, 2026-12-09: invalid
combinations of state, not the trees' structure, which is checked only
where nodes move between parents). Cheap ones are fatal checks in every
build, Debug and Release alike, at the transition that could break them;
whole-tree walks run in tests only (no expensive checks in Debug).

**Flags**
1. Meshed implies classified; installed implies meshed; drawn implies
   installed.
2. Proven implies uniform; seen implies a chunk.
3. A split node is neither certain nor chunk-sized.

**Intent**

4. A node with detail None has only descendants with detail None.
5. Eager implies a chunk at Full that isn't split.
6. A drawn node is wanted (its detail isn't None) or held.

**Terrain**

7. Nothing solid above the surface (owner, 2026-12-09;
   `kNothingSolidAboveSurface`): if one of a cube node's four lower
   children is Certain Air, the child above it is Certain Air too, once
   classified. More generally, a classified node directly above a Certain
   Air node of its size is Certain Air.
8. Cube roots lie over loaded column roots.

**Drawing**

9. A cube node is meshed only if it is a draw node, a water box, or held.
10. The 2D: no drawn column node has a drawn ancestor except a held one,
    and each root's area is covered by drawn column nodes exactly once
    once nothing is held.
11. The 3D: only draw nodes and water boxes are drawn, and held nodes
    while their replacement isn't.
12. Between the trees: no column node is drawn inside a 3D tile, and once
    the volumes drawn twice are fixed (below), no volume is drawn by both
    trees.
13. **The claim:** during a swap every point that was drawn stays drawn by
    some node, and once the swap is done, by exactly one.

## Transitions

| Transition | Owner | From → to |
|---|---|---|
| plan | Surveyor | a node created with its intent; or its intent changed |
| split (upgrade) | Surveyor | a draw node gets children; it is held, drawn, until every child is drawn (or empty or certain), then it stops being drawn and its meshes are dropped |
| merge (downgrade) | Surveyor | children no longer wanted; they are held until their parent is drawn as a draw node (meshed from its own data, regenerated only if that is gone), then freed |
| retire | Surveyor | detail None; held while drawn and not yet replaced, released once nothing under it is drawn |
| release | Surveyor, at the view's request | a retiring subtree that is no longer drawn is freed |
| classify | maker | planned → classified (and proven, if so) |
| certify | maker | uniform → certain, from the surface's recorded extremes |
| reveal | maker, at the view's request | a certain solid chunk → seen, regenerated |
| mesh | view | classified draw node → meshed |
| install | view, from the renderer | meshed → installed |
| draw, undraw | view | installed → drawn, and back; reported to the owner |
| tile flip | Surveyor | a 3D tile becomes 2D or back; the 2D inside it is retired, or planned again |

The 2D already behaves like this: a column node stays drawn until all its
children are drawn. The proposal gives the 3D the same rule, and makes the
rule across the 2D and 3D boundary the same too.

## The draw rule

One function of the two trees' states answers "who draws this volume",
in place of rules spread through the view, and is tested case by case:
- **3D:** a draw node or water box is drawn once installed, and a held
  node until its replacement is drawn.
- **2D:** from each root down, a node is drawn if it is installed and its
  children don't all cover its area; a node inside a 3D tile, or beyond
  the view radius, counts as covered and isn't drawn; no 2D below the
  2D's lowest top, or over a 3D tile.
- **Between them:** the volumes drawn twice (a 3D draw node and the 2D
  under 2D tiles) are resolved by hiding a drawn 3D node whose top lies
  above the 2D's lowest sample over its footprint, if the cases show this
  holds.

## Naming

Two of today's names change (owner, 2026-12-09):
- "coarse leaf" and `atLeafRung()` become a **draw node** and
  `atDrawSize()`;
- `drawable()` ("at its draw size and not uniform") goes, since a uniform
  node can be drawn (a water box, a seen solid chunk). Where the meaning is
  "a draw node that may still need making", that is written out, or given
  a name for it once the states are settled.

## Today, and what changes

How the code at step a differs from the above:
- **"Made" bundles two things.** `made` means the node's request has run
  and its result is installed. It keeps the classification, but the data
  went to the view to be meshed and was dropped, so "unmade" throws away
  both, and a node that only needs meshing again (merged back to its draw
  size, case 8) is regenerated in full. It becomes the flags classified
  and meshed. `leafData` (made at its draw size) goes with it.
- **No back channel.** Nothing tells the Surveyor or `Terrain` what is
  installed or drawn: `Terrain::release` takes a "held" callback from the
  view, which always answers "not held". Holding needs those reports, and
  so does the per-node drawn flag.
- **The gaps.** A split evicts a 3D draw node's meshes before its children
  are drawn (the upgrade gap); a downgrade releases the finer nodes before
  the coarse one is made (the downgrade gap). The 2D has neither.
- **The view writes the tree.** `release`, called by the view each update,
  merges and unmakes retiring subtrees; `reveal`, from the gap signals,
  sets `seen` and unmakes a node. Both become requests to their owners.
- **Outside means four things.** `leafAt` answers Outside for a point
  outside every root, a node with detail None, an unsplit node above its
  draw size with no uniform ancestor, and a child missing on the way down.
  A gap walk passes all four, and a ray that passed one isn't clear, so a
  solid chunk behind it isn't revealed.
- **The draw pass walks both trees every frame**, building a set and a
  map as it goes (`TerrainView::drawFlags`).
- **Column nodes inside a 3D tile are released at once,** so when a tile
  flips back to 2D they come back unmade (case 9).

## Cases to test

Each becomes a test of the draw rule or the transitions, first against
today's behaviour, then against the proposal:

1. A 3D tile beside a 2D tile: no gap and no overlap along their edge.
2. A column node over a footprint partly in a 3D tile.
3. A column node waiting for its children, over 3D: never drawn over the
   3D.
4. A 3D draw node and a 2D mesh both drawing one volume under 2D tiles.
5. The viewpoint below the 2D's lowest top: no 2D drawn.
6. An upgrade in the 3D: no gap.
7. A downgrade in the 3D: no gap.
8. A node split, then merged back to its draw size: meshed again, not
   regenerated.
9. A 3D tile flipping to 2D and back.
10. Retiring and held nodes on either side of the 2D and 3D boundary.
11. A gap walk through each answer of the point query.
12. A certain solid chunk seen by a ray: revealed, regenerated, drawn.
13. Open sea: a water box on an unsplit node, none left on one split
    since.
14. A column leaf beyond the view radius: covered, not drawn, so its
    parent gives way.
15. An eager chunk inside a retiring subtree: held, never released.
16. Nothing solid above the surface: a Certain Air node with an
    unclassified node above it, then classified.

## Open

- Whether the 3D can hold the way the 2D does (a parent kept drawn), or
  needs the coarse mesh kept beside its children's.
- Which invariants are cheap enough for a fatal check at every
  transition, and which run only in tests.
- Whether the plan's 3D tiles and the octree's intent become one state,
  since tiles decide the 2D and distance decides the 3D.
- The memory held while a held node and its replacement both exist.
