# Terrain Signals: a survey, and one framework

Status: under review (2026-12-12), brought up to date with the sweep built
and the face picks and B4's readback removed; the decisions so far are in
"Decisions" at the end, and questions are open. The first deliverable of
`octree-overhaul.md` step 6d. It surveys every mechanism that detects
missing terrain or changes what is drawn, says which are needed, and
sketches one framework to hold them. Built from it: the sweep (D1), the
face picks' removal, B4's readback's removal. Measured figures are from the
branch `octree` at 20df369, Release, on the HD 620 unless said otherwise; "walk" is the matrix's walk scenarios
(`attic/prototypes/verdict-matrix/`), "standing" the ground views
(`ground-*-s*-*`, 1,200 frames).

Mechanisms are named with what they are in the code, so the survey can be
checked against it. Where a figure is missing it is listed in section 6
rather than guessed.

## 1. The questions the terrain system keeps answering

Every mechanism below answers one of four questions:

1. **What should exist?** The plan: which nodes, at what detail, from the
   viewpoint alone. No pixels are involved.
2. **What is missing that someone is looking at?** Presence. A hole, a
   node not yet made, a neighbour behind a chunk's boundary.
3. **How detailed should what is drawn be?** Detail. Fine or coarse
   sub-cubes, an upgrade's children, which octants to refine.
4. **What may be released?** Retention. Held meshes, retiring nodes, a
   request nobody renewed.

Pixels answer questions 2 and 3 (the screen shows what is looked at);
geometry and state answer 1 and 4. Several mechanisms answer 2 and 3 at once
from one sample, which is where the framework below earns its keep.

## 2. The inventory

Costs are per frame unless stated. "Why" is `Terrain`'s tag for what made
a node (`Why::Eager, Gap, Swap, Probe, Sample2D, Sample3D, Sweep`; `Face` was removed).

### A. The plan (question 1; the CPU, no pixels)

| # | Mechanism | What it decides | Source | Output | Rate, priority | Cost |
|---|---|---|---|---|---|---|
| A1 | **Surveyor plan** (`Surveyor::plan`) | The quadtree: a column node splits while its spacing exceeds the level rule's (d / 128 within the handover, d / (64√2) beyond), never finer than the cap (about 8), 2:1 balanced, view radius 2¹⁷. The octree: a cube node splits while its centre is within its size's radius (256, 512, 1,024, 2,048 for sizes 128 to 1,024); its leaf's detail is that rung's. Intent, not teardown: a node no longer wanted retires. | Viewpoint and the tree's metadata; no noise | Boxes added and merged; `detail` per node | When the viewpoint has moved 16 units, or 0.5 s after a plan that left refinement (one rung a plan) | Not a registered metric (`PlanStats::milliseconds`, debug log) |
| A2 | **Eager chunks** | The 3×3×3 chunks around the viewpoint: made first, never released, always fine | Viewpoint | `eager`, `alwaysFine` on 27 nodes | Each plan; the top of the build's order | 27 or 28 chunks made at every standing view (`made_by.eager`) |
| A3 | **Certify** (`Terrain::certify`) | A made uniform cube node is proven air or water where the surface's exact extremes over its footprint say nothing solid lies there; it stops splitting | Extremes recorded as chunk-sized nodes are made | `proven` | Asked by the plan before it decides a split | Not measured |
| A4 | **Ground probes** (`Surveyor::groundAt`) | The 2D's detail distance uses the ground's height at a node's centre | `Terrain::heightAt` through a clipmap cache | The level rule's `d` | In the plan | Not measured separately |

### B. Detection from the screen (questions 2 and 3; GPU samples read back)

All GPU samples come from the lighting pass, are read back a frame or two
late (two frames in flight), and reach the CPU in one `GapPicks` per
readback.

