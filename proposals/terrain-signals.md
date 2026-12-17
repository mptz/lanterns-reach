# Terrain Signals: a survey, and one framework

Status: reviewed (2026-12-12); the decisions are in "Decisions" at the end,
and one question is open. The first deliverable of `octree-overhaul.md`
step 6d. It surveys every mechanism that detects missing terrain or
changes what is drawn, says which are needed, and sketches one framework
to hold them. Only the sweep (D1) and the face picks' removal are built. Measured figures are from the branch `octree` at 7fc758a, Release,
on the HD 620 unless said otherwise; "walk" is the matrix's walk scenarios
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
a node (`Why::Eager, Gap, Face, Swap, Probe, Sample2D, Sample3D`).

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
| B1 | **Gap picks** | A sky pixel whose ray points below the horizon steeply enough to reach terrain within the view radius (`TerrainView::gapSlope`): the 2D should be there | Per candidate pixel an `atomicAdd` (count, telemetry only) and an `atomicMax` of a 32-bit key (random bits, kind, scrambled pixel index) into the tile's pick; 48 tiles (8 × 6), exact over all candidates | `TerrainView::signal`: the pick's ray walked by `firstAlong` to the first cell the plan wants made, out to the outermost rung (2,048); `request(Why::Gap)`, or `reveal` if the ray reached a certain solid node through empty cells | `Why::Gap` requests; reveals | 16 walks a batch, rotating through the 48 picks; a batch that finds nothing doubles the wait, up to 64 frames; back to every frame when the camera moves 4 units or a chunk is made |
| B2 | **Face picks** (removed, octree 6d, 2026-12-12) | A drawn face of a 3D chunk on its boundary (cell 0 or 63, facing out) whose neighbour across it is unmade: something is missing behind it | The G-buffer writes the face's direction + 1 (gb2's alpha); the lighting pass offers the pixel to the same per-tile pick (kind bit) | The same walk, reach + 512√3, so the neighbour before the face is found; `request(Why::Face)` | `Why::Face` | With B1 |
| B2a | **Neighbour masks** (removed with B2) (`TerrainView::signalFlags`) | Which of a chunk's six faces have a Pending cell across their centre; the other faces write no boundary flag | None | Per 3D item, six `plannedAt` queries, recomputed over every item when anything changed | An item flag | On any change to the trees or items; not measured |
| B3 | **Seen samples** | Which item a random drawn pixel shows, and how far away | 2 per tile (96 a frame): each drawn pixel offers a 64-bit key (random bits, 14 bits of log distance, pixel index, item id + 1); each subgroup's winner reads the stored key and does an `atomicMax` only if larger; an item's chance is its share of the tile's drawn pixels | `noteSamples`, `requestFromSamples` | Four consumers, B3a to B3d | Every readback, all samples |
| B3a | Sub-cube seen | The octant's item was drawn | as B3 | `SubCube::seenAt`; the node's `seenOctants` to the tree (`reportSeen`) | Fine or coarse (C3); an upgrade's swap candidates (C1) | Every sample |
| B3b | Probe seen | A probe's item was drawn | as B3 | Its unmade child requested (`Why::Probe`) | A made node | Every sample |
| B3c | Sample on in-reach 2D | The 2D is drawn where the 3D should be | as B3 | The node containing the sample's point P requested (`Why::Sample2D`) | A made node | Every such sample, no walk |
| B3d | Sample on 3D | A 2D hill hidden by the stencil behind drawn 3D | as B3 | `firstAlong` from the camera to just before P; the first unmade cell requested (`Why::Sample3D`); air in front may be made first (a slow fix, owner 2026-12-12) | A made node | 16 walks a readback, rotating |
| B4 | **Visibility bits** | Which items the depth pyramid left unoccluded | `occlusion.comp` sets a bit per item; the draw list reads the state on the GPU the next frame | The bits (2 KiB) are read back every frame; **used by the CPU for telemetry only** (`render.seen.delay`) | None | Readback 2 KiB a frame |

### C. State-driven mechanisms (the CPU, no new pixels)

