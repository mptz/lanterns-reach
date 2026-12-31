# Worldgen — the crust (soil layers, crust strength, terrain normals)

How Terra decides what lies just under its surface: which material a cell
is (grass, soil, subsoil, gravel, stone) and how strongly the near-surface
rock resists the caves. Both follow from one idea: the worldgen pass first
computes what each cell needs to know about the surface near it, then each
cell's block is a local function of that information. The density model
these refine is `worldgen/dimension-profiles`; the fields they read are
`design/worldgen.md`; the design was worked out in v0.2.42
(`attic/surface-fields.md` keeps the options considered and why each was
chosen or not).

**In brief:** block choice is a function of a cell's distance from the
nearest surface and of that surface's steepness and elevation. On
near-flat ground the soil, subsoil and gravel layers are at their thickest
before giving way to stone, with grass on the soil's top. As slopes steepen
the layers thin, each over its own range of angles and in order: soil
first, then subsoil, then gravel. So at the same distance from the surface,
a steeper slope reaches deeper layers, or stone, sooner. Past the last of
those ranges the layers are gone, and steep slopes are bare stone with no
soil or gravel behind them. Above the stone line the layers thin away
regardless of slope, and gravel collects at the foot of steep ground. The
crust that keeps the caves below the surface follows the same distance and
steepness: it holds everywhere, thinning on steep, rugged ground.

## worldgen/crust-fields-first — Semantic fields first, block choice local after

- Decision: the worldgen pass computes, over the samples and their aprons,
  the information a cell's material depends on (the surface's gradient,
  the nearest surface point and its normal, the layers' thicknesses, the
  crust's thinning), and each cell's block is then a function of its own
  values only. Every lookaside happens once, in this preprocessing; block
  assignment reads no neighbour, in the Brick's own order.
- **Don't collapse the surface's direction to a scalar before the block
  choice.** What propagates inward is the nearest surface point and its
  normal (and its other values), not a depth or a thickness derived from
  them early; thickness by steepness is part of the decision at the cell.
  Each scalar shortcut tried (a depth along the column's own normal, a
  distance to air, a thickness cap) failed on a cliff face, where a cell is
  near the surface but the surface is steep.
- Why: shared information instead of rule-by-rule gathers, so later rules
  (strata, case-hardened faces, cave materials) read the same fields
  without accumulating their own searches; and cache-friendly assignment.
- Refines `worldgen/local-generation`: the cell decides from what is known
  at the cell, and what is known at the cell includes information
  propagated to it in preprocessing.

## worldgen/crust-tiers — Information in three tiers, by what it needs

| Tier | Information | Needs | Cost |
|---|---|---|---|
| 1. The column | depth below the surface (vertical, and d⊥ along the normal); the layers' thicknesses by slope and the stone line; grass | the column's own 2D samples | free |
| 2. The 2D neighbourhood | the nearest surface point (a top or an exposed side) and its normal; scree at cliff feet; the crust's distance to faces | the 2D apron | cheap (2D) |
| 3. The 3D neighbourhood | carved air: cave ceilings and walls, entrances, overhangs | the 3D apron | costly (3D) |

- **Height-field cliffs are tier 2.** Caves only carve below `surface`
  (`terra::kNothingSolidAboveSurface`), so near the surface the solid is a
  height field: a cliff is a set of steep columns, and anything propagated
  inward from the surface is fixed by the 2D heights within reach. A 3D
  propagation would compute the same thing at far greater cost and would
  need the layers above each box.
- **The split it gives:** 2D-informed surface features (soil, subsoil,
  gravel, grass, scree, later strata near the surface) are tiers 1 and 2;
  3D-informed ones (cave mouths, cave-wall materials, cave vegetation) are
  tier 3, bounded by the 3D apron.
- **Aprons** (`cartographer::kApron2D` 5, `kApronSamples` 2; a 3D column i
  is 2D column i + `kApronOffset`): information may travel no farther than
  the apron, or neighbouring nodes disagree at their shared face. The 2D
  apron needed is 1 (the slope's central difference) + 1 (where the
  density is read beyond the Brick, for cave-wall normals; the soil, read
  only for the Brick's own columns, doesn't pay it) + the reach. The 2D is
  cheap to widen; the 3D is kept narrow.

