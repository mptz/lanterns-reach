# Poles and temperature, and a cache the Cartographer keeps by place

Status: **for review** (drafted with the owner after v0.2.44, arc 5).
Proposed for v0.2.46 (after v0.2.45's voxel AO; not yet in `versions.md`).
It builds `worldgen/poles` and `worldgen/site-sets` (`design/regions.md`)
and the `temperature` field (`design/worldgen.md`,
`worldgen/noise-fields`), with the fixes below, and settles the
Cartographer's cache (`design/cartographer.md`, "Deferred and open").

## Why

- **Temperature's extremes are places** (`worldgen/poles`): pole sites
  give cold caps a traveller can walk toward and warm belts between them,
  hours apart rather than days.
- **Three uses now:**
  1. an input to **grass selection** (the eight grass kinds,
     `tools/textures/grass.py`, are for ranges of temperature and
     moisture; only `grass_meadow` is placed today);
  2. the **vegetation line** on mountains: where it is too cold, no soil
     or grass, bare stone and scree;
  3. the **snow line** on mountains and near the poles, which needs snow
     and ice blocks.
- **Slow data wants caching:** pole sites and latitude change over tens of
  miles, and recomputing them for every node is waste. How the
  Cartographer caches them, without following players, is the second half
  of this proposal.

## Poles

### As designed (`worldgen/poles`, `worldgen/site-sets`)

- **Pole sites** are a thinned Poisson point set per dimension (Matérn
  type II hard-core thinning) in lookup buckets: each bucket hashes, under
  its key, to a Poisson-distributed count of candidates at hashed
  positions, and a candidate with a higher-hashed one within radius r is
  dropped. Integer hashes, so the sites are bit-identical everywhere.
  No gap-fillers: a gap reads as tropics.
- **Spacing** about 2¹⁷–2¹⁸ ft (25–50 miles; placeholder): a pole hours
  from the equator.
- **Latitude** φ = d₁ / (d₁ + d₂), d₁ and d₂ the distances to the nearest
  and second-nearest poles: 0 at a pole, 0.5 on the **equator**, the set
  equidistant from two poles (a network of warm belts). Domain-warped
  distances and a smooth minimum keep caps from reading as circles and the
  equator from showing Voronoi kinks.
- **Temperature** is a curve over φ (a narrow, steep cold cap, a broad
  warm band), plus slow regional noise and a lapse rate with altitude.
- **Secrecy by distance:** pole sites on a key tier of their own,
  released out to about two pole spacings; the compass (later,
  `tools/compasses`) reads φ's gradient, from the server beyond that.

### Fixes

- **φ without a cliff at the lookup radius.** The design sets φ = 0.5
  where no pole lies within the lookup radius R, so φ would jump where the
  nearest pole leaves it. Capping both distances instead,
  φ = min(d₁, R) / (min(d₁, R) + min(d₂, R)), reaches 0.5 smoothly as d₁
  nears R, and a wide gap is tropics with no edge.
- **Triple junctions are not hotter** (owner). Where three pole cells
  meet, d₁ = d₂ = d₃ and φ = 0.5, as anywhere on the equator; the design's
  "hottest where three pole cells meet" didn't follow from φ and is
  dropped from `worldgen/poles`.
- **Cost:** scanning buckets is a few dozen hashes per point, too much at
  every 2D sample. φ and the curve are slow, so they are evaluated on a
  coarse world-aligned lattice of columns (as the geology's, 256 units
  to start) from the sites near the request, gathered once, and
  interpolated per column; the lapse rate is applied per column with the
  column's own surface (cheap, and where the detail is).
- **Keys:** the seed keys have two tiers (near, far). Pole sites get a
  **polar tier** of their own (key spacing about the lookup radius), and
  every request's declared reach (`invariant/cartographer/declared-reach`)
  grows to the lookup radius in that tier only: cheap for a sparse tier,
  but `requiredKeys` and the key-reach tests change with it.

### Temperature's uses

- **Moisture comes with it** (owner): `moisture`, a slow regional 2D field
  (in `worldgen/noise-fields`' primary set), on the same coarse lattice as
  temperature.
- **Grass.** Each kind stands for a range of temperature and moisture
  (`tools/textures/grass.py`): tundra cold; moor cool and wet; meadow cool
  to warm and moist; prairie temperate and seasonally dry; steppe
  semi-arid; desert warm and arid; savanna warm and seasonally dry; sward
  warm and humid. All eight are placed, chosen per column as the highest
  of smooth preferences over the two fields (as rock is). The
  kind is chosen per column from continuous fields, so its contacts don't
  follow chunk faces; the grasses' chunk budget is the chunk-variety
  proposal's vegetation half, later.
- **The vegetation line.** Where the column's temperature (after the
  lapse rate) is below a threshold, the soil layers thin out and stop:
  bare stone and scree above, tundra grass in the band just below. The
  layers' thicknesses already come per column (`worldgen/soil-layers`), so
  temperature scales them.
- **The snow line.** Colder still, snow on the top of the column (on
  stone, scree or grass), and ice on the sea and on cave water where it is
  colder than freezing. Steep faces stay bare (snow doesn't hold on
  cliffs), by the same slope bands as the soil's. **New blocks** (owner),
  full blocks, raw, textures in `tools/textures/`:
  - **snow**, possibly a couple of kinds (fresh, and old or wind-packed);
  - **ice**: opaque blue ice, and translucent ice with an opaque
    placeholder for it at a distance (as the coarse water bands stand in
    for static water, `render/transparency`).

## A cache the Cartographer keeps by place

### Today

The Cartographer is stateless but for its key cache: every request
samples its own grids, and no fields stay resident. The design allows a
cache for work shared across chunks, on one condition,
`invariant/cartographer/invisible-cache`: a hit equals recomputation,
eviction at any moment changes nothing, and two threads computing one
entry is benign. Its structure and eviction are open.

### What is cached

**World-aligned tiles of slow data,** each entry a pure function of its
tile and its keys:
- the pole sites of each lookup bucket;
- later, φ and temperature tiles on their coarse lattice, province lookups
  and other slow data.

Rules:
- **A tile is computed on its own world-aligned grid,** never from the grid
  of whichever request needed it first (the rule that makes the geology's
  lattice agree across nodes), so every hit is bit-identical to a
  recomputation.
- **A tile's keys lie within the declared reach of every request that
  reads it,** so caching changes no request's keys.
- **Computed outside the lock, inserted under it;** a duplicate
  computation is benign (the existing guideline).
- **Checked** by sampled regeneration's cold-cache variant.

### Freeing: swept by the Surveyor, not least-recently-used

- **Entries are kept until a sweep frees them.** The Surveyor periodically
  calls the Cartographer's **sweep**, passing the **regions to keep**
  (viewpoints to start; later bases, spawn and other places of interest).
  The Cartographer widens each region by each cache kind's own reach
  (pole sites matter out to the lookup radius; a φ tile less far) and
  frees what lies outside them all. The regions are an argument of the
  call, used during it and not stored.
- **Who knows what:** the Surveyor decides what matters; the Cartographer
  decides how far each of its caches must reach for it. Neither learns the
  other's concepts, and the Cartographer still knows nothing of players.
- **Freeing safely:** an entry a request is using must outlive the sweep
  (reference counts or the concurrency model's grace periods,
  `sim/concurrency-model`); a sweep frees in one batch.
- **The call:** only goal actors' and function actors' turns call the
  Cartographer (`worldgen/cartographer`), so the sweep is a call from the
  Surveyor's own work, with no reply. If a sweep is quick (a scan and a
  batch handed to a grace period), it runs in the Surveyor's turn; if it
  grows, it is a function actor of its own, run on the worker pool. Open:
  which, measured when built.
