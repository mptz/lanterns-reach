# Terrain Signals: what feeds the terrain, what was decided, what is left

Status: reviewed (2026-12-12). The survey this began as (octree step 6d's
first deliverable) led to most of what it proposed being built or removed;
sections 2 and 5 say what the system is and what was decided, section 6 what
is left. Measured figures are from the branch `octree` at 161f414, Release,
on the HD 620 unless said otherwise; "walk" is the matrix's walk scenarios
(`attic/prototypes/verdict-matrix/`), "standing" the ground views
(`ground-*-s*-*`, 1,200 frames). Mechanisms are named as they are in the
code, so this can be checked against it; a missing figure is listed in
section 6, not guessed. The design of the node states and probes is in
`design/terrain-states.md`; the plan and its results are in
`octree-overhaul.md` (step 6e for the probes).

Terms. A **seen sample** is a drawn pixel the lighting pass picked, with its
item id and view distance. A **probe** is a stand-in drawn where a node's
real mesh isn't on the GPU yet: it asks, when a sample lands on it, for the
real thing. A **slot** is one of a tile's sample picks (0: probes, 1: the 2D
standing as a probe, 2: every other drawn pixel). A **sighting** is anything a handler can act on: a
sample, a sweep ray.

## 1. The questions the terrain system keeps answering

1. **What should exist?** The plan: which nodes, at what detail, from the
   viewpoint alone. No pixels are involved.
2. **What is missing that someone is looking at?** Presence. A hole, a node
   not yet made.
3. **How detailed should what is drawn be?** Detail. Fine or coarse
   sub-cubes, an upgrade's children, which octants to refine.
4. **What may be released?** Retention. Held meshes, retiring nodes, a
   request nobody renewed.

Pixels answer questions 2 and 3 (the screen shows what is looked at);
geometry and state answer 1 and 4. Several mechanisms answer 2 and 3 at once
from one sample.

## 2. How it works now