| # | Mechanism | What it detects | GPU side | CPU side | Output | Rate, limits |
|---|---|---|---|---|---|---|
| B1 | **Gap picks** (removed, octree 6e, 2026-12-12) | A sky pixel whose ray points below the horizon steeply enough to reach terrain within the view radius: the 2D should be there | Per candidate pixel an atomicMax of a key into the tile's pick | The pick's ray walked by `firstAlong` to the first cell the plan wants made; `request(Why::Gap)`, or `reveal` | `Why::Gap` | 16 walks a batch with an exponential back-off. Anisotropic (a ray from deep underground that points up is never a candidate) and idle once the world is staged; replaced by the frontier probes, the seen samples and the sweep |
| B2 | **Face picks** (removed, octree 6d, 2026-12-12) | A drawn face of a 3D chunk on its boundary (cell 0 or 63, facing out) whose neighbour across it is unmade: something is missing behind it | The G-buffer writes the face's direction + 1 (gb2's alpha); the lighting pass offers the pixel to the same per-tile pick (kind bit) | The same walk, reach + 512√3, so the neighbour before the face is found; `request(Why::Face)` | `Why::Face` | With B1 |
| B2a | **Neighbour masks** (removed with B2) (`TerrainView::signalFlags`) | Which of a chunk's six faces have a Pending cell across their centre; the other faces write no boundary flag | None | Per 3D item, six `plannedAt` queries, recomputed over every item when anything changed | An item flag | On any change to the trees or items; not measured |
| B3 | **Seen samples** | Which item a random drawn pixel shows, and how far away | 2 per tile (96 a frame): each drawn pixel offers a 64-bit key (random bits, 14 bits of log distance, pixel index, item id + 1); each subgroup's winner reads the stored key and does an `atomicMax` only if larger; an item's chance is its share of the tile's drawn pixels | `noteSamples`, `requestFromSamples` | Four consumers, B3a to B3d | Every readback, all samples |
| B3a | Sub-cube seen | The octant's item was drawn | as B3 | `SubCube::seenAt`; the node's `seenOctants` to the tree (`reportSeen`) | Fine or coarse (C3); an upgrade's swap candidates (C1) | Every sample |
| B3b | Probe seen | A probe's item was drawn | as B3 | Its unmade child requested (`Why::Probe`) | A made node | Every sample |
| B3c | Sample on in-reach 2D | The 2D is drawn where the 3D should be | as B3 | The node containing the sample's point P requested (`Why::Sample2D`) | A made node | Every such sample, no walk |
| B3d | Sample on 3D | A 2D hill hidden by the stencil behind drawn 3D | as B3 | `firstAlong` from the camera to just before P; the first unmade cell requested (`Why::Sample3D`); air in front may be made first (a slow fix, owner 2026-12-12) | A made node | 16 walks a readback, rotating |
| B4 | **Visibility bits** (readback removed, 20df369) | Which items the depth pyramid left unoccluded | `occlusion.comp` sets a bit per item in the item-state buffer; the draw list reads it on the GPU the next frame | None (the host copy and its `render.seen.delay` are gone) | None | None |

### C. State-driven mechanisms (the CPU, no new pixels)

| # | Mechanism | What it does | Trigger | Output |
|---|---|---|---|---|
| C1 | **Upgrade and swap** | A node that splits keeps drawing its meshes ("held") until every child that is seen or eager is drawn; the rest of its children get probes (C2) | A plan splitting a drawn node | `Why::Swap` requests for seen children; the parent's drawn flag drops when its replacements are in |
| C2 | **Probes, stage 1** | An opaque magenta box over each unmade child whose octant had quads; a seen probe requests its child (B3b) | An upgrade | `Why::Probe`; the item stands until the child's meshes are installed |
| C3 | **Coarsening** | A sub-cube is fine while seen within its timeout T (4 s; doubled to 60 s when seen again within 2T of coarsening) and inside its band's fine reach (√2 × r/2, with the rungs' hysteresis), else coarse | Every seen-sample batch | A new version of the same item |
| C4 | **Reveal** | A gap's or a sweep's ray that reached a certain solid chunk through empty cells: it is drawn from now on (replaced by D2) | B1, D1 | The node classified again as Mixed and wanted |
| C5 | **Held meshes** | An upgraded parent's sub-cube meshes stay in the view off the GPU, so merging back reinstalls them with no request | A merge | `Terrain::reinstall` |
| C6 | **Water boxes** | An unsplit certain-water cube node is drawn as one box of water | After a plan or build | One item |
| C7 | **Request intake and build** | `Terrain::request` puts a point's node in the wanted set (expires after 3 s unless renewed, at most 256); the build makes the eager nodes first, else the wanted node nearest the focus, within a 4 ms budget a frame (2D first, then 3D); swap candidates one request each | Each frame | Nodes made, meshed, installed |
| C8 | **Release** | Retiring nodes (detail None) go once nothing under them is drawn or eager | Each update | Nodes released |

### D. 6d: built and planned

