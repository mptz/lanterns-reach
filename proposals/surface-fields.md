# Surface fields: soil layering, stony peaks and cliffs, normals in worldgen

Status: **decided, to build** (drafted and reviewed with the owner
2026-12-29 for v0.2.42; decisions below). Nothing built.

## Why

Today every land column has the same profile: grass in its top unit, dirt
(`soil_loam`) to 4 units down, stone below (`terra::material`, by vertical
depth below the column's own `surface`). So:

- **Steep slopes and cliffs carry soil.** A slope is a staircase of
  columns, and every step's top is grass with loam under it; terrace risers
  (`worldgen/terrain-shaping`'s per-octave terracing) are grass-capped
  steps. Only a cliff's lower side cells, more than 4 units under their
  column's top, show stone.
- **Peaks are grassy** to the summit: nothing reads elevation.
- **The 2D can't match the 3D on rock:** its top material is the same
  vertical rule at the surface, so always grass on land.
- **Normals are computed twice, after the fact, in meshing:** the 2D mesh's
  by central differences on its top grid (`surface_mesh.cpp`); the coarse
  3D's slope normals from the Brick's occupancy, a box 3 cells each way
  clamped at the Brick's edge, where its neighbours aren't known
  (`slope_normal.h`). Neither is available to worldgen, which needs them to
  choose materials, and the two can disagree at the 2D/3D handover.

The owner's direction: more horizontal information in worldgen, not a
per-column walk; normals computed in worldgen over sample points, in batch
kernels, so they exist before materials are chosen; the 2D using the same
inputs so stone peaks and cliffs blend from 2D to 3D; cliffs stone through,
not a skin over soil, so a field in depth, not only at the surface; and
elevation an independent factor in stoniness (for now one blended, noisy
line everywhere; climate later).

## What the terrain already gives

- **The surface is a height field.** Caves only carve below `surface`
  (`terra::kNothingSolidAboveSurface`), so the surface's normal at a column
  is a function of the 2D `surface` alone: n = (−∂h/∂x, −∂h/∂y, 1)
  normalised. Every node samples `surface` (from `landmass`) on its 2D grid
  first, with an apron of 5 samples beyond its box (`kApron2D`, v0.2.42;
  the 3D grids' stays 2, `kApronSamples`; section 2), and a
  request samples it once over the region of all the boxes it makes
  (`composeNodes`), before any 3D.
- **The caves can't reach the near surface.** The caves field is normalised
  to |n| ≤ 1 and is solid where bias(d) + n > 0 (`terra::solidAt`); the
  bias is the crust's 1.5 down to `crustDepth` (8), then falls linearly to
  the deep floor (0.15) at `fallDepth` (40). So nothing is cut where
  bias(d) ≥ 1, i.e. to d_safe = 8 + (1.5 − 1)/(1.5 − 0.15) × 32 ≈ 19.9
  units below the surface (computed from the profile in use, since the
  floor is tunable). The 3D sampling already stops at the surface per
  column (`sampleField`'s `zCount`), but samples the whole safe band, whose
  cells are solid whatever the caves say.

## The proposal

### 1. Surface fields: derived 2D grids, computed once per request

After `landmass` is sampled over the request's region, a pass over that
region computes, per column:

- the **gradient** of `surface` (∂h/∂x, ∂h/∂y) by central differences, and
  from it the **normal** and the **slope** (θ, or tan θ = |∇h|);
- the **elevation** (`surface` itself);
- the **layer thicknesses** (section 3) and from them the column's layer
  boundaries.

These are **derived fields**: pure functions of the sampled fields and
the specification, so sampled regeneration and the fingerprint cover them
(they are hashed with the node's grids) and nothing about keys changes.
They are cut into each made box with its grids, as `landmass` is, so a
node's data carries them (an extra few 2D grids, about 19 KB each at 69²
floats). Computed once over the region, the boxes of one request share the
work at their seams; the apron gives every node cell its neighbours.

**The scale of the slope (decided, A1, 2026-12-29).** A slope depends on
the horizontal distance it is measured over (a terraced hill is 27° over
200 units, its risers 40° over 10), and each level of detail measures over
its own sample spacing. A fixed scale (a snapshot of the surface after its
octaves of 64 units and longer, the same at every level) would have kept
stone from popping, but every cliff smaller than the scale would have kept
its soil: near-vertical grass on risers and rock steps up close. So **each
level uses the finest slope it resolves**, its own spacing's, for the soil
thickness and for the sweep's faces: full detail sees every riser, and a
small cliff turns to stone when its level first resolves it, about when it
spans 4 pixels, as its shape appears. To be experienced before any
correction. In reserve, if distant mountainsides read greener than they
turn out (a level is blind to the steepness of the octaves it doesn't
sample): an expected stone coverage per column from those octaves'
amplitudes and wavelengths (the shaping tables have them), blending the
top colour toward stone.

The lighting normal uses the same gradient (the surface as drawn), so the
pass computes one.

### 2. A surface vector field: depth along the normal

For a cell below the surface, its **distance to the surface along the
normal** is, for a height field, close to d⊥ = (surface − z) · cos θ, with
direction −n (the column's normal). Layers are chosen by d⊥, not by
vertical depth:

- on flat ground d⊥ is the vertical depth, so nothing changes there;
- on a slope the same soil thickness measured perpendicular is deeper
  vertically, as real soil mantles are;
- on a cliff, θ near 90°, layer thickness goes to zero (section 3), so the
  cliff is stone through, with no skin of soil and no soil behind a thin
  face of stone.

The field is the same one later work wants (strata dipping with the
surface, weathered rock, case-hardening on cliff faces), which is why it is
a vector field in depth and not only a surface normal.

**The column's own slope is not enough** (the owner's question,
2026-12-29). A column's normal is one value, but a column can have several
surfaces near it: a gentle column at a cliff's lip has its top above it and
the face beside it. By its own slope it keeps 4 units of soil, which the
face then shows as a stripe of loam under the lip, and its cells a block
or two behind the face are loam though the nearest air is the face. What
decides a cell's layer is its distance to the **nearest** surface point,
in any direction, and the soil's thickness there: behind a face the
nearest is the face (thickness about 0: stone), deep under a plateau it is
the top (the usual soil), and at the very lip, the two about equally near,
a thin layer is left, as on real cliff edges. So the layers blend over the
few blocks within reach of a face. The same holds on a steep slope's
staircase, where each step's riser is a small face.

**A layer sweep, top down.** In the horizontal layer at height z the air is
exactly the columns whose surface is below z, so a solid cell's distance
sideways to the surface is its distance within that layer to the nearest
air: a small 2D distance per layer, with no stepping between columns. Each
layer is rows of bits (as `slope_normal.cpp`'s occupancy rows; with the
apron a row is 64 + 2R bits, two 64-bit words), and per layer:

1. **Faces:** `faces` = the layer's air columns that are steep (slope
   above θ₂). The steep mask is 2D and the same for every layer (the
   surface-field pass makes it), so a one-block step on a gentle slope is
   not a face: its riser keeps its soil.
2. **Rings:** `faces` dilated k times, k = 1 … R: the cells within k of a
   face. A dilation is a few shifts and ORs per row; alternating 4- and
   8-neighbour steps keeps the distance near round.
3. **Soil:** a solid cell is soil where its vertical depth dv = h − z is
   under both its column's thickness T′ = T / cos θ (its own slope, as
   above) and its distance to the nearest face. "dv at least k" is itself a
   per-layer mask (the columns with h ≥ z + k), so

   `soil = solid & (dv < T′) & ~⋃ₖ (ringₖ & (h ≥ z + k))`

   all bit operations. Subsoil the same with its thickness; grass the
   soil's top cell where the column is vegetated (section 3).

**Incrementally:** the air shrinks as z descends (a column leaves the air
at its surface), so columns are bucketed once by the layer they leave at,
and each layer clears only its few bits: O(columns) for the whole Brick,
not per layer. **And it stops early:** below the highest surface less the
thickest soil less R, every cell is stone or cave, and the rest of the
Brick is a fill (with the caves' safe band, section 6).

**Cost:** per layer, R dilations of 2R + 64 two-word rows and a few masks:
a few thousand word operations per layer of a chunk, against 4,096 cells,
so cheaper than the material call per cell it replaces, and branch-free.
Whether it vectorises further (SIMD across rows, or wider rows in one
register) is to be explored when built.

**At every level of detail** the same, R in cells (R_units / the cell
size): one or two rings at 4-unit cells, none at 8 and above, where a face
is a steep column. Coarse cells take their topmost point's layer as now
(`render/terrain`).

**The apron** grows to R ≥ the thickest soil, about 5 at full detail, for
the 2D grid (73² or 74² samples a node in place of 69²; cheap in 2D). This
is one reason the work belongs in worldgen over the sample grids, which
have aprons, and not in meshing, which sees one Brick. As built: 5 for the
2D grids (`kApron2D`, 75² samples a node), the 3D's kept at 2 (widening
it too would sample about 30% more caves); a 3D column index i is 2D
index i + 3 (`kApronOffset`). The reach is one short of the apron, 4 at
full detail.

### 3. Stoniness: how thick the soil is

A column's soil thickness T (perpendicular, in units):

T = T₀ · f_slope(θ) · f_elev(z) · (1 + noise)

- **T₀**, the flat-ground thickness: 4, today's.
- **f_slope:** 1 on gentle ground, falling to 0 between about 30° and
  40°: real loose soil and scree stand up to their angle of repose (about
  35°); steeper ground is rock. A smoothstep over [θ₁, θ₂], tunable.
- **f_elev:** the **stone line**, for now one height everywhere with a
  blend and a noise: a smoothstep falling from 1 to 0 over [z_s − w, z_s +
  w] about a noisy z_s (base and amplitude tunable; a placeholder for the
  alpine line, which will follow temperature once climate exists,
  `worldgen/field-driven-features`). Peaks to about 5,500 units today; a
  first z_s of 3,000 ± 300 with a blend of 400 is a starting point to judge
  by eye.
- **noise:** a cheap 2D noise (a new low-frequency field, or an octave of
  an existing one) so the soil's edge on a slope or under the line is
  ragged, not a contour.

Then per column: **bare rock** where T < ½ (stone at the surface; no
grass); otherwise grass on top (its top unit), topsoil to T_top = min(T,
1.5), subsoil to T, stone below. That needs `subsoil_clay` in the worldgen
palette beside `grass_meadow`, `soil_loam` and `stone_grey`; under the sea
gravel as now. The same rule at every level of detail: the 2D's top
material and `beneath` come from it too (section 4).

Elevation and slope are independent factors, so a gentle summit above the
stone line is bare, a steep slope low down is bare, and a gentle slope
below the line keeps its soil.

### 4. The 2D

The 2D's `ColumnTop` takes its `material` (and `beneath`) from the same
column rule at the surface, so peaks and cliffs are stone in the 2D where
the 3D will be stone: the same rule on the same surface, each at its own
resolution (section 1's decision A). Its vertex normals come from the surface fields'
fine gradient in place of `surface_mesh`'s own central differences (the
same values; one place).

### 5. Every natural terrain normal from the worldgen pass

Only coarse meshes (cells of 2 units and more) carry a computed normal; full
detail lights each face by its axis. Today the coarse normal is the
occupancy gradient (which cells are filled) over a box 3 cells each way
(`slope::Field`), computed in the mesher and clamped at the Brick's edge,
where it doesn't know the neighbours. In its place (decided with the owner,
2026-12-29), every normal of naturally generated terrain is computed in the
worldgen pass, over the samples and their aprons, and the mesher only reads
them:

| Faces | Normal from | Computed |
|---|---|---|
| the generated surface | the height field's 2D gradient (the fine one, at the node's spacing; the 2D's too) | per column, in the surface-field pass |
| cave walls and carve-outs (section 8) | the density's 3D gradient: density = bias(depth) + caves, from the node's caves grid (the caves field's sampled values, with their apron) by central differences | per exposed cell next to carved air (the layer sweep finds them), in the same pass |
| player-placed and edited blocks | their own geometry, in the mesher | later: only once edited ground is drawn coarse (edited chunks stay at full detail, lit by axis) |

- **Why two natural sources:** near the surface the density says nothing
  about the surface's direction (in the crust the bias is a constant and the
  caves can't reach, so the step from air to solid is set by `surface`);
  at a cave wall the density's zero crossing is the wall, and its gradient
  the wall's true normal, smooth, not stepped like occupancy.
- **Why from worldgen:** the aprons give a Brick's edge cells their real
  neighbours, so no clamp seams; and the surface's normals are the 2D's
  values, so the lighting agrees at the handover.
- **Handed over in memory, not stored:** the mesher runs in the same turn as
  generation, on the same worker (`TerrainRequest::runTurn`: generate, then
  `meshTerrainNode`), and the tree keeps no node data (its classification,
  digest and occupancy only; a re-mesh generates again). So the normals go
  to the mesher as the simplest thing to read: the surface's per column,
  the caves' as a dense per-cell code array for the node (written at
  exposed cells; 256 KB for a chunk, alive for part of one turn), freed with
  the request. Merged quads average their cells' codes as now.
- **Computed only where needed:** gradients at exposed cells and per
  column; interior cells only if materials come to want direction (cave
  floors and ceilings, section 8), then as working data of the same pass.

With this, `slope::Field` no longer serves natural terrain; a geometry
normal in the mesher remains for edits, later.

### 6. Less 3D sampling, from the 2D

- **The safe band:** per column, the caves field is sampled only below
  `surface − d_safe`; cells above that (and below `surface`) are solid
  without it. Exact by construction (the bound is the field's
  normalisation and the profile), so a refactor check: digests identical.
  A chunk spanning the surface skips about 20 of its sampled rows per
  column; a coarse node, 20 units' worth.
- **Whole nodes:** a cube node whose box lies, at every column, between
  `surface − d_safe` and the sky is decided by the 2D alone (solid below
  the surface, air above), with no 3D samples: much of the surface's own
  chunks on gentle ground, where the surface varies by less than the band
  across a chunk.
- **Surface-exposed blocks** are then always within the 2D's knowledge:
  the visible top of the terrain, its materials (section 3) and its normals
  never need a 3D sample; the 3D field is read only where caves can be.

Measured on the frame baseline and the requests' times (walk, standing,
jump) before and after.

