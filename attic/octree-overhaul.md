# Octree Design (closed)

Closed 2026-12-17: the design intent is in `design/world-trees.md` and the
state model in `design/terrain-states.md`; the plan's remaining items went to
`versions.md` (v0.2.16). Kept for the record: the design as it stood, the
measured results and the rendering settings reached on the way. Some names
here are old (`terrain-signals` sections, the proposal's own references).

[Ed. note: To be installed in design.md once settled. Before install
we'll remove blow-by-blow content and focus on capturing design intent
not the process which got us there. We'll minimize deep discussion of
current state; how to get from where we are today to the settled design
is a question for our version tracking not design directories. When
installing the design, we'll look for state octree/spatial-subdivision
content in other design docs and review updates together.]

[Ed. note #3: Cut down to the design as built and the plan from here; the
step-by-step history, options weighed and measurements are in
`attic/octree-overhaul-history.md`.]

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
outside the trees: the Surveyor's height cache keeps the sampled ground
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

## Where the design stands

Built on branch `octree` (v0.2.16 "Motion") and on `main`. The mechanics of
nodes and states are in `design/terrain-states.md`, including "What feeds the
terrain" (the seen samples, the probes, the sweep and the request queue); the
process, options weighed and measurements of each step are in
`attic/octree-overhaul-history.md`. Rung numbers below are the defaults.

### Smooth LOD: sub-cubes, seen and coarsening

- **Rungs.** Each rung gives a node a draw size and two cell sizes: Full
  (64 units, cells of 1) within 256 of the viewpoint, Coarse2 (128) within 512,
  Coarse4 (256) within 1,024 (the handover to the 2D), Coarse8 (512) within
  2,048 (the 3D's reach) and Coarse16 (a 1,024 root drawn whole), all from one
  radius (`rungRadius` × cell size). A cube node splits within its children's
  fine reach plus a lead. Resolution 0, the 3×3×3 chunks around the viewpoint,
  is always fine and never released.
- **Sub-cubes.** A node's 64³ sample grid becomes 16 meshes together: per
  octant, a fine mesh (32³) and a coarse mesh (16³ by point sampling: each
  2×2×2 block takes its minimum corner's kind). Each octant is its own item.
  Coarse meshes carry isotropic seam caps, fine meshes caps too, and slope
  normals are computed so a fine-to-coarse step doesn't show in the lighting.
- **Seen drives detail.** An octant installs coarse and switches to fine on
  its first seen sample. A fine octant goes back to coarse once unseen for T
  seconds (4, doubled up to 60 when it is seen again within 2T, so toggling is
  bounded) or beyond the band's fine reach (√2 × r / 2, with hysteresis).
- **Refinement makes only what is seen.** A node splits only where its
  children's detail is wanted, and keeps drawing its mesh for each octant until
  that child is installed (the swap per octant); the unmade children get
  probes. The parent's sub-cube meshes stay in the view, off the GPU, so a
  retreat reinstalls them with no request.
- **Result against the tree before** (HD 620, ground views): 3D quads 37 to
  38%, the G-buffer pass 0.7 to 1.2 ms lower, the GPU's total 0.3 to 0.9 ms
  lower on average and up to 3 ms on heavy views; about 4× the items, and a
  node's meshing 0.75 → 5.5 ms median on the main thread.

### Detection and probes

Draw detection is an item-ID target (GB3's high 16 bits, item id + 1;
`kMaxItems` below 2¹⁶) sampled stochastically by the lighting pass: per tile
of an 8 × 6 grid, three 64-bit keys by `atomicMax` (probes, the flagged 2D,
every other pixel), each carrying the pixel's log view distance. The CPU
rebuilds a point from a sample and makes what is missing. The details, and
what each kind of sample does, are in `design/terrain-states.md` ("What feeds
the terrain"). A probe is an opaque box drawn into the G-buffer where a node's
mesh isn't installed yet: one per sub-cube of a node made for no sighting,
one per unmade child of an upgrade, and frontier probes over unmade leaves
below the ground beside made terrain. Probes are black, and magenta with the
seen-samples view (Right Alt+S) on. A solid chunk is an ordinary node, so no
node is sampled twice. The background sweep (four rays a frame, charged to a
10% credit) is the one source that asks for what no pixel has shown.

### 2D vs 3D

Inside the 3D's reach the 3D wins every pixel it draws, by a stencil
(`eD32SfloatS8Uint`): the 3D is drawn first in each G-buffer pass and writes
stencil 1, the 2D draws only where it is 0. The 2D therefore shows only where
the 3D has drawn nothing, and the pixels it still shows are the signal for
where the 3D is missing. The finest column nodes (512 units, at the cap) are
flagged, their pixels have a sample slot of their own, and Sample3D requests
only under that flag. Accepted artifacts: a thin band of 2D over the 3D's
skyline, far 3D showing through a 2D hill until its own 3D is made, and walls
filled in toward the camera. Retired: sinking the 2D, the per-node coverage
bookkeeping, and tiles.

The 2D's density follows `d / 128` within the handover and `d / (64√2)`
beyond (steps stay 2×; √2 sets where they fall), never finer than the cap, with
far surfaces simplified to a 4-pixel tolerance and given skirts so neighbours'
borders leave no open crack. The view radius is 2¹⁷; the haze's scale 100,000.

### Rendering costs settled on the way

- Draw commands are compacted in 16 distance bands (half an octave each from
  16 feet), each drawn nearest first; the second pass is unbanded.
- HDR and haze targets are R11G11B10F.
- The seen samples cost 0.3 to 0.55 ms of a lighting pass of about 1.6 to 1.9
  ms. Subgroup gating would recover it; not built (performance is fine).
- Not pursued: moving gb2's fields to the material table (no gain), 8-bit
  normals, a cheaper sun BRDF, light clustering until a scene has more than
  about 8 lights.

## Decisions that shaped it (so they aren't reopened by accident)

- Only seen children are made on an upgrade; guesses and candidate children
  are gone.
- No back-off on the seen samples, to keep a fast response to signals; one
  rate controller per source.
- Request classes are an ordering (Eager, Screen, Transition, Sweep); only the
  sweep has a share, its credit.
- Rejected: sinking the 2D; a per-fragment world-space mask of 3D-owned volume;
  punching holes in the 2D mesh; an invisible strobed 2D probe drawn visibly as
  a fallback; a duplicated probe-material 2D mesh; a distance cutoff for the
  flagged 2D.
- Removed: face picks, the visibility bits' readback, reveal, and the gap
  picks (niche and anisotropic: a sky pixel pointing up from a cave was never
  a candidate; the frontier probes, samples and sweep cover it).
- Probes stay black with the view off; making them invisible needs a separate
  probe pass that is not scoped.

## Open Questions

- **Water and the seen signal** (no work planned). The item-ID buffer never
  sees translucent water, but water needs no refinement. The open sea is a
  flat surface at sea level, on a cell boundary at every level, so a coarse
  and a fine mesh draw it identically, and certain water is one box at any
  size. Where water meets terrain (shores, the seabed) its boundary comes from
  the terrain's opaque quads, which are seen and refine as usual. An octant
  with only water surface stays coarse, and its surface is still drawn (a node
  made for a sighting installs coarse at once, a probe makes an unmade child).
  Revisit only if a seam between coarse and fine water shows.
- **Octants as nodes** (built; the record in `attic/octree-unified-nodes.md`, the design in `design/terrain-states.md`). An octant
  of a node is one node, keyed for its sub-cube state; a node splits only where
  its children's detail is wanted (its children's fine reach plus a 12.5%
  lead, `terrain.splitLead`), the swap is per octant, a cube root unsplit is
  drawn whole at 16-unit cells, and the rungs come from one radius
  (`terrain.rungRadius`, 256). Per-node coarse meshes stay (stage 5). The
  coarse mesh is 58 to 65% of 3D meshing time, the next thing to look at.
- **The split lead and the rungs.** The lead (`terrain.splitLead`, 12.5%) is a
  placeholder that works (owner, 2026-12-17: left as is); it was meant to become
  the distance moved in a fixed time at the movement mode's top speed. Whether
  the rungs' radius (`terrain.rungRadius`) should be shared with the 2D's level
  rule (`levelK`) is open.
- **Holes after a turn.** The aim is that lag shows as coarseness, never a
  hole. Turning toward an unseen octant shows a probe on a new line of sight,
  briefly; accepted for now.
- **Above-ground holes with no probe** (a mesh not installed, an evicted node,
  start-up, a jump): the 2D is expected to backstop them through its samples;
  not checked.
- **Non-visible loading** (addressed, owner 2026-12-17): a placeholder from an
  earlier planning cycle for a loading path outside the view frustum, which the
  background sweep became.
- **Edits.** Remaking a child must discard its ancestors' held meshes. The
  downsampling rule may want another rule for player builds, often a block
  thick, once terrain is editable.
- **Client and server.** The server holds no meshes and its fine regions follow
  several players; whether single-player has one octree or two is open.
- **Generation off the main thread.** A cube request is 20 to 180 ms on the
  frame thread, so a frame with one has a long tail (frame p99 about 57 to
  89 ms with p50 at the vsync 16.6 ms); later plan. Meshing is on the main
  thread too.

## Plan from here

1. **v0.2.16 h, i and j** (`versions.md`): h, near water's cost (where the
   absorbance and translucent passes spend 13.4 of 23.8 ms at `coast.json`, and
   the options to measure: a single-layer water pass, reduced resolution, a
   nearer translucency limit, fewer larger quads), a short report; i, the
   Cartographer's material selection audited and proposed as a module; j, the
   claim check, the transition-table audit and `terrain-states.md` cut down to
   design intent.
2. **Read the metrics already registered** (`terrain.plan_us`, `terrain.plans`,
   `terrain.request_to_made_us`, `terrain.frontier_scan_us`), and check an
   above-ground hole closes quickly through the 2D (a scenario with a jump or a
   forced eviction).
3. **Not planned, no current need:** an invisible probe pass; coarse back to a
   probe for GPU memory; `fill` and `refine` extracted from
   `requestFromSamples` and `noteSamples` (check each seen item has one owner
   first); moving the sweep into the Surveyor; subgroup gating of the seen
   samples; a different tile grid or samples per tile.
4. **Then:** the design intent here moved into `design/` (a terrain-trees doc),
   and the settled decisions and implementation detail to `attic/`.