| # | Mechanism | Sketch (`octree-overhaul.md`, 6d) |
|---|---|---|
| D1 | **Background sweep** | Built (octree 6d): 4 CPU rays a frame (owner, 2026-12-12), weighted toward the horizon and the player's movement, walked by `Terrain::firstVisibleAlong` (not the picks' `firstAlong`: it stops where a made node's occupancy, one bit per 2×2×2 block, blocks the ray) out to 1,024; requests at the lowest priority, built against a credit of 10% of the frame thread (`terrain.sweepBuildShare`), at most 32 outstanding; measured in `octree-overhaul.md`. A base that makes "nothing lingers" hold; "seen" keeps meaning drawn in the frustum. |
| D2 | **Probes for made and unmade nodes** (octree step 6e; step 1 built: solid chunks) | Replaces reveal and the invisible stages. One probe per sub-cube of a made node whose mesh isn't installed yet, one box per unmade node; a seen sample on a probe installs the sub-cube's coarse mesh, or requests the node. Black while they stand, magenta with the gaps view on (Right Alt+G), opaque either way for now; detection is the seen samples. The aim is invisible with the view off: a separate probe pass, depth-tested against the final depth, no G-buffer write, the per-tile pick done in its fragment shader, magenta into the HDR target with the view on (not scoped). Stage 3 (the depth-pyramid box test) is not planned. |

## 3. What each source has made, and what it costs

(Re-measured at 20df369 for this review: with the sweep built, the face
picks and B4's readback removed, and far surfaces with skirts, which closed
the cracks the gap picks had been chasing; finding 9. The earlier table had
a Face column, no Sweep column, and no sweep: gap 11, 4 and 80 in the walks
before the skirts.)

Chunks made by each source, since the run began (`terrain.made_by.*`;
`untagged` 0 in all):

| Run | Eager | Gap | Swap | Probe | Sample2D | Sample3D | Sweep |
|---|---|---|---|---|---|---|---|
| Standing, mountains s0-180 | 27 | 0 | 0 | 0 | 45 | 30 | 70 |
| Standing, far-field s3-135 | 28 | 7 | 0 | 0 | 15 | 23 | 60 |
| Standing, ground-3d s2-270 | 27 | 3 | 0 | 0 | 20 | 37 | 77 |
| Walk, mountains | 36 | 1 | 5 | 1 | 18 | 11 | 59 |
| Walk, ground-3d | 30 | 3 | 6 | 2 | 19 | 11 | 75 |
| Walk, far-field | 31 | 4 | 0 | 1 | 5 | 53 | 57 |

The gap picks are idle after start-up: `render.gap_candidates_frame` is 0
(p50, p99 and max) over every frame the histograms cover, and
`terrain.signal_us` has no values, in all six runs. The telemetry's
histograms start after the first 120 frames (1,080 of 1,200; 840 of 960),
so the 0 to 7 chunks the gap picks made were made in those. The sweep
makes 57 to 77 chunks in a run, the most after the eager seed.

CPU time of the sources (the six runs above): the sweep's four rays
(`terrain.sweep_us`) p50 23–36 µs, p99 89–139 µs; the sample requests
(`terrain.sample_requests_us`, a readback) p50 38–81 µs, p99 147–263 µs
(one 3.5 ms in far-field's walk). Both are small beside the build (cube
requests 17 to 50 ms p50, `worldgen.request.cube_us`; one is 20 to 180 ms on
the frame thread, so a frame with one has a long tail: frame time p99 58–87
ms in these runs, p50 16.6 ms). The sweep's build share (10%) bounds it; at
30% p99 was 93 to 126 ms (`octree-overhaul.md`).

GPU time: the lighting pass is p50 1.63–1.95 ms in these runs. The seen
samples were 0.32–0.56 ms of it in the earlier measurement (not repeated),
the largest single piece. The gap picks run on sky pixels only and weren't
separated. The occlusion pass is 0.03–0.04 ms; the depth pyramid (0.6 ms) is
for drawing, not a signal.

Other counts, in the walks: `terrain.probes_seen` 1–2 (0 standing). Sub-cube
switches and coarsenings were not re-measured here.

## 4. What the survey found

1. **The sweep and the seen samples are the busiest sources after the
   eager seed.** Standing, the sweep makes 60, 70 and 77 chunks;
   Sample2D and Sample3D together 75, 38 and 57; the gap picks 0 to 7. In
   the walks the sweep makes 57 to 75, the samples 23 to 58. Sample2D and
   Sample3D are 6a's; they ask for the 3D where it shows through or is
   missing in front of the 2D.
