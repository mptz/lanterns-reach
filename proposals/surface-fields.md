# Surface fields: soil layering, stony peaks and cliffs, normals in worldgen

Status: **for review** (drafted 2026-12-29 for v0.2.42). Nothing built.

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
  first, with an apron of 2 samples beyond its box (`kApronSamples`; to
  widen, section 2), and a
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

**The scale of the slope** is the one real decision (A below). A gradient
by central differences at the node's own spacing sees a different surface
at each level of detail: a coarse grid samples only octaves of wavelength
at least 4 spacings (`terra::finestSampled`), and a fractal surface's slope
is spread over its octaves (each octave's slope about the same, with gain
1/2), so the coarser the level, the gentler its slopes, and stone would
spread as one comes closer. Options:

- **A1, the node's own spacing:** simplest; the mismatch shows as stone
  appearing on approach, partly hidden by haze and by the stone
  superclasses matching the near rock's colour.
- **A2, a fixed scale λ (recommended):** the shaping engine builds
  `surface` octave by octave, coarsest first (`terra::schedule`); a
  snapshot of the state after the last octave of wavelength ≥ λ is the
  surface at scale λ (the mountains combined with it as after the last
  octave, `terra::finish` and `terra::withMountains` on copies of the
  state, so the snapshot is a surface, not a partial sum), and its
  gradient is the slope used for stoniness, the
  same at every level that samples down to λ (spacing ≤ λ/4). With λ = 64,
  that is every level with cells of 16 units or smaller, all of the near
  3D; the far 2D (and the far coarse 3D) see their own, gentler slopes.
  Cost: one copy of the 2D state, and a second gradient pass.
- **A3, both:** stoniness from the λ slope (big cliffs, consistent across
  levels) and, at full detail only, bare outcrops from the fine slope
  (small steps a few units high; small, so their pop on approach is
  small).

The lighting normal is a separate use and wants the fine gradient (the
surface as drawn), so the pass computes both.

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
have aprons, and not in meshing, which sees one Brick.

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
the 3D will be stone: the same inputs at the same scale (A2) give the same
answer at the handover. Its vertex normals come from the surface fields'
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

1. `landmass` by octaves (as now), with the snapshot at λ (A2);
2. `surface` (the clamp), as now;
3. gradients (fine and λ), normals, slopes;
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

## Stages

- **a. The safe band** (section 6, first item): no visible change, digests
  identical (the refactor check), and a measurement.
- **b. Surface fields** (section 1): computed, carried, hashed; the 2D's
  normals from them (section 4's second half). Captures identical or
  within a texel's rounding (the same normals); digests may move if the
  fields enter the fingerprint (no material changes yet).
- **c. Layering** (sections 2, 3, 4): 3D materials from the layer sweep,
  the 2D's from the column rule, the apron widened, `subsoil_clay` in the
  palette, the tunables in scenarios (`terrain.*`). References move; captures reviewed (mountains, cliffs,
  terraces, a peak above the line).
- **d. Whole-node decisions** (section 6, second item), measured.
- **e.** Every natural terrain normal from the worldgen pass (section 5):
  the surface's from the height field, cave walls' from the density's
  gradient, handed to the mesher in memory; `slope::Field` no longer used
  for natural terrain. Captures reviewed at the handover and in a cave.

## Decisions for the owner

- **A.** The slope's scale: A1, A2 (recommended, λ = 64), or A3.
- **B.** The slope thresholds θ₁, θ₂ (30° and 40° to start).
- **C.** The stone line: 3,000 ± 300, blend 400 to start; and whether its
  noise is a new field or borrowed.
- **D.** Subsoil in the profile now (`subsoil_clay` in the palette), or
  grass and loam over stone only until soils vary with climate.
- **E.** Scree (gravel at cliff feet: under steep ground, on gentle
  ground) now or later. It wants the upslope's steepness at a column, which
  the surface fields make cheap, but it is a deposit, not a soil.

## Open, later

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
