# Octree overhaul: the full working document (history)

The proposal as it stood at 0741366, before it was cut down to design intent
(`proposals/octree-overhaul.md`): the options weighed, each step's agreed details,
built notes, measurements and tuning. Kept for reference; not authoritative.
Some names in it have since changed (the gap picks, `gaps_check`, `gap_picks.h`
and the Right Alt+G view are the seen samples, `seen_check`, `seen_samples.h`
and Right Alt+S).

---

# Octree Design

[Ed. note: To be installed in design.md once settled. Before install
we'll remove blow-by-blow content and focus on capturing design intent
not the process which got us there. We'll minimize deep discussion of
current state; how to get from where we are today to the settled design
is a question for our version tracking not design directories. When
installing the design, we'll look for state octree/spatial-subdivision
content in other design docs and review updates together.]

[Ed. note #2: Much of what's here is really applicable to "the terrain
trees" (including the quadtree) but I started the document to plan
change to the octree and didn't go back and generalize the wording.]

## Overview

The octree is a data structure fixed to world coordinates which performs
3D spatial subdivision. Its tree roots are arranged on a cubical lattice
2^cubeRootLog2 apart (current value of cubeRootLog2 is 10, but hasn't
been tuned/carefully evaluated) spanning the entire world's extent of
10^9 voxels in +/- x, y, and z. The finest subdivision is currently
64 units on a side, the size of a chunk.

There's no point in subdividing empty space; our subdivision needs are
driven by the world's contents:

1. Voxel data: The octree allows us to look up voxel data in Brick form.
   Later, Chunk actors and whatever other storage strategy we implement.
   This is what makes the world editable and simulable. This category
   also includes classifications of the node based on the voxel data it
   is supposed or confirmed to hold, e.g. certainly all-air or guessed
   to be all-water.
2. Meshes: A 3D depiction of the portion of the world contained in an
   octree node's volume. This is what makes the world drawable.
3. Samples: Probes of world-generation data points such as height and
   solid/not-solid. This informs the refinement process of the octree.

These items are decoupled from one another and an octree node might
contain any combination of these types of data, or none.

An octree branch may have voxel data at multiple layers in the same
branch. Only full-detail voxel data is canonical for the world; coarse
voxel data is probes or approximations. These could be saved/loaded if
that saves time & effort over regeneration, but they're not a source
of truth. All voxel data not at full detail can be purged without
permanent loss of information. Voxel data at full detail can also be
purged without permanent loss of information if it arose entirely from
worldgen and has not been subsequently modified.

An octree branch may also have meshes at multiple layers in the same
branch. It will support storing 2 meshes in a *single* node: coarse
and fine. "Coarse" and "Fine" here are relative to a resolution also
stored in the octree node, e.g. a resolution-3 node has fine cells
4 units on a side and coarse cells 8 units on a side (resolution-N:
coarse cells 2^N units on a side, fine cells 2^(N-1)).

Currently we don't persist samples in octree nodes; sampling informs
the creation of other objects (bricks & meshes); however we may choose
to persist samples in some situations later. (One exception today,
outside the trees: the Surveyor's probe cache keeps the probed ground
height at each tile's centre, per tile size, in a small clipmap around
the viewpoint, so plans don't probe the same tile twice.)

The full ramifications of client-server multiplayer on the octree haven't
been mapped out. A server should hold no meshes because it doesn't draw.
A server's octree's fine detail regions will be driven by the needs of
multiple players while on a client, most octree updates will be driven
by the needs of the local player. It's unclear whether single-player
will have one octree for both voxel data and meshes, or two on either side
of a communications protocol.

## Octree vs Presence Bubble

The octree is fixed in world coordinates; the "presence bubble" is the set
of concentric spheres that determines what 3d is visible to a (possibly
moving relative to the world) viewpoint/observer like a player, at what
level of detail, and eventually also what aspects of the world will be
executed/simulated/editable as opposed to props in the distance. This
document will focus on the terrain-loading and LOD roles as simulation
isn't yet implemented, but the term "presence bubble" is intended to
reflect a wide range of viewpoint-relative activities. Much of our
viewpoint-specific functionality is devoted to maintaining the illusion
that the whole world is equally detailed and alive, though this is a
technical impossibility.

The presence bubble's concentric spheres correspond to different levels
of detail at different distances from the player. The intersection of
the mobile bubble with the static octree creates a moving fringe of
octree refinement, as we often subdivide data & meshes to finer levels
of detail when the bubble crosses them. However, we want this refinement
to be *data dependent* (in the case of worldgen, *terrain dependent*)
to avoid useless subdivisions like finely subdividing empty sky in order
to approximate the surface of a presence-bubble sphere with cubes.

## Terrain Tree Tenets

**Find what's visible**. The truly 3D nature and nigh-indefinite extent
of our world make it imperative to efficiently identify the small subset
of nearby space which is visible. Volume increases so quickly with radius
that we could easily exhaust memory & GPU resources with an indiscriminate
approach to loading and drawing the player's surroundings. The terrain
tree must enable this search for the visible surface.

**Fast spatial queries**. The octree's main role is to allow rapid
inspection of volumetric space, including point, ray, and volume-based
queries. Its implementation should use best-in-class algorithms,
well-optimized, as call volume will be high.

**No one cares about subdividing empty space.** Octree APIs don't allow
direct inspection of the skeleton of the octree, as mere subdivision is
purposeless. APIs must insist on, and callers must provide, semantic
information guiding the query e.g. finding the smallest node with
meshes containing a given point, or determining which node along a ray
is the first to be not-yet-generated.

**Represent uncertain as well as certain assessments.** We often won't
know for sure exactly what's present in a volume unless we sample at
the finest possible detail (1 sample = 1 voxel). Nevertheless, knowing
that a volume is "probably all water" or "mixed" is useful information
for rendering and guiding further refinement.

**The octree is the Surveyor's drafting table.** The Surveyor has the
complex job of scheduling spatial activities (sampling, building,
rendering, simulating, retiring, etc) against the world. The octree
is the board which helps it manage this activity; in a multithreaded
design the Surveyor will likely be the octree's sole writer, and
possibly its sole reader. [Today we don't stick to this sole-writer
principle exactly since we haven't built the multithreaded Actor
framework, but we should be wary of entanglement.]

**Minimize full-tree walks.** Walking the entire octree should be low
frequency event, used for cleanups and housekeeping. If we need data
frequently (e.g. every frame) or want to be able to plan in small
increments to avoid lag spikes, we should propagate counts, metrics,
and other information up the tree at node write time. For events
which must happen outside the current planning pass, we should log
commands to a buffer rather than ask other subsystems to search for
them via traversal.

## Proposed Designs

### Draw Detection Requirement

Designs below presume we can detect whether a mesh has been actually
drawn, as opposed to marked drawable and sent to the GPU. Culled vs
not-culled would be a workable signal, but given the coarseness of
culling, testing whether pixels have actually made it to the screen
is a more useful signal. This doesn't need to be exact--we can keep
costs down with stochastic approaches like the pixel-hashing we use
to determine when the background has been rendered. The signal also
doesn't need to be immediate--a delay of a few frames is tolerable,
as the processes described here are asynchronous in nature.

An item-ID buffer optimized for coarse/stochastic readout is a likely
solution. This may be merged with the pixel-hashing grid we use to detect
pixels drawn at infinite distance if the shapes of these designs are
sufficiently similar.

### Smooth LOD Refinement

Design sketch:
- Two layers of detail (coarse & fine) possible in every presence
  bubble layer. Innermost is resolution-1 (1x & 2x), then 2x & 4x,
  etc. out to 8x & 16x (for 1,024-unit nodes centered within 2,048
  units of the viewpoint).
- There's also resolution-0 which is always 1x, since there's no
  0.5x. This is used, for example, for the 3x3x3 chunks around the
  player. It bypasses the refinement process described below, since
  only one detail level is available.
- Sampling is at 64x64x64 as before, but meshing approach changes.
- When we mesh a 64x64x64 area (at any resolution) we construct 16
  meshes corresponding to its 8 sub-cubes: for each sub-cube, both
  fine (32x32x32) and coarse (downsampled to 16x16x16). Initially
  we install the 8 coarse meshes for drawing. [We might generate
  the 16x16 meshes when we sample the *parent*, or split the
  parent's fine 32x32x32 mesh if splitting a mesh is quicker than
  resampling; the child's 32x32x32 meshes involve a samping grain
  not visible to the parent.]
- When a coarse mesh is seen (pixels actually drawn, detected
  stochastically since that's probably faster) we flag that
  subcube as visible and switch its GPU-installed mesh from the
  coarse to the fine mesh.
- When the presence bubble dictates that a node should refine
  overall (i.e. it's in a nearer LOD tier), we don't refine all
  8 subcubes to greater detail; we refine only the visible ones.
  As soon as the *visible* subcubes are meshed, we install their
  (coarse) meshes on the GPU in place of the parent's.  Refinement
  to their fine meshes takes place as above, based on visibility;
  even if a cube was visible, we don't start out assuming any of
  its 8 subcubes will be visible.
- Whether we retain meshes at the parent level for when the
  player again moves farther away is TBD, but they're removed from
  the GPU pool.

### Visibility Probes

A placeholder octant that the plan wants (one not certain or guessed to
be air) gets a probe: a box whose only purpose is to tell whether that
octant's volume is in view. Seen, the octant is made; until then nothing
of it is meshed. Probes are cheap (one instanced cube draw for all of
them) and versatile: they find holes inside chunks, and an unmade
neighbour behind a visible chunk boundary is a placeholder too, so they
may take over much of what the gap candidates and face picks do today
(see "One visibility fill" below).

- **Shape:** the parent's mesh bounds in that octant (its sub-cube
  mesh's `meshBounds`, kept when the parent's meshes leave the GPU), so
  the probe stays close to where the surface was and is no more visible
  than it must be. A mostly buried octant's probe stays hidden.
- **Seen:** some of the probe's front faces pass the depth test against
  the frame's opaque depth: a ray from the camera enters the box before
  reaching anything drawn, so some of the octant's volume is in view.
  Probes behind transparent water count as seen (they are). A camera
  inside a probe's box (or the box crossing the near plane) counts as
  seen, decided on the CPU, since no front face draws there.
- **Read back** as the visibility bits are: a per-probe flag, cleared
  each frame, read after the frame's fence (a frame or two late).

A progression, each stage seen working before the next. (Revised, step 6e:
probes are drawn into the item-ID target and detected by the seen samples, so
they are opaque while they stand, black, and magenta with the gaps view on.
Stage 2 would return as a separate probe pass doing the per-tile pick itself,
so that they are invisible with the view off; not scoped. Stage 3 is not
planned.)

1. **Fully visible.** Probes drawn as opaque magenta boxes (the colour of
   the infinite-floor pixels) in the G-buffer pass, like any geometry:
   they write depth and colour, so they cover what is behind them, and
   the process can be watched. A probe's fragment shader, with early
   fragment tests, stores its seen flag (`seen[probe] = 1`; every
   surviving fragment writes the same value, so no atomics). It may
   over-report: a probe fragment drawn before terrain that later covers
   it still counts. Stage 2 is the exact one.
2. **Rasterized, ID only (invisible).** After the second G-buffer pass,
   once opaque depth is final: the same instanced draw, front faces
   only, depth-tested (less or equal) with depth writes off and no
   colour attachments, so probes never hide terrain or change the image.
   The same seen flag. A dev toggle draws them magenta again.
3. **Not rasterized.** Probes as GPU items with a box and no mesh,
   tested by the occlusion pass's box test against the depth pyramid,
   their result in the visibility bits; no fragments at all. Adopted
   only if its accuracy holds against stage 2: with both running, the
   box test's false positives (seen by the box, not by the raster) per
   frame are the measure. A false positive costs a refinement, never a
   hole.

A per-probe flag buffer rather than the item-ID target: a probe writing
its ID would hide the IDs of the terrain behind it from the stochastic
sampling, and could be seen at pixels the sampling never picks.

### Non-Visible Loading

[Still in progress]

### 2D vs 3D

(Owner, 2026-12-12.) Inside the 3D's reach (2,048 units) the 3D wins
every pixel it draws, by a stencil, so the 2D shows only where the 3D
has drawn nothing; and the pixels the 2D still shows are the signal for
where the 3D is missing. The 2D mesh already fits the terrain's
surface, steep slopes included, and the GPU already picks visible points
on it stochastically.

What this replaces, and why: where both are drawn, the 2D was sunk below
the surface by its error so the 3D wins (b5), and the 2D was hidden
where per-node coverage said the 3D drew its whole footprint. That
leaves three problems:
- the sunk 2D reads as a shallow hole in the 3D terrain where both show,
  marking their boundary;
- slivers of the 2D's triangles show in the 3D's concave corners;
- coverage is decided per node, so a surface straddling two stacked 3D
  nodes leaves the 2D unsunk under them (case 4).

**Assumptions** (owner, 2026-12-12), which the design leans on:
1. No 2D is meant to stay in front of 3D: where both exist, the 3D is
   always the one to show.
2. Some visible world-fill artifacts are expected by voxel players and
   are fine as long as they don't linger: detection may be
   probabilistic and a little late, but every artifact must keep
   producing signal until it is gone.

**The stencil.** Each G-buffer pass draws the 3D strictly before the
2D. 3D fragments write stencil 1; the 2D, unsunk, passes only where the
stencil is 0, so it never lands on a pixel the 3D drew, whatever the
depths. A 2D triangle poking out in a 3D concave corner falls on a 3D
pixel and is rejected. The 2D blocks inside the handover, drawn today in
the 3D's indirect quad draw, get their own draw after the 3D. The depth
buffer gains a stencil (`eD32SfloatS8Uint`).

**Detection.** One mechanism, today's walk (`Terrain::firstAlong`: a
sampled pixel's ray walked from the camera through the tree, the first
unmade node it reaches requested), fed from three sources:
- *seen samples on in-reach 2D items:* the 3D isn't drawing there;
- *seen samples on 3D items:* a 3D node farther than the ground on its
  ray means something nearer isn't drawn as 3D (a 2D hill in front of
  far 3D, hidden by the stencil, gets no samples of its own);
- *today's gap and face picks:* sky below the horizon, and a drawn face
  against unmade space at its node's boundary.

A walk ending at a drawn or decided node (made, or classified uniform)
requests nothing: for a 2D sample, the 2D lying slightly above the 3D
there. In front of the ground the first unmade node may be air; to
settle with 6a's details: whether the walk passes it, or starts where
the ray meets the ground (`TerrainView::groundAlong`, the true surface),
so the node holding the ground is requested directly.

**What is accepted, to be looked at:**
- *The 2D above the 3D's skyline:* where the 2D lies above the 3D at a
  silhouette against the sky, those pixels have no 3D, so a thin band of
  2D shows over the 3D's outline (about half a block near the viewpoint,
  more farther out). Its samples land in drawn nodes and request
  nothing.
