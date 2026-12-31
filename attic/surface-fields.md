# Surface fields and the crust: soil, stony peaks and cliffs, normals in worldgen

Status: **settled; in the attic** (its design folded into
`design/crust.md` at v0.2.42's close, 2026-12-31; kept for the options
weighed and each stage's record). Was: **being built** (v0.2.42; drafted and reviewed with the owner
2026-12-29). The 2D surface fields, the crust's depth along the normal, the
normals, the safe band and the wider 2D apron are built (stages a to e′).
**Plan of record (2026-12-30):** three tiers of information (column-local;
the 2D neighbourhood, as a 2.5D crust field indexed by depth below the
surface; the 3D neighbourhood, carved air), with the soil model (an
approximate catena) and its layers on tiers 1 and 2. The built face rule
drifted from the strategy below and is to be replaced by the 2.5D field;
the options considered, the diffusion kernel among them, are kept on
record. The caves' bias is retired into the crust model in v0.2.42
("Retiring the bias").

Sections are referred to by name (from code comments too), not number.

## Why

Before v0.2.42 every land column had the same profile: grass in its top
unit, dirt (`soil_loam`) to 4 units down, stone below (`terra::material`,
by vertical depth below the column's own `surface`). So:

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

## The strategy

The owner's direction for this release (2026-12-29, restated 2026-12-30):

- **Worldgen computes semantic fields first, and chooses materials from
  them locally after.** A pass over the samples and their aprons embeds
  smoothed nonlocal information, horizontal and vertical, into the
  terrain: in 2D the surface's gradient, slope and elevation; in 3D, the
  crust's own field. The owner's first form of the 3D part: initialise
  gradient vectors from the 2D surface, then traverse a kernel top down
  through the chunk's layers, diffusing those vectors into the crust
  (option M4 below).
- **Block choice is then a local function** of a cell's own field values.
  No look-asides to neighbours in the material decision. That keeps rules
  from accumulating ad hoc, one gather per rule, and lets materials be
  assigned in the Brick's own, cache-friendly order.
- **The fields are shared.** Soil, the crust's strength, openings, cave
  materials and later strata all read the same fields; none adds its own
  search.
- **Cliffs are stone through,** not a skin over soil: so a field in depth,
  not only at the surface.
- **The 2D uses the same inputs,** so stone peaks and cliffs blend from 2D
  to 3D.
- **Every natural normal comes from worldgen** over the samples with their
  aprons, not from the mesher.
- **Elevation is an independent factor** in stoniness (for now one
  blended, noisy line everywhere; climate later).
- **One crust treatment** for the grass-to-stone transition and for the
  caves (the owner: "remove the separate bias calculation in v0.2.42").

### How the build drifted from it

Each step below was reasonable where it was taken, against a difficulty
met at the time. None was put to the owner as a change of strategy, and
together they moved the 3D part from a field to a rule:

1. **Drafting** (2026-12-29): "a surface vector field" was written down as
   a scalar, the depth along the column's own normal (d⊥), plus a
   bitmask sweep for the distance to a steep face (M2). The diffusion
   kernel wasn't recorded as an option.
2. **Decision C2** (the crust): one depth for the soil and the crust, the
   smaller of d⊥ and the distance to a steep face.
3. **Stage c:** built a per-cell look-up of the steep columns within reach
   (M1) in place of the sweep, at reach 1 because the apron was shared
   with the 3D. The crust's bias was left on d⊥ alone, so the soil and
   the crust don't share one depth: C2 is half built. (Since revised:
   the soil model keeps d⊥ and the distance to steep ground separate.)
4. **Stage d′ (the run fill):** got the cache order by gathering each
   column's faces first; the look-aside stayed, moved out of the cell
   loop.
5. **Stage e′ (the wider 2D apron):** widened M1's reach to 4 and made it
   fast. That was further investment in the rule rather than the field.

6. **Tier 2, as first designed** (2026-12-30, in this rewrite): the
   normal was collapsed to a scalar again, twice (a distance to air, then
   a thickness cap), each the cheapest scalar that met the rule in mind;
   the first failed on a cliff face, the release's defining case,
   found only when building g2. The owner's form (propagate the normal
   with a magnitude; decide at the cell) was then adopted as designed.

Hence this rewrite: the options set out with their trade-offs, so the
choice is made on the strategy and recorded, rather than by the next
difficulty.

## Constraints every option must meet

- **Seams.** A node's cells must be a function of the samples a node has:
  its grids and their aprons. Information may travel no farther than the
  apron, or two neighbouring nodes disagree at their shared face. The 2D
  apron is 5 samples (`kApron2D`, 75² samples a node); reaches stop one
  short, at 4, because the outermost samples' slopes are one-sided in this
  node but central in the neighbour. The 3D (caves) apron is 2
  (`kApronSamples`); a 3D column index i is 2D index i + 3
  (`kApronOffset`). Widening the 3D apron to 5 would sample about 30% more
  caves (estimated, not measured).