## worldgen/surface-fields — Derived 2D fields over every node

- Decision: every node's fields carry derived 2D grids computed from its
  sampled fields (so the fingerprint and sampled regeneration cover them):
  `surface`'s gradient (`kSurfaceSlopeX`, `Y`, central differences over the
  node's grid and its apron) and openness (`kOpenness`, `erosion`'s E/σ as
  the landmass pass leaves it). With the sampled `stoneLine` field they are
  tier 1's inputs. A column node's `ColumnTop` carries its drawn surface's
  gradient (the 2D's normals).
- **Each level uses the finest slope it resolves** (its own spacing's), so
  full detail sees every terrace riser and a small cliff turns to stone
  when its level first resolves it; levels differ there by design.

## worldgen/nearest-surface — The nearest surface point, its distance and a blended normal

- Decision: for each cell, the surface point nearest it under an
  anisotropic metric, and the normals of the points near it blended.
  Candidates within reach, for a cell in column c at height z:
  - its own top, at d⊥ = (h(c) − z) · cos θ, with c's normal;
  - a neighbour's top above z, at the diagonal √((g·r)² + (h(c′) − z)²);
  - an exposed side, where a neighbour's surface is below z (air beside
    the cell at its height), at about g·(r − ½), carrying the steeper of
    the columns either side of it.
- **Surface points carry the height field's normal** (the surface fields'
  gradient), the normal a full-detail voxel would carry if voxels carried
  normals; never the voxel sides' geometric normals, which are all
  horizontal and would make every one-block riser on gentle ground steep.
- **The blend:** each candidate's normal weighted by exp(−((e − e*)/λ)²),
  how much farther it is than the nearest (e*). The nearest point alone
  would make every value it carries jump wherever the nearest point
  changes; the blend is continuous through the solid, so layer boundaries
  ease at lips instead of stepping.
- **For the soil** (`SurfaceSearch`, terrain.cpp): horizontal distance
  weighted by g (`terrain.taper`, 3), above 1 so a top cell's nearest point
  is its own top; reach T_max ÷ g + ½ columns, within the 2D apron; λ one
  cell. **For the crust** (`Crust`): isotropic, in units, faces within
  `terra::kCrustReach` (3 units); λ one unit.
- **Computed per column before the fill,** for the levels a box holds (16
  cells down, then stone), read by the fill with no lookaside; the 2D's
  side profiles from the same search, so the 3D and the 2D agree across the
  handover. The cell lattice is global in z, so a column's cells sit at the
  same depths below its top in every node.
- The closed form is a min-plus (distance-transform) kernel at radius R;
  an averaging kernel through depth levels would blend along sheets that
  follow the surface, right for orientation and wrong for distances.

## worldgen/soil-layers — An approximate catena: layers by slope and elevation

- Decision: three layers over stone, each with its own thickness on flat
  ground and its own slope band over which it thins to nothing
  (`terra::SoilTuning`, `terrain.layers`; placeholders):

  | Layer | Block | Thickness | Thins over |
  |---|---|---|---|
  | soil | `soil_loam` | 1.5 | 25° to 35° |
  | subsoil | `subsoil_clay` | 2.5 | 30° to 40° |
  | gravel | `gravel_grey` | 4.5 | 37° to 47° |
  | bedrock | `stone_grey` | below | |

- **A cell's block:** its distance to the nearest surface point against the
  layers' thicknesses at the blended normal's steepness (the column's own
  elevation and stone line). Thicknesses are perpendicular to the surface,
  so deeper vertically on slopes. A layer under half a unit is absent; the
  top is the first present layer; soil directly on rock is a normal case.
- **Grass** is part of the 2D surface: the soil's top cell, where soil is
  present. Non-solid vegetation comes later, on top.
- **Steep means bare by slope:** past every layer's band. A face (for the
  taper and scree) and bare rock are the same thing.