- *Far 3D through a 2D hill:* a 2D hill whose own 3D isn't made, in front
  of 3D that is, shows the far 3D where it drew, until the samples on
  that far 3D bring the hill's 3D in (owner: try it visually).

**To get right:**
- *The occlusion pyramid* is built after the first G-buffer pass, which
  draws the 2D; unsunk, the 2D could hide 3D just below it from the
  occlusion test. The pyramid is built from the 3D's depth alone,
  between the first pass's 3D and 2D draws (or from a copy of depth
  there).
- *The second G-buffer pass* draws newly visible 3D after the first
  pass's 2D, where the stencil can't help: both may show for a frame or
  two. Minor; marking the 2D's pixels with another stencil value would
  let that 3D overwrite them.

**Water.** The 3D's opaque sea floor sets the stencil, so the strip of 2D
drawn over the 3D's water (`coast.json`) goes wherever the floor is
drawn.

**Retired:** sinking and the coverage bookkeeping (b5), case 4's
failure, and tiles (the 2D's cap-sized column nodes marked 3D or 2D by
their centre's height, unread since the stencil).

**Cost.** The stencil test is nearly free, and early stencil rejects
the 2D's covered fragments before shading; the 2D's vertex and raster
work in the reach stays (6b's to reduce). The walks are CPU only, a few
dozen more a signal run, on the signals' schedule and backoff.

**Considered and set aside (owner, 2026-12-12):**
- *Sinking:* it shows the boundary.
- *A per-fragment mask of 3D-owned volume* (a world-space bit grid
  tested in the 2D's shaders): data structures in world coordinates are
  expensive and error-prone, when the 2D mesh and stochastic sampling
  already find the points that matter.
- *Punching holes in the 2D mesh* where 3D nodes are drawn: a re-mesh of
  large column nodes on every change in the 3D, clipping at box planes,
  and installs kept in step.
- *The in-reach 2D as an invisible, strobed probe,* drawn visibly only
  as a fallback (from frustum entry, or gap samples, until clean probe
  rounds), with both drawn in the outer band (1,448 to 2,048): the
  stencil gives per-pixel exclusion without the hide state, and the
  fallback doubled both meshes across whole items. A strobed invisible
  2D draw without the stencil stays the backup should the walks on 3D
  samples miss hidden 2D.

## Open Questions

- **Water and refinement.** An opaque item-ID buffer never sees
  translucent water, so "seen" can't gate water's refinement. Proposed:
  a node known to be water always refines. To inspect: whether that
  holds for nodes guessed (not certain) to be water, and whether mixed
  water/land nodes need a signal from the translucent passes.
- **Seams between coarse and fine meshes.** A coarse (16³) sub-cube
  mesh beside a fine (32³) one, or beside a neighbour at another
  resolution, sits up to a coarse cell off it, so cracks can show sky
  or 2D. Likely answer: skirts on 3D meshes, as the 2D has
  (`terrain_mesh.h`). To review with the downsampling rule, which
  decides whether the coarse surface lies above or below the fine.
- **Coarse/fine toggling.** A sub-cube switched to fine can be hidden
  behind a neighbour's coarse surface (the fine surface may sit lower)
  and, if "unseen" switched it back, flip every few frames. Needs
  hysteresis in the switch and/or a limit on back-and-forth toggles.
- **Unseen children.** Settled (owner): when a node refines, all 8
  children exist (the tree branches strictly 8 ways, as today), but only
  the seen ones are made; the rest stay placeholders, bare boxes with no
  data or meshes, as unmade children are today. Once the seen children's
  coarse meshes are installed they replace the parent's, and nothing is
  kept installed for the unseen octants: not being seen, they leave no
  hole now. Each gets a visibility probe (above) unless certain or
  guessed to be air; when a probe is seen, its octant is made. Still open: how much the parent keeps
  off the GPU (its other meshes, its samples), a memory against
  performance and smoothness trade-off for the detailed design.
- **Holes after a turn, and the release's aim.** v0.2.16's aim is that
  lag shows as coarseness, never as a hole. Turning toward an unseen
  octant shows a hole for the probe's detection delay (a frame or two of
  readback) plus meshing and install, or, with fully visible probes, a
  magenta box; only the eager chunks are exempt. To decide: an exception to the aim for octants that were out
  of view, or a fill fast enough that such holes are rare and brief.
- **One visibility fill.** Today two mechanisms fill what is missing:
  gap candidates (sky below the horizon) and face picks (a drawn voxel
  against unmade space at a chunk boundary); unseen octants add a third,
  a hole inside a chunk. Ideal (owner): one mechanism. Sketch: from
  sampled pixels (the item-ID sampling's), walk each pixel's ray from the
  camera to the depth drawn there (infinity for sky) and request the
  first unmade node it passes through. Sky is a ray to infinity through
  unmade space; a visible boundary face faces the camera, so its unmade
  neighbour lies between the camera and the face; an unseen octant lies
  in front of whatever is drawn behind it. Most of it exists
  (`Terrain::firstAlong`, the gap picks' per-tile sampling). Needed: the
  drawn depth at each picked pixel (walks clipped there instead of
  running to the 3D's reach), picks from any drawn pixel, and
  placeholders' guesses honoured (one guessed air passed through, as
  certain air is). With visibility probes, the walk may only be needed
  where there is no placeholder to probe (space beyond the tree's
  nodes); to settle once probes work.
- **Retreating.** Leaning (owner): keep a parent's coarse meshes off the
  GPU for a quick reinstall when the viewpoint moves away again; we are
  less bound by general memory than by compute and the GPU.
- **Latency, spread on purpose.** Each level waits for meshing, an
  install and a few frames of visibility feedback before the next. That
  latency is expected, and spreading the costs of sampling and meshing,
  probing visibility and GPU installs over frames is a goal. The eager
  nodes around the player keep it out of ordinary play (teleports to new
  vistas are rare).
- **Sub-cube meshes: a gamble to profile.** More meshes, but not 8× as
  many installed on average, since only seen sub-cubes refine. Smaller
  meshes cull better and carry fewer underground quads; greedy merging
  stops at smaller boundaries, so more quads, against coarser terrain on
  average. Edits will rebuild 32³ meshes, far cheaper than 64³. Profile
  item counts, quads and draw cost before committing.
- **Fine meshes built with the coarse.** Settled (owner): the 16 meshes
  of a 64³ grid are made together, fine ones held off the GPU until
  their octant is seen. Meshing time matters far less than GPU time and
  the frame rate (meshing will be multithreaded), so nothing is gained
  by meshing fine on first sight, which would also add latency.
- **The downsampling rule** (32³ to 16³): which voxel wins in a 2×2×2
  block (majority, any solid, the top one). It decides silhouettes,
  whether thin features vanish, and whether the coarse surface lies
  above or below the fine (seams, toggling, the 2D/3D coverage test).
  To discuss as part of the design.
- **1:1 detail.** The design needs a way to say "no LOD at all, 1:1
  detail" (the eager chunks around the player); "resolution-0" is one
  way, not settled. With it: whether such a node's sub-cubes are still 8
  items or one 64³ mesh, which sets the visibility feedback's grain near
  the player.

## Implementation Plan (sketch, for review)

Steps in order, each agreed before it is built, each with its tests and
its measurement in `releases.md`. Mapped onto v0.2.16's steps: this
document is e; steps 1–5b are f (a basic implementation with smooth LOD
transitions); step 6a is g (the 2D and 3D's fighting); 6b to 7 follow
within f and g's work. Open questions are settled at the step that needs
them, noted in brackets.

1. **Measure the gamble first** (no change to the game). Mesh the 3D at
   `ground-3d.json`, `mountains.json` and `far-field.json` both ways: as
   today (one 64³ mesh per leaf) and as 8 sub-cubes of 32³ fine and 16³
   coarse. The baseline is today's tree as built, which already leaves
   children guessed buried unmade (b6's guesses), not every wanted leaf
   made. Compare items, quads, mesh pool bytes, and the G-buffer pass's
   cost with each drawn (HD 620). A visibility oracle stands in for the
   refinement cascade (a sub-cube is fine where its volume shows pixels):
   first today's visibility bits with each leaf's mesh split into its 8
   sub-cube items (conservative, an upper bound on what is installed),
   then the item-ID buffer's exact count if the upper bound is marginal.
   Per made node, quads by octant, seen against unseen, and how many of
   the unseen octants' quads lie below the surface (cave walls and the
   like inside nodes made for their surface, which today are meshed at
   full resolution). Standing at 8 headings per place, and walking
   `walk.json`'s path with "seen" held over a window of frames. Try the
   candidate downsampling rules on the coarse meshes and look at them.
   [Sub-cube meshes: a gamble to profile; the downsampling rule.]
   Go or no-go on sub-cube meshes before step 3.
   - **Results** (2026-12-12, branch `octree`; `terrain.subcubeStudy`,
     `scenarios/study/`; HD 620, Release; each view once, standing; the
     conservative oracle, so the estimate is an upper bound on what is
     installed):

     | place, 8 headings | quads, estimate vs today | quads below the surface (of today's) | items vs today | G-buffer, today → estimate |
     |---|---|---|---|---|
     | far-field | 80.8% | 53.9% | 4.65× (+6.6 probes) | 6.31 → 5.83 ms |
     | ground-3d | 83.5% | 61.9% | 4.70× (+5.5 probes) | 5.28 → 5.24 ms |
     | mountains | 84.3% | 53.6% | 5.07× (+9.1 probes) | 7.50 → 6.93 ms |

     Per view the estimate ranges from 29% of today's quads (far-field,
     looking back at 180°) to 96%; looking along the ground, 80–93%.
     The G-buffer pass (both passes, the 2D included) gains 0–0.6 ms, up
     to 2.6 ms in one view (mountains at 270°: 11.19 → 8.57).
   - **Below the surface, by depth and octant** (four views): half or
     more of today's 3D quads lie a cell or more below the surface
     (checked against `Terrain::heightAt`: 364,113 against 364,660 of
     489,048 at ground-3d, 90°), most of them 64 or more units down (the
     crust holds: 1–8 units down only 7,000–10,000 a view). Up to two
     thirds of them are in octants wholly under the surface (their top
     under the lowest surface over their columns), which the box test
     mostly calls seen (60–90% of such octants): too generous an oracle,
     likely from the depth pyramid's coarse levels around silhouettes.
     Counting those octants unseen, as an exact oracle likely would, the
     estimate falls from 80–90% of today's quads to roughly 49–70% (by
     hand, not measured). The owner chose to build regardless (owner,
     2026-12-12): a better architecture for LOD and for edits even at
     today's cost, with levers left to cut quads further.
2. **Draw detection for meshes.** Extend the gap-pick pass: at its
   sampled pixels, read back the item ID and depth (an R32UI item-ID
   target written by the opaque G-buffer pass). Per item, the frame it
   was last seen, a frame or two late. Telemetry: pixels sampled, items
   seen per frame, and the time from an item's first visible frame to
   its being reported seen. Translucent items get no signal yet. [Water
   and refinement.]
   - **Built** (2026-12-12, branch `octree`; owner: a trickle like the
     gap picks, telemetry downstream): GB3 widened to R32, the item id + 1
     in its high 16 bits (`kMaxItems` must stay below 2¹⁶, a
     `static_assert`); per screen tile 2 seen samples a frame, pixels
     chosen by the CPU when it resets the gap picks' buffer, written by
     that pixel alone in the lighting pass (item, depth), read back with
     the picks; per item its last-seen frame (`Renderer::itemLastSeen`).
     Metrics: `render.seen.recent` (items seen within 60 frames),
     `render.seen.new`, `render.seen.delay` (frames from the box test
     turning an item visible to its first sample; items never sampled
     aren't counted). The image is unchanged (0 of 921,600 pixels differ
     at mountains, lavapipe); no validation errors; on the HD 620 at
     ground-3d the G-buffer passes are unchanged and lighting 1.57–1.58
     ms against 1.53 (choosing the pixels by a hash in the shader had
     cost 0.1 ms). At mountains (lavapipe) 116 items seen within 60
     frames, the delay's median 1 frame, p99 43.
3. **The node model.** A node's resolution, and per sub-cube a coarse and
   a fine mesh slot (installed, held off the GPU, or none); the 1:1 mark
   for the eager chunks [1:1 detail]. The tree's own validation and
   query APIs, so tests and dev views stop walking its structure from
   outside [tenet: no skeleton inspection]; tests moved to them as they
   are touched, not all at once. The states and transitions written into
   `design/terrain-states.md`'s table before the code, as v0.2.16 b did.
4. **Sub-cube meshing.** The seen samples change with it (owner,
   2026-12-12): drawn pixels compete for each tile's samples as the gap
   picks' candidates do, so a tile with anything drawn always yields one,
   each item's chance its share of the tile's drawn pixels; a 64-bit key
   (`shaderBufferInt64Atomics`, on the HD 620 and lavapipe): random bits,
   the item id + 1 (16) and the pixel's index in its tile (18); 30 random
   bits to start, which can flex. 64-bit atomics are required (owner,
   2026-12-12: the effective target is varied Linux and Windows platforms
   of the last decade, not the HD 620 specifically; a 32-bit item-only key
   is the fallback if that changes), checked at device creation with a
   clear error. A read-first `atomicMax` (`if (key >
   pick) atomicMax(pick, key)`) keeps the exact maximum while skipping
   the atomic once the tile's maximum is high (the gap picks can use it
   too). Each sub-cube its own item, a sample's item names its octant, so
   no depth is needed for seen; step 6d's ray walks bring depth back (a
   resolve pass, or 16 bits of it). Until this step, step 2's samples
   (pixels chosen by the CPU, item and depth read back) keep step 3's
   octant-by-position mapping working.
   The mesher makes the 16 meshes per 64³ sample
   grid (8 fine, 8 coarse by the chosen downsampling rule), with skirts
   on 3D meshes [seams]. Drawn as today's rule says, coarse first; no
   visibility gating yet. Checks: `gaps_check`, captures at the scenario
   places against today's, the seam report.
   - **Built** (2026-12-12, branch `octree`; owner: fine at once, coarse
     first with the seen switch in step 5, skirts there too; the study to
     `attic/prototypes/subcube-study/`): each 3D node's 16 meshes made
     together (fine split by octant, coarse from the downsampled Brick),
     held in the view, an item per octant with fine quads, installed fine;
     a uniform Brick's node (a water box) one item. The seen samples: drawn
     pixels compete by a 64-bit key, the subgroup's winner found in 32
     bits (random bits, then lane) so one lane per subgroup reads the
     stored key and does the atomic; seen by item. Captures match the
     earlier ones but for single pixels (mountains 5, far-field 1,
     ground-3d 4, coast 46 near the water), no validation errors; 3D items
     at ground-3d 29 (11 nodes), mountains 399. The lighting pass at
     ground-3d (HD 620): 1.92 ms against 1.57 with the CPU-chosen samples
     (a 64-bit read and atomic on every drawn pixel had cost 2.88: the
     subgroup reduction took most of it back; 0.09 of the rest is the
     second sample, about 0.27 the hash, the fetch and the vote on every
     drawn pixel). Accepted for now (owner, 2026-12-12: no
     micro-optimization until the design's broader shape settles); options
     noted for later: one sample a tile, every other pixel each way
     competing, or a compute pass over the G-buffer.
5. **Seen switches coarse to fine, and gates refinement.** A seen
   sub-cube's fine mesh replaces its coarse one, with hysteresis and a
   limit on toggles [coarse/fine toggling]. A node wanting to refine
   makes only the children whose sub-cubes were seen; the rest stay
   placeholders, each with a fully visible probe (stage 1); the parent's
   meshes leave the GPU once the seen children's coarse meshes are
   installed, kept off it for retreating [unseen children; retreating].
   New draw-rule cases, one by one, each with a test. Measured: meshes
   installed and quads drawn per frame, standing and walking, against
   step 1's figures; probes drawn and seen; time to full detail after a
   teleport; telemetry on toggles.
   - **Agreed** (owner, 2026-12-12): coarse first, fine on the first seen
     sample, one way in this step; seams capped isotropically on coarse
     meshes (`design/terrain-states.md`, "Sub-cubes"); only seen children
     made, the guesses and b6's candidates removed (the parent's octant
     quads decide which unmade children get probes); the swap per node;
     probes as ordinary items, magenta; parents' sub-cube meshes held for
     retreating (once terrain is editable, remaking a child discards its
     ancestors' held meshes).
   - **Built** (2026-12-12, branch `octree`): sub-cubes install coarse
     (fine in always fine nodes, or where the coarse mesh is empty) and
     switch to fine on the first seen sample (a new version of the same
     item; a node is ready once each item has a mesh installed); coarse
     meshes carry isotropic seam caps; the guesses, `childGuesses` and b6's
     candidates are gone, an upgrade making only its seen children
     (`Terrain::seenChild`) and the rest getting probes, opaque magenta
     boxes (a `probe` block, its texture from `tools/gen_block_texture.py`)
     whose seen samples request their child (`Why::Probe`); an upgrade's
     parent's sub-cube meshes held and reinstalled for a downgrade
     (`Terrain::setReinstall`, no request). Invariant 17; cases 6 and 20
     restated, 22 retired, 24–26 new. Release and Debug 37/37; no
     validation errors (lavapipe). At mountains standing (HD 620): the 3D
     330,607 quads against step 4's 524,923, the G-buffer pass 8.86 ms
     against 10.51, the GPU's total 13.92 against 16.31; 279 sub-cubes
     coarse, 267 fine. Walking mountains: 4 children made by swaps, 2 by
     probes, 8 probes standing, 5 nodes' meshes held, 260 switches.
5b. **Coarsening, with hysteresis** (owner, 2026-12-12: a fast follow to
   step 5, for memory and a lid on quad counts): a fine sub-cube back to
   coarse once unseen long enough, with a limit on back-and-forth toggles
   [coarse/fine toggling].
   - **Agreed** (owner, 2026-12-12): a sub-cube is fine while all hold:
     seen within its timeout, within its band's fine reach, and its
     coarse mesh not empty; an always fine node's sub-cubes are fine
     regardless. Otherwise it is coarse. Every switch is a new version of
     the same item, the old mesh drawn until the new one is installed, and
     both meshes stay held off the GPU, so switching makes nothing.
     - *Timeout.* Coarse once unseen for T seconds, T starting at 4 (the
       clock, not frames: the frame rate varies). The sampling rate makes
       this a screen-size rule too: 96 samples a frame, 2 a tile of about
       33,000 pixels at 1600×1000, so a sub-cube covering `a` pixels is
       sampled about 2a/33,000 times a frame, and one of 100 pixels about
       every 3 seconds at 60 fps. Those near the threshold would toggle by
       chance, hence:
     - *Backoff.* A sub-cube seen again within 2T of its timeout coarsening
       it has its T doubled, to at most 60 s; one seen again later has its
       T back at 4. This bounds how often any sub-cube toggles.
     - *Fine reach.* Within each rung's band, from half its radius r to r
       (Full's band taken as r/2 to r too, its inside eager or fine), a
       sub-cube is coarse beyond fineReach × r/2 from the viewpoint,
       seen or not, by its centre, with the rungs' hysteresis (coarse past
       fineReach × r/2 × (1 + h), fine again inside fineReach × r/2).
       fineReach is √2 by default (owner, 2026-12-12), the band's
       midpoint in on-screen size: a cell's on-screen size is cell ÷
       distance, so the cells then range from 0.71 to 1.41 times today's
       largest (fine at the band's inside edge) in every band, twice the
       smallest whatever the threshold; fineReach is a quality knob
       (1.5, half by radius: 0.67 to 1.33). Switches at 181, 362, 724 and
       1,448 feet with the default rungs; 2-unit cells from 181 feet.
       `terrain.fineReach` in a scenario tries another. It gives nearly the
       profile of rung radii at 0.71 of today's, by sub-cube swaps between
       meshes already made in place of node splits; the fine meshes beyond
       it are held unused until the viewer nears them.
     - Distance switches don't count toward the backoff. The seen octants
       the tree hears are unchanged (refinement still follows what was
       seen).
     - Deferred: a lid on fine quads (the least recently seen coarsened
       past a budget), unless the verdict matrix shows a need; retreating
       whole nodes once their children go unseen.
     - Risks accepted (owner, 2026-12-12: to be judged by eye): coarse
       meshes cover most of what is seen, so the downsampling's vertical
       bias shows more; at a band's outer edge a downsampled coarse mesh
       meets the next band's natively made fine one at the same cell size,
       the downsample fatter, a step of up to a cell (as unseen coarse
       sub-cubes there do today); 16-unit cells from 1,448 feet to the 2D
       (step g's to judge).
   - **Built** (2026-12-12, branch `octree`): `TerrainView::refreshSubCubes`
     after each read-back's samples; a sub-cube's seen time in seconds,
     its timeout, its last timeout coarsening and its lock; an always fine
     node's sub-cubes switched to fine if they were coarse.
     `SurveyorRules::fineReach`, `coarsenAfter`, `coarsenAfterMax`;
     `terrain.fineReach` in scenarios; telemetry `terrain.coarsened`,
     `terrain.backoffs`, `terrain.subcubes.locked`. Cases 27–29. Release
     and Debug 37/37; no validation errors (lavapipe, walking mountains).
     HD 620, one run each, the fine reach at √2 against 2 (the timeout
     alone; 2 still locks 41 sub-cubes standing, whose centres lie past r):
     | | √2 | 2 | step 5 |
     |---|---|---|---|
     | Mountains standing: 3D quads | 216,464 | 301,750 | 330,607 |
     | G-buffer, ms | 7.40 | 8.47 | 8.86 |
     | GPU total, ms | 12.44 | 13.56 | 13.92 |
     | Sub-cubes coarse (locked) / fine | 376 (251) / 154 | 271 (41) / 243 | 279 / 267 |
     | Timeouts / backoffs, 15 s | 16 / 12 | 29 / 23 | — |
     | Walking mountains (640×360): 3D quads | 208,443 | 299,223 | — |
     | G-buffer / GPU total, ms | 5.28 / 6.77 | 6.44 / 7.93 | — |
     | Timeouts / backoffs | 37 / 12 | 69 / 23 | — |

     Standing still, most timeouts are followed by a sighting within 2T
     (12 of 16): sub-cubes near the sampling's size threshold, as
     expected, which the backoff slows.
   - **Looked at** (owner, 2026-12-12, HD 620): good; 2-unit cells from
     181 feet not jarring; 16-unit cells at the bounds of what's workable,
     not beyond. Left to fix: the visible step up from fine to coarse.
   - **Downsampling, agreed** (owner, 2026-12-12): point sampling in place
     of "solid if any cell is", whose coarse surface stood ½ to 2 fine
     cells high on slopes (the max of four columns, rounded up). Each
     2×2×2 block takes its minimum corner's kind, as the Cartographer's
     cells take their minimum corner's sample, so the coarse mesh nearly
     matches the next band's native one; the average height is kept to
     within half a fine cell at any slope, thin features vanishing or
     staying by alignment. Natural terrain only: player builds, often a
     block thick, may want another rule once terrain is editable (owner,
     2026-12-12). Rejected for now: a majority vote with hashed ties (zero
     mean, but bumps on flat ground and a mismatch with native Bricks).
   - **Built** (2026-12-12): `sub_cubes::downsample` point sampled, a solid
     block's material the corner's column's topmost solid in the block
     (the block's topmost overall took a higher neighbour's dirt, patches
     of it on mountain slopes in the first capture); fine meshes carry caps
     too (`sub_cubes::addFineCaps`: a fine cell solid beside fine solid over
     coarse air), each mesh's caps buried beside its own kind. Against
     native Bricks made at twice the spacing, parents of 128 to 1,024 at
     four places (`testDownsampleMatchesNative`): 0.22%, 0.49%, 1.34%,
     1.99% of the cells not air differ in kind, solid in each alone within
     47:53, no top differing in material; the old rule 0.99%, 1.53%,
     4.00%, 5.46%, 98% solid in the downsample alone. HD 620, one run
     each: mountains standing 220,785 3D quads (216,464 before), G-buffer
     7.04 ms, GPU total 11.87; walking 219,752 quads, 5.49 and 7.15 ms.
     Release and Debug 37/37 (one Release `gaps_check` failure in 0.1 s,
     at start, not reproduced in two runs); no validation errors.
   - **Seam lighting** (owner, 2026-12-12, HD 620): artifacts at fine-to-
     coarse steps remained, seen only where slope normals blend in, and
     almost all gone with the ramp pushed out: the slope normals. Two
     causes: caps had none (lit by their axis amid sloped lighting), and
     each mesh's normals came from its own Brick at its own cell size (a
     coarse mesh's smoothed over twice the units, on the blockier
     point-sampled Brick). Built: `slope::Field`, the fine Brick's
     occupancy, giving the fine mesh's normals, the coarse mesh's
     (`slope::ofCoarse`: per exposed coarse cell, its 2×2×2 block's fine
     gradients summed) and the caps' (fine caps their cell's, coarse caps
     their block's). Coarse tops against the mean of the fine normals over
     their block's columns (`testSeamNormals`, made-up ground): rolling
     5.2° before, 2.0° after; steep 9.4°, 5.1°; rugged 16.0°, 6.1°.
     Not done: normals across node boundaries (each Brick's box clamped at
     its edge), left unless the artifacts show at band edges.
     Looked at (owner, 2026-12-12, HD 620): the artifacts addressed.
   - **Verdict matrix** (2026-12-12; HD 620, Release, one run a view;
     `attic/prototypes/verdict-matrix/`): `main` (6ceb1df) against
     `octree` (step 5b). The study's views stood high and looked down, so
     new ones near the ground, as in play (owner, 2026-12-12): per place,
     4 spots within 2,000 feet on land at the local median height, at eye
     height, level, 2 opposite headings each (24 views, 1280×720); a walk
     per place, landing every 8 frames (`=`), run twice.

     | place, 8 views (mean) | G-buffer, ms | lighting | GPU total | 3D quads | 3D items | meshing, ms (plan staged) |
     |---|---|---|---|---|---|---|
     | far-field | 4.98 → 4.24 | 1.49 → 1.93 | 9.40 → 9.14 | 115,051 → 43,755 (38%) | 20 → 72 | 35 → 194 |
     | ground-3d | 5.47 → 4.24 | 1.46 → 1.77 | 9.84 → 8.96 | 198,378 → 73,795 (37%) | 36 → 167 | 60 → 236 |
     | mountains | 5.78 → 4.59 | 1.50 → 1.87 | 10.30 → 9.43 | 194,320 → 71,868 (37%) | 32 → 137 | 43 → 212 |

     - The heavy views gain most: the GPU's total 15.72 → 12.62 ms at
       mountains' heaviest, 13.03 → 10.18 and 12.44 → 9.98 at ground-3d's;
       the worst view of the 24, 15.72 → 12.62. Light views (under 9 ms)
       lose up to 0.45 ms: the seen samples' lighting cost (step 4, +0.3
       to 0.45 ms) outweighs a small G-buffer gain there.
     - Meshing: a node's median 0.75 → 5.53 ms (max 2.01 → 7.32): the
       fine mesh's normal field, the split, the downsample, the coarse
       mesh, its caps and normals. On the main thread.
     - Walking (frame p50 16.6 ms, vsync, both): p99 at mountains 46.6 →
       56.8 and 48.6 → 54.8 ms; far-field 32.0 → 32.0 and 32.5 → 37.4;
       ground-3d 25.3 → 24.8 and 25.9 → 23.3. The GPU's total walking:
       mountains 9.09 → 8.44, far-field 7.75 → 6.98, ground-3d 7.07 → 7.23.
       The worse p99s are likely the meshing (the GPU's p99 at mountains
       12.0 against main's 13.1), not measured directly.
     - Held off the GPU: at most 5.8 MB of quads (a heavy view); the mesh
       pool's occupancy about the same (mean 0.164 → 0.153).
     - Not yet judged: the look (owner, HD 620).
   - **Committed** (owner, 2026-12-12): the approach is adopted. It looks
     much better than `main`, handles LOD smoothly, and gives visibility
     detection; the CPU cost is the right trade (3–7+ cores available in
     ordinary use against one GPU). The lighting pass and meshing are to be
     made cheaper later. The branch moved to `main` (a fast-forward), work
     continuing on `octree`.

6a. **2D vs 3D** (owner, 2026-12-12; the "2D vs 3D" section; v0.2.16's
   g). The stencil: 3D strictly before 2D in each G-buffer pass, the 2D
   (blocks in their own draw) passing only where the 3D drew nothing;
   the occlusion pyramid from the 3D's depth alone. Detection by
   today's walk from three sources: seen samples on in-reach 2D, seen
   samples on 3D, the gap and face picks (the core of 6d's one
   visibility fill, brought forward); whether the walk passes air in
   front of the ground or starts at it, settled with the details.
   Sinking, the coverage bookkeeping and tiles retired. Cases written and tested one by one: case 4, the 2D over the
   3D's water, a 2D hill in front of drawn 3D, a turn through unseen
   directions within the reach, a walk. Looked at: the 2D above the
   3D's skyline, far 3D through a 2D hill, and how long each lasts.
   Measured: the in-reach 2D's G-buffer cost before and after (the 2D's
   whole share today, HD 620, six matrix views near the ground: 0.66 to
   4.84 ms of the G-buffer pass); requests by `Why`; hole and
   see-through pixels over a turn and a walk, and how long they last.
   - **Agreed details** (owner, 2026-12-12), in three stages, each built,
     tested and shown before the next:
     - *Stage 1, the stencil* (rendering only). The depth buffer becomes
       `eD32SfloatS8Uint`, its stencil cleared by the first G-buffer pass
       and kept by the second; passes that only read depth (the pyramid,
       lighting, translucency) read its depth aspect. Every 3D pipeline
       (quads, cutouts, the probes) writes stencil 1; the 2D's pass only
       where it is 0 and write none. The 2D gets draw arrays of its own
       (opaque, cutout), column-node items flagged 2D, and in-reach ones
       (column nodes touching the reach, set by the plan) flagged too.
       Order: the first pass draws the 3D visible last frame, then the
       2D beyond the reach (it can never be nearer than in-reach 3D, so
       it stays an occluder in the pyramid, as today); the pyramid; the
       second pass draws the 3D newly visible, then all visible in-reach
       2D (so the pyramid holds no in-reach 2D, which could hide 3D just
       below it, and no 3D is drawn after in-reach 2D). An ordering
       question, nearly free: no separate measurement. Sinking and b5's
       coverage bookkeeping are removed, not kept as an optimization:
       with the stencil they no longer protect correctness, and "wholly
       covered by 3D" is the question the GPU now answers per pixel
       (should drawing covered 2D cost much, hiding by a per-item GPU
       flag of fragments that passed, re-checked about once a second, is
       6b's). Every made column node is drawn; tiles still decide what is
       made until stage 3. Accepted: far 3D behind a 2D hill is no longer
       culled by it, drawn and shown through it until its 3D is made.
       Tested: sinks gone, case 4 restated (the 2D never drawn over a
       pixel the 3D drew), the cases that leaned on sinking or coverage
       rewritten, lavapipe without validation errors. Looked at: the 2D
       above the 3D's skyline, far 3D through a 2D hill. Measured against
       today on the matrix views: the G-buffer pass, the 2D's share, 3D
       items drawn, 2D triangles culled by the pyramid.
       - **Built** (2026-12-12): the depth buffer `eD32SfloatS8Uint` (a
         depth-only view for sampling; the graph's attachment layout
         `eDepthStencilAttachmentOptimal`, the image the stencil attachment
         too); the 3D's mesh pipelines write stencil 1, the 2D's (blocks,
         cutouts, far surfaces) pass where it is 0; the 2D's command arrays
         3 and 4 (surfaces from 5); `Renderer::setTerrainKind` (GpuItem
         flags bits 2, 3) from `TerrainView::terrainKinds` (a column node's
         items 2D, in the reach where its footprint meets a cube root's);
         the in-reach 2D never drawn in the first pass. Sinking removed
         throughout (the view's sinks, `Renderer::setSink`), and b5's
         coverage hiding. Cases 2 and 3 restated (a partly covered column
         node drawn; the column nodes drawn the same with the 3D hidden),
         case 4 holds (both drawing a point: the column node's items the
         in-reach 2D), its expected failure gone; `testView` restated.
         Release and Debug 37/37; no validation errors (lavapipe). The
         stencil checked on captures of mountains s0-180, each settled
         1,500 frames and the dev features toggled at the end (runs
         reproduce exactly): of the 122,213 pixels the 3D draws, 691 change
         by more than 8 with the 2D drawn, all within 4 pixels of where the
         3D draws nothing (the haze's blur); none inside.
         HD 620, the 24 ground views against the matrix's `octree` runs
         (one run each), means of 8: both G-buffer passes far-field 4.33 →
         4.33 ms, ground-3d 4.33 → 4.41, mountains 4.68 → 4.90; the GPU's
         total 9.14 → 9.18, 8.96 → 9.05, 9.43 → 9.66. Walking mountains
         8.44 → 9.29 and 8.43 → 9.24. Most of the rise is more 3D drawn,
         made by face picks (mountains s0-000: 0 → 25 chunks by face, 3D
         items 58 → 176): with the stencil a 3D node's boundary faces below
         the ground (its outer walls, outside reading as air) win over the
         2D ground in front of them, so they show through it and offer
         face picks, and the 3D fills in toward the camera (stage 2's aim,
         arriving early, through walls seen until it does; inferred from
         the telemetry, not yet seen in a capture). The 2D triangles the
         pyramid culls fall in some views (far-field s3-315: 95,757 →
         233), the in-reach 2D no longer occluding; drawing all 2D in the
         second pass, and no split at all, measured no better.
       - **Looked at** (owner, 2026-12-12, HD 620): not obviously a visual
         problem. The walls' fill and its cost accepted for now (an
         unanticipated cost of the stencil); options kept: boundary faces
         not writing the stencil, by a shader's stencil value
         (`VK_EXT_shader_stencil_export`, likely not on NVIDIA) or a draw of
         their own.
     - *Stage 2, detection* (owner, 2026-12-12: the samples kept few, so
       each gives the CPU little more than a pixel and a depth, and the CPU
       does the rest; mechanisms kept orthogonal). Each seen sample
       carries its depth: the lighting pass already reads it where it
       offers the sample, and the winning lane packs about 14 bits of
       log-encoded distance into the key's free bits (the random bits
       moved to the top, so they still decide the winner; steps of about
       0.09%, ±1 unit at 2,048). The CPU unprojects pixel and depth into a
       world point P with the frame's matrix (kept for the picks already).
       - *A sample on in-reach 2D* requests the 3D node containing P, and
         nothing else (owner, 2026-12-12: one rule to keep in mind):
         nothing nearer on its ray can be undrawn ground (the 2D is drawn
         wherever the 3D isn't).

       No sample carries a guarantee (owner, 2026-12-12): they are a
       stochastic stream, and what matters is the aggregate, a wrong region
       going on yielding samples, across pixels, frames and viewpoints,
       until enough of them land where a request helps. Measured that way:
       how long hole and see-through pixels last over a turn and a walk.
       - *A sample on 3D* walks its ray from the camera to P (`firstAlong`)
         and requests the first unmade cell: for a 2D hill hidden by the
         stencil in front of drawn 3D. Accepted as a slow fix for now
         (owner): with nothing to tell unmade air from ground, the walk may
         request air cells in front first, a cell a run, before reaching
         the hill. Considered and set aside: height grids of the reach's
         column nodes kept on the CPU to test the cells (about 3 MB), and
         the strobed invisible 2D draw without the stencil.
       - *The gap and face picks* as today.

       A `Why` per source.
       - **Built** (2026-12-12): the seen samples' keys carry 14 bits of
         log-encoded view distance (bits 34–47, the random bits moved to
         48–63; within 0.05% from 0.05 to 131,072 units, `testGapKeys`);
         `TerrainView::requestFromSamples` after each read-back's samples:
         a sample on in-reach 2D requests the node containing its point
         (`Why::Sample2D`), one on 3D walks its ray to just before its
         point and requests the first unmade cell (`Why::Sample3D`), at
         most 16 walks a call, rotating; telemetry `terrain.made_by.
         sample2d`, `sample3d`, `terrain.sample_requests_us`. Cases 32 (4 of
         4 points on the in-reach 2D with their 3D unmade requested and
         made) and 33 (3 of 3 samples on far 3D with unmade cells before
         them requested). Release and Debug 37/37; no validation errors.
         HD 620 against stage 1, the 24 ground views (means of 8): both
         G-buffer passes far-field 4.33 → 4.97 ms, ground-3d 4.41 → 5.23,
         mountains 4.90 → 5.47; the GPU's total 9.18 → 9.96, 9.05 → 9.92,
         9.66 → 10.32; 3D items 86 → 158, 160 → 295, 156 → 209; chunks made
         by 2D samples 13, 30, 21 a view, by 3D samples 7, 16, 8. Walks: the
         GPU's total +0.1 to +0.7 ms; frame p99 far-field 36 → 48 and 33 →
         50 ms, ground-3d 25 → 40 and 23 → 43, mountains 54 → 51 and 56 →
         53 (more 3D meshed on the main thread). The requests' CPU time a
         read-back: p50 50–100 µs, p99 under 0.3 ms (one of 2.4 ms). More
         3D because the 2D's samples now ask for it wherever it shows within
         the reach, out to 2,048, while tiles still stop at the handover's
         1,024 for what else is made: some of stage 3's 3D arriving early.
     - *Stage 3, tiles retired.* Tiles no longer decide anything: the
       3D has been planned by distance everywhere since v0.2.15, made only
       where something asks; their `hidden` flag is unread since stage 1;
       only tests read which are 3D. So the stage is a removal: the
       Surveyor's tiles and the flag, the tests that used them reworked;
       a turn and a walk measured for hole pixels.
       - **Built** (2026-12-12): `Surveyor::markTiles`, `tiles3D()`,
         `SurveyorRules::tiles` and `TerrainNode::hidden` removed, the
         stale comments with them. The quadtree marked out unchanged: its
         column nodes (boxes and detail) fingerprinted over six viewpoints
         at two places, identical before and after (3,186 and 2,553
         nodes). Tests: `fill3D` and the cases ask for the ground within
         the handover in place of the 3D tiles; cases 1, 9 and 19, 17
         restated (the ground drawn everywhere; 3D released by moving
         away, its ground drawn at once and back again, 480 points, none
         undrawn; ground outside every cube root drawn, 3,216 points);
         `testTiles` reduced to its last check (`testHighAbove`: nothing
         3D made from 3,000 above); `testRungs` and `testUnderground`
         without tiles. A scenario `turn` event (degrees a frame over a
         frame range). Release and Debug 37/37; no validation errors.
         HD 620, a full turn in 240 frames at each place's first ground
         spot, settled 600 frames first, against standing the same length
         (two runs each): frames with hole pixels (the gap candidates)
         ground-3d none either way; mountains 84% of frames turning, up to
         23 pixels, against 1 pixel standing every frame; far-field the
         same 351 pixels standing and turning, there before 6a too (on
         `main` and the matrix's runs alike; to look into apart). Frame p99
         turning 46 to 81 ms against 19 standing (the 3D the turn brings in,
         meshed on the main thread). Walks against the matrix's (before
         6a): ground-3d no holes either way; mountains 504 → 461 frames of
         840 with hole pixels, at most 7; far-field p99 415 → 351.
6b. **2D sampling, optimized** (owner, 2026-12-12): the 2D's density
   halved from the handover on, as the 3D's cells grow there.
   - **Built, to look at** (2026-12-12): `SurveyorRules::levelKFar` (64;
     the level rule d / 64 from the handover, d / 128 within it, the cap
     kept at 8; `terrain.levelKFar`), the far surfaces' early stop and
     tolerance following it (`far_tolerance::LevelRule`: a node first
     drawn at s × 128 within the handover, else s × 64, no nearer than the
     handover). Measured: the 2D's triangles fall far less than its
     samples, the far surfaces being simplified to a tolerance in pixels
     (`farPixels`, 4), which at any distance is the same in units as
     before: at far-field's camera 505,165 → 437,330 (nodes about half,
     triangles a node about double; beyond 32,768 more, 44,025 → 83,372),
     the 2D's meshing 252 → 187 ms. HD 620, six ground views (one run
     each): triangles −10% to +22% by view, both G-buffer passes within
     noise; with `farPixels` 8 too, triangles about halved (−21% to −48%)
     but the G-buffer passes only 0.1–0.25 ms less. So the 2D's G-buffer
     cost at ground level is mostly not its triangles; the halved density
     a CPU saving (fewer nodes and requests, less meshing). To decide by
     eye (owner): keep d / 64, and whether `farPixels` goes up.
   - **Looked at** (owner, 2026-12-12): d / 64 too much: the coarser
     octaves dropped the 2D below the 3D. Aligned instead: the 2D's 8-to-16
     step at 1,448, with the 3D's locked 16-unit cells, then the same
     angular density on out (twice the range, half the detail): d / 64√2
     from the handover (16 to 2,896, 32 to 5,793). Steps stay 2× (node
     sizes are powers of two, and grids at every spacing share sample
     positions); √2 sets only where they fall. At far-field's camera
     459,873 triangles (505,165 at d / 128, 437,330 at d / 64), the 2D's
     meshing 239 ms.
   - **Agreed** (owner, 2026-12-12): it looks good; the right LOD against
     distance for the 2D.
   - **Then, performance tuning** (owner, 2026-12-12), in order: the fixed
     full-screen passes; overdraw in the G-buffer pass (suspected on the
     HD 620); empty indirect commands (every array's slot walked a draw);
     the draw distance against the haze. (Meshing off the main thread is
     planned apart, later.)
     - *The fixed passes* (HD 620, ground-3d s0-000: lighting 1.71 ms,
       present 1.29, blur 0.74, the pyramid 0.61). Throwaway builds found
       them limited by full-screen memory traffic, not instructions: the
       pyramid's depth reads 0.43 ms of its 0.61 (a gather no help, its
       levels past the first 0.05); present 1.0 ms of its 1.29 in its reads
       and arithmetic (the translucency targets about nothing, mostly
       empty; the tone curve about 0.15). The haze computed in the lighting
       pass and handed over in HDR alpha, so present reads no depth, saved
       0.0–0.1 ms net (present −0.15, lighting +0.05–0.1): reverted (owner:
       not worth it). Built instead: the HDR and haze targets
       R11G11B10F (4 bytes a pixel, from RGBA16F's 8; no alpha, so the
       light-count heatmap's tint moves into the lighting pass, applied
       before tone mapping, paler; no fallback format, owner: near-universal
       support, the startup check names it). Captures within 1 level of
       RGBA16F's on terrain, 2 in the v0.1 scene (no banding). The 24 ground
       views (means of 8): blur 0.76 → 0.55 ms, present 1.32–1.39 → 1.27–
       1.33, lighting unchanged; the GPU's total −0.26 ms at the median
       view (0.01 to 0.53).
     - *Overdraw* (`--count-fragments`: pipeline statistics around each
       G-buffer draw group). At ground level nearly all of it is the 3D's
       quads: 2D blocks are never drawn there, the far surfaces drawn last
       are rejected early, the second pass is about nothing. At 720p against
       360p (the same geometry) the first G-buffer pass is a fixed part
       growing with the 3D's quads (1.4 ms at 30k, 4.0 at 198k) and a part
       with the pixels (2.5–3.3 ms). Lavapipe's counts understate the
       HD 620's (far-field s3-135: 1.71 a screen pixel against 2.17).
     - *Empty indirect commands:* about 50 ns each on the HD 620 (every id's
       slot in every array, both passes: 0.15–0.25 ms a frame at 485–736
       ids); `drawIndexedIndirectCount` costs nothing for slots past its
       count. Compacting by atomics (the c2 plan's counts) lost the item-id
       order, which had drawn near items first: the 3D's fragments 2.17 →
       3.39 a pixel, the first pass 0.8–2.0 ms slower. Built instead
       (owner, 2026-12-12): compacted in distance bands, the G-buffer's quad
       arrays (3D and 2D, opaque and cutout) appended by band, each band
       drawn nearest first, up to its count (order within a band free); the
       translucent array and the surfaces one region each. 16 bands, half
       an octave each from 16 feet (the last from 2,896), against 8 an
       octave. Never full: each band a region of every id (24 MB of
       commands for 16 bands, from 4.3). HD 620, two runs each (first
       pass / GPU total, ms):

       | view | fixed slots | 8 bands | 16 bands |
       |---|---|---|---|
       | mountains s0-180 | 7.14 / 12.15 | 6.69 / 11.73 | 6.41 / 11.55 |
       | mountains s3-315 | 6.25 / 11.05 | 5.63 / 10.43 | 5.32 / 10.28 |
       | ground-3d s1-225 | 6.76 / 11.78 | 6.47 / 11.53 | 5.72 / 10.89 |
       | ground-3d s2-270 | 5.14 / 9.73 | 4.49 / 9.14 | 4.13 / 8.98 |
       | far-field s0-180 | 4.34 / 9.38 | 4.21 / 9.32 | 4.05 / 9.35 |
       | far-field s3-135 | 5.86 / 10.88 | 5.01 / 10.08 | 4.83 / 10.05 |

       The 3D's fragments a pixel at far-field s3-135: 2.17, 1.74, 1.65.
       The second pass, mostly empty bands, 0.26–0.34 → 0.36–0.42 ms with
       16. The draw list's pass 0.035 → 0.06 ms.
       Then (owner, 2026-12-12) the second pass unbanded (its few newly
       visible items in band 0): the second pass 0.35–0.42 → 0.16–0.23 ms,
       but the first slower by about as much, the GPU's total −0.12 to
       +0.02 (judged by the total: the passes' timestamps don't separate the
       indirect draws' cost cleanly). Cutout arrays keep their bands (leaves
       to come). Tried and not kept: 32 bands (the 3D's fragments 1.60 a
       pixel, totals within noise of 16); bands of 1,024 slots with a spill
       region of every id for a full band's overflow (5.6 MB, tested by
       forcing 4-slot bands: identical captures), but far-field s0-180's
       total 0.15–0.25 ms worse than with full-size bands, unexplained.
     - *Draw distance against the haze* (owner, 2026-12-12). The full radius
       stays: a dev toggle drawing only to half of it (65,536) changed at
       most 15/255 of a pixel on 18 views (the haze there h = 0.70), saved
       0–0.45 ms (the far 2D is cheap: its density falls as 1/distance) and
       1–40% of the triangles (most from 20,000 up), nothing at eye height;
       removed. The haze's scale L went from 63,030 to 100,000 (F kept at
       1.25 × the radius), chosen by eye on `ocean-horizon.json`. The haze's
       two exponentials cost nothing measurable (a linear stand-in: present
       1.33 → 1.36 ms, within noise). The far terrain's density had read the
       default haze's contrast, so moving L would have added triangles: it
       now reads (1 − d / R)², floored at 5%, a rule of the view radius
       alone, within 0.02 of the old curve to a quarter of the radius and
       about 2× coarser than it at three quarters. Triangles at 10 views,
       before and after: +0.02–0.05%; GPU totals within noise.
     - *Far surfaces' skirts* (owner, 2026-12-12: the 2D's gaps, long
       ignored, closed before the signals are measured again). The gap
       candidates at far-field (239–351 pixels in every frame, before 6a
       too) were cracks between neighbouring far surfaces: each node
       simplifies its own border, so two neighbours' border polylines
       disagree (different vertices kept, and a finer side's samples
       between a coarser side's), and where one is higher a ray from the
       other side passes under its edge and out to the sky. Each far surface
       now gets a skirt (`meshColumnSurface(..., skirts)`): a lowered copy of
       every border vertex (same x, y, material and normal) and a flap
       between neighbours, facing out, hanging by the edge's depth, the
       larger of 2 × the node's tolerance and 2 × the edge's steepest step
       between neighbouring samples, at least 1 unit: local, the mesh still
       depends on the node alone. The depth comes from
       `beacon_tests --assess-cracks`, which meshes the plan at a camera and
       measures how far each node's border stands above its neighbour's:
       up to 3.4 tolerances against a same-size or finer neighbour and up to
       11.5 against a coarser one (the finer side's samples between the
       coarse side's, which no tolerance bounds), about 2.6 spacings at
       most over five places; depth 2 and 2 leaves no border open at all
       five (1 and 2 does as well; 1 and 1 leaves 8 of 2,500 open). Tested
       (`testFarSurfaceSkirts`: the copies, the lowering, the flaps facing
       out, a flat sea's minimum, and no shared border left open at
       far-field and mountains; the test fails with the skirts shallower).
       Triangles +7–11% (far-field's 2D 460,039 → 498,469, memory 4.46 →
       4.84 MiB); HD 620, six ground views, 3 runs each: the G-buffer
       passes +0.01 to +0.04 ms, the GPU's total +0.00 to +0.05 (within
       noise). Gap candidates at far-field 239 → 0 (standing and walking;
       at mountains s3-315 43 → 0), the 55 pixels that changed there all
       the sky's colour before. Chunks made by gap picks in far-field's
       walk 80 → 4 (71 → 4 standing): they were chasing cracks; Sample3D
       made 22 → 62, so about 37 fewer chunks in all. The picks' backoff
       no longer runs there (`terrain.signal_us` 111 values → 0).
6c. **The lighting pass, optimized** (owner, 2026-12-12). Surveyed and
   closed (owner, 2026-12-12: far from the end-state lighting, so no
   performance work here unless a win is obvious; none was). Nothing built.
   - *Where the time goes* (HD 620; ground-3d 270°, far-field 135°,
     mountains 180°; each piece removed alone in a throwaway build, 3 runs):
     the pass takes 1.70–2.03 ms. The seen samples cost 0.32–0.56, the gb2
     read 0.14–0.26, the sun's BRDF against Lambert 0.10–0.20, the gb1 read
     0.07–0.16; with all four removed 1.08–1.14 ms is left, reading albedo,
     depth and the id and writing HDR (about 16 bytes a pixel at about
     13 GB/s). The seen samples' share, and the subgroup-gating fix that
     recovers all of it, are in 6d's entry, to be done with its review of the
     terrain signals.
   - *gb2 moved to the material table* (tried, not kept). Roughness,
     metallic and reflectance are per-material constants copied into every
     pixel; read from the table by GB3's id instead, with gb2 narrowed to one
     `R8_UINT` byte holding the boundary face (the G-buffer shaders no
     longer bind the table). Six ground views, 3–6 runs each: the lighting
     pass −0.08 to −0.12 ms, the G-buffer pass +0.00 to +0.13 (no gain from
     writing and clearing 3 bytes a pixel less; the same with an `R8_UNORM`
     target), the GPU's total −0.09 to +0.05 (mean −0.03); captures within
     1/255 (6–8% of pixels), no validation errors. Probably a cost per
     fetch and per write, not per byte (the attachment and the fetch both stay),
     or a flat image the GPU compresses already; not tested. Left as it is
     (owner: not worth reopening the G-buffer layout for it). The design's
     layout reserves gb0's alpha for material AO and lists gb2 for per-texel
     roughness and metallic (`design/render.md`, render/gbuffer-layout), so
     moving them to the table would have to be undone once authored PBR
     textures arrive.
   - *Not pursued:* 8-bit normals (0.04–0.08 ms, banding risk on slopes), a
     cheaper sun BRDF (0.10–0.20 ms, changes the look), light clustering (the
     test scenes have no point lights; when a scene has more than about 8).
6d. **Invisible probes, and one visibility fill** (its walks on seen
   samples brought forward into 6a). First, with the sweep (owner,
   2026-12-12): a survey of every mechanism that detects missing terrain
   or changes what is drawn, deciding which are needed and how they fit
   one framework (what each detects, its source on the GPU or CPU, the
   request or switch it makes, its priority, its cost), written down
   before anything is built (written up in `design/terrain-states.md`,
   "What feeds the terrain"; the survey itself is `attic/terrain-signals.md`). The inventory to start from:
   - *planned:* the Surveyor's plan by distance (rung radii, splits and
     merges, one rung at a time, hysteresis); the eager chunks; tiles (to
     retire in 6a stage 3); the 2D's level rule and cap;
   - *GPU-sampled:* gap picks (sky below the horizon) and face picks (a
     drawn face against unmade space, by the neighbour masks), walked on
     the CPU; seen samples (sub-cube switches and seen octants; 6a's 2D and
     3D sample requests); the visibility bits (occlusion, read back);
     probes (stage 1, magenta);
   - *state-driven:* upgrades by seen children (swaps), held meshes
     reinstalled for retreating, coarsening by timeout and the fine
     reach, reveal (a gap's ray through empty cells to a certain solid),
     certify (exact surface extremes proving air), water boxes;
   - *planned here:* the background sweep, invisible probes (stages 2, 3).

   And whether shader subgroups can cut the sampling's cost in the
   lighting pass (1.92 ms at ground-3d against 1.57 without the seen
   samples, step 4): the gap picks do an `atomicAdd` and an `atomicMax`
   per candidate pixel, which a subgroup reduction (`subgroupAdd`,
   `subgroupMax`, one atomic a subgroup) could cut, as the seen samples
   already do; the seen samples still hash on every drawn pixel, which one
   random draw a subgroup could replace (a lane chosen among the
   subgroup's drawn pixels by ballot, the subgroup's key weighted by its
   count, as u^(1/n), so each pixel's chance stays uniform). Measured on
   the HD 620.
   - *Measured in 6c's survey* (owner, 2026-12-12: to be done with this
     review, not before). The seen samples' cost is 0.32–0.56 ms of the
     lighting pass (1.70–2.03 ms) at ground-3d 270°, far-field 135° and
     mountains 180°, the largest piece: the rest is the G-buffer reads
     (gb2 0.14–0.26, gb1 0.07–0.16) and the sun's BRDF (0.10–0.20), over
     about 1.1 ms of memory traffic. Offering from only a fraction of
     pixels saves nothing (1 in 16: 1.96 against 2.03 ms), since every
     subgroup has a drawn pixel and does the 64-bit read and atomic. Whole
     subgroups chosen by a hash of their first pixel and the frame's seed
     (one uniform branch: `hashPixel(subgroupBroadcastFirst(x, y), seed) %
     N == 0`) saves all of it at N = 16 and 64: 2.03 → 1.50 and 1.48,
     2.02 → 1.47 and 1.45, 1.70 → 1.40 and 1.39 ms, with the same seen
     items (`render.seen.recent` 162/162, 61/61, 78/79) and sub-cube and
     sample-request counts within a few (3 runs each). A tile still gets
     its 2 samples a frame; its candidates are those of the chosen
     subgroups, random each frame, so an item's chance stays its share of
     the tile's drawn pixels. Candidates a tile: about 19,200 pixels over
     the subgroup's size over N (75 with 16-wide subgroups at N = 16; fewer
     with wider ones). A compute pass over a sparse set of pixels (step
     4's option) would add a dispatch and a barrier for no more saving.
     The gap and face picks stay per pixel: they run only on sky and
     boundary pixels and need to find small holes exactly.

   Then the background sweep (owner,
   2026-12-12): a few rays a frame (about 10) from the player, walked as
   the picks are (`firstAlong`, the first unmade cell requested) out to
   1,024 units (the handover), not the reach's 2,048 (owner, 2026-12-12:
   the sweep covers the region meant to be 3D; the band from 1,024 to
   2,048 is left to the 2D/3D handoff and the 2D's samples), in
   directions spread over the sphere but weighted toward the horizon (on
   dimensions with a 2D, as Terra) and toward the player's movement,
   increasingly with speed; their requests the lowest priority, served
   from what the build budget leaves after the focused signals. Not a
   detector of detail (fine sub-cubes still follow seen samples and the
   fine reach; owner, 2026-12-12: "seen" keeps meaning drawn in the
   frustum, not visible from the player's position, which a CPU ray can't
   tell at sub-cube grain), but the base that makes "nothing lingers" hold: every
   surface node visible from the player's position is eventually
   requested (a node's wait about 0.1–0.14 s at 10 rays a frame, before
   occlusion; the rays' own cost about 0.1 ms a frame), so the focused
   signals need be fast and relevant, not complete together. Its cost is
   what it requests: the air shell within the reach made once, kept down
   by the weighting and by stopping rays at the 3D's vertical extent.
   Probes to stage 2
   (rasterized, ID only), then stage 3 (the box test) run beside it and
   compared; adopted if its false positives are low. Probes extended to
   unmade neighbours at chunk boundaries; the depth-clipped ray walk kept
   only for what probes can't cover [one visibility fill]. `gaps_check`
   reworked to the new signals (quiet within its limit, no hole left),
   and a turn check: a scenario that turns the camera through unseen
   octants, measuring hole pixels and how long they last [holes after a
   turn, and the release's aim].
   - **The sweep, built** (2026-12-12; owner: 4 rays a frame, tunable, face
     picks to go next, the Surveyor's probes later):
     `TerrainView::sweep` casts `SurveyorRules::sweepRays` rays a frame
     (`terrain.sweepRays`, 4) from the camera, walked by `firstAlong` to
     the handover (1,024); the first unmade cell is requested
     (`Why::Sweep`, `terrain.made_by.sweep`), a certain solid node reached
     through empty cells revealed. Directions from a seeded SplitMix64
     (runs reproduce): around the sphere with the height's sine the square
     of a uniform number (71% within 30° of the horizon, a uniform
     sphere's 50%), and, moving, `speed / (speed + 8)` of them (at most
     0.7) within 30° of the motion. Lowest priority: a sweep node is made
     only when nothing else is wanted (`Terrain::step3D`), a signal naming
     its node takes it over, at most 32 outstanding. What it asks for is
     mostly ground, not air (in the test scene 313 of 423 chunks mixed): it
     completes the 3D shell within the handover, so its cost is that of
     more 3D, and a Cartographer request is 20 to 180 ms on the frame
     thread. Unthrottled, at 4 rays a frame: 460 to 630 chunks in 20 s,
     the 3D items in view 357 → 544 (mountains s0-180) and so on (+150 to
     +240), the GPU's total +1.3 to +1.9 ms, frame p99 about 20 → 145 to
     235 ms. So its requests are charged to a credit that accrues at a share
     of each frame (`terrain.sweepBuildShare`, 0.1): a sweep node is made
     only while the credit isn't owing. At 10%, HD 620, six ground views
     (two runs): 37 to 55 chunks in 20 s, 3D items +0 to +62, the GPU's
     total +0.08 to +0.35 ms (mean +0.20), frame p99 20–26 → 65–73 ms (one
     request in a frame); at 30%, three views: 102 to 123 chunks, p99 93 to
     126 ms. The walks at 10%: 35 to 44 chunks, +0.07 to +0.15 ms, p99
     +15 to +25 ms. `gaps_check` runs with the sweep off (its measure,
     the signals going quiet, never holds while the sweep has ground left
     to ask for). Tests: `testSweep`.
   - **The sweep stops at what is made** (2026-12-12; owner's algorithm, the
     CPU's, over a GPU draw of the rays: that would need a probe drawn for
     every unmade node it should stop at). The first sweep passed through
     drawn ground (`firstAlong` treats a drawn cell as seen-through, right
     for a pixel's ray): of 281 asks over 300 rays, 12 were buried and
     most others behind made ground. Now `Terrain::firstVisibleAlong`,
     node by node: an unmade node on the ray is asked for and ends it
     (`Want`); a made node is passed only where the ray has line-of-sight
     to its exit through its occupancy, one bit per 2×2×2 block of its
     Brick set where any cell is solid (`occupancy.h`, 32³ bits, 4 KB, built
     with the Brick at install, kept on the node; water and air don't
     block), else it ends there (`Blocked`); a certain solid node ends it
     (`Solid`, revealed when the ray was clear to it); a node with no
     occupancy blocks. Over the same 300 rays at the seed: 52 asks, none
     buried, 248 ended by what is made. A ground-height stand-in
     (`heightAt`, the node's surface range) was tried and dropped: 20 to
     27 µs a call, 0.6 to 1.1 ms a frame, and wrong in caves. A want is
     now stored as the point it was asked at, and the build asks the plan
     again which node holds it when the plan's shape has changed (a split
     or merge, `resolveRequests`), so a want survives its node being
     split (tested; the box key it replaces was stranded by a split).
     HD 620, six ground views, two runs, against the sweep passing through
     made ground: the sweep 21 to 31 µs a frame, 59 to 82 chunks made in
     20 s (39 to 49 before), 3D items in view 5 to 47 fewer, the GPU's
     total −0.61 to +0.14 ms, p99 within noise; the walks within noise.
   - **Face picks removed** (2026-12-12; owner: the sweep first, the probes
     to replace them later). The boundary face's flag in gb2's alpha and
     its per-fragment computation in the G-buffer pass, the lighting pass's
     face offer and the pick key's kind bit, the neighbour masks (six
     `plannedAt` queries an item, on every change) with `Renderer::
     setSignal`'s face bits and the item's cell.w bits, `Why::Face` and
     `terrain.made_by.face`, and the face walk's longer reach are gone;
     the gaps view's face tint too. A chunk item's flag is its bit 0 only.
     HD 620, six ground views (two runs) against the sweep alone: the
     chunks the face picks made (18, 33, 11, 10, 0, 11 at the views) come
     instead from Sample3D (+5 to +16 at five views) and the sweep; 3D
     items in view 364 → 334, 328 → 292, 393 → 352 at three views and
     smaller changes (the 3D toward the camera that the walls' fills
     brought, no longer made at once); the GPU's total −0.26, −0.38, −0.48,
     −0.11, +0.02 and −0.04 ms, lighting −0.03 to −0.07; in the walks 3D
     items 197 → 142, 272 → 229 and the GPU −0.37 and −0.33 ms (far-field's
     unchanged). At 20 s the captures differ in 0, 0 and 75 pixels at
     three views: the same ground, the same walls filled, by other sources
     by then; how long a wall lingers is what the interim costs, not
     measured here (the probes' coverage measurement). No validation errors.
6e. **Probes for made nodes, replacing reveal** (step 1 built, 2026-12-12; decisions and states in
   `design/terrain-states.md`). A reveal makes a certain solid chunk again, a
   second full request (the noise sampled twice: 20 to 50 ms). Instead a
   solid chunk is made like any node, meshed at make time (both meshes per
   sub-cube, the occupancy grid kept), and each of its sub-cubes stands at
   a probe until a seen sample lands on it, when its coarse mesh installs;
   then fine as today. One probe per sub-cube of a made node; one box per
   unmade node. Detection is the seen samples, statistical; probes stay
   opaque while they stand (black, magenta with the gaps view on), so stage 3
   of "Visibility Probes" (the box test) is not planned and stage 2 (invisible)
   would need a separate probe pass, not scoped. The gap picks stay as
   they are for now. In steps, each accepted before the next:
   1. Solid chunks made as ordinary nodes with sub-cube probes; reveal,
      `revealed`, the Solid answer and `CellPass::Solid` removed; tests for
      a solid chunk made, its probes standing, a seen sample installing
      coarse, and the sweep ending at it by its occupancy. The gaps
      view's dots extended from the gap picks to the seen samples: a
      second `shown` array of 2 entries a tile beside the picks', filled
      from the latest readback's samples by slot and painted in
      `lighting.frag`; a debugging aid. First built as the samples that led
      to an action, held 30 readbacks; changed after trying it to every
      sample for one readback, slot 0 (the probes') yellow and slot 1 cyan,
      so the dots show where the sampling lands whatever the terrain does. Above ground
      this changes little (3 to 8% of the chunks made are solid); an
      underground scenario is needed to see an effect.
      - **Built** (2026-12-12): `contentOf` keeps a certain solid chunk's
        Brick (one more pass over the sampled grids for its cells; not
        yet timed); `plannedAt` answers Drawn for it; its sub-cubes start
        at `SubMesh::Probe` (their fine mesh's bounds as a box, magenta)
        unless the node is always fine, and the first seen sample on one
        installs its coarse mesh (`refreshSubCubes`); a sample on a probe
        also walks for unmade cells in front, as any 3D sample does;
        `Terrain::reveal`, `makeRevealed`, `revealed`,
        `PlannedAnswer::Solid` and `CellPass::Solid` are gone, and
        `firstAlong` ends Blocked at a certain solid chunk. Gauge
        `terrain.subcubes.probe`; new `scenarios/terrain/underground.json`.
        Tests: `testSolidChunks` (49 solid chunks, each with a Brick and an
        occupancy, all answering Drawn), `testSolidProbes` (232 sub-cubes
        at probes, 160 always fine at fine; a sample installed one alone);
        `testReveal` retired.
        HD 620, the six runs of `attic/terrain-signals.md` section 3 against
        before: chunks made by each source the same within a few (the sweep
        70 → 67, 60 → 63, 77 → 76; Sample3D 11 → 14 at one walk), 3D items
        in view 318 → 318, 212 → 214, 299 → 297, 135 → 136, 216 → 230,
        51 → 50, the G-buffer and lighting passes and frame p99 within
        noise. Underground (the new scenario, 1,200 frames): 56 chunks made
        by the gap picks, 454 3D items in view, 276,199 quads; the capture
        is a cave passage.
   2. Which made nodes start at a probe: by reason, not by content (agreed
      2026-12-12). A node made for no sighting, that is, one only the sweep's
      rays asked for, starts its sub-cubes at probes; one made because
      something was seen (a sample, a gap pick, a probe, a swap), or meshed
      again as a replacement, installs coarse at once; an always fine one
      installs fine. The sweep is the only case where nothing has shown the
      node. Built (`TerrainNode::unseen`, from the request's `Why` in
      `Terrain::install`; `testUnseenProbes`): HD 620, the six runs and the
      underground scenario against step 1: at the end of a run 63 to 152
      sub-cubes still stand at probes (nobody sampled them), the coarse
      ones 100 to 140 fewer (e.g. 333 → 231, 404 → 263); the sweep makes
      the same within a few (67 → 77, 76 → 77, 59 → 65, 74 → 65, 54 → 60,
      15 → 10 underground); 3D items in view within 8; the G-buffer and
      lighting passes and frame p99 within noise (underground 62 → 23 ms,
      which I don't explain); the underground capture is the same cave
      passage with no probe box in view. Not yet: coarse back to a probe
      after a long unseen time.
      - **Probe pixels are a candidate class** (2026-12-12). The seen
        samples are uniform over every drawn pixel, so a probe's chance is
        its share of the tile's pixels: a thin sliver at the edge of a probe
        waits seconds (2 × pixels ÷ 19,200 a frame at 60 fps). As the gap
        picks work, the probe block's material now carries a property
        (`"probe": true`, bit 1 of `pbr.w`, the shading-model bits; the
        ghost is bit 0), which the lighting pass reads from GB3's material
        id: slot 0 of each tile's samples takes probe pixels alone, slot 1
        every other drawn pixel, none offered to both. Accepted: the uniform
        slot is one a tile, so coarse to fine and the 2D-to-3D samples
        converge more slowly (the 2D-to-3D slower is accepted), and a tile
        with no probe leaves slot 0 idle (a priority bit would let slot 0
        fall back to any pixel; not done). Tests: block parsing of
        `"probe"`; the probe block's material. HD 620, the six runs and the
        underground: nothing regressed (lighting p50 1.50 to 1.76 ms, frame
        p99 within noise); but 14 mid-walk and mid-turn captures, with the
        shader as it was and as it is, show no probe box at all, so the
        slivers are not reproduced here and the effect is unmeasured.
        Looked at by the owner (live, 2026-12-12): probes disappear much
        faster, so fast that they are hard to confirm by eye though possible
        when watching continuously; the dots (slot 0 yellow, slot 1 cyan,
        the latest readback's, whatever the samples led to) are mostly absent,
        appear briefly on probes, and are more useful as a diagnostic than the
        held dots of acted samples; the terrain looks right.
   3. Probes at the frontier of made terrain, from the Surveyor; then the
      gap picks decided (a count that should stay 0 after start-up, if
      every hole has a probe) and the sweep's place.
      - **Built, to look at** (2026-12-12; the gap picks stay for now): the
        Surveyor marks `TerrainNode::probeWanted` on an unmade draw leaf
        within the handover (1,024) that lies wholly below the ground (its
        top at or below the covering column's `surface.low` less 3 of that
        column's spacings) and beside a made node that isn't certain solid;
        the view stands a probe over its whole box, retired once the node is
        made and installed. Underground only: above it the 2D backstops a
        hole. `Terrain::columnOver` (the finest classified column node over a
        box), `Surveyor::markFrontierProbes`, `TerrainView::syncFrontierProbes`;
        `testFrontierProbes` at the underground scenario's camera (40 leaves
        flagged, each with a probe, none beyond the handover; one made and its
        probe retired). Not measured: the scan's cost (about a hundred leaves
        in reach, six point queries each), nor the look of a 512-unit probe.
        Seen live (owner, below ground): chunk-sized probes appeared briefly
        (under a second, every few seconds of flying, never standing still)
        over cave walls already built, around terrain refinement. Found with
        a temporary log of every held parent dropped while a child's
        sub-cubes were at probes: in an upgrade the sweep's rays do not stop
        at a held parent's drawn mesh, so the sweep made a child under it; it
        was made unseen, so its sub-cubes started at probes, its probe items
        counted as installed, the child covered its area and the parent was
        dropped, leaving a probe where visible terrain had been until a
        sample landed. Two fixes: a node made for no sighting starts at
        probes only if nothing is drawn over its centre (a held parent's
        mesh), and `firstVisibleAlong` treats a drawn node over an unmade
        leaf as the made node the ray meets (line of sight through its
        occupancy), not a cell to ask for. The owner saw no more flicker,
        and probes only on new lines of sight. (The frontier probes' own
        check against drawn terrain, `drawnAt` at the leaf's centre, did not
        address this; the sub-cube probes were not in the diagnostic.)
      - **Gap picks removed** (2026-12-12; the owner's call: niche, and
        anisotropic, a sky pixel pointing up from a cave is never a
        candidate). `TerrainView::signal` with its walks and back-off,
        `Why::Gap` (`kWhyCount` 7), the pick arrays and their dots, `gap::Pick`
        and the pick key, the sky-candidate count (`render.gap_candidates*`,
        `render.gap_picks`), the candidates' magenta tint and `gapSlope`, and
        `terrain.signal_us`, `terrain.signal_interval` and
        `terrain.made_by.gap` are gone. The request expiry that `signal` ran
        each frame is in `TerrainView::update`. The buffer is the header, the
        samples and their dots; `Renderer::GapPicks` became `SampleBatch`. The
        gaps view (Right Alt+G) shows the seen samples only. `--check-gaps`
        waits for the terrain to go quiet; at the gaps scenario: quiet at
        5.2 s, 34 3D requests, 27 eager, 24 from 2D samples, 5 from 3D
        samples. Tests: the pick-key checks out of `testSampleKeys`; the
        generic request reason in the tree tests is `Why::Sample3D`.
      - **Built, to try** (2026-12-12): the 2D standing as a probe. The
        quadtree's finest column nodes (spacing at most `capSpacing()`, 8, so
        512 units with the 3D on) carry `kTerrain2DProbe`, set in
        `TerrainView::terrainKind` on in-reach column nodes; `cell.w` bit 10
        carries it into GB3 bit 15 (the material id is masked `0x7FFF`).
        `kSamplesPerTile` is 3, one class per pixel: slot 0 probes, slot 1
        the flagged 2D, slot 2 every other pixel (refinement, `seenOctants`,
        Sample3D). Sample2D needs the in-reach bits; Sample3D stays and
        requests only where `Terrain::columnOver` of its cell has the flag,
        so it ends near 1,400 to 1,600 and picks up the skyline band. Dots:
        yellow, green, cyan. `testTwoDProbeKind` (48 flagged nodes, all 512
        units, none with the 3D off); `gaps_check` quiet at 7.4 s, 26 chunks
        from 2D samples, 5 from 3D. Not yet run: the full suites, the
        HD 620.
   - **Left from the terrain-signals review** (closed; the survey is in
     `attic/terrain-signals.md`). Not planned, no current need: an invisible
     probe pass (probes stay black; magenta with the seen-samples view), coarse
     back to a probe for GPU memory, `fill` and `refine` extracted from
     `requestFromSamples` and `noteSamples` (check first that each seen item
     has one owner), the sweep moved into the Surveyor, the subgroup gating of
     the seen samples, a different tile grid or samples per tile. To measure
     (metrics registered, not yet read: `terrain.plan_us`, `terrain.plans`,
     `terrain.request_to_made_us`, `terrain.frontier_scan_us`): the plan's
     time and rate, the request-to-made wait, the frontier scan, and whether
     an above-ground hole (a mesh not installed, an eviction, a jump) closes
     quickly through the 2D.
7. **Water.** A node known to be water refines regardless of being seen,
   or by a signal from the translucent passes, as step 2's telemetry and
   a look at the coast suggest [water and refinement].

Not in this plan: the "Non-Visible Loading" section, still to be
written; the move of settled design into `design/`.