| # | Mechanism | What it does | Trigger | Output |
|---|---|---|---|---|
| C1 | **Upgrade and swap** | A node that splits keeps drawing its meshes ("held") until every child that is seen or eager is drawn; the rest of its children get probes (C2) | A plan splitting a drawn node | `Why::Swap` requests for seen children; the parent's drawn flag drops when its replacements are in |
| C2 | **Probes, stage 1** | An opaque magenta box over each unmade child whose octant had quads; a seen probe requests its child (B3b) | An upgrade | `Why::Probe`; the item stands until the child's meshes are installed |
| C3 | **Coarsening** | A sub-cube is fine while seen within its timeout T (4 s; doubled to 60 s when seen again within 2T of coarsening) and inside its band's fine reach (√2 × r/2, with the rungs' hysteresis), else coarse | Every seen-sample batch | A new version of the same item |
| C4 | **Reveal** | A gap's ray that reached a certain solid chunk through empty cells: it is drawn from now on | B1 | The node classified again as Mixed and wanted |
| C5 | **Held meshes** | An upgraded parent's sub-cube meshes stay in the view off the GPU, so merging back reinstalls them with no request | A merge | `Terrain::reinstall` |
| C6 | **Water boxes** | An unsplit certain-water cube node is drawn as one box of water | After a plan or build | One item |
| C7 | **Request intake and build** | `Terrain::request` puts a point's node in the wanted set (expires after 3 s unless renewed, at most 256); the build makes the eager nodes first, else the wanted node nearest the focus, within a 4 ms budget a frame (2D first, then 3D); swap candidates one request each | Each frame | Nodes made, meshed, installed |
| C8 | **Release** | Retiring nodes (detail None) go once nothing under them is drawn or eager | Each update | Nodes released |

### D. Planned in 6d

| # | Mechanism | Sketch (`octree-overhaul.md`, 6d) |
|---|---|---|
| D1 | **Background sweep** | Built (octree 6d): 4 CPU rays a frame (owner, 2026-12-12), weighted toward the horizon and the player's movement, walked as the picks are, out to 1,024; requests at the lowest priority, built against a credit of 10% of the frame thread (`terrain.sweepBuildShare`); stops at the first unmade node or where a made node's occupancy (one bit per 2×2×2 block) blocks the ray; measured in `octree-overhaul.md`. A base that makes "nothing lingers" hold; "seen" keeps meaning drawn in the frustum. |
| D2 | **Invisible probes, stages 2 and 3** | Probes drawn with depth test only and no colour (stage 2), then tested against the depth pyramid as items with no mesh (stage 3), their result in a per-probe flag; adopted if false positives stay low. They may take over much of what the gap and face picks do. |

## 3. What each source has made, and what it costs

(Re-measured after far surfaces got skirts, which closed the cracks the gap
picks had been chasing; finding 9. Before, in the walks: gap 11, 4 and 80,
Sample3D 6, 4 and 22 for mountains, ground-3d and far-field.)

Chunks made by each source, since the run began (`terrain.made_by.*`):

| Run | Eager | Gap | Face | Swap | Probe | Sample2D | Sample3D |
|---|---|---|---|---|---|---|---|
| Standing, mountains s0-180 | 27 | 0 | 25 | 0 | 0 | 45 | 20 |
| Standing, far-field s3-135 | 28 | 8 | 15 | 0 | 0 | 14 | 17 |
| Standing, ground-3d s2-270 | 27 | 3 | 11 | 0 | 0 | 20 | 29 |
| Walk, mountains | 40 | 1 | 23 | 5 | 1 | 17 | 5 |
| Walk, ground-3d | 33 | 3 | 22 | 5 | 1 | 18 | 3 |
| Walk, far-field | 36 | 4 | 0 | 0 | 1 | 5 | 62 |

CPU time of the signals over the six runs above (`terrain.signal_us`, a
batch of walks, none in far-field where the picks are quiet;
`terrain.sample_requests_us`, a readback): the gap and face walks p50 0–121 µs
and p99 97–439 µs; the sample requests p50 46–97 µs and p99 155–279 µs. Both
are small beside the build (cube requests 17 ms p50 at mountains,
`worldgen.request.cube_us`).

GPU time: the seen samples cost 0.32–0.56 ms of the lighting pass on the
HD 620 (1.70–2.03 ms in all), the largest single piece of it. The gap and
face picks run on sky and boundary pixels only and weren't separated. The
occlusion pass is 0.04 ms; the depth pyramid (0.6 ms) is for drawing, not a
signal.

Other counts, in the walks: sub-cube switches 7–105, coarsenings 27–62;
`terrain.probes_seen` 1–2 (0 standing).

## 4. What the survey found

1. **The seen samples are the busiest source after the eager seed.**
   Standing, Sample2D and Sample3D together make 65, 31 and 49 chunks,
   more than the gap and face picks together (25, 23, 14). Sample2D and
   Sample3D are 6a's; they ask for the 3D where it shows through or is
   missing in front of the 2D.
2. **Four requesters share one question.** `signal` (B1, B2),
   `requestFromSamples` (B3c, B3d) and `noteSamples` (B3b) each decide a
   cell and call `Terrain::request`; B3d and the picks both call
   `firstAlong`, with different limits (a distance, or the reach) and
   different stops (`CellPass::Want`, a certain solid). B3c is a walk of
   length zero: the cell is P's. One function could take a sighting and
   fill from it.