### 7. Batch kernels

A request's work becomes passes over its whole region, each a plain loop
over contiguous rows (vectorisable, and the existing octave sampler
already is):

1. `landmass` by octaves (as now);
2. `surface` (the clamp), as now;
3. gradients, normals, slopes;
4. per column: the stone line's and the soil noise's values, T and T′, the
   steep mask, the 2D's top and `beneath`;
5. caves only below each column's safe depth;
6. per box, the layer sweep top down (section 2), stopping early into a
   fill.

Steps 3 and 4 are per column; step 5 removes 3D samples; step 6 replaces a
material call per cell with bit operations per row. SIMD for steps 3, 4
and 6 to be explored when built.

### 8. Caves, entrances and overhangs: carve-outs only

The owner's plan (2026-12-29): cave entrances and overhangs are carve-outs
from the 2D surface, never solid above it, so `surface` stays the top of
the solid everywhere (`terra::kNothingSolidAboveSurface` holds). That is
what this design rests on, so it is compatible, with four adjustments when
carve-outs come:

- **The safe band becomes per column.** An entrance or an overhang is the
  near surface cut, so wherever one can be, the crust must let the caves
  (or a carving feature) through there: d_safe is computed per column from
  that column's bias (or the feature's 2D footprint), and the caves are
  sampled from that depth down. Elsewhere the band and its saving stand.
  Stage d's whole-node decisions use the per-column band too.
