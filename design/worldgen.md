# Worldgen — noise fields

The sampled fields that drive terrain and gameplay, and the discipline that keeps
their cost bounded. See `core/worldgen-integer-domain` (discrete decisions stay
integer) and `world/progressive-lod` (fields are sampled at the needed LOD).
Generation is never skipped under load and stays repeatable
(`sim/subsystem-rate-degradation`): load may delay it, never alter it.

**The model in one line (defined fully in `worldgen/dimension-profiles`; stated
here so the fields below make sense):** terrain everywhere is one thresholded 3D
field, `density(x,y,z) = bias(x,y,z) + noise`, solid where it clears a threshold.
This **form** is universal; its **content is per-dimension** — a dimension is its
*(bias profile + noise field set + feature response curves)*, since different dimensions have
different worldgen objectives. Within a dimension the noise carries no built-in
notion of up or "ground"; the **bias** is a smooth low-frequency term supplying
large-scale structure. An **Earth-like** world is simply a **2D parameterization
of the bias** — a function of depth below `surface(x,y)`, a 2D height field
(air above, a solid crust just below, falling back towards zero deeper) —
combined with that dimension's 3D noise: the bias supplies the large-scale
"there is ground around here," the noise supplies the caves, the shelves and
mouths at the surface, and the overhangs where the bias lets it. Zero the bias and you get caves everywhere; make it a function of a
horizontal axis and you get an endless cliff.
"Elevation" is therefore *emergent* (wherever the summed field crosses threshold),
not an input the model reads.

*(Tenet `worldgen/metered-information` lives in `TENETS.md`.)*

The large-scale structure (regional fields, provinces, poles, site sets)
is `design/regions.md`; cross-chunk features (trees, continuations,
structures) are `design/worldgen-features.md`; the seed key hierarchy is
`design/seed-keys.md`; the dimension warp is in `design/dimensions.md`.

## worldgen/noise-fields — Every field is 3D; cost is tuned by per-field sample-grid spacing + interpolation
- **Open:** territory (parked; `design/open-questions.md`).

- **Sample grid versus noise lattice:** a field's **sample grid** is where
  it is evaluated before interpolation (the cost knob below); each noise
  octave's **lattice** is where its random values live, the one that is
  keyed (`worldgen/seed-keys`, `deps/noise`). The two are independent: a
  sample grid is chosen for cost and smoothness, a lattice for the
  octave's scale.

- **Fields are 3D; the cost knob is sample-grid spacing, not dimensionality.**
  Every field is conceptually a 3D function f(x,y,z). It is evaluated on a coarse
  3D sample grid and **interpolated** to the per-voxel value. Spacing is a per-field
  (and potentially per-axis) tuning knob. This is why cubical chunks earn their
  keep: fields CAN vary vertically (Nether-style 3D biomes), you just don't pay
  1-foot vertical resolution for a field that varies regionally. "2.5D/columnar"
  is merely the special case "fine in x,z, absent in y" — not a separate model.

- **Cost model:** worldgen cost per field ≈ (sample count) + (cheap
  interpolation per voxel). Sample count scales as 1/spacing³, so a 64-spaced
  sample grid costs ~1/262,144 the samples of a per-voxel field. Cost is a continuous
  dial (spacing), not a 2D-vs-3D binary.

- **One sample grid per node** (`world/octave-pyramid` for terrain
  shape): each level's octaves are evaluated on its terrain node's grid (64
  per axis below the roots, so spacing halves with the node) and added to
  the parent's composed field, interpolated; the finest octaves are
  evaluated per voxel. A field's spacing at a level is the node's, so the
  per-field cost knob is the field's octave range: a field that varies
  only regionally has only coarse octaves, stored high in the tree (the
  roots, on their own per-field grids), and read from there below.
  **Interpolation is part of the field's definition:**
  the field *is* "each level evaluated on its grid and added to its
  parent's, interpolated with a stated kernel", so progressive refinement, a jump to full detail, the
  server and a client all compute the same values, and a coarse stage's
  stored grid is the exact input to the next (`world/progressive-lod`).
  Prior art: Minecraft evaluates density at coarse cell corners and
  interpolates, choosing granularity per component of its density graph;
  one grid per level of octaves is a Laplacian pyramid.
  **Superseded in v0.2.15 step f (owner, 2026-12-05): direct sampling.**
  The first version doesn't compose levels. Every node samples its own grid
  points, apron included, with every octave of wavelength at least 4 times
  its spacing (2, the Nyquist limit, aliases Simplex noise, which isn't
  band-limited), so there is no parent data and no interpolation, and a
  point query (the planning probe) takes the same sum as a grid and is
  exact. Keys, and the one-grid-per-node cost model, stay. The interpolation
  and reconstruction notes below describe the pyramid design
  (`world/octave-pyramid`). Neither is the committed long-term approach
  (owner, 2026-12-09): the intent is a pragmatic setup chosen for
  performance, composing from a parent's data where that pays and
  sampling directly where it doesn't.
  - **Reconstruction:** trilinear at about two samples per cell for coarse
    octaves (two samples per cell is the Nyquist floor; gradient noise is
    zero at its own lattice points, so sampling on the lattice shows
    nothing); cubic, or about four samples per cell, for octaves rendered
    near the player, where trilinear's creases, slight aliasing and periodic
    variance banding would show. The kernel is now one parent-to-child
    step per level, and its choice is open (`world/octave-pyramid`: an
    interpolating cubic is the 4-point Dubuc–Deslauriers scheme).
  - **Sample grids are powers of two,** for handling and nesting: they nest
    with chunks and volumes, independent of the lattices below. The owned
    samples of a block stay a power of two per axis, plus one sample at the
    far edge and an apron as wide as the kernel's reach, both generated by
    the block's own turn, so no block reads its neighbours.
