# world/world-trees — The world's spatial trees

How the world's space is subdivided, and how the trees decide what exists and
what is drawn. Today they hold generated terrain; the octree is also where
generated structures and player builds will live.

Related: `design/terrain-states.md` (the state model: node flags, sub-cubes,
states, invariants, transitions and the draw rule), `design/render.md` (the
passes), `design/surveyor.md` (the Surveyor's wider role),
`design/cartographer.md` (what a node's data comes from). The path to this
design, its measurements and the options weighed are in `attic/`
(`octree-overhaul-history.md`, `octree-overhaul.md`, `octree-unified-nodes.md`,
`terrain-signals.md`).

Marks: *[not reached: …]* follows intent the code doesn't meet yet, with the
current state.

## Two trees

Both are fixed in world coordinates.

- **The octree** subdivides space into cube nodes, each splitting into 8. Its
  roots lie on a lattice 1,024 apart (a placeholder, not tuned), wanted where
  their centres are within the 3D's reach (`reach3D`, 2,048) of a viewpoint.
  The finest subdivision is a chunk (64 units); a chunk's 8 octants are
  nodes too, but only drawn, never sampled. It is general spatial
  subdivision: terrain today, and the structures and builds placed in the
  world. *[not reached: only generated terrain is in it.]*
- **The quadtree** subdivides the ground plane into column nodes: a
  heightfield picture of the generated terrain, everywhere out to the view
  radius (2¹⁷), drawn where the 3D doesn't reach or hasn't drawn. It holds
  generated terrain only. How structures and builds appear beyond the 3D's
  reach (folded into the 2D, as far impostors, or by the 3D reaching
  further) is open.

A node can carry three kinds of content, decoupled from each other, in any
combination or none:
1. **Voxel data:** what makes the world editable and simulable (a Brick
   today; later chunk actors and other stores), and the node's classification
   from it (certainly all air, guessed all water, mixed). Only full-detail data
   is canonical. Coarser data is an approximation and can be dropped. Full
   detail from worldgen alone can be dropped too, since it regenerates; edited
   data can't. *[not reached: nothing is edited yet.]*
2. **Meshes:** what makes it drawable. A node holds two, coarse and fine,
   relative to its own cell size.
3. **Samples:** worldgen's field values, which guide refinement. They aren't
   kept in the trees. Two caches hold them: the Surveyor's height cache (the
   ground height at tile centres, per tile size, in a clipmap around the
   viewpoint), and Terrain's remembered surface extremes (per 64-unit square,
   from chunk-sized nodes sampled at full detail, propagated up), which let a
   node be proven air. So whether a node is proven depends on what was made
   before.

**Client and server.** A server holds no meshes, since it doesn't draw, and its
fine regions follow several players' needs; a client's follow its own player's.
Whether single-player has one octree for both data and meshes, or two on
either side of a protocol, is open. *[not reached: single-player only.]*

## The trees and the presence bubble

The trees are fixed to the world; the presence bubble moves with a viewer. The
bubble is the set of concentric shells that decide, by distance, what is seen
and at what detail, and eventually what is simulated or editable rather than
a prop in the distance. *[not reached: only detail and loading today.]* Much
of the viewer-relative work keeps up the illusion that the whole world is
equally detailed and alive.

Where the moving bubble crosses the fixed trees, they refine: a moving fringe.
The refinement is data-dependent (for worldgen, terrain-dependent), so empty
sky isn't finely subdivided to approximate a sphere with cubes.

## Tenets

- **Find what's visible.** The world is fully 3D and nearly unbounded, so the
  small visible part of nearby space must be found efficiently; an
  indiscriminate approach would exhaust memory and the GPU.
- **Fast spatial queries.** Point, ray and volume queries, with best-in-class
  algorithms: the call volume is high.