- **Levels of detail: visual continuity, not identical rules**
  (2026-12-30). A coarse node is replaced by finer ones as the player
  approaches, so it needs only to look right from its own distance. Rules
  are of three kinds:
  - **World-space patterns stay in units:** the stone line, the layers'
    presence and edge noise, patches. A coarse node samples the same
    world-space function at its own spacing (the per-level octave rule
    drops octaves it can't resolve). A wavelength that scaled with the
    cell size would change its shapes' size from rung to rung, visible as
    shifting at each rung boundary. Slope bands' angles have no size, and
    each level measures slope at its own spacing (decision A).
  - **Rules that change the shape stay in units:** the crust's bias, the
    safe band, O2's openings. A crust or opening that scaled with the cell
    size would open holes at a distance that close as the player
    approaches, a worse popping than a colour's.
  - **Rules for the material inside the solid may scale with the cell
    size:** the layers' thicknesses in depth, the taper's reach, tier 2's
    depth levels. A visual choice, judged by eye, starting with the same
    rule in cells (the owner's suggestion): every level then has a taper
    and its full layering, since the 2D apron is 5 samples at every level.
  What the reach bounds is a rate, not a size: the soil's taper at a lip
  (the soil model), not its thickness.

  **What a coarse cell's side shows** is where the third kind is
  visible: beyond the 2-unit rung only tops show, and the taper never
  changes a top cell (g ≥ 1). A riser 8 units tall shows mostly gravel
  and rock up close, with thin soil bands at its top. For an 8-unit cell
  standing for it:
  - **in units, its topmost point** (as now): closest to the material
    there, but thin layers vanish (a 1-unit soil can't win an 8-unit
    cell);
  - **in cells** (the starting point): each layer a cell thick, so the
    thin layers are exaggerated, about 8 times their thickness at 8-unit
    cells, which may suit showing more materials at a distance;
  - **by coverage** (the layer covering most of the cell's depth): the
    most faithful downsample, thin layers vanishing as by the topmost
    point.
  Only coarse sides depend on this choice, so it can change later without
  touching anything else. **Decided (2026-12-30):** in cells to start,
  compared by eye with the other two once g1 and g2 show coarse sides.

  **The 2D follows the same rule.** Its tops are already consistent: a
  top cell's own term (under 1 unit) beats every neighbour's (at least
  g·r ≥ 1), so a top is decided per column, alike in the 2D and the 3D.
  Its block columns (column nodes inside the handover, cells of 8 units
  and more) draw sides as the top material in the top cell and one
  material, `beneath`, below it (`terrain_mesh.cpp`). Tier 2 needs only
  the 2D grid and its apron, which column nodes have, so their sides can
  show the same profile: runs of materials down the side from tiers 1
  and 2, a short per-column list by cell depth in place of `beneath`
  (and at a lip the taper's stone). With the same coarse-level choice as
  the 3D's, so the two agree across the handover, where the 3D's 8-unit
  cells and the 2D's block columns meet. Far surfaces (triangles) stay
  tops only. **Decided (2026-12-30), to try:** with g1 (the profile) and
  g2 (the taper).
- **Carve-outs only.** `surface` is the top of the solid everywhere
  (`terra::kNothingSolidAboveSurface`; "Caves, entrances and overhangs").
  So within a layer the air is the columns whose surface is below it, and
  everything about the 2D surface's geometry is available in closed form
  from the height field.
- **Determinism:** fixed evaluation order; floats as elsewhere.
- **Cost:** measured with `beacon_tests --time-cartographer` against the
  build before, across the ground and underground.

## What the terrain already gives

- **The surface is a height field.** Caves only carve below `surface`, so
  the surface's normal at a column is a function of the 2D `surface`
  alone: n = (−∂h/∂x, −∂h/∂y, 1) normalised. Every node samples `surface`
  (from `landmass`) on its 2D grid first, with its 2D apron, and a request
  samples it once over the region of all the boxes it makes
  (`composeNodes`), before any 3D.
- **The caves can't reach the near surface.** The caves field is normalised
  to |n| ≤ 1 and is solid where bias(d) + n > 0 (`terra::solidAt`); the
  bias is the crust's 1.5 down to `crustDepth` (8), then falls linearly to
  the deep floor (0.15) at `fallDepth` (40). So nothing is cut where
  bias(d) ≥ 1, i.e. to d_safe = 8 + (1.5 − 1)/(1.5 − 0.15) × 32 ≈ 19.9
  units below the surface (`terra::safeDepth`, from the profile in use).
- **The caves are known before materials.** A node's whole caves grid
  (the Brick and its 3D apron) is sampled before any cell's material is
  chosen, so a material pass can read solidity below a cell, not only
  above it.

## The surface fields (2D): decided, built

After `landmass` is sampled over the request's region, a pass computes,
per column:

- the **gradient** of `surface` (∂h/∂x, ∂h/∂y) by central differences, and
  from it the **normal** and the **slope** (θ, or tan θ = |∇h|);
- the **elevation** (`surface` itself), and the **stone line**'s value (a
  new 2D field, `stoneLine`);
- the **soil thickness** T (below) and whether the column is **steep**.

These are **derived fields**: pure functions of the sampled fields and the
specification, so sampled regeneration and the fingerprint cover them
(hashed with the node's grids), and nothing about keys changes
(`kSurfaceSlopeX`, `Y`; `ColumnTop::slopeX`, `Y` for the 2D). They are cut
into each made box with its grids, as `landmass` is.

**The scale of the slope (decided, A1).** A slope depends on the
horizontal distance it is measured over (a terraced hill is 27° over 200
units, its risers 40° over 10), and each level of detail measures over its
own sample spacing. A fixed scale (a snapshot of the surface after its
octaves of 64 units and longer, the same at every level) would have kept
stone from popping, but every cliff smaller than the scale would have kept
its soil: near-vertical grass on risers and rock steps up close. So **each
level uses the finest slope it resolves**, its own spacing's: full detail
sees every riser, and a small cliff turns to stone when its level first
resolves it, about when it spans 4 pixels. In reserve, if distant
mountainsides read greener than they turn out: an expected stone coverage
per column from the unsampled octaves' amplitudes and wavelengths,
blending the top colour toward stone. The lighting normal uses the same
gradient.

**Stoniness: how thick the soil is.** A column's soil thickness T
(perpendicular, in units):

T = T₀ · f_slope(θ) · f_elev(z) · (1 + noise)

- **T₀**, the flat-ground thickness: 4.
- **f_slope:** 1 on gentle ground, falling to 0 between 30° and 40° (B):
  loose soil and scree stand up to their angle of repose (about 35°);
  steeper ground is rock. Past 40° the column is **steep**.
- **f_elev:** the **stone line**, one height everywhere for now, with a
  blend and a noise: falling from 1 to 0 over the blend about a noisy
  height (C: 3,000 ± 300, blended over 400). A placeholder for the alpine
  line, which will follow temperature once climate exists
  (`worldgen/field-driven-features`).
- **noise:** not yet; the stone line's noise makes its edge ragged.

Then per column: **bare rock** where T < ½; otherwise grass in its top
unit, loam to 2, `subsoil_clay` to T (D), stone below; under the sea
gravel. Elevation and slope are independent factors, so a gentle summit
above the stone line is bare, a steep slope low down is bare, and a gentle
slope below the line keeps its soil.

**The 2D** takes its top `material` and `beneath` from the same column
rule at the surface, so peaks and cliffs are stone in the 2D where the 3D
will be, each at its own resolution (A). Its vertex normals come from the
surface fields' gradient.

## The soil model: an approximate catena (concept, 2026-12-30)

The soil approximates a **catena**: its thickness follows the cell's
position on the hillslope (thin on summits, shoulders and steep
backslopes, thick on gentle ground and at feet). So horizontal position
matters on purpose. It is weighted differently from vertical depth, and
most of it costs no reach at all.

**In brief** (for the design docs, agreed with the owner 2026-12-30):
"Block choice is a function of a cell's distance from the nearest surface
and of that surface's steepness and elevation. On near-flat ground the
soil, subsoil and gravel layers are at their thickest before giving way
to stone, with grass on the soil's top. As slopes steepen the layers
thin, each over its own range of angles and in order: soil first, then
subsoil, then gravel. So at the same distance from the surface, a steeper
slope reaches deeper layers, or stone, sooner. Past the last of those
ranges the layers are gone, and steep slopes are bare stone with no soil
or gravel behind them. Above the stone line the layers thin away
regardless of slope, and gravel collects at the foot of steep ground."

**Thickness per column, from local properties.** Each column's
thicknesses come from its own 2D values: slope and the stone line (built,
"The surface fields"), and later curvature (convex shoulders thin,
concave feet thick). A soil body tens of units wide then follows from the
columns themselves. Each reads its own gradient, and the thickness
changes as fast as the slope does: hillslope-scale variation needs no
hillslope-scale reach. Curvature is local too: a 3×3 stencil, or, smoothed
over a radius ρ so that it sees the hill's form rather than its risers, an
apron of ρ. Each layer (soil, subsoil, later a regolith such as gravel)
has its own thickness function. The thicknesses aren't bounded by any
apron: 12 units on flat ground and 3 on moderate slopes is a tuning, not
a cost.

**A near-field taper, where the slope changes faster than its stencil.**
At a lip, a riser or a step between a flat column and a steep one, the
column's own slope doesn't describe its neighbourhood. A gentle column at
a cliff's lip keeps its full soil by its own slope, and the face shows it
as a stripe of loam under the lip. There the soil tapers with the
horizontal distance r to the nearest steep ground. The depth allowed at r
is

T(r) = min(T_column, T_steep + g · r)

where T_steep is the steep ground's own thickness and g the taper rate,
in units of depth per unit across. (As built in g2, the taper is a
threshold on one anisotropic distance to air, D, which rounds this
wedge's corner and counts every neighbour: "Tier 2: the 2.5D crust
field". The reach bound below is the same.) Horizontal distance counts more than
vertical depth (g > 1): a steep wedge, the soil running to the lip and
thinning over its last few columns, as on real cliff edges. Its reach is

reach = (T_max − T_steep) / g

| T_max | T_steep | g | reach |
|---|---|---|---|
| 12 | 3 | 2.25 | 4 |
| 12 | 0 (bare cliff) | 3 | 4 |

So **the apron bounds the taper rate, not the thickness**: with the 2D
apron's reach R = 4, g ≥ (T_max − T_steep) / 4. A thicker soil needs a
steeper taper or a thicker minimum on steep ground; a gentler lip needs a
wider 2D apron, never a wider 3D one.

**Direction.** Steep ground below the cell (a lip, a shoulder) is erosion
and thins the soil. Steep ground above it (a foot) is deposition and may
thicken it (colluvium, scree): the other half of the same model, in the
concept now and built later (decision E keeps scree out of v0.2.42). So
the taper reads which side the steep ground is on, not only how far.

**What this replaces.** The first draft, and the built face rule (M1),
compared d⊥ with the distance to a face directly: an isotropic distance to
the nearest surface (g = 1, T_steep = 0). That ties the reach to the
thickness, so a 12-unit soil would need a reach of 12. The anisotropic
taper separates the two.

**The 2D** needs no taper: its top material is the d ≈ 0 case, and T(r)
≥ g · r ≥ 1 for every r ≥ 1, so the taper never reaches a top cell. Its
top stays the per-column rule.

**The crust** reads d⊥ (C2) and, with its own reach of 3, the distance to
cliff faces ("Retiring the bias": decided 2026-12-30).

### Layers and their visibility (concept, 2026-12-30)

The aim, as with the stone line: more of the terrain's blocks visible in
transitions, in noisy, organic shapes, not smooth predictable lines.

**The layers,** top down, with placeholder thicknesses until geographic
fields exist:

| Layer | Block (placeholder) | Thickness |
|---|---|---|
| soil | `soil_loam` | 1 to 2 |
| subsoil | `subsoil_clay` | 2 to 3 |
| gravel (regolith) | `gravel_grey` | 3 to 6 |
| bedrock | `stone_grey` | below |

So the stack is 6 to 11 units on gentle ground. One gravel per stone
superclass once geology chooses the bedrock; `gravel_grey` until then.

**The rule.** Per column, a thickness per layer, any of which may be 0.
The column's top is the first layer present; its sides show whichever
layers a step, riser or face cuts through (with these thicknesses,
terrace risers and small steps show stripes of all three). A layer may be
missing anywhere in the stack: soil directly on rock is a normal case.

**Grass** is part of the 2D surface: a per-column rule in the surface
fields (where the vegetation line already lives) decides whether a soil
column's top block is grass. Non-solid vegetation comes later, on top.
**Bare soil tops** (decided 2026-12-30): rarely, by a threshold on the
profile field's regional channel (eroded scars, the ground just below the
vegetation line), in g4; until then grass on every soil top. Not by a
rule such as grass needing a gentler slope than the soil: that would draw
a predictable fringe along the contours.

**"Steep" means bare by slope:** past the last layer's band, so a face
(for the taper) and bare rock are the same thing whatever the bands'
angles (today `steep` is fixed at 40°, where the gravel band would run
to about 42°).

**Each layer strips at its own slope band,** ordered top down: soil first
(25° to 35°), subsoil next (30° to 40°), gravel last (37° to 47°), bare
rock beyond. Placeholders (first 20° to 30°, 25° to 35° and 32° to 42°;
shifted 5° steeper with the owner, 2026-12-30, so grass holds on steeper
ground). As a slope steepens it can pass from meadow through exposed
subsoil and a gravel slope to rock. Gravel on slopes near the angle of
repose is scree: talus rests at about 33° to 37°, so most scree comes from
the band itself, per column, with no reach. The foot side of the
near-field taper only shapes the very base of a cliff.

**Not every band everywhere.** Direct grass-to-stone transitions are
common in real terrain and should be here. Two mechanisms, with no
special cases:

- **Presence per layer:** each layer's thickness is multiplied by its own
  regional presence field (a thresholded, warped noise), so in places a
  layer is simply absent, as on thin soils over bedrock. Where subsoil
  and gravel are both absent, a steepening slope goes from grass straight
  to stone. Each field's coverage is the dial for how common its band is
  (say gravel on a minority of transitions, exposed subsoil rarely; to
  judge by eye). Geology and climate replace the noise later: gravel on
  frost-shattered high ground and under cliffs, less on massive rock.
- **Band edges that cross:** each layer's band edges carry decorrelated
  noise, with amplitudes comparable to the gaps between bands, so the
  order sometimes inverts locally. Where gravel's band ends before the
  soil's, the gravel is already gone where the soil ends, and grass meets
  stone.

**The noise,** all 2D, analytic and per column, so seam-free and agreeing
across levels as the stone line does:

- a separate field per boundary (or decorrelated channels of one), so the
  layers' edges don't run in parallel but cross and pinch;
- two or three scales each: a broad one (tens of units) for shape, a fine
  one (a few units) for raggedness; fine octaves sampled only at levels
  that resolve them (the existing per-level octave rule), so coarse levels
  see the broad shapes;
- domain warping (the noise's coordinates shifted by another noise), so
  thresholded shapes flow rather than form blobs;
- no per-block hash dither: coarse levels couldn't reproduce it, and their
  colour would differ from the fine level's mix.

**Rationing the noise fields** (decided 2026-12-30: below, under
"Decided"). A new 2D field costs no keys
(a `KeyId` is a tier and a region, shared by every field sampled there),
but its octaves (3 to 6 ns a sample each), a `Field` id and its bands, and
per node a stored grid (75² floats, about 22 KB) and its share of the
fingerprint and world records. So, from free to cheap:

1. **From the surface itself (tier 1):** slope and elevation (the bands,
   the stone line), and **curvature as a capped weight on the noise**,
   not its only source of raggedness: real soil edges follow small bumps
   and dips (thinner on bumps, thicker in dips), and it is coupled to the
   terrain. Its limits: a second derivative is dominated by the finest
   octave a level resolves, so it changes much from rung to rung (top
   materials show at every distance: popping), hence **curvature at a
   fixed scale in units** (smoothed over a few units, or from a coarser
   lattice; an apron of the smoothing radius, fine for materials); on
   terraces it concentrates at risers' lips and feet, so alone it would
   draw edges along the contours in regular bands; on smooth ground it is
   about 0, where patches matter most; and it follows the slope's changes,
   so too much of it makes edges predictable. Judged by eye on terraced
   and plain ground.
2. **`erosion` for openness (O2):** rugged against smooth ground, over
   patches hundreds of feet to miles across; more openings and thinner
   profiles on rugged ground is geologically sensible. Sampled today to
   build `landmass`, not stored per node, so its grid is kept (about 22 KB
   a node). Not `terraces`: its fine band follows the terrace pattern.
3. **One new field, its bands kept as channels:** a field's bands are
   separate sets of octaves, and octaves are independent noise, so a
   field whose bands are kept as separate grids (not summed) gives 3 or 4
   uncorrelated channels at no extra cost. A **profile** field (how
   developed the soil profile is):
   - a regional band (thousands to hundreds of feet): presence,
     thresholded at different levels so the layers nest (low: soil
     directly on rock; high: the full profile), as real thin soils do;
   - a mid and a fine band (tens of feet, a few feet): each layer's band
     edges, each layer combining them (and curvature) in its own weights,
     so the edges don't run in parallel.
   Keeping band grids separate is a small change to `sampleField` and
   `FieldSampler`, which sum the bands into one grid today.
4. **Warping with what's at hand:** a true coordinate warp samples a field
   again at shifted coordinates (twice its cost), so instead one channel's
   thresholds warped by another channel, or by curvature or the slope's
   direction; a true warp kept for the one channel that needs it most, if
   any.
5. **The grass rule needs no field:** soil present, slope, the stone line;
   a bare soil patch, if wanted, a threshold on the profile field's
   regional band.

So the minimum is one new field of 3 or 4 bands, curvature, the stone
line, `erosion` and the slope bands.

A correction to item 3: channels from bands cost their octaves as
separate fields would (a channel needs 2 or 3 octaves to look organic);
the saving comes from layers **sharing** channels, and bands as channels
only save bookkeeping.

**Decided:** curvature as an option in g4, kept only if it helps by eye;
`erosion` for openness (g3), switched for its own noise if openings
cluster wrongly or the coupling to the terrain's tuning gets in the way;
three shared channels for g4 (one regional for every layer's presence,
nesting the layers by threshold; a mid and a fine one for the layers'
edges, combined in each layer's own weights), a channel added only where
layers look too alike; **three separate fields**, no sampler change;
warped thresholds to start, a true warp decided by eye in g4.

**Patches on gentle ground:** a low-frequency disturbance field thins the
upper layers in patches even on flat ground (gravel patches, a thin rocky
spot); later curvature puts them on convex knolls, where outcrops sit.

**To try by eye:** scree streaks running downslope (the noise stretched
along each column's gradient direction, turning patches into chutes and
fans). Where the slope's direction changes quickly, the rotated frame may
kink.

**Cost:** a handful of 2D fields at 2 or 3 octaves over a node's 75² grid,
about 0.1 to 0.5 ms a node (estimated from 3 to 6 ns a sample an octave,
not measured); no 3D cost. The 2D takes its top from the same rule, so
the bands and patches carry into the far terrain.

**In v0.2.42** (decided 2026-12-30): stages g1 and g4. Scree as gravel on
slopes near the angle of repose comes with the gravel band (g1), and as a
narrow band at cliff feet within tier 2's reach (g2). Wide talus aprons
(runout over a fraction of a cliff's height) are not modelled: the 2D
height field doesn't model runout (decision E, as revised).

## The plan of record: three tiers of information (2026-12-30)

Information for choosing materials falls into three tiers, by what it
needs. Each rule's cost follows from its tier, and a rule needing more
than its tier gives is a decision to take explicitly (a wider apron), not
a workaround.

| Tier | Information | Needs | Cost |
|---|---|---|---|
| 1. Column-local | depth below the surface (vertical, d⊥); per-column thicknesses, slope bands, presence, grass | the column alone | free |
| 2. The 2D neighbourhood | distance to height-field cliffs and lips, with side; propagated normal-like information; the soil model's taper | the 2D apron | cheap (2D) |
| 3. The 3D neighbourhood | distance to carved air: cave ceilings and walls, O2 openings, overhangs | the 3D apron | costly (3D, kept at 2) |

**Why cliffs are tier 2.** The surface is a height field, so a cliff is a
set of steep columns, and anything propagated inward from the surface
(a distance, a blended normal, a diffused vector) is a function of x, y
and z fixed by the heights within reach. A propagation through the 3D
volume would compute the same function, at far greater cost and needing
the layers above each box. So the lookasides happen once, in 2D
preprocessing, and block assignment reads only its own column: the
strategy's split, propagation first and local decisions after.

**The separation it gives** (the owner, 2026-12-30):
- **2D-informed surface features** (soil, subsoil, gravel, grass, the
  taper, later strata orientation near the surface): tiers 1 and 2.
- **3D-informed surface features** (cave openings, cave-wall materials,
  cave vegetation such as glowing moss): tier 3.

### Tier 2: the 2.5D crust field, indexed by depth

Per column, values at a handful of **depths below the column's own
surface** (placeholders: 0, 1, 2, 4, 8, 12 units; units and scale to be
settled). A chunk reads its column's values and interpolates at each
cell's depth. Indexed by depth, not z:

- **the same under any chunk:** every node computes it from its 2D grid,
  whatever the node's z, so no layers above a box are needed and
  neighbours agree where their 2D aprons overlap;
- **a cliff's dependence on z fits:** a cliff counts for a cell only above
  its foot, which at depth d under column c is the comparison h(c′) <
  h(c) − d for a neighbour c′;
- **2D cost:** about 75² columns × 6 to 8 levels × a 3×3 kernel × a few
  passes, under a million operations a node (estimated); a few hundred KB
  a node stored compactly (for example 75² × 6 levels × 8 bytes, 270 KB),
  no 3D apron.

**What it holds** (decided 2026-12-30, the second time): per column, at
each depth level, **the surface point nearest the cell under the
anisotropic metric, and its distance**: which point it is, so its
**normal** and every other surface value there (its thicknesses, the
stone line's value, later the presence channels) travel with it. The
principle (the owner): propagate steepness itself, a normal with a
magnitude, inward from the surface, and **don't collapse it to a scalar
before the block choice**. Block choice is then a function of the
distance and the nearest point's normal and values, at the cell.

- **The surface points carry the height field's normal:** the surface
  fields' gradient, the normal a full-detail voxel would carry if voxels
  carried normals; not the voxel sides' geometric normals (every side is
  vertical, which would make each 1-block riser on gentle ground steep).
  The blocks' sides are artefacts; the surface they stand for is the
  smooth height field.
- **The candidates** for a cell in column c at height z, within reach:
  its own top (distance d⊥ = (h(c) − z) · cos θ, its column's normal); a
  neighbour's top above the cell's height (the diagonal √((g·r)² +
  (h(c′) − z)²), that neighbour's normal); and an exposed side, where a
  neighbour's surface is below the cell (air beside it at its height,
  distance about g·(r − ½)), carrying the height field's normal there
  (the steeper of the two columns either side of it). Cheap
  approximations are welcome: the metric and the side's normal need not
  be geometrically exact.
- **How the cases come out:** a cliff face, 20 down: the nearest point is
  on the face, its normal steep, so bare rock at any distance. A lip:
  near the top, the top (normal up) wins, so soil, thinning with
  distance; toward the face the face wins, so stone: the profile pinches
  out over the last column. A gentle riser: its side's normal is gentle,
  so it is mantled. A cliff's foot: the face rises above the cell, far
  under the metric, so the foot keeps its own profile (scree a separate
  rule).
- **The crust** reads the same field in g3: its strength a function of
  the distance and the nearest point's normal (thinner where it is steep,
  O2; the same thickness along the normal elsewhere, C2). One field for
  the soil and the crust.
- **Later, by eye:** if transitions look hard-edged, the normals of
  nearby surface points blended by distance, in true geometry (the
  smoothing the averaging kernel would give, without its sheets).

Superseded, the same day: one "anisotropic distance to air" with the
layers as thresholds on it (a cell beside a cliff face is near air, so it
came out subsoil all the way down the face), and the soil's "cap" by the
weighted distance to bare ground (a scalar again). Both collapsed the
normal to a scalar before the block choice.

**How it is computed:** closed form, a nearest-point (min-plus)
propagation over the neighbours within reach, keeping the winner's
identity; the same cost as carrying a distance alone. Reach: a neighbour
matters only nearer than the cell's own top and within the thickest
profile, so T_max ÷ g, within the 2D apron.

**The depth levels:** the soil's at every cell depth (the cell lattice is
global in z, so a column's cells sit at the same depths below its top in
every node), down to a cap (16 cells to start; deeper, stone), each a
distance (8-bit) and the nearest point (which column, and whether a top
or a side). The 2D's sides and the 3D's cells read the same record, so
they agree across the handover. The crust's, for g3, every 4 units to
40, the same record.

**Block assignment** then reads, per cell: its column's tier 1 values,
its tier 2 record at its depth (the nearest point, its distance, through
that point its normal and values), and (for cells near carved air) its
tier 3 values. In the Brick's order, with no lookaside.

**The averaging kernel** (M4, in 2.5D) is not used for this: in the
depth-indexed frame its lateral blending runs along sheets that follow the
surface, not horizontal planes. Blending normals, if wanted, is done in
true geometry (above).

### Tier 3: carved air

Per exposed or near-exposed cell, from the density and the caves grid
with its 3D apron, computed after the caves are sampled and before
materials ("What the terrain already gives": the caves are known first).
It serves cave walls' and ceilings' materials, the O2 mouths' walls,
cave vegetation, and the cave walls' normals already built ("Normals
from worldgen"). Its reach is the 3D apron's, about 2 cells at full
detail; a crust on cave ceilings or a mouth's wall thicker than that is a
decision to widen the 3D apron (about 30% more caves samples, estimated).
The record of options for it: "Cave ceilings and lower strata" below.

## Retiring the bias: the crust from the crust model (plan of record, v0.2.42)

**What the bias does today** (`terra::bias`, `kDefaultBias{1.5, 8, 40,
0.15}`; solid where bias(d⊥) + caves > 0, the caves within ±1):

| Depth along the normal | Bias | Effect |
|---|---|---|
| 0 to 8 | 1.5 | above the caves' bound: nothing cuts |
| 8 to 40 | falls linearly from 1.5 to 0.15 | from about 20 (the safe band) the strongest of the caves field cuts, more easily the deeper |
| below 40 | 0.15 | constant: caves cut where the field is under −0.15 |

So it does two jobs, neither a trend with depth:
1. **Near-surface inhibition with a soft lower edge.** The ramp matters
   to the look: with a hard limit, caves meeting it would have flat roofs
   parallel to the terrain about 20 units under it; with the ramp they
   shrink and pinch out as they rise.
2. **A global abundance constant:** the floor sets how much of the deep
   volume is carved (about 21%).

**The plan** (the owner, 2026-12-30): retire the bias as a separate
profile and give each job its own home.

- **The crust's strength from the crust model** (job 1). Each cell's
  resistance to the caves comes from tiers 1 and 2, as the soil does: a
  rock crust under the loose layers whose thickness varies per column,
  thinner on steep ground and where a low-frequency openness field is
  high (so **O2 is part of the crust model**, not a factor on a profile),
  and thinner near cliffs through tier 2. Its lower edge stays soft: the
  strength tapers into the deep value over a band rather than stopping
  at a depth. One mechanism for the soil and the crust: the uniform
  treatment asked for at the start of the release.
- **Cave abundance, a constant owned by the caves** (job 2), as a
  placeholder: the deep threshold. Cave density varying over broad x, y
  and z comes later as its own mechanism and replaces the constant
  without touching the crust.
- **The safe band per column:** the shallowest depth where the crust's
  strength falls below the caves' bound, from that column's tier 1 and 2
  values; the caves are sampled from there down, so stage a's saving
  stays. Exact whatever the profile does below that depth: it need not be
  monotonic, and with the cliff term it won't be (a cell above a cliff's
  foot sees the face and has a thinner crust, one below it doesn't). The
  saving shrinks a little near cliffs.

**Constraints** (from the sections above):
- It changes the shape, so it **stays in units** at every level ("Levels
  of detail").
- **Continuous** in depth and across columns: the cave walls' normals are
  the density's central differences between neighbouring columns
  ("Normals from worldgen"), so a step in the strength would tilt their
  lighting. So the crust reads a continuous steepness weight (a
  smoothstep over the slope) and a smooth function of the cliff
  distance, not the binary steep flag or integer column steps. The soil,
  which only picks materials, can stay discrete.
- **Computed over the request's region before the caves:** the
  per-column safe band depends on tier 1 (slope, openness) and tier 2
  (the cliff term), so both are computed over the request's region, with
  the same values each node computes for itself at every column it
  reads, before the caves are sampled (the gradient's pattern, stage b).
  Otherwise the region could skip a sample a node then reads.
- **Water in caves** had its home in the bias: open air below sea level
  is water only to `crustDepth` (8) under its column's top
  (`terra::material`). With openings, a mouth on an underwater slope
  would hold water for its first 8 units and dry air behind (a wall of
  water), and caves under low coastal land would hold pockets of water.
  **Decided (2026-12-30):** for now no crust thinning where the surface is
  below sea level plus a margin: sea floors stay sealed, sea cliffs open
  above the waterline only. Flooding by connectivity is beyond what a
  cell can know locally. The water rule takes its own depth constant in
  place of `crustDepth`.
- **The cliff term vanishes at coarse levels:** in units with reach 3, it
  is 1.5 samples at 2-unit cells and under one at 4, so thin walls and
  openings behind faces seen up close don't appear at a distance (the
  levels-of-detail rule: shape in units, detail under a cell not drawn).
  A place to watch for popping as the player approaches.
- **The trees move:** cave shapes change everywhere, the first change in
  the release to move the trees' digest. The composition test's bias
  bound (65:35), the safe band's tests and the shape test's "no hole:
  nothing overhangs" (`crustWhole`, which O2 breaks on purpose) are
  rewritten around the new model, not relaxed; `terrain.caveFloor` is
  only in `scenarios/README.md` and two test files.
- **What it replaces:** `terra::bias` and `BiasProfile`, `densityAt`'s and
  the cell fill's formula, the global `terra::safeDepth` (per column),
  the caves' sampling bound in `sampleField` (per column), and the
  `terrain.caveFloor` tuning (the abundance constant's key in its place).

**The crust beside cliff faces (decided, 2026-12-30): a taper at faces,
its reach 3 units to start.** A sideways crust of 8 to 20 units would
need about that reach (a much wider 2D apron); thin walls behind faces
are where O2 wants openings anyway; a taper is between. Its reach is
bounded by the 2D apron:

2D apron needed = 1 (slope stencil) + 1 (density read beyond the Brick)
+ the crust's reach

- **The slope stencil** (intrinsic): "steep" is a central difference, so
  no value a node uses may rest on its outermost 2D sample, whose slope
  is one-sided here and central in the neighbour.
- **The density read beyond the Brick** (intrinsic, given stage e): the
  cave walls' normals take the density's central differences (±1), and
  their face test the sample beside the Brick, so the density is read at
  the caves grid's 1 to 66, 2D 4 to 69. (The caves grid's outermost ring
  is sampled but not read today.) The soil doesn't pay this: its
  materials are decided for the Brick's own columns, 2D 5 to 68.
- **The reach** (a parameter): 3 fits today's apron of 5; 4 would need 6
  (77² samples a node, about 5% more 2D). Only full detail is affected
  (in units, 3 is 1.5 samples at 2-unit cells). The high side has a
  spare sample (the far edge); the grid stays symmetric.

So 3 to start, and an apron of 6 only if the walls behind faces look too
thin. The soil's taper keeps its reach of 4.

## The options considered for the crust's information (record)

How the plan of record was reached (2026-12-30). Each option is kept with
its trade-offs.

**What it is for.** Every cell below the surface needs to know, locally:

- how deep it is under the surface, and in which direction the surface
  lies: soil layers and the crust's bias read this;
- whether steep ground is near horizontally, how far, and on which side
  (a lip below, a foot above): the soil model's taper;
- later: whether carved air is near, above, beside or below it (cave walls
  and ceilings, the O2 openings), and an orientation for strata and
  case-hardened faces.

**Why the column's own slope isn't enough.** A column's normal is one
value, but a column can have several surfaces near it: a gentle column at
a cliff's lip has its top above it and the face beside it. That is the
soil model's near-field taper. The first draft took it as the distance to
the nearest surface in any direction (isotropic); the soil model weights
horizontal distance differently (above).

### M0. Column-local depth along the normal

d⊥ = (surface − z) · cos θ, from the column's own normal: on flat ground
the vertical depth, on a slope the perpendicular depth (real soil mantles
are deeper vertically on slopes), on a cliff (θ near 90°) a thickness of
nothing. Built as the base of stage c: the soil and the crust's bias both
read it.

- **For:** exact and cheap (a constant factor per column); seam-free;
  agrees across levels of detail as the slope does.
- **Against:** blind to every surface but the column's own top: the lip's
  stripe of loam (the soil model).

### M1. The face rule (built, stages c and e′)

Per column, a list of the steep columns within reach (4 at full detail)
lower than its top, nearest first. A soil cell is stone if one of those
faces, below its top, is nearer than its depth d⊥: the isotropic case of
the soil model's taper (g = 1, T_steep = 0), with its reach tied to the
thickness. The cell loop reads only its column's list, in the Brick's
order.

- **For:** seam-safe (bounded reach, inside the apron); exact and
  testable per cell; measured at no cost
  against the build before it (stage e′).
- **Against:** it is a decision, not information: nothing is left for a
  later stage to read, so each later rule (the crust's depth for C2, O2,
  cave walls, strata) would add its own gather, which is the ad hoc
  accumulation the strategy avoids. Hard thresholds (a binary steep mask,
  a `min`) give one-block steps at lips and no blend. No direction:
  a cell knows only its own column's normal. Horizontal distance within
  a layer only (a wedge, not a true distance). Blind to carved air. Its
  reach is in units, so at 8-unit cells and above it does nothing (in
  cells it would, per "Constraints every option must meet").

### M2. The bitmask layer sweep (designed, not built)

The design written in the first draft: per horizontal layer, top down, the
layer's steep air columns as rows of bits, dilated k = 1 … R times; a
solid cell is soil where its vertical depth is under both its column's
thickness and its ring distance:

`soil = solid & (dv < T′) & ~⋃ₖ (ringₖ & (h ≥ z + k))`

Columns bucketed by the layer they leave the air at, so each layer clears
only its few bits; it stops early into a fill below the thickest soil.

- **For:** branch-free and cheap (a few thousand word operations a layer
  of a chunk); the same reach and seam properties as M1; can take carved
  air as faces, and rings in z for air below (section "Caves, entrances
  and overhangs").
- **Against:** the same as M1 on substance. Its output is masks, a
  decision, with no field for later stages, no blend and no direction. It
  is a faster M1, or an implementation of M3's distance, not an option of
  its own on the strategy.

### M3. The bounded crust field, first form (superseded by the 2.5D field)

The first form of M3, superseded the same day by tier 2's depth-indexed
2.5D field (the plan of record), which computes the same height-field
information once per column in 2D. A pass over the Brick, layer by layer
top down and in its order, that **writes a small record per cell** and
decides nothing. Materials are
chosen after, from the record alone. A first cut of the record:

- **depth:** d⊥, along the column's normal (the soil's layers and the
  crust's bias both read it: C2);
- **steep ground near:** the horizontal distance r to the nearest steep
  ground within reach R, and which side it is on (below the cell: a lip;
  above: a foot), for the soil model's taper. Both measures are kept, not
  combined into one distance, so each consumer weights them as it needs;
- **normal:** the surface's direction, blended from the top's normal and
  the steep ground's by r (smooth at lips);
- **later:** the distance to carved air (above, beside, below: see "Cave
  ceilings and lower strata"), and an orientation for strata.

Each layer's values are a closed-form function of the 2D surface fields
within reach (and, later, the solidity around the cell), not a recurrence
through the layers above. So a node needs no layers above its box, and the
reach is the apron's, exactly.

- **For:** it meets the strategy: shared information, local decisions,
  the Brick's order, no rule-by-rule gathers. Smooth by construction.
  Seam-safe, as M1. Completes C2 (one depth
  for the soil and the crust) and gives O2, cave materials and strata one
  thing to read.
- **Against:** horizontal reach capped at 4 at full detail (the 2D
  apron); beyond that only the 2D fields carry nonlocal information, at
  their own scale. Memory: as working data per layer, small; kept for the
  whole Brick for later stages, 262,144 cells × the record (8 bytes: 2 MB
  a chunk, for part of a turn). More code than M1 to replace it, and the
  references move again (a blend changes materials at lips).
- **Open:** the record's exact contents and precision; r's metric
  (rings of 4- and 8-neighbour steps, or exact within R); the taper's
  shape (linear in r, or smoothed); whether the crust's bias takes r
  (caves would recede from cliff faces); whether coarse levels take a
  degenerate field or the column's own values.

### M4. The diffusion kernel (the owner's first form; on record)

Seed each column's surface cell with its gradient vector (the normal,
with its depth), then traverse a kernel top down through the layers: each
cell's vector is a weighted mean of the layer above's within the kernel's
radius, so the surface's direction and nearness diffuse into the crust,
smoothed both horizontally and vertically.

- **For:** the most direct form of the strategy: one smooth field of
  vectors, everything after it local. Vertical smoothing comes for free:
  a cell under a lip inherits a blend of the top's and the face's
  directions.
- **Against, seams:** a recurrence has unbounded reach. After L layers a
  kernel of radius r has spread r·L columns, so it must be capped (the
  owner wanted that anyway): truncated to the apron, or renormalised. A
  node's cells also depend on the layers above its box, back to the
  surface. That surface can be far above it (on a cliff, the relief within
  the apron), so a node would sweep extra layers above its box, from the
  2D surface alone, down to the depth past which nothing reads the field
  (the crust's, about 20 to 40 units).
- **Against, levels of detail** (as first written; since 2026-12-30 the
  levels need visual continuity only, so a kernel in cells is acceptable
  for material inside the solid): a kernel iterated per layer at each
  level's cell size differs by level unless it is defined in units.
- **Against, what it can know:** information flows down only. A cave
  below can't affect the cells above it, so it gives no crust for cave
  ceilings and no look-ahead to lower strata (the owner's point,
  2026-12-30).
- **Compared with M3:** because the surface is a height field, what M4
  diffuses from the 2D surface is available to M3 in closed form, layer by
  layer, without a recurrence. A recurrence pays off for information the
  2D can't give, which is carved air, and a top-down one can't see the
  carved air below. So M3 is adopted, and M4 is kept as the record of the
  intent, and as the form to revisit if a field wants smoothing over more
  than the apron's reach.
- **Revived in 2.5D (2026-12-30):** run through tier 2's depth levels
  instead of a chunk's layers, the kernel needs no layers above any box
  (the field is indexed by depth below each column's own surface, the
  same under every node) and its lateral reach is the 2D apron's. Its
  limit, no look-ahead to caves below, belongs to tier 3 by design. So it
  is one of tier 2's ways to propagate.

### Cave ceilings and lower strata: a second axis (now tier 3)

M1 to M4 differ in what they record. Separately, there is the question of
what seeds the information and which way it flows:

- **From the 2D surface only, top down** (M1, M2, M4 as described): no
  cave ceilings.
- **From the surface and carved air, both ways:** the caves are known for
  the whole Brick and its 3D apron before materials ("What the terrain
  already gives"), so M2 or M3 can read carved air within k layers below
  as well as above and beside. That gives a cave's roof and walls their
  own crust (case-hardening, sediment on floors, the O2 mouths' walls).
  The limit: the 3D apron is 2, so near the Brick's sides and bottom,
  carved air beyond 2 cells isn't seen. Either the reach for carved air
  is 2, or the 3D apron widens (about 30% more caves samples, estimated).
- **A true 3D distance to air** (as C3 below, out to the crust's fall):
  exact in every direction, but 40 rings a layer and an apron of 40 at
  full detail. More than the crust needs.

### Comparison

| | Information for later stages | Smooth | Seams | Levels of detail | Cave ceilings | Cost | State |
|---|---|---|---|---|---|---|---|
| M0 column depth | per-column depth | per column | safe | agree | no | least | built (base) |
| M1 face rule | none (decides) | no | safe, reach 4 | in units (none ≥ 8); in cells possible | no | level with before | built |
| M2 bit sweep | none (masks) | no | safe, reach 4 | units or cells | with z rings, 2 cells | least of the 3D ones | designed |
| M3 first form | per-cell record | yes | safe, closed form | units or cells | with look-down, 2 cells | moderate (est.) | superseded |
| M4 diffusion | per-cell vectors | yes | needs layers above the box; capped | units or cells | no (top down) | moderate, plus layers above | on record |
| **Tier 2: 2.5D field** | per column, per depth level | yes (closed form or M4's kernel) | safe, 2D apron | depth levels in units or cells | tier 3's job | 2D only (est. under 1 M operations a node) | **plan of record** |

## The crust's strength and openings (C2 built; O2 within the crust model)

**Before v0.2.42:** no cave reaches the surface anywhere. Since v0.2.15 g
(caves only carve; the crust 1.5 from the surface down, above the caves'
bound of 1, "buried only briefly"), the crust is unbroken to about 20
units below every column's top. Before that, openings came from the
crust's one-unit rise from 0 (pockmarks wherever the caves were strong at
the surface, steep faces included), the ramp above the surface (solid
above it), and for four days from a 2D `overhang` field that weakened the
crust to 0.6 (cave mouths). The crust was measured **vertically**, so its
thickness against a slope or a face wasn't controlled.

**How to measure the crust** (the bias's depth d):
- **C1, vertical:** `surface − z`. Exact at every level of detail, but its
  thickness against slopes shrinks with steepness and is undefined
  against faces.
- **C2, along the normal** (decided, built from M0): d⊥, the same crust
  thickness perpendicular on every slope; the safe band per column at the
  vertical depth d_safe / cos θ. At a cliff's lip, under the plateau just
  behind the face, it overstates the distance (the column's own top is
  flat), so the crust is thinner there than it looks. As decided, the
  depth was one for the soil and the crust, the smaller of d⊥ and the
  distance to a steep face; as built, the crust reads d⊥ only. Since the
  soil model (2026-12-30) the two measures stay separate (tiers 1 and 2):
  the soil and the crust read the same d⊥, the soil's taper reads r, and
  the crust reads r too, at its own reach of 3 ("Retiring the bias").
- **C3, the true distance to the surface air** per layer out to the
  crust's fall (about 40 cells): exact, but 40 rings a layer and an apron
  of 40 at full detail, and slightly different between levels near faces.

**Whether, and how much, to open it:**
- **O1, none** (now).
- **O2, natural mouths where the crust thins** (decided, stage f): the
  crust's strength per column falls with steepness and with a
  low-frequency 2D openness field: crust = 1.5 · (1 − k · steep(θ) ·
  openness), so on gentle ground it holds and on steep ground, where the
  field is high, it drops below the caves' bound and the caves at depth
  open through it. Real openings are mostly in cliffs, steep valley sides
  and gorges. The degree is the dial: k and the field's coverage, tuned by
  eye. The safe band becomes per column (exact still). Its materials want
  carved air in the crust's 3D information (the second axis above).
- **O3, deliberate entrances** (later): features placed by hash over
  region cells (as ore sites will be), each a passage carved from the
  surface to the caves, preferring slopes and cliffs. It needs a feature
  placement system, which doesn't exist yet. Complements O2. Two requirements,
  from trying entrances by thinning the crust (k 1, 2026-12-31): the
  thinning left the outermost cells solid where f was just above 0 (the
  profile's full-strength zone still covering them) while the caves cut
  the cells behind, so the front broke into veils of floating blocks
  (solidity is decided per cell, with no connectivity). So a carved
  entrance must **clear the skin itself**, not rely on the crust thinning
  to nothing; and it needs a pass that **removes or reattaches fragments**
  left disconnected next to carved air wherever a carve's edge crosses
  thin rock.
- Karst (sinkholes on limestone in the rain) is the flat ground's own kind
  of opening, for when rocks and climate exist.

Like the soil, the crust's depth on a slope follows each level's resolved
slope (A), so caves under slopes may differ slightly between levels of
detail (the composition test's bound, stage c).

## Normals from worldgen: built

Only coarse meshes (cells of 2 units and more) carry a computed normal;
full detail lights each face by its axis. Every normal of naturally
generated terrain is computed in the worldgen pass, over the samples and
their aprons, and the mesher only reads them:

| Faces | Normal from | Computed |
|---|---|---|
| the generated surface | the height field's 2D gradient (the surface fields; the 2D's too) | per column |
| cave walls and carve-outs | the density's 3D gradient: density = bias(depth) + caves, from the node's caves grid and its apron, by central differences | per exposed solid cell below the safe band (`NodeContent::caveNormals`) |
| water | flat: the sea's surface, not the floor under it | per column below sea level |
| player-placed and edited blocks | their own geometry, in the mesher | later: only once edited ground is drawn coarse |

- **Why two natural sources:** near the surface the density says nothing
  about the surface's direction (in the crust the bias is a constant and
  the caves can't reach, so the step from air to solid is set by
  `surface`); at a cave wall the density's zero crossing is the wall, and
  its gradient the wall's true normal, smooth, not stepped like occupancy.
- **Why from worldgen:** the aprons give a Brick's edge cells their real
  neighbours, so no clamp seams; and the surface's normals are the 2D's
  values, so the lighting agrees at the handover.
- **Handed over in memory, not stored:** the mesher runs in the same turn
  as generation, on the same worker, and the tree keeps no node data. The
  Cartographer's include boundary keeps the 8-bit code out, so normals
  travel as vectors and the mesher encodes them. A coarse cell's code is
  the mean of its fine cells' (its 2×2 columns' where no cave wall or sea
  is among them).
- Lighting stays as built (closed 2026-12-30): the surface's normals are
  the height field's gradient, the cave walls' the density's; tier 2
  holds distances, no normal, and nothing needs one for lighting.

`slope::Field` no longer serves natural terrain; it is kept for edits.

## Less 3D sampling

- **The safe band** (built): per column, the caves field is sampled only
  where the depth along the normal is at least d_safe; cells above that
  (and below `surface`) are solid without it. Exact by construction (the
  bound is the field's normalisation and the profile). Its slopes are the
  gradient over the whole 2D grid, so a column at the 3D apron's edge
  gets the node's central slope.
- **Whole nodes** (dropped): measured, the safe band had already taken
  their saving; the time was in the content pass, which the run fill
  (the cells in the Brick's own order) halved instead.
- **Surface-exposed blocks** are always within the 2D's knowledge: the
  visible top of the terrain, its materials and its normals never need a
  3D sample; the 3D field is read only where caves can be.

## Caves, entrances and overhangs: carve-outs only

The owner's plan (2026-12-29): cave entrances and overhangs are carve-outs
from the 2D surface, never solid above it, so `surface` stays the top of
the solid everywhere. That is what this design rests on, with four
adjustments when carve-outs come:

- **The safe band becomes per column.** Wherever an entrance or overhang
  can be, the crust must let the caves (or a carving feature) through: the
  band is computed per column from that column's bias (or the feature's
  2D footprint). Elsewhere the band and its saving stand.
- **The crust's 3D information includes carved air,** so soil thins
  toward an entrance's walls as toward a cliff's, and carved air counts as
  a face whatever its slope (a cave wall is rock). A cave's roof near the
  surface is rock, not soil, so carved air below a cell counts too: the
  look-down of "Cave ceilings and lower strata", within the 3D apron.
- **The 3D's normals** for carved faces are the density's gradient, as
  cave walls' already are.
- **The 2D doesn't see small carve-outs:** its top stays `surface`. A
  large one (a collapsed doline, a gorge's undercut) would want the 2D's
  top lowered where carved, a question for when such features exist.

## The passes, in order

A request's work as passes over its region and boxes, each a plain loop
over contiguous rows:

1. `landmass` by octaves, over the request's region;
2. `surface` (the clamp);
3. the surface fields (tier 1): gradients, normals, slopes, the stone
   line, the layers' thicknesses, the steep mask, the 2D's top and
   `beneath`; then tier 2, the 2.5D crust field per column and depth
   level (closed form or the kernel), over the same 2D grid;
4. per box, the caves only below each column's safe depth;
5. per box, tier 3: carved air near cells, from the caves grid (after 4);
6. per box, materials from tiers 1 to 3, in the Brick's order, with no
   lookaside;
7. per box, the cave walls' normals; then meshing.

SIMD for 3, 5 and 6 to be explored when built. Measured on the frame
baseline and the requests' times (walk, standing, jump) before and after.

## Stages

- **a. The safe band** ("Less 3D sampling"): **built** (2026-12-29).
  `terra::safeDepth` from the profile in use (19.85 units by default);
  the caves sampled only where d ≥ it. Digests identical (baselines, walk,
  jump on the HD 620); ctest 41/41 Release and Debug. A chunk across the
  ground 27.8 → 20.5 ms (−26%), 8 of them 113 → 99 ms (−13%); underground
  unchanged (`beacon_tests --time-cartographer`, Release).
- **b. Surface fields** ("The surface fields"): **built** (2026-12-29).
  Every node's fields carry `surface`'s gradient (`kSurfaceSlopeX`, `Y`,
  derived field ids past the noise fields'), per node over its grid with
  its apron (the same values as over the request's region at every sample
  a node uses); a column node's `ColumnTop` carries its drawn surface's
  gradient (the sea flat: the 2D's normals, `slopeX`, `slopeY`), hashed in
  the fingerprint. Both 2D meshers (the far surfaces, and the block
  columns' coarse slope normals, a third place that computed them) read it
  in place of their own differences. Digests and captures identical
  (baselines, walk, jump on the HD 620; the trees' digest doesn't hash
  fields); ctest 41/41 Release and Debug. `--write-world` records now
  include the new fields, so records written before differ.
- **c. Layering and the crust** (the surface fields; M0 and M1; C2):
  **built** (2026-12-29). Each column's soil (`terra::columnSoil`): 4
  units along the normal, thinning from 30° to 40°, and to nothing through
  the stone line (3,000 ± 300 by a new 2D field, `stoneLine`, 8,192 and
  4,096 units, blended over 400); grass in the top unit, loam to 2,
  `subsoil_clay` to the soil's depth, stone below; bare stone where the
  soil is under half a unit; gravel under the sea. The crust's bias reads
  the depth along the normal, and the caves' safe band is along it too.
  The 2D's top and `beneath` by the same rule. Tunable:
  `terrain.soilDepth`, `soilSlopes`, `stoneLine`. As built, differing from
  the design:
  - **The face rule (M1), not the layer sweep (M2):** per potential soil
    cell, the steep air columns beside it within `reach`; and **reach 1**:
    the apron (2) was shared by the 2D and 3D grids, and its outermost
    samples' slopes are one-sided here but central in the neighbouring
    node, so the reach stops one short. Widened in e′.
  - **The crust doesn't take the face distance:** d⊥ alone, so C2's one
    depth is half built (see "How the build drifted from it").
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
- **d. Whole-node decisions** ("Less 3D sampling"): **dropped**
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
- **e. Every natural terrain normal from the worldgen pass** ("Normals
  from worldgen"): **built** (2026-12-29). The surface's per column from
  the surface fields (stage b's gradient); cave walls' from the density's
  gradient, per solid cell below the safe band beside a cell that isn't
  (the apron's samples beyond the Brick), carried as vectors
  (`NodeContent::caveNormals`); water lit flat. The mesher fills each
  cell's code from these; `slope::Field` no longer serves natural terrain
  (kept for edits later). Trees unchanged; meshes and captures moved (the
  coarse 3D's mountainsides and far caves; the sea up to 7/255) and repeat
  (walk `trees 73832304eeb7e83e meshes 5d4190740ba121b4`, jump `trees
  b0accc0c68d96941 meshes c8aeac78bd833c65`); ctest 41/41 Release and
  Debug. Meshing time not measured separately.
- **e′. The wider 2D apron** ("Constraints every option must meet"):
  **built** (2026-12-29). The 2D grids (landmass, the surface fields, the
  stone line) take an apron of 5 (`kApron2D`; 75² samples a node), the
  caves grid keeps 2 (`kApronSamples`), a 3D column index i the 2D's i + 3
  (`kApronOffset`); the caves' safe band takes its slopes from the
  gradient over the whole 2D grid, so a column at the 3D apron's edge gets
  the node's central slope. The face rule's reach is 4 columns at 1-unit
  cells (from 1), 2 at 2-unit, 1 at 4-unit. Its faces are gathered
  nearest first, only for columns with soil inside the box and only those
  below a soil cell's top, so the first that counts is the nearest:
  without that the wider reach cost a chunk across the ground about 35%
  (8 chunks 80 → 115 ms); with it no difference measured, underground or
  across the ground (`--time-cartographer`, three runs each). Trees
  unchanged; meshes moved in two of the five baseline scenarios
  (standing-far-field, standing-ground-3d) and in walk and jump, captures
  pixel-identical, and three runs repeat (walk `trees 73832304eeb7e83e
  meshes 160bfad7ee364a8b`, jump `trees b0accc0c68d96941 meshes
  789a2a43bd6dc963`); ctest 41/41 Release and Debug. The apron serves any
  of M1 to M4.
- **f. Openings** (O2): folded into g3 (2026-12-30): the crust model's
  thinning by slope and openness ("Retiring the bias").
- **g. The rest of v0.2.42** (decided 2026-12-30: everything, in this
  order, each verified on its own):
  - **g1. Layers and slope bands, no new noise** ("Layers and their
    visibility"): **built** (2026-12-30). `terra::SoilTuning` per layer
    (soil 1.5 units, 25° to 35°; subsoil 2.5, 30° to 40°; gravel 4.5,
    37° to 47°; all through the stone line), a layer under half a unit
    absent; the gravel layer on land; grass on the soil's top cell only
    (before, a second cell could be grass); "steep" past every layer's
    band; `gravel_grey` on land, under the sea (4 units) and in the
    hotbar (the v0.2.41 note). The layers counted in cells at coarse
    levels (in cells to start). The 2D's block sides as runs down the
    profile (`ColumnTop::beneath`, `SideRun`, 4 a sample) in place of one
    material. Scenario key `terrain.layers` in place of `soilDepth` and
    `soilSlopes`. Found on the way: in cells, the layers reach caves'
    floors near the surface at coarse levels (64 units of gravel under
    the sea at 16-unit cells, 136 of the land's stack), so those floors
    differ by level; not seen in flying through caves, so left until it
    shows (the owner: option d, over capping the layers at the safe
    band). Tests rewritten around the layers, not relaxed in substance:
    the composition test bounds surface tops only (measured 39%, 14%, 3%
    and 1.4% differing at parents of 128 to 1,024, every pair of
    neighbouring layers in both directions: decision A over more
    transitions; bounded at 45%, 18%, 4%, 2%) and reports cave floors;
    the coarse Bricks' check is grass exactly where the soil is; the
    root's land tops are the layers' materials. Trees unchanged; meshes
    and captures moved (subsoil on slope transitions and step edges; the
    hotbar's gravel) and two runs repeat (walk `trees 73832304eeb7e83e
    meshes 6bf1b827a2b0288c`, jump `trees b0accc0c68d96941 meshes
    f7143b413c8424cc`); ctest 41/41 Release and Debug. Time: across the
    ground 8 chunks 81–86 → 91–92 ms (the face rule over a stack twice
    as deep; g2 replaces it), the rest unchanged.
  - **g2. Tier 2** ("Tier 2: the 2.5D crust field"), replacing the face
    list (M1): **built** (2026-12-30). `SurfaceSearch` (terrain.cpp): per
    cell, the surface point nearest it under the anisotropic metric (its
    own top's d⊥, a neighbour's top's diagonal, or an exposed side's
    g·(r − ½) carrying the steeper of the columns either side), keeping
    which sample's normal and values it carries; the block from that
    distance and that point's soil, so faces are bare and lips pinch out;
    per column for the levels the box holds (16 cells down, then stone),
    read by the fill with no lookaside; the 2D's sides from the same
    search. g (`terrain.taper`, 3) and the reach (T_max ÷ g + ½, 4).
    Scree at the foot of steep ground rising beside a gentle column
    (`terrain.scree`, 2 units, thinning over 4 units; in units, since it
    shows on tops: in cells it made 2D and coarse tops differ by level,
    found by the composition test). Colluvium not built (buried). The
    crust's term moved to g3 (it moves the trees). Found and fixed on the
    way: a 2D side can need 5 runs (scree first), so `kBeneathRuns` 6; a
    top cell's reference point above the surface had passed the scree
    test with no scree (grass gone from coarse tops). Exact early-outs
    (no neighbour below the cell and none near enough) and `sqrt` for
    `hypot`. Trees unchanged; meshes moved in 3 of 5 baselines and in walk
    and jump, captures moved (gravel on treads at the feet of steep
    steps), three runs repeat (walk `trees 73832304eeb7e83e meshes
    b1698791a9cd5efa`, jump `trees b0accc0c68d96941 meshes
    d7765c8bb7646e31`); surface tops differing between levels 34%, 14%,
    3%, 1.4% (within g1's bounds); ctest 41/41 Release and Debug. Time:
    across the ground 8 chunks 91–92 → 94–103 ms; column nodes about 0.5
    to 1.5 ms more (the 2D's side profiles).
  - **g3. The crust model replaces the bias** ("Retiring the bias"):
    **built** (2026-12-31). The crust's strength is the old profile's
    curve (`BiasProfile`) read at e ÷ f: e the distance to the nearest
    surface point (isotropic, in units, its own top's d⊥ or a face within
    `terra::kCrustReach`, 3 units), f = 1 − steepness · opening, the
    steepness the blended normal's (nearby points' height-field normals
    weighted by how much farther each is than the nearest, λ 1 unit) and
    the opening from openness (`erosion`'s E/σ, a new field `kOpenness`
    from the landmass pass at no sampling cost) and the sea (none below sea
    level + 8, `terra::CrustTuning`, placeholders: k 0.9, steepness over
    40° to 60°, openness over 0.5 to 1.5). The safe band per column (the
    safe depth × the column's least f), in the caves' sampling as in every
    node. Block selection takes the blended normal too (the soil's, λ 1
    cell), so layer boundaries ease at lips. The deep floor is the caves'
    abundance (`terrain.caveAbundance`, from `caveFloor`); water in caves
    by its own constant (`kCaveWaterDepth`). The trees did not move (as
    predicted they would): openings fall in nodes the surface already
    makes mixed. In the mountains scenario about 3,200 cells carved within
    the old 20-unit band (z 5,600 to 6,200), still under rock: at k 0.9 f
    is at least 0.1, so a crust of about 2 units (the safe depth × 0.1)
    always remains, and no cave reaches the outside. Tried after: k 1 (f
    to 0 on the steepest, most open ground) made real mouths (tens to
    hundreds of cells carved at the surface in the land baselines, none at
    sea), but on distant steep faces rows of coarse notches; reverted to
    0.9 with the owner (2026-12-31): thinning the crust won't make
    entrances as good as carving them deliberately (O3). k 1 is also the
    profile's degenerate end (the crust's depth scaled to nothing).
    Found on the way: the blend can alternate materials down a 2D side
    (runs capped, the last going on down); Debug's `terrain_tree_1` past
    its 600 s limit under load, from 2D side profiles computed to stone
    though drawn only to a neighbour's top (now only as deep as drawn: 123
    s alone, from about 185 before g3); `densityAt` builds a light crust
    (no per-node caches). Shortcuts: exact ones kept (the deep floor below
    40 units with no neighbour near; distance alone where the crust can't
    thin); a tighter safe band (the steepest normal within reach) dropped
    with the owner (it is exact for solidity but not for cave-wall lighting
    beside the band, and caves are far from final: the wrong optimisation
    now); a gentle-ground shortcut for the blend tried and removed (slower
    at the tests' mountain place). Debug and Release digests identical
    (underground, walk). Trees unchanged; meshes and captures moved and
    repeat (walk `trees 73832304eeb7e83e meshes 3f4905fed3cbbf42`, jump
    `trees b0accc0c68d96941 meshes 6c8e4a344a42ad69`); ctest 41/41
    Release and Debug. Time, accepted with the owner: across the ground 8
    chunks 97–103 → 130–155 ms, underground 326–340 → 365–383 ms (the
    blend's search), column nodes 0.5 to 2 ms more.
  - **g4. Presence and edge noise:** **skipped** (2026-12-31, the owner):
    the slope-based layers look good without it, and the noise fields are
    better saved for choosing stone types later (geology). Its design
    stays in "Layers and their visibility" and "Rationing the noise
    fields", for if the layers want variety later; bare soil tops (its
    regional channel) go with it.

## Decisions (with the owner)

- **2026-12-30, the sea floor:** its 4 units of gravel become
  `gravel_grey` (from `gravel_mixed`), one gravel block on land and under
  the sea; a sea floor profile of its own later.
- **2026-12-31, g4 skipped:** no presence or edge noise in v0.2.42; the
  slope-based layers stand alone, and new noise fields are saved for
  stone types (geology).
- **2026-12-31, cave entrances:** not from the crust's thinning (O2 thins
  it to about 2 units at the steepest, most open ground, k 0.9, and makes
  no mouths); entrances carved deliberately later (O3), with feature
  placement.
- **2026-12-30, the 2D and lighting:** the 2D's block sides show the same
  profile from tiers 1 and 2 (in place of `beneath`), with the 3D's
  coarse-level choice, to try in g1 and g2; lighting stays the height
  field's and the density's gradients (no propagated normal).
- **2026-12-30, coarse cells and bare soil:** coarse cells read the inner
  materials in cells to start, by eye; the taper's shape is D's level
  sets (closed); bare soil tops rarely, by the profile field's regional
  channel (g4).
- **2026-12-30, tier 2 (the second time):** the nearest surface point
  and its distance per column and depth level, the point's height-field
  normal and values travelling with it; block choice from the distance
  and normal at the cell; the crust from the same field in g3. Supersedes
  the distance to air and the thickness cap (both collapsed the normal
  to a scalar). Cheap approximations welcome; no scalar before the
  block choice.
- **2026-12-30, tier 2's depth levels:** sampled, every unit to 14, every
  4 to 40, 8-bit at a quarter unit, read by interpolation; the profile as
  terms in reserve.
- **2026-12-30, tier 2's core value:** one anisotropic distance to air per
  depth level (the own column's d⊥, or each neighbour's √((g·r)² +
  max(0, h′ − z)²), the least), the layers thresholds on it; the crust's
  the same with its own weight and reach 3; the foot side a separate
  value. Computed in closed form (a min-plus kernel at radius R); the
  averaging kernel for vectors when they have a consumer.
- **2026-12-30, the noise and scree:** curvature an option in g4;
  `erosion` for openness; three shared channels as three separate fields;
  warped thresholds. Scree at cliff feet as a narrow band within tier 2's
  reach (g2); wide talus aprons not modelled.
- **2026-12-30, scope:** v0.2.42 builds everything: the layers and their
  visibility, tier 2 and the crust model, in stages g1 to g4.
- **2026-12-30, the crust and the noise:** the crust tapers at cliff faces
  with a reach of 3 units (the 2D apron of 5; 6 only if the walls look too
  thin); no crust thinning below sea level plus a margin (sea floors
  sealed, sea cliffs open above the waterline); the safe band from the
  shallowest depth where the caves can cut (no monotonicity needed); the
  crust continuous across columns (a steepness weight, not the steep
  flag); tiers 1 and 2 over the request's region before the caves;
  "steep" means bare by slope.
- **2026-12-30, retiring the bias:** in v0.2.42 the bias as a separate
  profile goes. Its near-surface inhibition becomes the crust model's
  strength (variable thickness, O2 within it, a soft lower edge); its
  deep floor becomes a cave abundance constant owned by the caves, until
  broad cave density is its own mechanism; the safe band per column.
- **2026-12-30, levels of detail:** visual continuity, not identical
  rules. World-space patterns and rules that change the shape stay in
  units; rules for the material inside the solid may scale with the cell
  size, starting with the same rule in cells, judged by eye.
- **2026-12-30, the plan of record:** three tiers of information by what
  each needs (the column; the 2D apron; the 3D apron). Height-field cliffs
  are tier 2, propagated once in 2D into a 2.5D crust field indexed by
  depth below each column's surface, which block assignment reads
  locally; carved air is tier 3, bounded by the 3D apron. This replaces
  M3's per-cell 3D form; the kernel (M4) is one way to propagate tier 2.
- **2026-12-30, layers and their visibility:** soil, subsoil, gravel
  (regolith) and bedrock, each layer present or absent per column, each
  stripping at its own slope band (soil first, gravel to the angle of
  repose), with decorrelated, warped presence and edge noise, so bands
  show in patches and direct grass-to-stone transitions stay common.
  Grass part of the 2D surface; `gravel_grey` the placeholder gravel.
- **2026-12-30, the soil model:** an approximate catena. Thickness per
  column from local 2D properties (slope, the stone line, later
  curvature), unbounded by any apron; a near-field taper at lips and feet,
  anisotropic (horizontal distance counting more than depth), whose reach
  is the thickness contrast over the taper rate, so the apron bounds the
  rate, not the thickness. Parameters to be set later; the concept first.
- **2026-12-30, the crust's 3D information reopened:** the face rule (M1)
  drifted from the strategy; the options M0 to M4 and the second axis
  (carved air, both ways) recorded side by side. The owner's direction:
  the bounded crust field (M3), adopted once this rewrite is reviewed; the
  diffusion kernel (M4) kept on record, with its limit (top down only: no
  cave ceilings, no look-ahead to lower strata).
- **Crust (2026-12-29):** C2 (the crust measured along the normal, one
  depth with the soil) in v0.2.42; O2 (natural openings where steep
  ground and an openness field thin it) as stage f.
- **A.** The finest slope each level resolves; the expected-coverage
  correction in reserve.
- **B.** Soil thins between θ₁ = 30° and θ₂ = 40°; past θ₂ a column is
  steep, a face. Tunable.
- **C.** The stone line at 3,000 units, ± 300 of noise, blended over 400,
  to judge by eye; one height everywhere until climate. Its noise is
  analytic: precomputed noise tiles (chosen and rotated at random) were
  weighed and set aside. Our 2D noise is 3 to 6 ns a sample an octave
  (`beacon_tests --time-noise`, AVX2, this host), so 2 or 3 octaves over a
  node's 2D grid are 50 to 90 µs against a request's 35 ms or so, and a
  tile's lookup would save perhaps 50 µs. Tiles break continuity at their
  edges (visible as kinks in a soil edge or the stone line unless
  cross-faded, which doubles the lookups), need prefiltered copies to
  agree across levels of detail (analytic octaves agree by construction),
  repeat at the kilometre wavelengths the line wants, and need a set per
  world seed. Precomputed patterns would pay for expensive features
  (erosion stamps simulated offline, authored shapes), not for noise. The
  real noise cost is the 3D caves (about 6 ns a sample, 8 octaves, up to
  about 16 ms a chunk), which the safe band cuts directly.
- **D.** Subsoil now: grass, loam, `subsoil_clay`, stone, with
  `subsoil_clay` in the worldgen palette.
- **E.** No scree in v0.2.42: this release is the grass-to-stone
  transition. Scree goes to the open items. **Revised 2026-12-30:** scree
  as gravel on slopes near the angle of repose comes in with the gravel
  band (stage g1); scree as a deposit at cliff feet stays out. **Revised
  again 2026-12-30:** a narrow band at cliff feet comes in too (the
  taper's foot side, within tier 2's reach, stage g2); wide talus aprons
  stay out, as the 2D height field doesn't model runout.

## Open, later

- The sea floor's own profile: sand, silt and gravel by depth and
  exposure (today 4 units of `gravel_grey` over stone).
- Wide talus aprons and runout below tall cliffs: a larger-scale measure
  of steep ground uphill (a wider 2D apron, or a coarse "height of steep
  ground above" field). The narrow band at cliff feet is in g2.
- Climate: the stone line from temperature, soils from temperature and
  moisture (`geology/soils-and-sediments`), aspect (sunny and shady sides).
- Curvature in the soil model's per-column thickness: thin on convex
  shoulders, thick in hollows, over a stencil within the apron.
- Cave materials by direction: sediment on floors, bare rock or crusts on
  ceilings and overhangs, from the crust field's carved-air distance and
  the density gradient's normal.
- The specific rocks under the superclasses, from geology's fields
  (`geology/generation-sketch`), and strata following the crust field's
  orientation.
- Smoothing beyond the apron's reach (M4's form, or a wider apron), if a
  field turns out to want it.
- Solid above `surface` (arches, floating rock): ruled out; everything
  here assumes `surface` is the top of the solid.