2. **Four requesters share one question.** `signal` (B1), `requestFromSamples`
   (B3c, B3d), `noteSamples` (B3b) and `sweep` (D1) each decide a cell and
   call `Terrain::request`. Two walks exist: `firstAlong` (the picks and
   B3d), which passes drawn cells because a pixel's ray has seen through
   them, and `firstVisibleAlong` (the sweep), which stops at a made node it
   has no line-of-sight through, because no pixel has seen. They differ in
   limits (a distance, or the reach) and stops (`CellPass::Want`, a certain
   solid, `Blocked`). B3c is a walk of length zero: the cell is P's. One
   function could take a sighting and fill from it.
3. **Presence and detail are two outputs of one stream.** A seen sample
   says "this item is on the screen": for a made octant that means fine
   (B3a, C3); for a probe, a hole to fill (B3b); on the 2D, a missing 3D
   (B3c); on the 3D, perhaps a hidden hill (B3d). The decision is made by
   who owns the item, not by the sample.
4. **Rate control differs by source.** B1 backs off exponentially to 64
   frames and resets on movement or a chunk made; B3 requests on every
   readback with no backoff; the sweep is a fixed 4 rays a frame (23–36 µs)
   and its builds are throttled by a credit; probes and swaps are driven
   by the build. The common limits are the wanted set (capped at 256,
   expiring after 3 s, at most 32 of them the sweep's) and the build's 4 ms
   a frame.
5. **Priority is nearly flat, except for the sweep.** The build takes the
   eager nodes first, then the wanted node nearest the focus, whatever
   made it; the sweep's requests come last (`sweepOnly`, `kMaxSweepRequests`)
   and cost against their credit. A signal naming a sweep node takes it
   over.
6. **The visibility bits' readback was unused and is removed** (20df369).
   It fed one telemetry histogram; the draw list reads the same state on
   the GPU. D2's stage 3 would use bits of its own.
7. **The neighbour masks (B2a) are gone** with the face picks (6d).
8. **The probe and swap machinery serves a rare event.** Swaps made 0–6
   chunks and probes 1–2 in the three walks; standing, none. They matter
   when an upgrade completes (a rung boundary crossed), and their price is
   held meshes (memory, with the sub-cubes' both meshes: 4.9 MB at
   mountains) and a path through the build and view. Whether they are
   worth that is not known; no measurement has compared an upgrade with
   and without them.
9. **A persistent hole in far-field was cracks between far surfaces**
   (found and closed after this draft's first measurements: skirts, in
   `octree-overhaul.md`). Gap candidates were p50 239 pixels through the
   far-field walk (351 standing) and 80 chunks were made by gap picks,
   chasing pixels nothing could fill. With the skirts: 0 candidates, 4
   chunks by gap, and the walks no longer run there (far-field's walk:
   gap 80 → 4, Sample3D 22 → 62; the table in section 3 is after the fix).
10. **"Seen" means two things.** The seen samples mean a drawn pixel
    showed this item. Rays (picks, the sweep) and probes mean visible from
    the viewpoint, and a CPU ray can't tell that at sub-cube grain (the
    owner's note for D1). The names and the framework should keep the two
    apart.
11. **The seen samples' cost has a cheap fix, to be taken with this
    review.** Whole subgroups chosen by a hash recover all of the 0.3–0.55
    ms, with the same seen items (6c's survey, in 6d's entry in
    `octree-overhaul.md`). It changes who offers a sample, not what a
    sample is, so it fits any framework below.
12. **The gap picks are idle once the world is staged.** No candidate
    pixel in any frame after the first 120 in six runs (section 3); the
    chunks they made (0 to 7) were made in those. The sweep and the picks
    do the same thing, walk a ray to the first unmade cell and ask for it:
    the picks from a pixel that shows sky, out to 2,048, the sweep from the
    viewpoint in a random direction, out to 1,024. The picks stay as they are
    for now (Decisions).
13. **A reveal is a second full request.** `Terrain::reveal` discards the
    certain solid chunk and `makeRevealed` asks the Cartographer for it
    again as a `Produce::Node` request, which samples both grids over the
    chunk's box and builds the Brick: 20 to 50 ms for a node whose noise
    was sampled when it was classified. The Cartographer keeps no sampled
    values between requests. Removed in octree step 6e's step 1: a certain
    solid chunk is made like any node, its sub-cubes at probes until seen.
14. **Most of what the sweep makes is air.** Counted once, over five runs
    (the counters are not kept): of the chunks the sweep made, 19 to 31
    were mixed and 27 to 59 air. A cube request that yields air costs about
    half a mixed one at the same size (pooled: 24 against 54 ms at 128
    units, 28 against 49 at 256), and air requests were 10 to 25% of the
    cube requests' time. Reducing it was considered (a surface-bounds guess
    for air cells, cheaper air requests) and left: the basic algorithm
    stays, and a guess that holds only while nothing is generated above the
    surface would fail as trees and structures arrive.