- **The stone line:** above it (3,000 ± 300 by the `stoneLine` field,
  blended over 400) every layer thins to nothing regardless of slope; a
  placeholder for the alpine line, which will follow temperature.
- **Thickness per column, a taper near faces.** The catena's large-scale
  shape comes from each column's own slope; reach is needed only where the
  slope changes faster than its stencil (lips, risers), where the nearest
  steep point takes over. Horizontal distance counts more than depth
  there (g > 1), so the profile pinches out over the last column or so of
  a lip. The apron bounds the taper's rate, not the thickness: a thicker
  stack needs a steeper taper or a wider 2D apron, never a wider 3D one.
- **Scree:** gravel laid on gentle ground at the foot of steep ground
  rising beside it (`terrain.scree`, 2 units, thinning over 4 units). In
  units, since it shows on tops. Talus slopes themselves come from the
  gravel band (loose rock rests at about the angle of repose). Wide talus
  aprons are not modelled: the height field doesn't model runout.
- **Under the sea:** 4 units of `gravel_grey` over stone (`kSoilDepth`).

## worldgen/crust-strength — The crust's strength, from the same distance and steepness

- Decision: a cell below the surface is solid where crust strength + caves
  > 0. The strength is the profile's curve (`terra::BiasProfile`: 1.5 to
  8 units, falling to the deep value by 40) read at e ÷ f:
  - e, the cell's distance to the nearest surface point for the crust
    (worldgen/nearest-surface): walls behind cliff faces keep a crust;
  - f = 1 − steepness · opening, the steepness the blended normal's (over
    40° to 60°), the opening k · openness · land (openness `erosion`'s E/σ
    over 0.5 to 1.5; none below sea level + 8 units, fading in over the
    next 8; `terra::CrustTuning`, placeholders; k 0.9).
- **Two jobs, two homes.** Near-surface inhibition is the crust's; how much
  of the deep volume the caves carve is the caves' own constant
  (`terrain.caveAbundance`, 0.15), to be replaced by broad cave density as
  a mechanism of its own. The profile's soft lower edge matters to the
  look: caves shrink and pinch out as they rise, rather than meeting a flat
  limit parallel to the terrain.
- **The crust thins but doesn't open.** At k 0.9, f is at least 0.1, so a
  crust of about 2 units always remains (its outermost cell or so at full
  strength, unbroken): caves come close under steep, rugged ground and
  never reach the outside. Entrances are carved deliberately
  (worldgen/cave-entrances), not made by thinning. k 1 is the profile's
  degenerate end (its depth scaled to nothing).
- **The safe band per column:** the caves are sampled only where they can
  cut, below the safe depth (`terra::safeDepth`, about 20 units) times the
  column's least f (1 − opening), along the normal; the rest is solid by
  the crust alone. The same per-column band in the caves' sampling over a
  request's region and in every node that reads them.
- **Water in caves:** open air below sea level is water within
  `kCaveWaterDepth` (8 units) of its column's top; sea floors are sealed,
  so no mouth opens under water.
- **Continuous** in depth and across columns (the blended normal, smooth
  weights), since the cave walls' normals are the density's gradient.

## worldgen/crust-levels-of-detail — Visual continuity, not identical rules

- Decision: a coarse node is replaced by finer ones as the player
  approaches, so it needs only to look right from its distance. Three
  kinds of rule:
  - **World-space patterns stay in units:** the stone line, scree, noise;
    a pattern whose size scaled with the cell size would shift at each
    rung boundary. Slope bands' angles have no size; each level measures
    slope at its own spacing.
  - **Rules that change the shape stay in units:** the crust's strength,
    its reach, the safe band. Holes at a distance that close on approach
    pop worse than colours.
  - **Rules for the material inside the solid scale with the cell size:**
    the layers' thicknesses and the taper are counted in cells, so a
    coarse side shows the profile (each layer a cell thick, exaggerated,
    which suits showing more materials at a distance). Tops are unaffected
    (the taper never changes a top cell); in cells the layers also reach
    caves' floors near the surface at coarse levels, accepted while not
    seen.