- **No one cares about subdividing empty space.** The APIs don't expose the
  skeleton: callers ask semantic questions ("the smallest node with meshes
  holding this point", "the first node along this ray not yet generated").
- **Represent uncertain as well as certain assessments.** A volume's content
  is known for sure only at full detail, but "probably all water" or "mixed" is
  useful for drawing and for deciding what to refine.
- **The trees are the Surveyor's drafting table.** The Surveyor schedules the
  spatial work (sampling, building, drawing, simulating, retiring); in a
  multithreaded design it is likely the trees' sole writer, and perhaps sole
  reader. *[not reached: the build and the view write state to the tree today
  (a node's data, the view's reports), single-threaded; avoid entangling them
  further.]*
- **Minimise full-tree walks.** A walk of the whole tree is for cleanup and
  housekeeping. What is needed often is propagated up the tree when a node is
  written, and what must happen outside a plan is logged as commands, not
  found by searching. *[not reached: the plan, the build's wanted scan, the
  frontier scan and the draw flags each walk the trees.]*

## Detail

**Rungs.** Cell size c (1, 2, 4, 8, 16 units) is drawn within `rungRadius` × c
of the viewpoint (256: 256, 512, 1,024, 2,048, 4,096): one input, each band
twice the one inside it. A node's fine mesh is used out to its band's fine
reach, `fineReach` × r / 2 (√2, the band's midpoint in on-screen size: 181,
362, 724, 1,448, 2,896), and its coarse mesh beyond. The 3×3×3 chunks around
the viewpoint are always fine and never released.

**Sub-cubes.** A drawn cube node is its 8 octants, each with a fine mesh at the
node's cell size and a coarse one at twice it, made together. A sub-cube shows
coarse first and fine once seen, and goes back to coarse when unseen past a
timeout (which backs off when it is seen again soon) or beyond the fine
reach. The coarse mesh is the node's own data downsampled; each node keeps its
own, since a node often wants some octants coarse and some fine. Seams between
coarse and fine sub-cubes are capped, and the normals are matched so a step in
detail doesn't show in the lighting.

**Octants as nodes.** An octant of a node is a node: one containment model.
A drawn node need not be a leaf; a split node's children are its octant nodes.

**Splitting.** A node splits only where its children's detail is wanted: within
its children's fine reach, plus a lead for the time a child takes to make
(`splitLead`, 12.5%, a placeholder that works). The intent is the distance the
viewer can move in a fixed time at the movement mode's top speed. Unsplit, a
node draws all its octants; a cube root unsplit is drawn whole at 16-unit
cells. A split node's mesh stays drawn for each octant until that child
replaces it (the swap per octant), then is kept off the GPU so a retreat
reinstalls it at once.

**Lag shows as coarseness, never a hole.** *[not reached in full: a turn toward
an unseen octant can show a probe briefly, accepted for now.]*

## What feeds the trees

Four questions, answered by different things: what should exist (the plan),
what is missing that someone is looking at (presence), how detailed what is
drawn should be (detail), and what may be released (retention). Pixels answer
presence and detail, geometry and state the other two, and one sample often
answers both.

**The plan** (the Surveyor) decides from the viewpoint and what is split which
nodes are wanted and at what detail, and marks where frontier probes stand.

**The seen samples.** The lighting pass picks a few drawn pixels per screen tile
each frame and reads back which item each shows and how far away it is. Each
pixel is offered to one class: probe pixels, the finest 2D standing in for
missing 3D, and every other pixel. A sample on a probe asks for the node it
stands for; on a sub-cube, marks it seen (it goes fine; an upgrade's seen
children follow); on the flagged 2D, asks for the 3D at its point; on far 3D,
walks its line of sight for anything unmade in front.

**Probes** are how a missing node is seen: an opaque box drawn where a node's
mesh isn't on the GPU yet, which a sample then lands on. Black, and magenta
with the seen-samples view on (Right Alt+S). *Invisible with that view off is
the aim [not reached: needs a separate probe pass, not scoped; today a probe
hides what is behind it].*

**The sweep** is the one source that asks for what no pixel has shown: a few
rays a frame from the viewpoint, weighted toward the horizon and the motion,
stopping at what is made and has no line of sight through it. It makes
"nothing lingers" hold: every surface visible from the viewpoint is
eventually asked for.

**Rate.** Requests are an ordering (eager, then what is seen, then what
completes a transition, then the sweep), nearest first; the sweep only
while nothing else is wanted, filling spare workers (its chains out capped
at the pool's workers less one: v0.2.35, in place of a credit of the frame
thread's time). The seen samples have no back-off, so a signal gets a fast
response.

The mechanics (slots, keys, the table of what each sample does, the wanted set
and its limits) are in `design/terrain-states.md`.

## 2D and 3D

Within the 3D's reach the 3D wins every pixel it draws, by a stencil: it is
drawn first and marks its pixels, and the 2D draws only where it is unmarked.
So no 2D is meant to stay in front of 3D, and the pixels the 2D still shows are
where the 3D is missing. The finest column nodes in the 3D's reach stand in for
it: their pixels are sampled as a class of their own and ask for the 3D at
their point.

Some visible artifacts are accepted as long as they don't linger (they keep
producing signal until gone): a thin band of 2D above the 3D's skyline, far 3D
showing through a 2D hill until the hill's own 3D is made, and walls filled in
toward the camera.

**The 2D's density.** The level rule `d / 128` within the handover (1,024) and
`d / (64√2)` beyond, never finer than the cap (the spacing at the handover,
8: 512-unit nodes), steps of 2× (√2 sets where they fall, aligned with the
3D's 8-to-16 step). Far surfaces are simplified to a tolerance of 4 pixels and
given skirts, so neighbours' borders leave no crack. The view radius is 2¹⁷.

## Decisions

Settled, so they aren't reopened by accident.

- **Stored ids carry generations** (v0.2.21): node,
  sibling set and render item ids, checked wherever a stored id is used (a
  goal actor's target, an in-flight mark, a seen sample naming an item),
  since ids are reused at once and work or samples can outlive them.

- **Only seen children are made on an upgrade**; the rest get probes.
- **Each node keeps its own coarse mesh**, rather than falling back to its
  parent's fine mesh: going coarse stays per sub-cube.
- **Water needs no refinement.** The item-ID target never sees translucent
  water, but open sea is flat at sea level, on a cell boundary at every level,
  so coarse and fine draw it alike; certain water is one box at any size, and
  shores come from the terrain's opaque faces, which are seen. A water-only
  octant stays coarse. Revisit only if a coarse-to-fine water seam shows.
- **The mesher treats outside a node as air.** A neighbour's drawn resolution
  isn't known when a node is meshed, so a boundary face can't be culled
  against the neighbour's data; boundary faces also close the cracks between
  neighbours at different resolutions.
- **Probes stay black** with the seen-samples view off, until invisible ones are
  scoped.
- **Rejected:** sinking the 2D below the 3D (it shows the boundary); a
  per-fragment world-space mask of 3D-owned volume; punching holes in the 2D
  mesh; an invisible, strobed 2D probe drawn visibly as a fallback; a
  duplicated probe-material 2D mesh; a distance cutoff for the flagged 2D.
- **Removed, and why:** boundary-face picks and neighbour masks (the probes,
  samples and sweep cover them); reading back the occlusion test's visibility
  bits (nothing used them); revealing a solid node by sampling it again (a
  solid node is an ordinary node, so nothing is sampled twice); sky-pixel gap
  picks (idle once the world is staged, and blind looking up from a cave).

## Open

- Whether the rungs' radius (`rungRadius`) should be shared with the 2D's
  level rule (`levelK`).
- Holes above ground with no probe (a mesh not installed, an eviction, a
  jump): the 2D backstops them through its samples. The 2026-12-17 jump
  measurement (from three baseline scenarios, landing at sea) found no
  sky-coloured hole from 3 to 600 frames after it; only a start-up gap of
  about 100 sky pixels at `standing-ground-3d` until frame 400 to 800.
- The remembered surface extremes are never evicted and must be invalidated
  where a chunk is altered (remembering is fine).
- Edits: remaking a node must discard its ancestors' held meshes; player
  builds, often a block thick, may want another downsampling rule.
- Generation off the frame thread: a cube request takes 20 to 180 ms there, so
  a frame with one has a long tail; meshing is on it too.
- Neighbour cells past a node's faces, for normals that agree across node
  boundaries (`versions.md`, v0.3: a deeper apron, a Brick of any shape, the
  fringe).
- How structures and builds appear beyond the 3D's reach (above).