`Why` is `Terrain`'s tag for what made a node: `Eager, Swap, Probe,
Sample2D, Sample3D, Sweep` (and `Untagged`, which should never occur).

### 2.1 The plan (question 1; the CPU, no pixels)

| Mechanism | What it decides | Rate |
|---|---|---|
| **Surveyor plan** (`Surveyor::plan`) | The quadtree: a column node splits while its spacing exceeds the level rule's (d / 128 within the handover, d / (64√2) beyond), never finer than the cap (about 8), 2:1 balanced, view radius 2¹⁷. The octree: a cube node splits while its centre is within its children's band radius (256, 512, 1,024, 2,048 for sizes 128 to 1,024); a leaf's detail is its rung's (64 Full within 256, 128 Coarse2 within 512, 256 Coarse4 within 1,024, 512 Coarse8 within 2,048: the draw sizes). Intent, not teardown: a node no longer wanted retires. Viewpoint and the tree's metadata only; no noise. | When the viewpoint has moved 16 units, or 0.5 s after a plan that left refinement (one rung a plan). Time not registered as a metric. |
| **Eager chunks** | The 3×3×3 chunks around the viewpoint: made first, never released, always fine | Each plan; the top of the build's order |
| **Certify** (`Terrain::certify`) | A made uniform node is proven air or water where the surface's exact extremes over its footprint say nothing solid lies there; it stops splitting | Before a split |
| **Height cache** (`Surveyor::groundAt`, the `heightSamples_` array; named "ground probes" until 6e, which collided with the visibility probes) | The 2D's detail distance uses the ground's height at a node's centre (`Terrain::heightAt`, 20–27 µs a call), in a toroidal cache: 64 × 64 tiles for each tile size | In the plan |
| **Frontier intent** (`Surveyor::markFrontierProbes`) | Which unmade leaves want a probe (2.3) | After a plan and after nodes are made |

### 2.2 The seen samples (questions 2 and 3; the GPU's pixels, read back)

The screen is a fixed grid of 8 × 6 tiles. Per tile and frame the lighting
pass keeps three keys by `atomicMax`, so 144 samples a frame, read back a frame
or two late (two frames in flight). A key is random bits (the rank), the
pixel's log view distance, its index in the tile (scrambled each frame) and
its item id + 1 (GB3's high bits).
- **Slot 0 is the probes'.** Only pixels of the probe block's material are
  eligible (`"probe": true` in its JSON; bit 1 of the material table's
  shading-model value, `pbr.w`; the ghost is bit 0). A tile with a probe in
  view yields one every frame, and a lone sliver is found at once.
- **Slot 1 is the 2D standing as a probe.** The quadtree's finest column
  nodes (spacing at most `Surveyor::capSpacing()`, 512 units with the 3D on)
  carry the flag `kTerrain2DProbe`, set in `TerrainView::terrainKind`, which
  the item's `cell.w` bit 10 carries into GB3 bit 15. None with the 3D off.
- **Slot 2 is every other drawn pixel.** An item's chance is its share of the
  tile's remaining drawn pixels. Each pixel is offered to one slot only. This
  is the slot that feeds refinement, `seenOctants` and Sample3D.

What the CPU does with a sample depends on what the item id gives it:

| Item | Needs | Action |
|---|---|---|
| A **probe** (an unmade node's, or a sub-cube at probe) | The id alone | The node is requested (`Why::Probe`); a sub-cube's coarse mesh installs |
| A **sub-cube** drawn coarse or fine | The id alone | Marked seen (`seenAt`, the node's `seenOctants`); it refines to fine, and an upgrade's swap candidates follow |
| The **2D standing as a probe** (Sample2D) | The id and a point | The pixel's world position is rebuilt from its screen position and distance; the node containing it is requested (`Why::Sample2D`). The 2D is shown only where the 3D drew nothing, so the 3D is missing there |
| A **3D** node (Sample3D) | The id and a walk | Only where `columnOver` the sample's cell has the 2D-probe flag, so the walk is aligned with Sample2D's region. The 3D is drawn, but something nearer on the same line of sight may be missing (a 2D hill hidden by the stencil). `firstAlong` walks the ray from the camera to just before the point, cell by cell, and requests the first unmade cell (`Why::Sample3D`); at most 16 walks a readback, rotating. It can ask for air in front first (the slow fix) |

Sample2D and Sample3D are the same hole seen from two sides. The GPU casts
no rays; the walk is the CPU going along the plan.

The **seen-samples view** (Right Alt+S) paints each readback's samples as dots at
their pixels for that readback only, whatever they led to: slot 0 yellow,
slot 1 green, slot 2 cyan, and the probes magenta (otherwise black, 2.3).

### 2.3 Probes

A probe is an opaque box drawn into the G-buffer like any item, so it is
detected through the seen samples and hides what is behind it. There are
three kinds:

| Kind | When | Shape | Retired |
|---|---|---|---|
| **Sub-cube probes** | A node is made for no sighting (only the sweep asked for it: `TerrainNode::unseen`) and nothing is drawn over it: each of its 8 sub-cubes starts at `Probe` | A box over the octant's own fine-mesh bounds | A sample on it: its coarse mesh installs (then fine as before) |
| **Upgrade probes** | A split node's held parent is dropped: each unmade child whose octant had quads | A box over the parent's mesh bounds in that octant | The child is made and installed |
| **Frontier probes** | The Surveyor wants one for an unmade draw leaf: not eager, within the handover (1,024), wholly below the ground (its top at or below `surface.low` of the finest classified column node over it, less 3 of that node's spacings), beside a made node that is not certain solid (the plan's answer Drawn, or Empty from a classified uniform node, at a point outside each face), and with nothing drawn over its centre | The leaf's whole box | The flag clears, or the node is made and installed |

Which nodes start at a probe is decided by why they were made, not by what
they hold: a node made because something was seen installs coarse at once; an
always fine one installs fine; only the sweep's nodes, which nothing has
shown, start at probes, and not under a drawn node (a held parent), where the
area is on screen. A certain solid chunk is an ordinary node (a Brick from
the cells already sampled, meshes made together, occupancy kept), so nothing
is sampled twice; it replaced reveal.

Frontier probes are underground only: above ground the 2D shows through a
hole in the 3D, and the seen samples ask for it. A probe's look: black, and
magenta with the seen-samples view on, opaque either way.

### 2.4 The background sweep

Four CPU rays a frame from the viewpoint, directions from a seeded SplitMix64
(the elevation's sine the square of a uniform number, so 71% lie within 30° of
the horizon; while moving, `v / (v + 8)` of them, at most 0.7, within 30° of
the motion), out to the handover. A ray walks `Terrain::firstVisibleAlong`:
it asks for the first unmade node; at a made node (or an unmade leaf under a
drawn one) it needs line of sight to the exit through the node's occupancy,
one bit per 2×2×2 block of its Brick, else it ends there. Requests are
`Why::Sweep`, built last and charged to a credit of 10% of the frame thread
(`terrain.sweepBuildShare`, capped at 50 ms), at most 32 outstanding. Its
four rays cost 23–36 µs a frame. Unthrottled it made 460–630 chunks in 20 s
and frame p99 reached 145–235 ms, hence the credit. It is the base that makes
"nothing lingers" hold, and the only source that asks for what no pixel has
shown.

### 2.5 State-driven mechanisms (the CPU, no new pixels)

- **Upgrade and swap.** A node that splits keeps drawing its meshes ("held")
  until each child that is seen or eager is drawn; the rest get upgrade
  probes. A child counts as covering its area when its items are installed.
  `Why::Swap` requests for the seen children.
- **Coarsening.** A sub-cube is fine while seen within its timeout T (4 s,
  doubled to 60 s when seen again within 2T of coarsening) and inside its
  band's fine reach (√2 × r / 2, with the rungs' hysteresis), else coarse.
- **Held meshes.** An upgraded parent's sub-cube meshes stay in the view off
  the GPU, so merging back reinstalls them with no request.
- **Water boxes.** An unsplit certain-water node is drawn as one box.
- **Request intake and build.** `Terrain::request` puts the node at a point
  in the wanted set (stored as the point, re-resolved against the plan when
  its shape changes; expires after 3 s unless renewed; at most 256). The build
  makes the eager nodes first, then the wanted node nearest the focus,
  within a 4 ms budget a frame (2D first, then 3D); a swap candidate is one
  request each; the sweep's last.
- **Release.** Retiring nodes (detail None) go once nothing under them is
  drawn or eager.

### 2.6 Removed

| Mechanism | Removed | Why |
|---|---|---|
| **Face picks** and the **neighbour masks** | octree 6d | A boundary face's neighbour is a probe's or the samples' and the sweep's case |
| **Visibility bits' readback** (`render.seen.delay`) | 20df369 | Nothing read it; the draw list reads the same state on the GPU |
| **Reveal** (a certain solid chunk reached by a ray: discarded and made again) | 6e step 1 | A second full request, 20 to 50 ms, for a node already sampled |
| **Gap picks** (a sky pixel below the horizon, walked to the first unmade cell, with a back-off), the sky-candidate count and its tint | 6e | Idle once the world is staged (section 3); blind looking up (a ray from deep underground that points up is never a candidate); the frontier probes, the samples and the sweep cover it |

## 3. What each source has made, and what it costs

Chunks made by each source, since the run began (`terrain.made_by.*`;
`untagged` 0 in all), at 161f414 (the probes, the gap picks' removal and the
2D standing as a probe all built). Two runs each; a range is the two runs:

| Run | Eager | Swap | Probe | Sample2D | Sample3D | Sweep |
|---|---|---|---|---|---|---|
| Standing, mountains s0-180 | 27 | 0 | 1 | 46 | 27 | 73–75 |
| Standing, far-field s3-135 | 27 | 0 | 0 | 16 | 27 | 61–64 |
| Standing, ground-3d s2-270 | 27 | 0 | 0 | 21 | 37 | 82–85 |
| Walk, mountains | 36 | 5 | 4 | 20 | 13 | 60–65 |
| Walk, ground-3d | 30 | 5 | 2–3 | 23 | 13 | 70–75 |
| Walk, far-field | 31 | 0 | 1–2 | 5 | 50–51 | 60–63 |
| Underground (1,200 frames) | 27 | 0 | 66 | 0 | 1 | 8 |

The gap picks, before they went, made 0 to 7 chunks in the six runs above
(in the first 120 frames only) and 56 in the underground scenario
(`underground.json`), the one place they did real work; the frontier probes
replaced that (at its camera 40 to 50 leaves are flagged), and the probes now
make 66 there. After step 2 (nodes made for no sighting at probes), at the
end of a run 63 to 152 sub-cubes still stand at probes.

The 2D standing as a probe against the build before it (d7be31e, same
scenarios, two runs each): Sample2D made 4 to 7 more chunks in the three
walks and the mountains view, Sample3D 4 to 6 fewer in walk-ground-3d and
mountains standing, the rest within 1, and the sweep a few more (5 to 10 in
three runs, inside the 7 that two runs of one build differ by).

CPU time (the seven runs): the sweep's four rays (`terrain.sweep_us`) p50
25–36 µs, p99 101–139 µs (underground 16 and 62–69); the sample requests
(`terrain.sample_requests_us`, a readback) p50 36–77 µs, p99 131–279 µs.
The 2D-as-probe build's p99 was 0 to 50 µs above the one before it in
several runs and its p50 within 8 µs. Both are small beside the build (cube
requests 31 to 48 ms p50, `worldgen.request.cube_us`, underground 58 to 72;
one is 20 to 180 ms on the frame thread, so a frame with one has a long tail:
frame time p99 57 to 89 ms, p50 16.6 ms, the vsync). Two runs of one build
differ by 2 to 8 ms in p99, more than the builds differ by, so no change in
frame time is claimed. The sweep's share bounds the tail; at 30% p99 was 93
to 126 ms. The frontier scan (about a hundred leaves in reach, six point
queries each) is not measured.

GPU: the lighting pass is p50 1.57–1.76 ms (underground 1.89), 0.06 to 0.13
ms below the build before the three slots in every scenario (repeats agree
within 0.06 ms). Before the slots the seen samples were 0.32–0.56 ms of it,
the largest single piece. The occlusion pass is 0.03–0.04 ms; the depth
pyramid (0.6 ms) is for drawing, not a signal. The pool is 14–19% occupied in
these views, so GPU memory isn't under pressure above ground.

## 4. What the survey found

1. **The sweep and the seen samples are the busiest sources after the eager
   seed.** Standing, the sweep makes 61 to 85 chunks and Sample2D and
   Sample3D together 43 to 73; in the walks 60 to 75 and 28 to 56.
2. **Two ray walks exist.** `firstAlong` (Sample3D) passes drawn cells,
   because a pixel's ray has seen through them; `firstVisibleAlong` (the
   sweep) stops at a made node it has no line of sight through, because no
   pixel has seen. A drawn node over an unmade leaf is a made node to the
   sweep.
3. **Presence and detail are two outputs of one stream.** A seen sample says
   "this item is on the screen": for a made octant that means fine; for a
   probe, a hole to fill; on the 2D, a missing 3D; on the 3D, perhaps a
   hidden hill. Who owns the item decides, not the sample.
4. **"Seen" means two things.** The seen samples mean a drawn pixel showed
   the item. Rays (the sweep) and probes mean visible from the viewpoint, and
   a CPU ray can't tell that at sub-cube grain. The names should keep them
   apart.
5. **Rate control differs by source.** The seen samples act on every readback
   with no back-off; the sweep is a fixed four rays a frame with its builds
   throttled by a credit; probes and swaps are driven by the build. The
   common limits are the wanted set (256, expiring after 3 s, at most 32 of
   them the sweep's) and the build's 4 ms a frame. (The gap picks had a back-off
   of their own, to 64 frames.)
6. **Priority is nearly flat, except for the sweep.** Eager first, then the
   wanted node nearest the focus, whatever made it; the sweep's last. A
   signal naming a sweep node takes it over.
7. **The probe and swap machinery serves a rare event.** Swaps made 0–5
   chunks and probes 1–4 in the walks; standing, at most 1. (Underground the
   probes made 66, the frontier probes' work.) They matter when an
   upgrade completes. Their price is held meshes (4.9 MB at mountains) and a
   path through the build and view.
8. **A persistent hole in far-field was cracks between far surfaces** (closed
   by skirts, `octree-overhaul.md`): the gap picks had chased pixels nothing
   could fill (80 chunks in the walk, 4 after).
9. **The seen samples' cost has a cheap fix, not built.** Whole subgroups
   chosen by a hash recover all of the 0.3–0.55 ms with the same seen items.
   It changes who offers a sample, not what a sample is.
10. **Most of what the sweep makes is air.** Counted once over five runs (the
    counters are not kept): of the sweep's chunks 19 to 31 were mixed and 27
    to 59 air. An air request costs about half a mixed one at the same size
    (24 against 54 ms at 128 units), and air requests were 10 to 25% of the
    cube requests' time. Reducing it was considered (a surface-bounds guess
    for air cells, cheaper air requests) and left: the basic algorithm stays,
    and a guess that holds only while nothing is generated above the surface
    would fail as trees and structures arrive.
11. **"Installed" is not "showing terrain".** An upgrade's parent was dropped
    when its children "covered" it, and a child counted as covering once its
    items were installed, probe items included. The sweep, whose rays didn't
    stop at the held parent, made a child under it; it started at probes; the
    parent went, and the area flashed a probe for a moment on every refinement.
    Fixed by starting such a node coarse and by the sweep treating the held
    parent as made (found with a temporary log of held parents dropped over
    probes).

## 5. Decisions

**The framework**
- Presence and detail are the two outputs: one `fill`, one `refine`. Which
  acts on a seen item is decided by who owns it. (Not yet extracted; 6.)
- Request classes are an ordering (Eager, Screen, Transition, Sweep). Only
  the sweep has a share, its credit. Screen is one class. If more is needed
  later it is a priority queue or a QoS approach, not static shares.
- Swaps and probes stay. The sweep's wants stay in `Terrain::requests_` with
  their `Why`; the Surveyor reads none.

**The probes**
- Detection is the seen samples, through a candidate class like the gap
  picks' sky pixels: the probe material's property, slot 0. The uniform slot
  is one a tile, so coarse to fine converges more slowly; that is accepted.
- The 2D in reach of the 3D is a probe too: nodes of 512 units or less carry
  a flag into GB3, and their pixels have their own slot (1). Three slots,
  disjoint, so each pixel offers once. Sample3D stays and requests only where
  the 2D-probe flag is set over its cell. Rejected: duplicated probe-material
  2D meshes, a distance cutoff, removing Sample3D.
- One probe per sub-cube of a made node, so only the seen octants install;
  one box per unmade node.
- Which nodes start at a probe is decided by why they were made (2.3).
- A solid chunk is an ordinary node; reveal is gone.
- Frontier probes: underground only, to the handover, whole-leaf boxes.
- A probe's look: black, magenta with the seen-samples view on, opaque either way for
  now. Invisible with the view off is the aim (6).

**Removals.** Face picks, neighbour masks, the visibility bits' readback,
reveal and the gap picks (2.6).

**Names** (reconciled to the design): the seen samples are `seen_samples.h`,
the `seen::` namespace, `Feature::SeenSamples` (the view, Right Alt+S),
`seenScramble`, `--check-seen` and ctest `seen_check`; the Surveyor's
"ground probes" are the `heightSamples_` array; `Renderer::setSignal` and
`signalFlags` are `setChunkFlag` and `chunkFlags` (the one bit marking a 3D
chunk item, beside the terrain kinds).

**The sweep's sky cost** is left: the basic algorithm stays (finding 10).

## 6. What is left

Grouped; each says what depends on it.

**A. Decisions this survey owes**
1. **One rate controller or one per source.** One source (the seen samples)
   has no back-off, one (the sweep) a fixed rate, and the gap picks' back-off
   is gone, so a shared controller would be modelling less than before.
   Leaning: per source, as it is.
2. **The sweep's place and its rate.** Whether it moves into the Surveyor
   (it would then be the requester of its own wants, and the three
   `Why::Sweep` special cases in `request`, `resolveRequests` and `sweepOnly`
   could go); whether its rate is per unit time and not per frame; whether it
   is multithreaded (single writer). Its reach is the handover (1,024), where
   the 3D reaches 2,048.
3. **Sample3D: kept, aligned to the flagged region.** It requests only where
   the 2D-probe flag is set, so it reaches about 1,024 to 1,600 and not the
   whole 2,048. It builds at normal priority, where the sweep waits on its
   credit. Removing it would delete `firstAlong`, the cell-by-cell `walkRay`
   in `chunk_walk.h` and `kSampleWalks`. Not yet measured: how much of its
   work is plain air in front of a surface.
4. **`fill` and `refine` extracted** from `requestFromSamples` and
   `noteSamples`, with no change to what is requested; first verify that every
   seen-item case has exactly one owner. Request classes as an ordering
   follow it.

**B. The probes**
5. **Invisible with the view off**: a separate probe pass, depth-tested
   against the final depth with no G-buffer write, the per-tile pick done in
   its fragment shader, magenta into the HDR target with the view on. Probes
   become a list of boxes, not mesh items, which also removes their item,
   version and install bookkeeping. Not scoped. Without it, a probe hides what
   is behind it; it would show a hole for a frame or two instead.
6. **Coarse back to a probe** after a long unseen time, for GPU memory. No
   current need (the pool is 14–19% full).

**C. The sampling**
7. **Tile grid and samples per tile** (8 × 6 and 3). At equal total samples,
    more samples per tile and smaller tiles detect equally well; smaller
    tiles cost less in the shader (each pixel loops over its tile's slots)
    and cut competition between probes. Chosen as starting values; the picks
    shared the grid.
8. **The subgroup gating** for the seen samples (finding 9): a contained
    change, measured, not built.
9. **The dots' array size** follows `kSamplesPerTile`; it need not.
10. **Watch:** slots 0 and 1 sit idle in tiles with no probe and no flagged
    2D, leaving one uniform sample there; whether coarse-to-fine feels slower
    for it. Not measured.

**D. To measure**
11. **The Surveyor plan's time and how often plans run**: registered
    (`terrain.plan_us`, `terrain.plans`), not yet read.
12. **The wait from request to made**, one histogram over every source
    (`terrain.request_to_made_us`): registered, not yet read. It runs from
    the request first made to the leaf made, not to its mesh installed (the
    upload has its own latency, `mesh.upload.latency_frames`); a request that
    expired and was asked again counts from the later ask. Per source is an
    array of the same, if the aggregate looks odd. Whether nearest-first
    starves a source is read off its tail; no separate measure.
13. **Holes above ground with no probe** (frontier probes are underground only):
    a mesh not installed, an evicted node, start-up and jumps. The 2D is
    expected to backstop them through Sample2D; not checked. Measure the frames
    until the hole closes, and which source closes it.
14. **Frontier probes** (`markFrontierProbes`): the scan's cost
    (`terrain.frontier_scan_us`, registered, not yet read) and the look of a large probe (whole-leaf boxes, up
    to 256 units within the handover).

**E. Next to this survey, not part of it**
15. **Water** (octree step 7): the item-ID buffer never sees translucent
    water, so "seen" can't gate its refinement; proposed: a node known to be
    water always refines.
16. **Holes after a turn**: the aim is that lag shows as coarseness, never a
    hole. Turning toward an unseen octant now shows a probe on a new line of
    sight, brief, which has been accepted for now.
17. **Non-visible loading** (a section of `octree-overhaul.md` still to be
    written).
