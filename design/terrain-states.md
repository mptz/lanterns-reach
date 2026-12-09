# world/terrain-states (draft) — The terrain trees' states, invariants, transitions and draw rule

Three parts work on the quadtree (column nodes, the 2D) and the octree
(cube nodes, the 3D): `Terrain` holds the trees and their made data, the
`Surveyor` decides what should exist at what detail, and the
`TerrainView` holds the meshes and decides what is drawn. Their overlap, and the 2D and the
3D's especially, has been a main source of bugs (owner, 2026-12-09). This
file writes the model down so states, transitions and the draw rule can be
checked one by one (`versions.md` v0.2.16 step b).

**Status:** a working draft for v0.2.16, describing the code as it is at
step a, for the owner's review. Nothing here changes behaviour yet. Where
today's behaviour is a known problem, it is marked **(noted)**; proposals
are marked **(proposed)**. Design docs record intent, not implementation
(owner, 2026-12-09): before v0.2.16 closes, this file is cut down to the
design (the states, invariants and draw rule as intended), and the
implementation detail moves to the code's own comments.

## The state of a node

A node's state is a few fields in three places.

- **In the tree** (`TerrainNode`, `terrain_tree.h`):
  - `live`: the slab slot is in use.
  - **Shape:** `children` (none: a leaf; else an inner node), `parent`.
  - **Made data:** `made` (generated and classified: the request that
    makes it, its parent's request for its children, has run and the result
    is installed; it keeps its classification and the surface's range over
    its footprint, and the data itself went to the view, so only roots hold
    any; being made says nothing about meshes), `leafData` (made as a drawable leaf, so the view
    may hold meshes for it), `certainty` (Mixed, Air, Water, Solid) and
    `proven` (the certainty holds at full detail), `seen` (revealed: a
    ray saw it though it is solid).
  - **The Surveyor's intent** (cube nodes; column nodes use `detail` only
    for 3D tiles): `detail` (Full, Coarse2, Coarse4, Coarse8, None) and
    `eager`.
- **"Made" bundles two things (noted; owner, 2026-12-09):** a lasting
  fact, the node's classification, and a hand-off that happened once, its
  data meshed by the view and dropped. "Unmade" throws both away, so a node
  that only needs meshing again (merged back to its draw size, case 8) is
  regenerated in full. **(Proposed;** owner, 2026-12-09: flags, not
  independent states**):** decompose it into bits of the node's state:
  **classified** (certainty and surface known), **meshed** (the view holds
  meshes for its current data), **installed** and **drawn** (from the
  view's reports), and later **data kept** (an edited chunk's Brick, as
  live chunk storage). The named states below are combinations of these
  flags with the node's shape and intent, and the invariants say which
  combinations are invalid (meshed without classified, drawn without
  installed, and so on).
- **In the plan** (`Surveyor`): the set of 3D tiles (`tiles3D_`), and the
  hysteresis, which reads what is split now.
- **In the view** (`TerrainView`): a node's items (`items_`; meshes, each
  an item with a version), which items the renderer has installed at
  their latest version, and the draw flag computed each frame.

Derived predicates used everywhere: `uniform()` (made and not Mixed),
`certain()` (uniform and proven), `atLeafRung()`, `drawable()` and
`waterBox()` (an unsplit uniform water cube node at Full).

**Naming (owner, 2026-12-09; to fix in step b).** Two of today's names
mislead:
- `atLeafRung()` is true for a cube node, not split further, whose size is
  the one its rung draws as one mesh: a chunk (64) at Full, 128 at the
  2-unit rung, 256 at the 4-unit rung, 512 at the 8-unit rung. The code calls
  those larger ones "coarse leaves", but there is one octree: the same 512
  node is an inner node when the viewer is near and a leaf drawn with
  8-unit cells when far, "leaf" being only the tree's current shape. **(Proposed:** a **draw node**, a node
  at its rung's draw size, with cells of 1, 2, 4 or 8 units;
  `atDrawSize()`.)
- `drawable()` is "at its draw size and not uniform", which doesn't follow
  from the name: a uniform node can be drawn (an unsplit water box, a
  revealed solid chunk), and the exclusion comes from uniform nodes being
  made without a Brick to mesh, so there is nothing for a gap walk to ask
  for. What it really means is "a draw node that may still need making".
  **(Proposed:** drop it for `atDrawSize() && !uniform()` where that is
  meant, or a name for that meaning, such as `wantsMaking()`, once the
  states are settled; Solid nodes may become directly drawable later.)

## The states

Named states, as combinations of those fields.

**Cube nodes (the octree)**