## 5. A framework, as a proposal

One idea: **sightings in, requests and switches out**.

### Sightings

A sighting is where the screen showed something a handler can act on:

| Kind | From | Carries |
|---|---|---|
| Gap | B1 | pixel ray, no distance |
| SeenItem | B3 | pixel ray, distance, item |
| Sweep | D1 | a ray, no distance |
| ProbeSeen | B3 / D2 | the probe's item |

### Two handlers

- **`fill(sighting)`: presence.** From a sighting with a distance: P is
  known; a column node in the reach asks for the 3D node containing P; a
  3D item asks for the first unmade cell before P. From one without: walk
  to the reach, request the first cell the plan wants made, or reveal a
  certain solid one. All of it is `firstAlong` plus `request`; the Why is
  the sighting's kind.
- **`refine(item)`: detail.** The sub-cube's `seenAt` and the node's
  `seenOctants`, owning the timeouts and the fine reach (C3) and the swap's
  candidates (C1). It reads SeenItem sightings only.

A SeenItem is offered to both; which acts is decided by who owns the item
(a sub-cube refines, a probe fills, a column node in the reach fills).

### One queue, with classes

`Terrain::request` stays, with a class in each request: **Eager** (A2),
**Screen** (gap, samples, probes: something is in view), **Transition**
(swap candidates), **Sweep**. The classes are an ordering. The sweep keeps
its credit (`terrain.sweepBuildShare`) as the only share; the other classes
get none until a measurement (7 in section 6) shows one being starved, and
then not static shares: a priority queue or a QoS approach. Expiry and the
cap stay. A request's Why stays for telemetry and `made_by`.

### One rate controller

Each source states a rate (walks a frame) in place of its own backoff. A
shared back-off (a source that finds nothing waits longer, resets on
movement or a make) replaces the gap picks' private one and can apply to
the samples and the sweep. This is the least settled part: the gap picks'
backoff exists because their walks mostly find nothing once the world is
whole, and the same would hold for the sweep.

### The GPU side

The lighting pass keeps one sampling site: the picks exact (they run on
sky pixels only and must find small holes), the seen samples
statistical and gated by subgroup. Stage 2 or 3 probes (D2) would produce
ProbeSeen sightings from their own flags, not through the sampling.

### What this would remove or keep

| Mechanism | Verdict (a proposal) | Reason |
|---|---|---|
| A1, A2, A3, A4 | Keep | The plan, unchanged |
| B1 gap picks | Removed (octree 6e) | Idle once the world is staged (finding 12) and blind looking up; the frontier probes, the seen samples and the sweep cover it. The candidate count went with them |
| B2 face picks, B2a | Removed (octree 6d, 2026-12-12) | Probes to cover a boundary's neighbour; until then the samples and the sweep |
| B3a to B3d | Keep as SeenItem handlers | Fold B3c and B3d into `fill` |
| B4 readback | Drop | Unused except one metric (`render.seen.delay`, dropped with it); D2's stage 3 would bring it back if it wants it |
| C1 swap, C2 probes (stage 1) | Keep | Rare (finding 8), but likely to survive; no measurement planned |
| C3 coarsening | Keep; part of `refine` | Memory and quads |
| C4 reveal | Replaced by sub-cube probes (D2) | A second full request for a node already sampled |
| C5 to C8 | Keep | State and housekeeping |
| D1 sweep | Built; a source in the framework | Its place (Surveyor or tree) and its rate per unit time are for the replan |
| D2 probes | Build as a source; compare stages as planned | |

## 6. To measure before deciding

Still to measure: 1, 6 and 7. The others are done, moot or not planned.

1. The Surveyor plan's time a plan and how often plans run (a registered
   metric, not only a debug log).
2. ~~`signalFlags`'s time~~ (moot: the neighbour masks are gone; it now
   sets one bit an item).