- **Lattices are not aligned**: each octave's lattice has its own
  spacing, roughly halving per octave but with spacings that share no
  common factor, plus its own offset that is not a simple fraction of a
  cell, so lattice points of different octaves never coincide (aligned
  power-of-two lattices stack their lattice points into a faint grid at the
  coarse spacing, a classic fBm artifact) and frequency ratios aren't
  exactly 2. This is standard practice: Musgrave's guidance for fBm is a
  lacunarity near 2 but not exactly 2, and per-octave rotations and offsets
  are as common. In frequency terms, aligned power-of-two lattices put
  spikes at harmonics of the base lattice frequency (gradient noise is
  zero at lattice points, so coincident lattice points stack their zeros);
  a non-integer lacunarity only shifts each octave's band slightly, leaving
  a smooth spectrum. Keys don't depend on lattices at all
  (`worldgen/seed-keys` blends whole fields per key region), so nothing
  needs lattices to nest; sample grids, chunks and volumes stay powers of
  two, each level's grid set by its node (`world/octave-pyramid`). **A random
  rotation per key region and octave, isotropic noise only:** Perlin
  noise's axis bias is invisible at block scale, where blocks are
  axis-aligned anyway; at map scale, each octave in each key region is
  rotated by a rotation derived from the key, so the bias points a
  different way in each region and octave and no mountain ranges line up
  across the world (`worldgen/seed-keys`).
  **As built (v0.2.15):** not yet. The noise is FastNoise2 (`deps/noise`),
  SuperSimplex for the coarse 2D fields and Simplex for the caves, which
  replaced the first toy noise (its sinusoids showed artifacts at 120° and
  regular frequency bands). A field's octaves in a key region share one
  rotation, lacunarity is exactly 2 and there is no offset (owner,
  2026-12-05: the region offset dropped, since one offset can't separate
  nesting lattices), so the lattices nest. No offsets (owner,
  2026-12-09); a per-octave rotation is a possible fix if a grain shows,
  though not expected to be needed (`worldgen/seed-keys`).
- **The finest octave is where amplitude reaches a voxel:** with gain 0.5
  and spacing roughly halving, an octave's amplitude is about A₀·λ/λ₀, and
  octaves below about one voxel of amplitude flip almost no cells. Fine
  detail beyond that comes from fields with their own amplitudes (cave
  fields, `erosion`, detail noise, the per-voxel hash), not from the tail of
  one fBm.
- **Each field's octave range is a design choice,** not a given: its
  coarsest octave comes from its purpose (the scale of the largest feature
  it describes), its finest from where it stops mattering (amplitude below
  a voxel, or another field taking over), and its octave count is about
  log₂ of the two spacings' ratio. Preliminary ranges (lattice spacings):

  | Field | Coarsest | Finest | Octaves | Why it stops there |
  |---|---|---|---|---|
  | `landmass` | ~64k ft | ~8k ft | ~3 | only continents and coasts |
  | `uplift` | ~32k ft | ~1k ft | ~5 | where mountains rise; finer shape is `surface`'s |
  | `surface` | ~32k ft | ~2–4 ft | ~13–14 | relief larger than the ramp is all `surface`'s (`worldgen/dimension-profiles`) |
  | `erosion` | ~16k ft | ~256 ft | ~6 | smooth versus rugged at mid scales |
  | `overhang` | ~16k ft | ~2k ft | ~4 | patches of a few to tens of kilometres; the ramp's width needs no finer detail |
  | regional fields | ~64k ft | ~4–8k ft | 2–4 | climate varies over miles |
  | cave fields | ~256 ft | ~2–4 ft | ~6–7 | down to voxel scale |

  **v0.2.15 builds one set of octave ranges that differs from these:** two
  key tiers (near, octaves 512 down to 4; far, 262,144 down to 1,024), and
  `landmass` is one series of 17 octaves from 262,144 down to 4, not a
  coarse field apart from `surface`'s detail. `erosion` runs 262,144 down
  to 1,024. The ranges above stay the intent for the full field set; the
  built ones are tuning of Terra's toy generator (see "As built" under the
  primary fields).

- **Interpolation rule (preserves `core/worldgen-integer-domain`):** the one hard
  ban is **never linearly blend a categorical's IDs** — averaging category indices
  is meaningless (`(desert=3 + forest=7)/2 = tundra=5` is garbage; the IDs aren't
  a metric space). That is the *only* thing forbidden. It is NOT a ban on coarse
  categorical fields:
  - **Continuous fields** (temperature, moisture, alignment=0.3, …) interpolate
    normally between grid samples. Default **trilinear**; upgrade a specific
    field to smoothstep/cubic only if visible grid-aligned creasing shows
    (likely for regional fields with sharpish transitions, e.g. an evil region's
    edge).
  - **Categorical fields may be evaluated at ANY granularity**, just like
    continuous ones — this is the same "different granularities for different
    fields" knob, applied to a derived categorical. A coarse categorical (classify
    once per grid cell / chunk corner, voxels take the category by
    nearest-grid-point / region assignment) is legitimate and cheap; it never
    invents a category absent from the corners, so no garbage. Classifying
    per-voxel (interpolate the continuous *inputs* to each voxel, then classify)
    is just the max-smoothness, max-cost end of the SAME knob, not a requirement.
  - **Smoothness across a categorical boundary comes from blending CONTINUOUS
    values derived from the category, never the category itself.** Sample the
    categorical coarse, then derive continuous per-category *membership weights*
    (or material/quantity values) and blend THOSE — e.g. a coarse "cactus"
    vs "forest" selection on the sample grid, then smoothly blend a continuous
    cactus-density→tree-density value across the seam. (Most
    features skip the categorical entirely and read the fields directly,
    `worldgen/field-driven-features`.) The discrete category is
    chosen at the end (or the blended continuous material is used directly). This
    honors the ID-ban (we blend quantities, not indices) while giving smooth
    transitions at coarse classification cost.
  - **The gate still applies:** any discrete classification is a
    `core/worldgen-integer-domain` decision. The requirement is
    same-machine, same-binary, same-SIMD-level determinism, with the
    fastest SIMD path (`invariant/cartographer/same-machine-determinism`).
    Masking low bits of the inputs would not make classification identical
    across machines: it only moves the boundary (`deps/noise`). Continuous blending
    is derived-side and needs no gate.

  Short form: **blend continuous values (incl. category-derived weights) at any
  granularity; never blend category IDs; the discrete classification is the gate.**