| State | Fields | Drawn |
|---|---|---|
| Inner, unmade | children; not made | no |
| Inner, made | children; made, not leafData (it made its children's request, or was made before it split) | no |
| Leaf, unmade | no children; not made; detail a rung | no; a gap walk may want it |
| Leaf, made, meshes pending | made, leafData; items not all installed | no |
| Leaf, drawn | made, leafData; items installed; at a leaf rung | yes |
| Leaf, made empty | made; nothing to mesh (air), no items | nothing to draw |
| Uniform, not proven | made; Air, Water or Solid at its level; not proven | its mesh if it has one; still splits by distance |
| Certain | made, uniform, proven | water: a water box if unsplit at Full; solid: not drawn unless seen |
| Revealed | a certain solid chunk, `seen`; made again as Mixed | as a leaf |
| Retiring | detail None; something under it made | no (a retiring leaf isn't drawn) |
| Eager | a chunk, `eager`, detail Full | as a leaf; never released |

**Column nodes (the quadtree)**

| State | Fields | Drawn |
|---|---|---|
| Unmade | not made | no |
| Made, meshes pending | made; items not all installed | no |
| Ready leaf | made; items installed | yes, if in view, not under 3D, not hidden by the developer features |
| Ready inner | children; its own items installed (a parent keeps its mesh) | yes, while its children aren't all ready (see below) |
| Inside a 3D tile | detail None | no; released at once |
| Beyond the view radius | a leaf | counted as covered, not drawn |
| Root | made, never meshed | no |

**Draw state from the children (noted).** Whether a ready inner column
node is drawn depends on whether its children all cover their areas, and
`TerrainView::drawFlags` works that out by walking both trees in full
every frame, building a set and a map as it goes. **(Proposed,** owner,
2026-12-09: the draw pass at 60 fps stays cheap): each node keeps its
drawn state (and whether its area is covered) as part of its state,
updated by the events that change it (an install, a retire, a split, a
merge, a tile flip), so the per-frame pass only reads flags, or nothing
when nothing changed.

**What `leafAt` answers** (for the gap walks, the signals and reveal):
Outside, Unmade, Made, Air or Solid. **Outside means four different things
today (noted):** a point outside every cube root; a node with detail None
(retiring, or under 2D tiles where it reaches the surface); an unsplit,
undrawable leaf with no uniform ancestor; and a child missing on the way
down. A gap walk passes all four as if empty, and a ray that passed one
isn't "clear", so a solid chunk behind it isn't revealed. **(Proposed:**
separate states, Empty (known), NotPlanned, Retiring and NotRepresented,
each consumer acting on the ones it means.)

## Invariants (proposed)

State combinations that must never exist (owner, 2026-12-09: the focus is
invalid combinations of state, not the trees' structure, which is checked
only where nodes are moved between parents). Cheap ones are fatal checks
in every build, Debug and Release alike, at the transition that could
break them; whole-tree walks run in tests only (no expensive checks in
Debug).

**Tree**
1. A node with children is neither certain nor chunk-sized (exists:
   `addChildren`'s fatal check).
2. `leafData` implies `made`; `proven` implies uniform; `seen` implies a
   chunk.
3. A node with detail None has only descendants with detail None.
4. `eager` implies a chunk-sized leaf with detail Full.
5. **Nothing solid above the surface** (owner, 2026-12-09;
   `kNothingSolidAboveSurface`): if one of a cube node's four lower
   children is Certain Air, the child above it is Certain Air too, once
   made. More generally, a made node directly above a Certain Air node of
   its size is Certain Air.
6. Cube roots lie over loaded column roots.

**View**

7. A node has items only if it is made, and, for a cube node, `leafData`
   or a water box.
8. A drawn item is installed at its latest version.
9. The 2D: no drawn column node has a drawn ancestor, and each root's
   area is covered at most once by drawn column nodes (exists: `testView`
   checks both).
10. The 3D: only leaves at a leaf rung, and water boxes, are drawn.
11. The 2D and the 3D: no column node is drawn over a 3D tile (exists:
    `testView`). **(Noted:** under 2D tiles a 3D leaf and the 2D may both
    draw one volume, deliberately for now.)
12. **(Proposed, the claim):** every point that was drawn stays drawn by
    some node during a swap, and by exactly one once it is done.

## Transitions today

Each operation, what it does to a node's state, and where it may leave a
gap.

| Operation | From → to | Gap |
|---|---|---|
| `addChildren` (split) | leaf → inner; a leaf with `leafData` loses its meshes at once (evicted) | 3D: the area shows a gap until the children are drawn (noted: no holding) |
| `merge` (a whole subtree) | inner → leaf; descendants freed with their meshes; an inner node made as one that is now drawable is unmade | 3D: a gap until it is made again as a leaf; 2D: none (a parent kept its mesh) |
| `setIntent` | detail changes; to None marks the tree as retiring | — |
| `certify` | uniform → certain, from the surface's recorded extremes | — |
| make (`build`, `install`) | unmade → made; the visitor adds items | — |
| `unmake` | made → unmade; meshes evicted | yes, until made again |
| `release` | a retiring subtree not held → merged or unmade, roots removed; column nodes in 3D tiles at once; a coarse parent whose children all went is merged to be made as a leaf | 3D downgrade: a gap until the coarse leaf is made |
| `reveal` | certain solid chunk → seen, unmade, wanted | until made |
| `removeRoot` | the root and its subtree freed | at the view's edge |
| install (renderer) | items pending → installed | — |
| retire (view) | items → empty meshes, ids reused | hidden at once |

Two kinds of gap follow from these: the upgrade gap (`addChildren` evicts
before the children are drawn) and the downgrade gap (`release` frees the
finer leaves before the coarse one is made). The 2D has neither, because a
parent keeps its mesh and is drawn until all its children are ready.

## The draw rule today

`TerrainView::drawFlags`, every frame:
- **3D:** a cube node is drawn if all its items are installed at their
  latest version and it is at a leaf rung (or a water box). A chunk column
  with one drawn is "covered".
- **2D:** from each root down: a node with detail None (inside a 3D tile)
  counts as covered and isn't drawn; an inner node whose children all
  cover their areas isn't drawn; else, if it is ready, it is drawn and its
  descendants hidden; else not, and the gap fills when its children are
  ready. A leaf is drawn if ready and within the view radius (beyond it,
  counted as covered). Every 2D draw is also off if the viewpoint is below
  the 2D's lowest top, if the node's footprint holds a 3D tile (or, without
  tiles, a drawn 3D leaf), or if the developer features hide it.

**(Proposed:** one function of the two trees' states answering "who draws
this volume", tested case by case, in place of these rules spread through
the view.)

## Cases to test (draft list)

Each to become a test of the draw rule or the transitions, before
behaviour changes:

1. A 3D tile beside a 2D tile: no gap and no overlap along their edge.
2. A column node over a footprint partly in a 3D tile: hidden whole, so a
   gap shows where its children aren't ready (noted).
3. A coarse 2D node waiting for its children, over 3D: never drawn over
   the 3D.
4. A 3D leaf and a 2D mesh both drawing one volume under 2D tiles (noted).
5. The viewpoint below the 2D's lowest top: no 2D drawn.
6. Upgrade in the 3D: the coarse leaf's meshes evicted before its
   children are drawn (noted: the upgrade gap).
7. Downgrade in the 3D: the finer leaves released before the coarse leaf
   is made (noted: the downgrade gap).
8. An inner node made as one, merged and now drawable: unmade and made
   again, a gap meanwhile.
9. A 3D tile flipping to 2D, and back (now with hysteresis): the column
   nodes released at once inside a tile, so the 2D comes back unmade.
10. Retiring and held nodes on either side of the 2D and 3D boundary.
11. A gap walk through a cell that is Outside but not empty: the four
    meanings of Outside.
12. A certain solid chunk seen by a ray: revealed, made, drawn.
13. Open sea: a water box on an unsplit node, none left on one split
    since.
14. A column leaf beyond the view radius: covered, not drawn, so its
    parent gives way.
15. An eager chunk inside a retiring subtree: held, never released.

## The interface between planning, making and drawing

**Owners, by field** (owner, 2026-12-09: no two writers to one
structure, for when the work is multithreaded). The Surveyor owns the
trees' shape and intent: it creates the subdivisions and may put metadata
on them. Each node's generated state (classified, its surface, its data
handed to the view) is written by what makes it: today the build, which
installs a request's results into its nodes; later the actors the
Surveyor installs on nodes, which call the Cartographer and write their
own node's results. That is partitioned ownership, not two writers of one
field, so install-by-maker stays. Invariants that span the two owners'
fields (detail None means nothing under it is drawn) are checked where
they hand over.

What changes now, to last: **the view's inputs become requests to the
owner of what they change.** Today `Terrain::release`, called by the view,
merges and unmakes retiring subtrees, and `reveal`, from the gap signals,
sets `seen` and unmakes a node. **(Proposed):** a release is a request to
the Surveyor (it changes structure); a reveal is a request to the node's
maker to make it again (it changes generated state); `want` is already
only a request. The draw pass only reads.

**The back channel** (owner, 2026-12-09: what's missing). Nothing tells the
Surveyor or `Terrain` what is installed or drawn: `release`'s "held"
callback always answers "not held". **(Proposed):** the view reports
per-node events (installed, drawn, no longer drawn) to the trees' owner,
which records them in the node's state, so the Surveyor reads them like
any other field. Holding needs exactly this, and the per-node draw state
(above) comes from the same events.

## Open

- What a held node is, exactly (drawn, no longer wanted, waiting for its
  replacement), and whether the 2D's way (a parent keeps its mesh) can
  serve the 3D too.
- Which invariants are cheap enough for a fatal check every update in
  Release, and which run only in tests.
- Whether the plan's 3D tiles and the octree's own intent should be one
  state, since tiles decide the 2D and distance decides the 3D.