- **The layer sweep's air includes carved air,** so soil thins toward an
  entrance's walls as toward a cliff's, and carved air counts as a face
  whatever its slope (a cave wall is rock). Carved air below a cell needs
  a look downward as well (a cave's roof near the surface is rock, not
  soil): the caves are known before materials, so the sweep reads the
  carved masks of the k layers below too (rings in z, the same bit
  operations).
- **The 3D's normals** for carved faces are the density's gradient, as
  cave walls' (section 5); only columns whose safe band allows carving
  need the test.
- **The 2D doesn't see small carve-outs:** its top stays `surface`, and an
  entrance or a rock shelter is too small to matter at its distances. A
  large one (a collapsed doline, a gorge's undercut) would want the 2D's
  top lowered where carved, a question for when such features exist.

### 9. The crust, and openings in it (decided, 2026-12-29: C2 and O2)

**Today:** no cave reaches the surface anywhere. Since v0.2.15 g (caves
only carve; the crust 1.5 from the surface down, above the caves' bound of
1, "buried only briefly") the crust is unbroken to about 20 units below
every column's top. Before it, openings came from the crust's one-unit
rise from 0 (pockmarks wherever the caves were strong at the surface,
steep faces included), the ramp above the surface (solid above it), and
for four days a 2D `overhang` field that weakened the crust to 0.6 (cave
mouths). The crust is also measured **vertically**, so its thickness
against a slope or a face isn't controlled; no cave breaks a face today
only because adjacent columns never differ by 20 units.

**How to measure the crust** (the bias's depth d):
- **C1, vertical** (today): `surface − z`. Exact at every level of detail,
  but its thickness against slopes shrinks with steepness and is undefined
  against faces.
- **C2, along the normal** (recommended): d⊥ = (surface − z) · cos θ, from
  the surface fields (the owner's "a magnitude with each unit normal"): the
  same crust thickness measured perpendicular on every slope. Per column a
  constant factor, so as cheap as now, and the safe band stays per column
  (its vertical depth d_safe / cos θ). It approximates the true distance
  where the surface is locally plane; at a cliff's lip, under the plateau
  just behind the face, it overstates the distance (the column's own top
  is flat), so the crust is thinner there than it looks, which is where a
  cliff's openings would be anyway.
- **C3, the true distance to the surface air** per layer (the soil sweep's
  measure, out to the crust's fall, about 40 cells): exact in every
  direction, but 40 rings a layer and an apron of 40 at full detail; and
  the distance differs slightly between levels of detail near faces, so
  solidity would too. More than the crust needs.

**Whether, and how much, to open it:**
- **O1, none** (today).
- **O2, natural mouths where the crust thins** (recommended to try first):
  the crust's strength per column falls with steepness and with a
  low-frequency 2D openness field: crust = 1.5 · (1 − k · steep(θ) ·
  openness), so on gentle ground it holds and on steep ground, where the
  field is high, it drops below the caves' bound and the caves at depth
  open through it. Real openings are mostly in cliffs, steep valley sides
  and gorges (erosion exposing what is below), and C2 measures the crust
  across those faces. The degree is the dial: k and the field's coverage
  (say, a share of steep faces) tuned by eye. The safe band becomes per
  column (section 8), exact still. Materials: carved air joins the soil
  sweep (section 8).
- **O3, deliberate entrances** (later): features placed by hash over
  region cells (as ore sites will be), each a passage carved from the
  surface down to the caves, preferring slopes and cliffs. Guaranteed,
  countable, legible access for play; it needs a feature placement
  system, which doesn't exist yet. Complements O2 rather than replacing it.
- Karst (sinkholes on limestone in the rain) is the flat ground's own kind
  of opening, for when rocks and climate exist.

**Decided (with the owner):** C2 and O2. In v0.2.42 at least C2, so the
crust and the soil share one treatment: **one depth for both**, d =
min(d⊥, the distance to a steep face within the sweep's R), d⊥ = (surface
− z) · cos θ. The soil layers are d < T (the sweep's `dv < T′` is d⊥ < T
restated) and the bias is bias(d): no separate vertical depth for the
caves. The safe band stays per column, at the vertical depth d_safe /
cos θ (deeper under slopes: the crust is the same thickness across them).
The world moves (caves under slopes recede a little), so C2 is built with
the layering (stage c), one move of the references. The crust still holds
everywhere until O2. O2 follows as its own stage (f), in v0.2.42 if it
fits, else the next. Like the soil, the crust's depth on a slope follows
each level's resolved slope (decision A), so caves under slopes may
differ slightly between levels of detail; judged when built.

## Stages

- **a. The safe band** (section 6, first item): **built** (2026-12-29).
  `terra::safeDepth` from the profile in use (19.85 units by default);
  the caves sampled only where d ≥ it. Digests identical (baselines, walk,
  jump on the HD 620); ctest 41/41 Release and Debug. A chunk across the
  ground 27.8 → 20.5 ms (−26%), 8 of them 113 → 99 ms (−13%); underground
  unchanged (`beacon_tests --time-cartographer`, Release).
- **b. Surface fields** (section 1): **built** (2026-12-29). Every node's
  fields carry `surface`'s gradient (`kSurfaceSlopeX`, `Y`, derived field
  ids past the noise fields'), per node over its grid with its apron (the
  same values as over the request's region at every sample a node uses);
  a column node's `ColumnTop` carries its drawn surface's gradient (the
  sea flat: the 2D's normals, `slopeX`, `slopeY`), hashed in the
  fingerprint. Both 2D meshers (the far surfaces, and the block columns'
  coarse slope normals, a third place that computed them) read it in place
  of their own differences. Digests and captures identical (baselines,
  walk, jump on the HD 620; the trees' digest doesn't hash fields);
  ctest 41/41 Release and Debug. `--write-world` records now include the
  new fields, so records written before differ.
- **c. Layering and the crust** (sections 2, 3, 4, 9: C2): **built**
  (2026-12-29). Each column's soil (`terra::columnSoil`): 4 units along the
  normal, thinning from 30° to 40°, and to nothing through the stone line
  (3,000 ± 300 by a new 2D field, `stoneLine`, 8,192 and 4,096 units,
  blended over 400); grass in the top unit, loam to 2, `subsoil_clay` to
  the soil's depth, stone below; bare stone where the soil is under half a
  unit; gravel under the sea. The crust's bias reads the depth along the
  normal, and the caves' safe band is along it too. The 2D's top and
  `beneath` by the same rule. Tunable: `terrain.soilDepth`, `soilSlopes`,
  `stoneLine`. As built, differing from the design:
  - **The face test, not yet a layer sweep:** per potential soil cell, the
    steep air columns beside it within `reach`; and **reach 1**, not about
    5: the apron (2) is shared by the 2D and 3D grids, and its outermost
    samples' slopes are one-sided here but central in the neighbouring
    node (they could disagree on steepness: a seam), so the reach stops
    one short. That handles the column beside a face, whose side shows.
    The wider 2D apron followed (below); the sweep not yet.
  - **The crust doesn't take the face distance:** d⊥ alone (a face only
    makes a cell more solid, and within the safe band caves can't cut
    anyway), so `densityAt` stays per column.
  - **The levels of detail now differ** where decision A says they will:
    the composition test's downsample check measured 13% of tops differing
    at parents of 128 (3.1% at 256, 0.4% at 512, 0.1% at 1,024), and a
    63:37 bias in cave cells at 128 (the finer crust deeper under slopes);
    nothing seen in play, so its bounds were relaxed to the design (20%,
    6%, 1%, 0.3%; 65:35), not the design changed.
  Trees' digests unchanged; meshes and captures moved and repeat (walk
  `trees 73832304eeb7e83e meshes 0129cca43c1cacbf`, jump `trees
  b0accc0c68d96941 meshes 9566c2d708aa1392`); ctest 41/41 Release and
  Debug. Time: a column request 0.3 to 0.5 ms more, a root about 4 ms
  more (the stone line's field); a chunk across the ground 20.5 → 17.5 ms
  (the safe band deeper under slopes).
- **d. Whole-node decisions** (section 6, second item): **dropped**
  (2026-12-29). Measured first: stage a already leaves such a node's caves
  with no samples, so only a zeroed grid would be saved; the time was in
  the content pass (cells and classification, about 3 of a surface
  chunk's 12.5 ms).
- **d′. The run fill** (in its place, built 2026-12-29): the cells layer
  by layer, x fastest (the Brick's and the caves grid's own order; column
  by column every access was a layer apart, 4,096 cells, and missed the
  cache), with what is the same through a column (its surface, soil,
  water, and its steep neighbours for the face rule) gathered per column
  first, so filling reads no neighbour; the safe band's solid and the
  stone below the soil decided by a comparison. Each cell's decision as
  before: digests and captures identical (baselines, walk, jump on the HD
  620), ctest 41/41 Release and Debug. The content pass about 3 → 1.5 ms
  a surface chunk (the order was the cost: the stretches alone, column by
  column, saved nothing measurable).
- **e.** Every natural terrain normal from the worldgen pass (section 5):
  **built** (2026-12-29). The surface's per column from the surface fields
  (stage b's gradient); cave walls' from the density's gradient, per solid
  cell below the safe band beside a cell that isn't (the apron's samples
  beyond the Brick), carried as vectors (`NodeContent::caveNormals`: the
  Cartographer's include boundary keeps the 8-bit code out, so the mesher
  encodes); water lit flat (the sea's surface, not the floor's slope). The
  mesher fills each cell's code from these (a coarse cell's the mean of its
  fine cells', its 2×2 columns' where no cave wall or sea is among them);
  `slope::Field` no longer serves natural terrain (kept for edits later).
  Trees unchanged; meshes and captures moved (the coarse 3D's mountainsides
  and far caves; the sea up to 7/255) and repeat (walk `trees
  73832304eeb7e83e meshes 5d4190740ba121b4`, jump `trees b0accc0c68d96941
  meshes c8aeac78bd833c65`); ctest 41/41 Release and Debug. Meshing time
  not measured separately.
- **e′. The wider 2D apron** (section 2): **built** (2026-12-29). The 2D
  grids (landmass, the surface fields, the stone line) take an apron of 5
  (`kApron2D`; 75² samples a node), the caves grid keeps 2
  (`kApronSamples`), a 3D column index i the 2D's i + 3 (`kApronOffset`);
  the caves' safe band takes its slopes from the gradient over the whole
  2D grid, so a column at the 3D apron's edge gets the node's central
  slope. The face rule's reach is 4 columns at 1-unit cells (from 1), 2 at
  2-unit, 1 at 4-unit. Its faces are gathered nearest first, only for
  columns with soil inside the box and only those below a soil cell's top,
  so the first that counts is the nearest: without that the wider reach
  cost a chunk across the ground about 35% (8 chunks 80 → 115 ms); with
  it no difference measured, underground or across the ground
  (`--time-cartographer`, three runs each). Trees unchanged; meshes moved
  in two of the five baseline scenarios (standing-far-field,
  standing-ground-3d) and in walk and jump, captures pixel-identical, and
  three runs repeat (walk `trees 73832304eeb7e83e meshes
  160bfad7ee364a8b`, jump `trees b0accc0c68d96941 meshes
  789a2a43bd6dc963`); ctest 41/41 Release and Debug.
- **f. Openings** (section 9: O2): the crust thinned on steep ground by
  an openness field; the safe band per column; carved air in the sweep
  (section 8). In v0.2.42 if it fits.

## Decisions (with the owner, 2026-12-29)

- **Crust (section 9):** C2 (the crust measured along the normal, one
  depth with the soil) in v0.2.42; O2 (natural openings where steep ground
  and an openness field thin it) as stage f.

- **A.** The finest slope each level resolves (section 1); the
  expected-coverage correction in reserve.
- **B.** Soil thins between θ₁ = 30° and θ₂ = 40°; θ₂ also makes a face in
  the layer sweep. Tunable.
- **C.** The stone line at 3,000 units, ± 300 of noise, blended over 400, to
  judge by eye; one height everywhere until climate. Its noise (a new
  low-frequency 2D field, or an octave borrowed from an existing one) is
  chosen when built, analytic either way: precomputed noise tiles (chosen
  and rotated at random) were weighed and set aside. Our 2D noise is 3 to
  6 ns a sample an octave (`beacon_tests --time-noise`, AVX2, this host),
  so 2 or 3 octaves over a node's 2D grid are 50 to 90 µs against a
  request's 35 ms or so, and a tile's lookup would save perhaps 50 µs;
  while tiles break continuity at their edges (visible as kinks in a soil
  edge or the stone line unless cross-faded, which doubles the lookups),
  need prefiltered copies to agree across levels of detail (analytic
  octaves agree by construction), repeat at the kilometre wavelengths the
  line wants, and need a set per world seed. Precomputed patterns would pay
  for expensive features (erosion stamps simulated offline, authored
  shapes), not for noise. The real noise cost is the 3D caves (about 6 ns
  a sample, 8 octaves, up to about 16 ms a chunk), which the safe band
  (section 6) cuts directly.
- **D.** Subsoil now: grass, loam, `subsoil_clay`, stone, with
  `subsoil_clay` in the worldgen palette.
- **E.** No scree in v0.2.42: this release is the grass-to-stone
  transition. Scree (gravel at cliff feet) goes to the open items.

## Open, later

- Scree: gravel at the feet of cliffs, on gentle ground below steep ground
  (the upslope's steepness at a column, cheap from the surface fields); a
  deposit, not a soil layer.

- Climate: the stone line from temperature, soils from temperature and
  moisture (`geology/soils-and-sediments`), aspect (sunny and shady sides).
- Curvature: thin soil on convex ridges, thick in hollows (the catena).
- Cave materials by direction: sediment on floors, bare rock or crusts on
  ceilings and overhangs, from the nearest wall's normal (section 5's
  density gradient) for cells within reach of a cave.
- The specific rocks under the superclasses, from geology's fields
  (`geology/generation-sketch`), and strata following the vector field.
- Solid above `surface` (arches, floating rock): ruled out (section 8);
  everything here assumes `surface` is the top of the solid.
