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

### Non-Visible Loading

[Still in progress]

### 2D vs 3D

[Still in progress]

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
- **Unseen children.** Leaning (owner): unseen children exist only as
  placeholders with minimal data (the tree branches strictly 8 ways),
  and the parent keeps information rather than being cleared when its
  children are made. How much the parent keeps is a memory against
  performance and smoothness trade-off for the detailed design.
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