- **The 2D follows the same rule:** a column node's tops are the 3D's top
  rule, and its block sides show runs of materials down the same profile
  (`ColumnTop::beneath`, `SideRun`), only as deep as a side is drawn, with
  the 3D's coarse-level choice, so the two agree across the handover.
- Rule-level differences are measured (the composition test bounds the
  share of surface tops differing between levels).

## worldgen/terrain-normals — Every natural normal from worldgen

- Decision: the normals of naturally generated terrain are computed in the
  worldgen pass, over the samples and their aprons, and the mesher only
  reads them: the surface's from the height field's gradient per column
  (the surface fields; the 2D's too), cave walls' from the density's
  gradient (crust strength + caves, central differences over the caves
  grid and its apron) per exposed solid cell below the safe band
  (`NodeContent::caveNormals`), water flat. A coarse cell's normal is the
  mean of its fine cells'. Player-placed and edited blocks will take their
  own geometry's, in the mesher (`slope::Field`), once edited ground is
  drawn coarse.
- Why: the aprons give a Brick's edge cells their real neighbours (no clamp
  seams), and the surface's normals are the 2D's values, so lighting agrees
  at the handover.

## worldgen/cave-entrances (draft) — Entrances carved deliberately

- Decision: cave entrances are features placed by hash over region cells
  (as ore sites will be), each a passage carved from the surface to the
  caves, preferring slopes and cliffs; they need the feature placement
  system (`design/worldgen-features.md`). Not natural mouths from the
  crust's thinning, which leaves veils of loose blocks where the crust is
  nearly gone and looks worse than carving.
- **Requirements:** a carved entrance clears the crust's skin itself; and
  a pass removes or reattaches fragments left disconnected next to carved
  air wherever a carve's edge crosses thin rock (solidity is decided per
  cell, with no connectivity).
- Karst (sinkholes on limestone in the rain) is the flat ground's kind of
  opening, for when rocks and climate exist.

## Invariants

- **`invariant/crust/caves-sampled-where-they-cut`** — The caves field is
  sampled at every sample where crust strength + caves could be ≤ 0; the
  samples left unsampled are solid by the crust alone, whatever the caves.
  - **Enforced:** test: the composition test checks every node's caves
    samples against a reference sampled where the per-column safe band
    says (`checkAgainstReference`); the band's bound (e ≤ d⊥, f ≥ 1 −
    opening) is by construction.
  - **Why:** a cave cut read from an unsampled 0 would be missing.
- **`invariant/crust/node-local`** — A node's materials and solidity depend
  only on its own grids and aprons: no value it reads rests on its 2D
  grid's outermost samples (one-sided slopes) or past its aprons.
  - **Enforced:** review: the reaches are bounded by the apron arithmetic
    (worldgen/crust-tiers); test: Bricks made alone and with neighbours
    agree (the composition test's single nodes against children).
  - **Why:** neighbouring nodes would disagree at their shared face (a
    seam).
- **`invariant/crust/build-independent`** — Generation is the same in
  every build.
  - **Enforced:** review: the terrain digests compared by hand between
    Debug and Release (v0.2.42: the underground baseline and walk, equal);
    no standing test yet.

## Open

- Variety in the layers: presence and edge noise per layer (thresholded,
  warped, shared channels), and bare soil tops; designed and set aside,
  since the slope-based layers stand on their own and noise fields are
  better spent on stone types (`design/geology.md`).
- Curvature in the per-column thickness (thin on convex shoulders, thick in
  hollows), at a fixed scale in units.
- Deposition: colluvium below steep slopes (scree is built), wide talus
  aprons.
- Cave ceilings, walls and floors with their own materials (tier 3),
  within the 3D apron; a crust thicker than 2 cells around a cave is a
  decision to widen it.
- Strata and case-hardened faces following the surface's orientation, the
  first consumers of a propagated orientation (an averaging kernel in true
  geometry).
- The stone line from temperature; soils from climate and rock
  (`design/geology.md`, `geology/soils-and-sediments`).
- The sea floor's own profile (sand, silt, gravel by depth and exposure).
- In reserve: an expected-coverage correction if distant mountainsides
  read greener than they turn out (a level is blind to the steepness of
  the octaves it doesn't sample).