3. ~~The picks' GPU cost on a view with many gap candidates~~ (no view has
   candidates now, so the cost is moot until one does).
4. ~~Hole pixels at an upgrade with probes and held meshes on and off~~
   (not planned: probes and swaps stay).
5. ~~What lies under far-field's persistent gap pixels~~ (done: cracks
   between far surfaces, closed by skirts; finding 9).
6. The latency from a sighting to the node installed, per source, so the
   sources' shares of the build can be set from data.
7. The build's order on a walk: whether the nearest-first rule starves
   any source's requests (the wanted set's age at its make).

## 7. Order of work

1. Measurement 1 (the Surveyor plan's time); 2, 3 and 5 are done or moot,
   4 is not planned.
2. ~~Drop B4's readback and `render.seen.delay`~~ (done, 20df369).
3. The subgroup gating for B3 (a contained change, measured already).
4. `fill` and `refine` extracted from `signal`, `requestFromSamples` and
   `noteSamples`, with the existing cases and `gaps_check` as the check,
   and no change to what is requested. First verify that every current
   seen-item case has exactly one owner.
5. Classes in the request queue (ordering, with the sweep's credit).
6. Probes for made nodes (D2, octree step 6e), in its steps: solid chunks
   as ordinary nodes with sub-cube probes, replacing reveal (done); which
   nodes start at a probe (done: by reason, the sweep's only); the
   frontier probes and the gap picks' fate.

## Decisions

- Presence and detail are the two outputs: one `fill`, one `refine`; which
  acts on a seen item is decided by who owns it.
- Request classes are an ordering. Only the sweep has a share (its credit).
  Screen stays one class.
- B4's readback and its metric are dropped.
- Swaps and probes (C1, C2) stay.
- The sweep's wants stay in `Terrain::requests_` with their `Why`; the
  Surveyor reads none. Revisit when the sweep's place (Surveyor or tree) and
  its rate per unit time are replanned.

- Probe pixels are a candidate class: the probe block's material has a
  property the lighting pass reads, slot 0 of each tile's samples takes
  probe pixels alone, slot 1 every other drawn pixel. The 2D-to-3D samples
  and coarse to fine converge more slowly (one uniform sample a tile); that
  is accepted.
- Which made nodes start at a probe is decided by why they were made, not
  by content: only a node made for no sighting (the sweep's) starts at
  probes; one made because something was seen installs coarse at once; an
  always fine one installs fine.
- Reveal is replaced by probes (octree step 6e). A solid chunk is made like
  any node (Brick from the cells already sampled, meshes made together,
  occupancy kept), so nothing is sampled twice. Each sub-cube of a made
  node whose mesh isn't installed stands at a probe (a small box in its own
  item) until a seen sample lands on it; then its coarse mesh installs, and
  fine as today. A probe per sub-cube, not per node, so only the seen
  octants install. An unmade node keeps one probe for the node, replaced
  by its sub-cubes' when it is made. Detection is the seen samples
  (statistical); a probe is drawn into the item-ID target, so it is opaque
  while it stands (black, magenta with the gaps view on); invisible probes
  would need a separate pass (D2's stage 2, reworked), not scoped. The
  walks end at a made node by its occupancy; the Solid answer, `reveal`
  and `revealed` go.
- Frontier probes (octree step 6e, step 3): the Surveyor wants a probe for
  an unmade draw leaf below the ground beside a made node that isn't certain
  solid, out to the handover (1,024); the view stands a probe over the node's
  whole box. Built.
- The gap picks are removed (octree step 6e), with `Why::Gap`, the walks and
  their back-off, the pick arrays and dots, and the sky-candidate count and its
  tint. A hole with no probe is found by the seen samples (a 2D in reach where
  the 3D should be) and the sweep. `--check-gaps` now waits for the terrain to
  go quiet (nothing made, nothing wanted, the plan built, for a second).

## Open

- Whether a coarse sub-cube goes back to a probe after a long unseen time.
- A probe's look while it stands: black, and magenta with the gaps view on
  (Right Alt+G); the lighting pass shades the probe material black unless the
  view is on. The aim is invisible with the view off, which needs a separate
  pass for the probes (depth-tested against the final depth, no G-buffer write,
  the pick in its fragment shader, magenta into the HDR target with the view
  on; probes then a list of boxes, not mesh items). Not scoped.

- One rate controller shared by every source, or one per source. Left until
  it is clear which sources survive (the gap picks, the probe stages).