- **Tiers (cost-control):** a conceptual field lives in the cheapest tier that
  works.
  1. **Primary fields** — independent multi-octave noise on their own sample grid.
     The real cost; keep the count small and the spacing as coarse as each field
     tolerates.
  2. **Derived fields** — cheap math over primaries (combine, threshold,
     gradient). No new noise.
  3. **Discrete / integer fields** — integer-domain hashing, not noise (structure
     seeds, territory). Reproducible by construction.
  - **Tier discipline:** a new field is derived or discrete UNLESS it demonstrably
    needs independent noise.
  - **Dual-purpose mandate:** gameplay fields must also influence worldgen
    (terrain, materials, features) — one evaluation serves both. No
    gameplay-only noise fields if avoidable.

- **Primary fields (sampled, plus the per-dimension bias), with default sample-grid spacing intent:**
  - `surface` — a 2D height field `surface(x,y)`. Its only job is to parameterize
    the Earth-like dimension's bias by depth below it (the model in the
    header; details in `worldgen/dimension-profiles`): it sets *where the ground
    tends to be*, while the uniform 3D noise supplies the actual terrain. 2D by
    nature. Not used in bias-free (no-sky) dimensions. It is not called
    `elevation` because it parameterizes a bias; the elevation itself is
    emergent. **Two parts**:
    - **The large scale is derived, not sampled:**
      `S(landmass, uplift, erosion)`, shaped by curves rather than being one
      self-similar fBm, which would give the same kind of hills everywhere.
      Its inputs are coarse (continents, mountain masses, ruggedness), so
      recomputing `S` at a node from its inputs' composed fields is cheap.
    - **The detail is conventional fractal terrain:** `surface`'s own
      octaves, added to `S`, from the scale where the shaping curves stop
      down to a few units, with amplitudes modulated by the large fields
      (`erosion` for smooth or rugged, `uplift` for mountain detail).
    So `surface = S(landmass, uplift, erosion) + detail`, and only the
    detail is a sum of octaves that composes level by level.
    - **Scale** (owner, 2026-12-09: the earlier figures, peaks to 10,000 ft
      and landmasses 6–12 miles across, were guesses; these are the scale
      tuned by eye in v0.2.15, still to be tuned by feel): **landmasses
      about 15–30 miles across** (`landmass`'s coarsest octave 262,144 ft,
      continents about 25 miles), so the middle of a large one is ten or so
      miles from the sea, with smaller islands and larger lobes from the
      noise. The land itself mostly under about 3,000 ft. **Mountains
      mostly to about 5,000–6,000 ft**, rarely higher, up to the declared
      ceiling of 8,192 ft, where the rare peak clamps; sea depths to match,
      down to −8,192 ft. **Two kinds of mountain:** broad massifs on the
      continents' high ground, and narrower, winding ranges that cross the
      land and meet the sea in headlands and islands; their crests are
      sharp and their sides cut by terraced cliffs in places. Where each
      kind rises is set by the fields (open). The coarse octaves (about
      1,000 ft and longer) are drawn everywhere in view
      (`world/octave-pyramid`), and from any high point a view usually
      includes coastline and sea.
    - **Coast profile:** a height curve over `landmass` gives deep ocean, a
      steep continental slope, a shallow and flat continental shelf, the
      coast, and lowland plains rising inland.
    - **Rare drama**: `uplift` is mostly zero and occasionally high;
      where it rises, a ridged term scaled up to about 10,000 ft raises
      peaks, and the same below sea level gives rare trenches. `erosion`
      still sets smooth versus rugged at mid scales.
    - **Reaches nearly to block scale**: Terra's bias
      is a cap with a narrow ramp (`worldgen/dimension-profiles`), so the 3D
      noise moves the ground only within the ramp and every hill and slope
      larger than it comes from `surface`. Its octaves therefore run down to
      a few units; they are 2D, so even the fine ones are cheap.
    - Prior art: Minecraft (1.18 onwards) shapes terrain from continentalness,
      erosion and peaks-and-valleys fields through splines.
  - `landmass` — continent scale, 2D: land versus ocean,
    and how far inland or offshore; the input to the coast profile. Coarsest
    levels only.
  - `uplift` — (added) a rare-mountain and trench mask, 2D: a low-frequency
    field through a high threshold, so mostly zero, with its own ridged term
    where it rises. Coarse to mid levels.
  - `temperature` — regional horizontally, with an optional slow VERTICAL
    gradient (colder up high) a coarse 3D sample grid captures for free. Crops, mobs,
    survival pressure. With poles (proposed, `worldgen/poles`), it is a
    curve over the latitude coordinate φ plus this regional noise.
  - `moisture` — regional; with temperature, the main input to vegetation and
    ground-cover response curves (`worldgen/field-driven-features`). Coarse 3D.
  - `erosion` — fine-ish horizontal; flatness vs. ruggedness independent of the
    `surface` bias (so terrain isn't boringly height-correlated).
  - `overhang` — 2D, regional: how strongly the surface tends to cliffs,
    shelves, arches and cave mouths (karst, sea cliffs, canyons); it sets
    Terra's bias's ramp and crust (`worldgen/dimension-profiles`), so
    overhanging and floating terrain follows it. Deliberately not
    `weirdness`, so natural overhangs can appear anywhere. Coarse levels
    only.
  - The regional gameplay fields (`weirdness`, `alignment`, `yield`,
    `liminality`, `savagery`, `habitation`, `antiquity`) are
    `worldgen/regional-fields` (`design/regions.md`).
  - **As built (v0.2.15, Terra's toy generator; a first version, with
    placeholder numbers):** the surface is not yet `S(landmass, uplift,
    erosion) + detail`. One per-octave engine (`worldgen/terrain-shaping`)
    builds the height from `landmass` (one series from 262,144 ft down to
    4, so the 2D height reaches the 3D with no separate `detail`),
    ridged `mountains`, a terrace control and `erosion`, plus two style
    fields. `erosion` is a full-scale field that moves relief around
    rather than a separate smooth-or-rugged mask. The mountains' two
    triggers (a field of ranges and the continental high ground) stand in
    for `uplift`'s rare drama, and no coast profile, shelf or trench is
    built: coasts come from where mountains meet the sea. `uplift`,
    `overhang`, `weirdness` and `detail` are off (the crust is
    impenetrable, so no true 3D terrain yet; `overhang` returns when it can
    be made to work). Height is declared to −8,192 to 8,192 ft and
    clamped. The coast profile, `uplift`'s rarity and trenches, and the
    two kinds of mountain above remain the design intent, to be revisited
    when the toy generator is replaced.
  (Note: the former `openness` field is just the zero-bias case of the unified
  density model (`worldgen/dimension-profiles`), not a separate field.)

- **Volumetric cave fields (2) — the fine-3D cost outlier:**
  - Caves need FINE resolution in ALL THREE axes (near per-voxel) — the only
    fields that do, and by far the most expensive. We commit to **noise-only
    caves** (no path-based carvers).
  - **Two primary 3D noises** (`cave_primary`, `cave_secondary`); cave
    *morphologies* are DERIVED by thresholding/combining them, not separate
    primaries:
    - *spaghetti/noodle* — carve a thin shell near an iso-value (optionally both
      noises near-zero AND-ed → thin tunnels through 3D space);
    - *cheese* — carve where a single noise exceeds a high threshold → large
      caverns.
  - **Cost is controlled by LOD + masking:**
    - `world/progressive-lod` defers caves entirely — distant terrain is a
      coarse level that never samples cave noise; caves are evaluated only when
      a box refines to interior-detail LOD. This is what makes 3D caves affordable.
    - Cheap regional fields MASK the expensive sampling: don't evaluate cave
      noise above the surface (from `surface`) or where a depth/`weirdness`
      gate says "no caves," so average cost ≪ worst case.
  - Pairs with fluids (`sim/fluids`: flooded caves/aquifers)
    and
    `yield` (exposed ore in cave walls → extraction → `data/entity-ledger`).

- **Derived fields (examples, not noise):** there is no `biome`
  classification: features read the fields directly
  (`worldgen/field-driven-features`), and a soft classification such as
  "jungleness" is derived on demand only where gameplay needs it. `slope` (gradient of the surface/density field), `danger`/`threat` (from alignment, savagery, weirdness,
  remoteness, stabilization field — what `mobs/spawning` reads, NOT its own
  noise).

- **Discrete / territorial (NOT noise):** civilization influence / territory is
  emergent discrete state (seeded capitals spreading influence, neighbor-
  dependent borders) — structurally like the stabilization-field spread, not like
  a sampled continuum. Parked as an open discrete subsystem (see
  `open-questions`); do not force it into the noise-field list.

- **V2 bookmark:** a VECTOR field (`flow`/`ley`/`current`) — direction, not a
  scalar — would unlock wind, water current, ley lines, migration/propagation
  bias. Genuinely interesting but a V2 concept; noted, not committed.

## worldgen/field-driven-features — No official biomes: features are parameterized directly on combinations of noise fields, through soft conditions

- Decision: there is **no authoritative biome classification**. Terrain,
  vegetation, ambient effects and decorations are each **parameterized
  directly on COMBINATIONS of the raw noise fields**: e.g. cactus on
  hot + dry + low, bromeliads on cold + dry + high, an ambient effect on
  humid + warm. Each condition in a combination is soft (a sigmoid on one
  field, `core/soft-thresholds`), and the combination is a **soft AND** — the
  product of its conditions' sigmoids (each in [0, 1]) — so a feature's
  suitability is high only where all of its conditions hold and falls off
  smoothly as any one fails. (A soft OR, where one is wanted, is
  1 − Π(1 − cᵢ).) The suitability then drives the feature's density or
  probability. Quantizing to official biomes is
  hard categorization with its own problems (biome blending) and loses
  information; reading the fields directly incurs neither.
- **Mush is controlled by steepness, not by categories.** A condition's steepness
  sets how wide a transition is: shallow gives gradual ecotones, steep gives
  crisp, memorable regions, and a hard boundary is just the limit. Crispness is
  therefore tunable per feature (and per feature pair) without a categorical
  step — `core/soft-thresholds` applied consistently. This is how `core/earned-vastness` is met:
  distinct, perceptible places come from steep shoulders where they're wanted.
- **Coherence comes from shared inputs.** Flora, ground cover and ambience
  that respond to the same moisture and temperature fields stay correlated
  because they read the same values; no category is needed to bundle them.
  Features may be **clustered ad hoc, or not**, as design wants (e.g. a group of
  "hot + dry" features tuned together).
- **Two separate things replace "biome":**
  1. **Artistic prototypes** — design-time evaluation targets, not system
     objects. "Do our deserts feel like deserts?" is a review and playtest
     question judged against reference intent; nothing in the engine knows the
     word "desert". Fixing a wrong-feeling combination is a curve adjustment.
  2. **Quantitative classification on demand** — "jungleness" as a soft
     membership computed from the fields, added **only when gameplay calls for
     it** (e.g. a player wants a map to a jungle), derived, never stored, never
     fed back into generation (`core/authority-derived-split`).
- **Rarity and distribution** are properties of the field distributions and
  transfer functions, measured directly by sampling field histograms over a
  large area ("what share of land has moisture > x at temperature > y") and
  tuned by adjusting curves.
- **Discrete outcomes still go through the gate:** where a curve output decides
  something discrete and reproducible (place a cactus or not, which
  architectural style), it is read through `core/worldgen-integer-domain`; the
  interpolation rule in `worldgen/noise-fields` (never blend category IDs) still
  applies to any discrete selection a feature makes.
- **Fits the machinery:** response curves are declarative per feature in the
  content grammar (`data/grammar`), like `sim/process-kernels`; evaluation is
  per voxel and purely local, with no classification pass.
- Open: the curve families and their parameters; the grammar syntax for
  declaring a feature's response; tooling for field-histogram measurement.
- **Idea bank: strange places from field combinations** (proposed; not
  committed). Each is a combination of
  fields plus at most one mechanism, not a biome category:
  - **Acid rainforests:** realistic in kind (volcanic regions produce acidic
    rain); a rainforest (high moisture and temperature) downwind of volcanic
    geology, amplified by `weirdness`. Acid dissolves carbonate rock, so
    limestone becomes karst (sinkholes, etched pinnacles, caves,
    `geology/*`), with acidic pools and waxy or glassy plants. Mechanism:
    acidity as a geology-driven input to weathering, so exposed metal
    corrodes faster (`sim/random-ticks`' weathering closed forms); a slow,
    forgiving pressure (`core/realistic-in-kind`).
  - **Entropical islands:** tropical islands where order decays faster.
    Mechanism: a regional **decay-rate multiplier** read by
    `persist/diegetic-persistence`, with costlier stabilization: beautiful
    places that are hard to hold. The disorder shows in the appearance
    channel (shimmering, subtly scrambled textures from the hash), not in
    stored noise, so `worldgen/metered-information` holds. Islands come from
    the ocean profile plus `surface`; the entropy could derive from
    `weirdness` and `liminality`, needing no new field. Ethics: faster decay
    in a chosen, legible place is consistent with
    `persist/presence-not-absence` while basic stabilization stays
    affordable there.

## worldgen/dimension-profiles — One unified density-field FORM; per-dimension content (bias + noise fields + feature response curves) is the character

- Decision: Terrain is defined by ONE model *form* in every dimension: a
  thresholded **signed density field**
  `density(x,y,z) = bias(x,y,z) + Σ amplitude·noise(...)`, solid where
  density > threshold, open otherwise. What is **universal is the FORM** (this
  equation, thresholded; one unified evaluation; no separate 2D-heightmap code
  path — the Earth-like heightmap is just one choice of bias). What is
  **per-dimension is the CONTENT**: a dimension is defined by its
  **(bias profile + noise field set + per-feature response curves)** — all
  three, not bias alone. Different dimensions have different worldgen *objectives* (the
  Terra wants naturalistic surface; Enigma/dungeon wants challenge-carving;
  Aether wants alien otherness), so they legitimately use different
  fields and different feature response curves, not one shared field set
  reparameterized.
- **Sky and directional light are part of the profile** (`render/shadows`):
  whether a dimension has a sun/moon, a lit sky, neither,
  or something else. The generator also answers sun/sky exposure for terrain
  that isn't loaded, via octave-bounded evaluation.
- Why this model (over a separate 2D heightmap path):
  - **Embarrassingly parallel / GPU-native — independent of whether fields are
    shared.** Every term is a pure function of the voxel's own coords; no voxel
    reads another. This holds whether dimensions share a field set or each has
    its own — per-dimension fields do NOT touch parallelism (the parallelism comes
    from per-voxel purity, not from noise being identical across dimensions). Maps
    to a compute shader with zero inter-thread communication (ties to
    `sim/fluids`).
  - **It is where the field has moved** (Minecraft 1.18, No Man's Sky, Enshrouded,
    etc.): gradient + warped noise, thresholded.
  - **It unifies surface, caves, overhangs, floating masses, and voids** into one
    evaluation — no "stitch caves onto a heightmap" seam.
- **Shared infrastructure, per-dimension content.** What's common across
  dimensions is the *machinery* — the density-field evaluator, the per-field
  sample-grid/interpolation cost model (`worldgen/noise-fields`), the integer-domain
  gate for discrete decisions (`core/worldgen-integer-domain`), the local-
  interface structure-placement primitive. What's per-dimension is the *content
  plugged into it*: which fields, their sample grids, the bias, the feature
  response curves.
  Terra's field set is "Terra's fields," not "the fields." A new
  dimension defining its own generator is expected, not an exception — and
  `core/earned-vastness` says this is exactly where a dimension earns its vastness
  (a distinct generator, not a reskin). Noise is not uniform across
  dimensions with only the bias changing: the parallelism win doesn't need
  field uniformity, and dimensions have different worldgen objectives.
- Cost discipline (consistent with `worldgen/noise-fields`): the `bias`/gradient
  must be **analytic or coarse-sampled low-frequency** — never another fine noise
  — so the composition stays in the established per-field sample-grid cost model.
- **The gradient/bias is the dimension parameter.** Example profiles:
  - **Earth-like (Terra): a profile in depth below `surface`**. Signs: a
    positive bias pushes towards solid, a negative one
    towards air, and zero leaves the 3D noise alone to decide. With
    `d = surface(x,y) − z` the depth below the 2D height field, the bias is
    a function of `d` and of slow regional 2D fields, in Terra the 2D
    terrain field **`overhang`**: how strongly the
    surface tends to cliffs, shelves, arches and cave mouths, as in karst,
    sea cliffs and canyons. It varies in patches of a few to tens of
    kilometres, and is deliberately not `weirdness`, the gameplay field of
    strangeness (`regions.md`), so natural overhangs can appear anywhere.
    Whether `weirdness` should raise `overhang` is to revisit later, for
    instance once provinces bias both:
    1. **Above the surface** (`d < 0`): strongly negative, so air, reached
       over a **ramp** of width `w(x,y)` above `surface`. Inside the ramp
       the noise can still reach above the cap: shelves, arches and, where
       the ramp is wide, floating islands. Narrow in most of Terra, wide
       where `overhang` is high.
    2. **Just below it, a kink to positive:** a solid **crust**, strongly
       positive, so the surface is intact rather than riddled with holes.
       Cave mouths break through only where the noise beats the crust;
       weaker crusts where `overhang` is high give more of them.
    3. **Deeper, falling back towards zero,** so the 3D noise dominates and
       the deep world is caves and masses, possibly about half solid far
       down; how the profile varies with depth is open and doesn't affect
       the surface.
    The profile needn't be a smooth sigmoid: piecewise linear is fine, and
    cheaper. Relief bigger than the ramp comes from `surface`, so `surface`
    carries octaves down to a few units (`worldgen/noise-fields`); the 3D
    noise adds shelves, mouths and texture at the surface, and the caves
    below it. The realized surface is still the threshold crossing of
    `bias + noise`, NOT `surface(x,y)` read back: the 2D field sets where
    the ground is, the combined field is the truth. (A linear
    `bias = z − surface` would make the deep world solid and leave all
    relief below about 64–256 units to the 3D noise, with overhangs
    possible almost anywhere.)
  - **Floating / sky-island ("upside-down") dimension:** a **one-sided downward
    dissolve** — terrain up top that frays into islands and then into nothing as
    z descends (biased towards open air at low z, solid band up high, with
    the noise breaking the underside into islands). World above, void below. This
    is the chosen flavor for the floating dimension.
  - **Endless cliff:** bias depends on a HORIZONTAL axis (solid where x<0, open
    where x>0, sigmoid transition) → a wall extending forever in y and z. Shows
    the "gradient" is any smooth low-frequency bias, not strictly vertical.
  - **No-sky / solid medium (cave world, underdark):** `bias ≈ 0` everywhere, so
    the noise alone decides solid/open → caverns and masses throughout. (This is
    the former `openness` field — now just the zero-gradient case of the unified
    model, not a separate field.)
- **Goal: no system should REQUIRE the concept of "surface."** In a unified
  density-field world where some dimensions have no surface (floating, no-sky,
  deeply 3D), any surface-dependent system is a special case that breaks dimension
  uniformity. So "ground Z at (x,y)" is NOT an input systems consume — it is at
  most a local optimization a system computes for itself. Target designs:
  - **Structure gen** attaches to **density features found by LOCAL query**, not
    to a surface height: a structure seeds at a location and discovers its own
    anchor by sampling the local density field (nearest solid/air interface, a
    flat-enough patch, a cavern floor, a cliff face). Surface, cave, and
    floating-island structures then share ONE placement primitive — "find a
    qualifying local interface" — differing only in which interface they request.
    Works identically in every dimension.
  - **Pathing is fully 3D** (walkable = solid-with-air-above, discovered locally),
    which the world already demands (caves, overhangs, floating terrain;
    `core/chunk-locality`). A pather needing "the surface height" is implicitly
    assuming a 2.5D world; we avoid that. Surface-Z may serve only as a *seeding
    hint* to start a search near the top, never as a requirement.
  - Unifying principle: **systems query the density field LOCALLY rather than
    consuming a precomputed global summary of it.** "Surface height" is a 2.5D
    summary; a 3D-uniform design prefers local interface queries.
- **Surface-Z cache is demoted to an optional self-managed optimization.** Not
  required, not blessed — a system MAY memoize its own local queries if profiling
  warrants, but nothing is *designed to need* it, and a dimension where "surface"
  is ill-defined simply never has one. No system branches on "does this dimension
  have a surface."
- **Why the gameplay demand is gone (unlike Minecraft):** Minecraft needs cheap
  authoritative surface/sky height because spawning, crops, and light all read
  it. Here those are decoupled — spawning keys off the stabilization field
  (`mobs/spawning`), and lighting is presentation-only (`light/visibility-only`).
  So "sky visibility" and "surface height" also decouple: sky visibility is a
  presentation/ambience query (open air above, for weather/skybox/AO), surface
  height a placement convenience — neither authoritative, neither the same lookup.
- **Acknowledged cost (this is a real constraint, not a free win):** 3D
  navigation is more expensive than 2.5D surface-following (larger search space),
  and local-interface structure placement is more complex than stamping at
  `height[x][y]`. We accept that cost because dimension uniformity is worth it,
  and we actively prefer surface-free designs over reaching for surface-Z as the
  easy default.
- **Far Lands note:** a bias defining a bounded solid region can structurally
  reach a void edge far out; the world is already bounded at ±10⁹
  (`coords/f64-authoritative`), and per-dimension bias choices decide whether an
  edge is reachable/meaningful. Not a bug to design around — a property of the
  chosen bias.

## worldgen/local-generation — Decide each cell from what is computed at the cell; avoid probing neighbouring samples or columns

- Decision (owner, 2026-12-04): keep world generation as local as we
  reasonably can and keep local probing to a minimum. A cell's content is
  decided from the fields evaluated at that cell (its density, its depth
  below `surface`, its hashes), not by searching its column or its
  neighbours for a result to react to. Where the probe would have made a
  decision exact, take the field's bias into account in a test at the cell
  and accept some randomness in the outcome.
- Example: grass. Searching each column for its topmost solid cell gave
  grass exactly one cell thick on every exposed top. The rule now is
  grass where a solid cell is within a unit of `surface` (or above it, on a
  shelf), dirt to `kSoilDepth`, stone below (`terra::material`). Grass under
  a cave cut just below the surface is lost, and grass depth varies a
  little. Both are accepted.
- Why:
  - **Every level of detail can run the same rule.** A coarse block has no
    column of fine cells to search; a test at the cell works the same at
    any cell size, so coarse and full-detail terrain agree on materials
    without a separate approximation.
  - **Cost and parallelism.** A cell that reads only its own inputs needs no
    apron of extra samples and nothing from other cells
    (`worldgen/dimension-profiles`: every term is a pure function of the
    voxel's own coordinates).
- **Kin:** `core/closed-form-first` prefers evaluating a value directly to
  stepping towards it; this is the same preference applied to space, and
  more specific: direct evaluation at the cell over searching around it.
- **Scope:** terrain cells. Feature placement that genuinely needs an
  interface (a structure's anchor, above) may still query locally, but such
  queries should be rare and bounded, and a decision a cell can make by
  itself should never need one.

## worldgen/terrain-shaping — A few fields with many octaves, shaped per octave in our own code; novelty within an overall-realistic landscape

- Decision (owner, 2026-12-05): terrain variety comes from **a few noise
  fields with many octaves**, interacting, rather than from many fields
  each aimed at one geographic feature over a narrow range of scales. A
  shaping field has one clear role (a character such as `k` for the
  per-octave sigmoid, or how strongly a place is a mountain range), and
  the variety emerges from how it modulates the octaves it applies to.
  - Precedent: Minecraft (since 1.18) shapes its whole terrain from a
    handful of low-frequency parameter fields mapped through splines;
    Musgrave's multifractals (ridged, hybrid) get their character from
    how octaves interact, not from more fields.
  - Why: fewer fields means fewer seed keys (`design/seed-keys.md`), a
    level of detail that stays consistent (every node either samples an
    octave or omits it), cheaper sampling, and no seams where a
    separately placed feature meets the terrain around it.
  - Limits: emergent results are harder to steer, so tuning is a search
    by eye (scenario tuning, `terrain.gains` and kin, is the tool for
    it). Features that depend on what lies far away (rivers, drainage,
    lakes in basins, deltas) can't come from fields evaluated point by
    point; they would need a different kind of pass, an exception to
    `worldgen/local-generation` to be decided when we get there, not more
    fields.
- Decision (owner, 2026-12-05): **octaves are evaluated and shaped in our
  own code**, one at a time, where a field's shaping needs it, rather than
  through FastNoise2's fBm node, which sums them internally. The terrain's
  quality is central to the game, and the multifractals that matter for
  it (ridged, hybrid, heterogeneous, derivative-damped) are all defined
  per octave; the octave table already reasons per octave (tiers, keys,
  which octaves a level of detail samples).
  - Cost measured (v0.2.15 step h, Release `-O3`, with the first shaping,
    a sigmoid per octave on 18 `landmass` octaves): 1.07–1.17× the
    fBm-per-band time; at `-O2`, where the sigmoid loop wasn't vectorised,
    1.53×. The engine since built (below) was not re-measured at this
    level.
  - We own the speed: our loops rely on the compiler vectorising them at
    the SSE2 baseline; FastSIMD, which FastNoise2 itself uses, is the
    fallback if a loop grows past that. Debug must stay playable, so
    each such loop is measured there too.
  - Determinism is only what `invariant/cartographer/same-machine-determinism`
    asks: the same results on the same machine, binary and SIMD level.
    Across machines and builds the server is authoritative and corrects
    a client (owner: worth it for speed, as long as players hardly ever
    notice), so these loops take whatever floating-point flags are
    fastest; `-ffp-contract=off` measured no faster or slower anyway
    (clang 19, `-O3`, with and without `-march=native`).
- Rule (owner, 2026-12-05; v0.2.15 step i, revising an earlier rule that
  every shaping state how far it can move and steepen a value):
  **no bounds are derived from the generator's formulas.** The formula
  bounds (`omittedAmplitude`, `probeReach`, `surfaceMargin`, `shapedBound`)
  grew loose as shapings multiplied, and coupled the 3D to how the surface
  is generated. Instead the surface has a **declared range**, −8,192 to
  8,192 ft, clamped, with the contract that nothing solid lies above it
  (`world/octave-pyramid`), and nodes are classified from their own
  samples. Rare extremes clamp and are never fatal: a far
  surface tile spanning more than its 16-bit heights hold keeps its top and
  clamps its lowest up. A tuning that pushes many places to the range is
  detected by measurement (the share of samples at the ceiling), not by a
  proof.
- Decision (owner, 2026-12-05): **novelty within an overall-realistic
  landscape**, not pure realism as a goal. For a game, legibility and
  wonder count for more than geological accuracy, and pure realism tends
  to be monotonous at game scales.
  - What makes a landscape read as real is mostly a few cues: believable
    proportions (mountain heights against valley widths, slopes against
    the block size), water that behaves plausibly (no perched lakes,
    coasts that make sense), and some sign of process (valleys widening
    downstream).
  - Rule of thumb: realistic where the eye has strong expectations
    (water, coastlines, how mountains are built), novel where it doesn't
    (rock forms, how regions vary, what lies underground). Noise-made
    novelty that reads only as noise, alike at every scale, is the
    failure to avoid.
- Decision (owner, 2026-12-05): **three kinds of terrain, each a
  full-scale field, cross-faded by narrow-band fields.** fBm (`landmass`,
  weathered by erosion) for rolling, classic fractal terrain; ridged
  (`mountains`) for knife-edges and points, the highest ground and the
  steepest slopes short of cliffs; and terraces, cliffs at every scale
  from 1,000 feet and more down to a few, as a flavour mixed into the
  other two rather than a third surface in the max. Narrow-band fields
  (one octave each, sampled in full) only decide how the three combine.
  Escape hatches for the cost of the fine octaves exist (Wang tiles of
  pregenerated noise, cheaper noise for the near band), so three full-scale
  fields are affordable.
  As built in v0.2.15: the three share one engine (below), and the
  narrow-band fields are the trigger field (sampled in full) and the style
  fields; where mountains stand is decided by triggers on a ridged sum
  rather than by a cross-fade.
- Design (owner, 2026-12-05; built in v0.2.15 steps h and j for Terra's toy
  generator, tuned by eye, so the tunings are placeholders but the shape
  of the engine is the design): **one per-octave engine for the three.**
  - **The engine:** one pass, coarsest octave first, with no intermediate
    fields and no revisiting, for `landmass` (F), `mountains` (R), the
    terrace control (C) and `erosion` (E), after the two style fields. Per
    key region, the octave's positions in the region's frame go through
    one vectorised loop and one single-octave FastNoise2 call (seed + i, as
    its fractals do), blended over regions by weight before any nonlinear
    step; then the running states are updated in vectorised loops. The
    noise work equals FastNoise2's fractal nodes'; the extra is a pass over
    the running sums per octave. The grid sample, the point estimate and
    the tests' reference all run the engine, so they stay bit-identical;
    level of detail is where the loop stops. The trigger field and the 3D
    caves stay on FastNoise2's nodes. Noise tiers: near (octaves 512 down
    to 4) and far (262,144 down to 1,024), with no continental or mid tier.
  - **F:** F is `landmass`, one series at gain 0.5 from 262,144 (top
    amplitude about 2,800 ft) down to 4 (the near tier's gain is 0.65, so
    the rough patches show). Each octave is added after its erosion factor
    and terracing.
  - **E** (owner, 2026-12-05: erosion as a full-scale field read per
    octave, kept apart from C so the two don't couple): a decaying sum
    Eᵢ = decay Eᵢ₋₁ + nᵢ over the octaves from 262,144 to 1,024 only, so
    the finer octaves read E as it stands there and vary by patches, not
    at their own scale (rougher in some places than others). Each landmass
    octave is scaled by 1 − dᵢ to 1 + dᵢ along a smoothstep of Eᵢ/σᵢ, dᵢ a
    per-octave contrast table (0 for the two coarsest octaves, rising
    through the hills to about 0.9 for the finest), applied after the
    octave's terracing, so it varies cliff heights too. The mean factor is
    1: erosion moves relief around and doesn't change its amount. (The
    first version's far, mid and near curve points averaged 0.55,
    flattening the terrain; they are gone, as are `erosionDetail` and the
    percentile machinery.)
  - **R and the mountains:** R is a ridged sum, rᵢ = 1 − 2|nᵢ|, weighted
    across octaves (FastNoise2's weighting, run across all of them), from
    65,536 down to 4, linear (no exponent), centred. M = height × R / A + L,
    A the ridged octaves' summed amplitude and L `landmass`'s first two
    octaves (the lift, so inland ranges stand higher than coastal ones).
    Where mountains stand is decided by **two triggers**, combined as the
    larger: *ranges*, β·D + γ·min(L, 0), D from a trigger field T at
    262,144 and 131,072 (D is highest along T's winding zero lines), buried below sea
    level at the continental rate γ; and *continental*, γ·min(L − level,
    0), so mountains stand on high ground and are buried below it. The
    triggers only offset M: the height is the base plus the smooth soft
    excess of M over the base, land and sea alike. Mountain edges are a
    contour of a many-octave sum, ragged at every scale like a coastline.
  - **C:** a decaying sum Cᵢ = decay Cᵢ₋₁ + nᵢ (owner, 2026-12-05: decay,
    as E's, in place of a gain), never part of the height; each
    octave's terracing mix from it, mᵢ = smoothstep((C − t) / w), so the
    patches nest: coarse octaves set regions, finer ones vary within
    them. **F and R take separate mixes** (owner, 2026-12-05), so mesa
    country and ledged mountains don't always coincide.
  - **Terracing:** each octave's own contribution is quantised before it
    is added (owner, 2026-12-05: not the running sum, for less strict
    strata and more lenticular cliffs), from the 65,536 octave down, by a
    stair that only lowers (its tread at the step's foot; a centred one's
    lips stood as walls along every step contour). A cliff is as tall as
    its octave's amplitude allows (hundreds of feet from the far octaves, a
    foot or two from the finest), so the levels nest: horizontal strata,
    ledges and shelves, and mesas where the coarse mixes are high.
  - **Winding** (owner, 2026-12-05): a cliff's size comes from its octave
    and its line from finer ones, so cliffs don't run long and straight:
    an octave's stair is taken of its contribution plus that of the next W
    finer octaves of its field, so the cliff follows that sum's contour
    while the step stays the octave's. W varies by place from two
    continental **style fields** (`landStyle` and `ridgeStyle`, regions
    tens of miles across): landmass winds by thirds of its style (0, 2, 3
    finer octaves); the ridged octaves are untraced over the lower half of
    theirs and wind by 0 and 1 in the quarters above; borders are blended,
    so there is no seam. One style is mostly in view at a time.
  - **Flats by truncation: dropped** (owner, 2026-12-05): designed (one
    lowering-only stair of the landmass sum at absolute levels after a
    truncation octave), not built; winding and the styles gave the
    variety it was for, steppe-like ground included.
  - **Coasts from the mountains** (owner, 2026-12-05): no coast rule. Plain
    coasts are where no trigger raises the base, and mountainous ones
    (headlands, islands, drowned valleys) where a range meets the sea. In
    place of two coasts mixed by a `ranges` field, belts, a shelf's
    smoothstep damping, trenches and cuts, all gone.
  - **Known issue, deferred** (owner, 2026-12-09): **spires** from ridged
    terracing. A lowering-only stair meets the surface at every step
    boundary, so a ridged summit whose value falls in a riser's band keeps
    its height while its flanks are cut by most of a step. Winding doesn't
    prevent it. Options are a finer top octave for the terraced ridged
    ones, a smaller step on the coarse ones, or accepting rare ones as
    hoodoos.
- **Kin:** `worldgen/field-driven-features` (features read combinations of
  fields directly, no categories) is the same preference applied to what
  sits on the terrain; `worldgen/dimension-profiles` keeps the form of the
  density field fixed while its content varies.

*(The dimensions themselves (the set, their identities and cosmology) live in
`design/dimensions.md`.)*