- **A size cap only if needed:** the first caches are small (pole sites
  are a few numbers a bucket), so between sweeps memory barely grows. If a
  cache later holds something large (structure plans), a cap drops the
  entries farthest from the last regions given (the oldest, before any),
  so a burst (fast travel, an Aether route) stays bounded without waiting
  for a sweep.

### Considered

| | Least-recently-used | Kept until swept (chosen) |
|---|---|---|
| Results | invisible | invisible |
| The hot path | bookkeeping on every access, under a lock shared by the workers | lookups and inserts only; the cost in a periodic batch |
| What is kept | what was touched recently: an idle player's area can go while others move | what lies near the regions that matter now, however recently touched |
| Memory | a hard bound | grows between sweeps (a cap if a cache is large) |
| Coupling | none | the regions, as a call's argument, not stored |
| Freeing safely | entries freed while requests run, one by one | the same need, once a sweep, in a batch |

Also rejected: **ancestor data in the request** (the roots' fields kept
by the tree, `world/surveyor`; not built): ties the cached data to which
nodes the Surveyor keeps, and so to the view. **Precomputing around spawn
or players:** couples the cache to locations directly.

## Tests and measurements

- φ continuous (no jump at the lookup radius), 0 at poles and 0.5 on the
  equator; the sites bit-identical from any request; the polar tier's
  keys within every request's declared reach.
- The cache: hits equal recomputation (the cold-cache check); a sweep
  frees what lies outside the widened regions and nothing in use.
- Measured: the land's share by temperature band; the grass kinds'
  shares; snow and bare ground above the vegetation and snow lines; the
  cost per node with and without the cache; the cache's size after a
  walk and a jump.
- The owner's look on the GPU: caps, the equator, snowy peaks, grass by
  climate.

## Open

- Spacing, r, the lookup radius and the curve's shape; whether triple
  junctions are hotter (above).
- The grass kinds' bands over temperature and moisture; moisture's
  wavelengths.
- The vegetation and snow lines' thresholds and the lapse rate.
- How many snow kinds; where each ice is placed (blue ice on old, deep
  ice; translucent on fresh water ice).
- The polar tier's key spacing and release radius (with the compass,
  later).
- Whether other dimensions have poles (the Aether and Enigma may have
  none).
- The sweep in the Surveyor's turn or a function actor of its own; its
  period.