3. **Presence and detail are two outputs of one stream.** A seen sample
   says "this item is on the screen": for a made octant that means fine
   (B3a, C3); for a probe, a hole to fill (B3b); on the 2D, a missing 3D
   (B3c); on the 3D, perhaps a hidden hill (B3d). The decision is made by
   who owns the item, not by the sample.
4. **Rate control differs by source.** B1 and B2 back off exponentially
   to 64 frames and reset on movement or a chunk made; B3 requests on
   every readback with no backoff; probes and swaps are driven by the
   build. There is no common budget: the wanted set is capped at 256 and
   expires after 3 s, and nothing says how the sources share the build's
   4 ms.
5. **Priority is nearly flat.** The build takes the eager nodes first,
   then the wanted node nearest the focus, whatever made it. The sweep
   (D1) needs a lowest class, so requests will need a class.
6. **The visibility bits are read back and not used.** B4's readback
   feeds one telemetry histogram. The draw list reads the same state on
   the GPU. D2's stage 3 would use the bits (a probe's result); until then
   2 KiB a frame is read for a metric.
7. **The neighbour masks (B2a) are recomputed over every item** on any
   change, six `plannedAt` queries each. Not measured; at 400–800 items it
   is probably small, and it grows with the item count.
8. **The probe and swap machinery serves a rare event.** Swaps made 0–5
   chunks and probes 1 in the three walks; standing, none. They matter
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

## 5. A framework, as a proposal

One idea: **sightings in, requests and switches out**.

### Sightings

A sighting is where the screen showed something a handler can act on:

| Kind | From | Carries |
|---|---|---|
| Gap | B1 | pixel ray, no distance |
| Face | B2 | pixel ray, no distance; the face |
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
sky and boundary pixels only and must find small holes), the seen samples
statistical and gated by subgroup. Stage 2 or 3 probes (D2) would produce
ProbeSeen sightings from their own flags, not through the sampling.

### What this would remove or keep

| Mechanism | Verdict (a proposal) | Reason |
|---|---|---|
| A1, A2, A3, A4 | Keep | The plan, unchanged |
| B1 gap picks | Keep; becomes a source of Gap sightings | The only detector of the 2D missing at the horizon; D1 may cover most of what remains |
| B2 face picks, B2a | Removed (octree 6d, 2026-12-12) | Probes to cover a boundary's neighbour; until then the samples and the sweep |
| B3a to B3d | Keep as SeenItem handlers | Fold B3c and B3d into `fill` |
| B4 readback | Drop | Unused except one metric (`render.seen.delay`, dropped with it); D2's stage 3 would bring it back if it wants it |
| C1 swap, C2 probes (stage 1) | Keep | Rare (finding 8), but likely to survive; no measurement planned |
| C3 coarsening | Keep; part of `refine` | Memory and quads |
| C4 reveal | Keep; part of `fill` | |
| C5 to C8 | Keep | State and housekeeping |
| D1 sweep | Build as a source in the framework | |
| D2 probes | Build as a source; compare stages as planned | |

## 6. To measure before deciding

Each is cheap, and none is done.

1. The Surveyor plan's time a plan and how often plans run (a registered
   metric, not only a debug log).
2. `signalFlags`'s time, over item counts 400 to 2,000.
3. The picks' GPU cost: the lighting pass with the gap and face picks off,
   on a view with many gap candidates (far-field's walk).
4. ~~Hole pixels at an upgrade with probes and held meshes on and off~~
   (not planned: probes and swaps stay).
5. ~~What lies under far-field's persistent gap pixels~~ (done: cracks
   between far surfaces, closed by skirts; finding 9).
6. The latency from a sighting to the node installed, per source, so the
   sources' shares of the build can be set from data.
7. The build's order on a walk: whether the nearest-first rule starves
   any source's requests (the wanted set's age at its make).

## 7. Order of work

1. Measurements 1, 2, 3 and 5 (they change what the rest would be); 5 is
   done.
2. Drop B4's readback and `render.seen.delay`.
3. The subgroup gating for B3 (a contained change, measured already).
4. `fill` and `refine` extracted from `signal`, `requestFromSamples` and
   `noteSamples`, with the existing cases and `gaps_check` as the check,
   and no change to what is requested. First verify that every current
   seen-item case has exactly one owner.
5. Classes in the request queue (ordering, with the sweep's credit).
6. Probes stage 2 and 3 (D2), measured against the picks.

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

## Open

- One rate controller shared by every source, or one per source. Left until
  it is clear which sources survive (the gap picks, the probe stages).
