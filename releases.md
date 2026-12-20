# Release notes

Per point release: the choices made where `versions.md` left something open
(the simplest reversible option each time, so revisit freely), the results of
verification, and measurements. How to build and run is `BUILD.md`; what a
release is meant to do is `versions.md`. Once an arc closes, its notes move
to `attic/` and a short, dense summary stays here.

## Tagging a release
A point release is tagged `vX.Y.Z` (annotated, `git tag -a`) on the commit
that closes it. That commit sets `project(beacon VERSION X.Y.Z)` in
`CMakeLists.txt`, so the window title, the F1 overlay and the Vulkan app
version match the tag, and marks the release closed in `versions.md` and
here. Documentation commits after it aren't tagged. The tag message is the
release's title and claim from `versions.md`. Tags are pushed only when the
owner says so.

## Retired branches
A branch whose work is done is merged into `main` (a fast-forward where it
can be), tagged `archive/<branch>` (annotated) on its tip, and deleted with
`git branch -d`. The tag message says what the branch was for and where its
record is. `git tag -l 'archive/*'` lists them apart from the `v*` releases.
Pushed, like release tags, only when the owner says so.

## v0.1 (closed 2026-11-04)
The build notes for v0.1 through v0.1.9 are history in
`attic/build-notes-v0.1.md`.

## v0.2.0 to v0.2.8: arc 1, the chunk payload (closed 2026-11-29)
The per-release summaries, v0.2.8's notes and the detailed notes for
v0.2.0–v0.2.7 are in `attic/releases-v0.2-arc1.md`. What still holds from
them:
- Clang only, `-Werror`, `-Wthread-safety`, `-ffp-contract=off`; frame
  pointers in every build.
- Mesh-path invariants are fatal checks in every build; captures are
  compared by visible difference (`tools/compare_captures.sh`).
- The engine is Beacon; the game and project are Lantern's Reach.

## v0.2.10: preparation for terrain (closed 2026-11-29)
Design and specification only; no code changed but two comments and the
version.
- **Words:** "seam" means a visible joint only (`net/client-server-seam`
  became `net/client-server-boundary`); "cut" is not used, the term is
  mosaic.
- **One tree spans the view** (`world/surveyor`): fixed, world-aligned
  2¹⁷ roots, at most 3×3 loaded; column nodes (2D, four children) by
  default; cube nodes (3D, eight children) at most 2¹³, near viewers, in
  weird regions, where players have built and where content places them.
  Terra's constants are hard-coded for now.
- **What nodes keep:** below the roots, metadata and a mesh only, ancestors
  of the mosaic included; fields and Bricks exist only while a mesh is
  built; roots keep their fields, so regenerating any node is one
  Cartographer request from its root. Exceptions: the Vicinity's Bricks,
  edited chunks' blobs, a sibling set being refined.
- **Terra's bias** (`worldgen/dimension-profiles`): a piecewise-linear
  profile in depth below `surface`: a cap with a ramp above, a solid crust
  just below, falling towards zero deeper; `surface` is a shaped base plus
  detail octaves down to block scale.
- **Simulation distance** 128, 256 or 512 blocks: an isotropic sphere that
  bounds absorption, not membership, with heuristics choosing what runs.
- **The look** (`render/terrain`, "A′"): real blocks to about 256 units,
  2- and 4-unit coarse blocks to a handover at about 1,024, a block-shaded
  surface with face-weighted shading beyond; the radii are runtime
  settings, the real-block radius at least the simulation distance, and
  real blocks to the handover ("A") are kept as the comparison. A coarse
  block takes its topmost visible cell's material. Coarse blocks beyond
  the handover are arc 7 (v0.2.60–.65), if wanted; the final review moved
  to v0.2.70.
- **Arc 2 is v0.2.10–.19:** v0.2.12 split into blocks (.12) and far
  surfaces (.13); far cube nodes drawn from their height field in v0.2;
  rung steps by hysteresis alone (no TAA in v0.2); v0.2.14 keeps up at
  walking speed single-threaded.
- **Worldgen palettes** (`worldgen/cartographer`): the Cartographer's Bricks
  hold its own worldgen materials, translated to interned state ids
  outside it. Water is blue glass until fluids; BLAKE3 is the crypto hash
  for seeds and keys.
- **v0.2.11 and v0.2.12 detailed** in `versions.md`, with their build
  choices confirmed by the owner.

## v0.2.11: the Cartographer API and the toy pyramid (closed 2026-11-29)
- **Step a, the library and its boundary:**
  - `beacon_cartographer` (`src/cartographer/`) holds the API: node boxes
    (column or cube, aligned, 2⁶ to 2¹⁷, cubes at most 2¹³), requests,
    owned move-only results (empty until steps d and e), and the entry
    guard's single-threaded stand-in, `EntryScope`. `beacon_core` links
    it; it doesn't link `beacon_core`.
  - `tools/check_includes.py` (the `include_boundary` test) follows quoted
    includes transitively from `src/cartographer/` and allows only the
    standard library, glm, BLAKE3, Tracy and its listed project headers;
    `include_boundary_rejects_fixture` checks that a source including
    `chunk_world.h` fails. `no_direct_output` now covers `src/`'s
    subdirectories.
  - Worldgen materials and palettes (`cartographer/worldgen_material.h`);
    `WorldgenTranslation` in `beacon_core` interns a palette's blocks once
    and remaps a Brick's palette, moving its index words
    (`mapBrickEntries` in `brick.h`). It is fatal for a palette that names
    air, an unknown block, a material twice, or two materials as one state.
  - A `worldgen` log channel; `worldgen.request.column` and `.cube`
    (counts and `_us` timings) and `worldgen.request.size64` to
    `.size131072` in the registry.
  - Request metrics are counted by kind and by node size, and timed by
    kind only (not by kind and level), to keep the registry's metric
    count down.
  - Checks: ctest passes, Debug (30) and Release (29).
- **Step b, stub keys and the key cache** (`cartographer/seed_keys.h`):
  - The world seed is BLAKE3 of the seed string; non-ASCII seeds are
    rejected until normalisation is decided. Stub keys are BLAKE3 key
    derivation (`blake3DeriveKey256`, `uid.h`) over the world seed,
    dimension, tier, grid and region.
  - `uid.cpp` moved from `beacon_core` into its own `beacon_uid` library,
    which the Cartographer links, and `uid.h` joined its allowed headers
    (owner: better than skipping the helper).
  - Tiers near, mid and far at spacings 2¹⁰, 2¹³ and 2¹⁷, with odd offsets
    379, 3,011 and 48,611, so no two tiers' boundaries coincide and none
    lies on a node boundary. Each tier's top node size equals its spacing.
  - `blendAt`: weight 1 inside a region, a linear ramp over a band of an
    eighth of the spacing around each boundary, a product over axes (at
    most 4 regions for columns, 8 for cells). `fieldParams`: a field's
    seed and rotation per region (about z for 2D fields, uniformly random
    for 3D), by BLAKE3 keyed with the region's key.
  - `requiredKeys`: for each tier the request's chain reaches, its columns
    over the tier's top ancestor widened by the grid's overhang and half
    the band; far-tier cells over the roots' regional span (z within
    ±2¹⁶); near and mid cells for cube requests. At most 3×3 columns and
    3×3×3 cells per tier, as `worldgen/seed-keys` says. With fixed offsets
    and aligned ancestors the half-band widening never matters; it is
    kept as a margin.
  - `KeyCache` (kept until restart, under a short lock; a region given two
    different keys is fatal) and `KeyView`: a lookup outside the declared
    set that isn't in the cache is fatal in every build, and every
    undeclared lookup is fatal in debug builds. `generate` returns
    `NeedsKeys` with the missing declared keys, and the result once they
    are given.
  - The undeclared-key case is tested in-process through the throwing
    fatal handler, as the other fatal checks are, not as an
    `expect_failure` run.
  - Checks: ctest passes, Debug (30) and Release (29). The reach test
    fails when `requiredKeys` drops a tier at its top size (checked by
    breaking it on purpose).
- **Step c, the toy generator** (`cartographer/toy_noise.h`,
  `cartographer/terra_toy.h`):
  - **Toy noise:** an octave is the mean of three sinusoids of its
    wavelength (120° apart about z for 2D fields, three orthogonal axes
    for 3D), turned by the key region's rotation and a per-octave one,
    phases from the field seed plus the octave index. It stays within ±1
    and changes by at most 2π·δ/λ over δ. `FieldSampler` blends it over
    key regions through the request's `KeyView`, caching each region's
    field parameters.
  - **Fields:** 2D `landmass`, `uplift`, `erosion` (normalised to a total
    amplitude of 1) and `detail` (A = λ/8, about 128 units in all, down
    to 2 units); 3D `weirdness` (regional, folded into the roots, rising
    weakly with height) and `caves` (256 down to 4 units).
  - **Lacunarity 2** (owner), not the spec's "about 1.9": wavelengths
    halve, so each field adds one octave per level, evenly, which suits
    the pyramid (no octave oversampled, no level that adds nothing). Two
    octaves in a bin, or none, is no goal in itself; real noise will
    produce both, since `worldgen/noise-fields` keeps its lacunarity near
    but not exactly 2 against lattice artifacts, and the toy's sinusoids
    have no lattice. The binning's handling of both is tested on made-up
    wavelengths. (1.8 was tried first, to make the toy produce them.)
  - **Binning:** the largest node size at most 32λ (two samples per
    wavelength on a 64-sample grid), or the roots for 2¹⁶ and up. The
    design's other condition (refined by the time the octave is drawn,
    about 125λ) is approximated: by the level rule a level at 32λ is
    refined within about 128λ. A bin's tier is near up to 2¹⁰, mid up to
    2¹³ and far above, matching `requiredKeys`.
  - **`surface`** = a coast profile on `landmass` (−600 to +120 units, sea
    level at 0), plus ridged mountains up to 1,600 units where `uplift` is
    near zero, damped by `erosion`, plus `detail`. The slopes used for
    bounds are 6,100, 3,600 and 600 units per unit of each field, and a
    test samples that they hold.
  - **The bias**, piecewise linear in depth d below `surface`. It is 0 at
    the surface. Above, it ramps to a cap of −1.5 over 4 units (48 where
    fully weird). Below, it rises to a crust of 1.5 within one unit (0.6
    where weird), holds to 8 units, and falls to a floor of 0.25 by 40.
    The caves' total amplitude is 1, so no hole reaches through the crust
    outside weird regions, cave mouths can open where weird, and nothing
    is solid above the ramp.
  - **Materials:** grass on the topmost solid above sea level, dirt to 4
    units, stone below; gravel instead of grass and dirt under the sea;
    water (blue glass) in open air below sea level, never in caves.
    Terra's worldgen palette translates against the shipped blocks.
  - `beacon_tests --terrain-bins` prints the table:

    ```
    field      octave   wavelength   amplitude   bin (node size)  tier
    landmass        0      65536.0      0.5161           131072  far
    landmass        1      32768.0      0.2581           131072  far
    landmass        2      16384.0      0.1290           131072  far
    landmass        3       8192.0      0.0645           131072  far
    landmass        4       4096.0      0.0323           131072  far
    uplift          0      32768.0      0.5161           131072  far
    uplift          1      16384.0      0.2581           131072  far
    uplift          2       8192.0      0.1290           131072  far
    uplift          3       4096.0      0.0645           131072  far
    uplift          4       2048.0      0.0323           131072  far
    erosion         0      16384.0      0.5161           131072  far
    erosion         1       8192.0      0.2581           131072  far
    erosion         2       4096.0      0.1290           131072  far
    erosion         3       2048.0      0.0645           131072  far
    erosion         4       1024.0      0.0323            32768  far
    detail          0        512.0     64.0000            16384  far
    detail          1        256.0     32.0000             8192  mid
    detail          2        128.0     16.0000             4096  mid
    detail          3         64.0      8.0000             2048  mid
    detail          4         32.0      4.0000             1024  near
    detail          5         16.0      2.0000              512  near
    detail          6          8.0      1.0000              256  near
    detail          7          4.0      0.5000              128  near
    detail          8          2.0      0.2500               64  near
    weirdness       0     131072.0      0.5333           131072  far
    weirdness       1      65536.0      0.2667           131072  far
    weirdness       2      32768.0      0.1333           131072  far
    weirdness       3      16384.0      0.0667           131072  far
    caves           0        256.0      0.4115             8192  mid
    caves           1        128.0      0.2469             4096  mid
    caves           2         64.0      0.1481             2048  mid
    caves           3         32.0      0.0889             1024  near
    caves           4         16.0      0.0533              512  near
    caves           5          8.0      0.0320              256  near
    caves           6          4.0      0.0192              128  near
    ```
  - Checks: ctest passes, Debug (30) and Release (29).
- **Step d, composition** (`cartographer/compose.h`, `cartographer/grid.h`):
  - **Requests** name a node, or its children (four columns, eight cubes,
    or a column's cube children over a z range the caller gives, at most
    16 high), and carry the root's data, the only ancestor data that
    exists between requests. Every request composes its chain from the
    root in one call. A root's own request has no ancestor.
  - **Grids:** below the roots, 64 samples per axis over the box, plus the
    far edge and a two-sample apron (69 per axis); at a root, the 2D fields
    at a spacing of 1,024 (133²) and `weirdness` at 4,096 over z within
    ±2¹⁶ (37³). Samples lie on the world lattice of their spacing. They are
    stored as float and composed in double.
  - **The recursion:** the parent's field interpolated by the 4-point
    Dubuc–Deslauriers kernel, then the level's octaves in index order.
    Interpolation is separable (x, then y, then z, each sum from zero in
    index order), and `beacon_cartographer` and `beacon_tests` build with
    `-ffp-contract=off`, so every sample is the same expression whatever
    grid it is computed in. Root to 2¹⁶ is a copy (both at spacing 1,024).
  - **3D noise starts at the cube ceiling:** a cube node's `caves` chain
    starts at the 2¹³ cube containing it (`world/octave-pyramid`). The
    regional `weirdness` stays on the roots' grid; step e reads it at any
    point by direct tricubic interpolation, one formula (the spec's open
    question, whether regional fields use the same kernel).
  - **Results hold every 2D field at the node's spacing:** "a field with
    no octave in a level's bin isn't copied" is moot when node data is
    transient. A chain computes every level anyway, and holding the field
    is what step e's `surface` and bias need.
  - **Children** are cut from one grid at their spacing over the parent's
    box (or the column's z range), sharing internal aprons; 2D fields are
    composed once per footprint.
  - **Checks** (`cartographer_composition`, its own ctest entry, 37 s in
    Debug): every 2D sample, and sampled 3D ones with the apron's corners,
    of roots, single nodes from 2¹⁶ to chunks in two roots, and children
    of every kind, match a reference that evaluates the recursion per
    point from the root, memoized, without grids, to the bit. Each child
    cut from a shared grid matches its own request. A cold Cartographer,
    keys given in reverse and requests shuffled, gives the same bits.
    Changing one kernel weight by a part in a million fails both the 2D
    and the 3D checks. Bad requests are fatal: another root's data,
    children of a chunk, a misaligned z range, cube children above 2¹³.
  - **Toy noise prepared once per region and octave** (directions, phases)
    and cached in `FieldSampler`: a cube chunk's chain went from 627 to
    360 ms. About half of what is left is `sin` itself.
  - `beacon_tests --time-cartographer` (Release, the HD 620 machine's
    CPU, one thread):

    ```
    root (2D fields, regional 3D)                    84.39 ms     474.7 KiB in 1 node(s)
    column 2^16 (chain of 1)                          0.26 ms      74.8 KiB in 1 node(s)
    column 2^10 (chain of 7)                          3.46 ms      74.8 KiB in 1 node(s)
    column chunk 2^6 (chain of 11)                    5.62 ms      74.8 KiB in 1 node(s)
    cube 2^13 (3D chain of 1)                        53.67 ms    1358.1 KiB in 1 node(s)
    cube 2^9 (3D chain of 5)                        281.82 ms    1358.1 KiB in 1 node(s)
    cube chunk 2^6 (3D chain of 8)                  359.37 ms    1358.1 KiB in 1 node(s)
    children: 4 columns of 2^9                        5.76 ms     299.1 KiB in 4 node(s)
    children: 8 cube chunks                         378.72 ms   10864.7 KiB in 8 node(s)
    children: 2^10 column to 2^9 cubes, 2 high      761.63 ms   10864.7 KiB in 8 node(s)
    ```
    A cube chunk then cost eight full 69³ levels of 3D noise (2.6 M
    samples), about 140 ns a sample with the toy's three sines.
  - **Each chain level narrowed to what the level below reads** (owner,
    2026-11-29): its region aligned out to its own spacing, not the whole
    ancestor's grid, the two-sample apron covering the kernel's reach
    (checked by the interpolation's fatal bound). The values are the same,
    so the composition test passes unchanged:

    ```
    root (2D fields, regional 3D)                    59.93 ms     474.7 KiB in 1 node(s)
    column 2^16 (chain of 1)                          0.25 ms      74.8 KiB in 1 node(s)
    column 2^10 (chain of 7)                          0.86 ms      74.8 KiB in 1 node(s)
    column chunk 2^6 (chain of 11)                    0.74 ms      74.8 KiB in 1 node(s)
    cube 2^13 (3D chain of 1)                        55.82 ms    1358.1 KiB in 1 node(s)
    cube 2^9 (3D chain of 5)                         78.28 ms    1358.1 KiB in 1 node(s)
    cube chunk 2^6 (3D chain of 8)                    9.04 ms    1358.1 KiB in 1 node(s)
    children: 4 columns of 2^9                        3.24 ms     299.1 KiB in 4 node(s)
    children: 8 cube chunks                          79.67 ms   10864.7 KiB in 8 node(s)
    children: 2^10 column to 2^9 cubes, 2 high      435.79 ms   10864.7 KiB in 8 node(s)
    ```
    A cube chunk's chain fell from 360 to 9 ms, and a column chunk's from
    6 to 1 ms. What's left is mostly the output level's own grid and the
    `sin` of each level's octave. (A correction: the first account here
    said the bias would decide most samples far from the surface. It
    decides only above the surface, certainly air past the ramp, and a
    thin crust certainly solid. Deeper, the caves noise decides. Deep
    terrain stays cheap because the Surveyor doesn't ask for nodes nobody
    can see, `world/surveyor`, not because of bounds.)
  - Checks: ctest passes, Debug (31) and Release (30).
- **Step e, bounds, heights and Bricks** (`cartographer/terrain.h`):
  - **Density** = bias(`surface` − z, profile(weird share)) + caves. The
    weird share is per column, read from the roots' `weirdness` at the
    surface by direct tricubic (Catmull–Rom) interpolation: the design's
    ramp width w(x, y), and one formula at any point. Column nodes take
    the caves as zero (owner).
  - **A cell of a Brick at spacing s takes the sample at its minimum
    corner,** so cells at every spacing share positions.
  - **Certainty** of a cube node: `Mixed`, `Air`, `Water` or `Solid`.
    `Water` was added: a certainly-air box below sea level and above the
    surface everywhere is open sea, and a child flagged only as air would
    have lost its water. Per sample, the bias's range over the surface's
    remaining movement (the detail octaves to come, plus the coarse
    fields' through their slopes) is added to the caves' value, widened
    by the caves still to come. Between samples, the cubic kernel can
    overshoot, so both margins add an eighth of the samples' spread. That
    margin is a placeholder, checked, not proven. A certain child of a
    sibling set holds its flag and nothing else.
  - **Surface bounds** per node (low, high, widest ramp): what a planner
    uses to choose the z range of a column's cube children.
  - **A column node's top** per sample of its 2D grids: s · round(surface
    / s), its material (grass above sea level, else gravel), and the
    water's level.
  - **Bricks** for every non-certain cube node at its spacing. Materials
    follow the top rule: each column's top is its highest solid sample
    under air near the surface, else the surface itself. Each cell's
    material is that at its topmost point, so a coarse cell at the top is
    grass, not dirt. Chunk-sized leaves carry the Brick's content digest
    over worldgen materials.
  - **Checks** (in `cartographer_composition`):
    - 600 seeded columns over stacked full-detail chunks: the topmost
      solid lies within [height − 2, height + ramp + 1] of the column
      node's height. Outside weird regions the crust from 2 to 7 units
      down has no hole. Top materials are right; water lies over sea
      floors. The run's columns were 300 land, 300 sea, 100 weird.
    - Each Brick's cells are its density's sign (sampled), and its digest
      is its own.
    - The tops of coarse Bricks at 2 and 4 units hold their top material.
    - Children of cubes over land and sea, above, at and below the
      surface band: 28 air and 4 water children, each checked against a
      chunk-sized leaf inside it at full detail. The cube ceiling high
      above is all air. No child came out certainly solid (the crust is
      thinner than any child here).
    - A chunk's translated Brick has the same digest made alone or as a
      child.
    - Making `classify` call air too eagerly fails 148 checks against full
      detail.
  - Timings with content (Release, plugged in; the step d numbers were
    within a few percent):

    ```
    root (2D fields, regional 3D)                    63.85 ms     647.7 KiB in 1 node(s)
    column 2^16 (chain of 1)                          1.27 ms     121.5 KiB in 1 node(s)
    column 2^10 (chain of 7)                          2.96 ms     121.5 KiB in 1 node(s)
    column chunk 2^6 (chain of 11)                    1.59 ms     121.5 KiB in 1 node(s)
    cube 2^13 (3D chain of 1)                        64.30 ms    1422.3 KiB in 1 node(s)
    cube 2^9 (3D chain of 5)                         91.41 ms    1390.3 KiB in 1 node(s)
    cube chunk 2^6 (3D chain of 8)                   22.05 ms    1358.3 KiB in 1 node(s)
    children: 4 columns of 2^9                        5.58 ms     485.9 KiB in 4 node(s)
    children: 8 cube chunks                         155.44 ms    6952.4 KiB in 8 node(s)
    children: 2^10 column to 2^9 cubes, 2 high      518.44 ms   11122.5 KiB in 8 node(s)
    ```
    Content (bounds, classification, the Brick) costs a cube chunk about
    13 ms over its 9 ms chain. That is the per-column surface and
    tricubic weirdness, computed three times (bounds, classification,
    Brick), and the per-sample density; sharing the columns is an easy
    later saving.
  - `cartographer_composition` takes about 58 s in Debug, beside the 42 s
    equivalence entry.
  - Checks: ctest passes, Debug (31) and Release (30).
- **Step f, checks and the dump tool:**
  - **Sampled regeneration** (`Cartographer::setRegenerationInterval`,
    `checkPending`): every Nth successful request records a fingerprint,
    BLAKE3 over everything its result holds (grids, tops, the Brick's
    digest, bounds, certainty). Pending checks run in batches of eight in
    a shuffled order. Each regenerates the request and its root from
    scratch with a cold key cache holding only the declared keys, given
    in reverse. A mismatch is counted (`worldgen.regeneration.checks`,
    `.mismatches`), logged, and fatal in debug builds. Debug builds check
    every 16th request, release none, by default. Test-only:
    `CartographerTestAccess` (pending count, corrupting a fingerprint).
    Tests: every request of a mixed set checked with no mismatch; a
    corrupted fingerprint found (fatal in Debug, counted in Release).
  - **`beacon --dump-terrain DIR [--seed TEXT] [--at X,Y]`** (no window, no
    GPU; `terrain_dump.h`) writes:
    - `bins.txt` and `summary.txt`;
    - `root.png`;
    - two overviews around the viewpoint, at 64 and 16 units a pixel;
    - `level-<size>.png` for every column level at the viewpoint;
    - x–z slices of Bricks at 1, 4 and 16 units a cell, with the full
      detail density;
    - the same slices at the weirdest land column of the root.

    A spec deviation: the seed and viewpoint are flags, not a scenario's
    (scenarios gain `world.seed` in v0.2.12). The `dump_terrain` ctest
    entry runs it and checks every file (about 10 s in Release, 50 s in
    Debug).
  - **First look** (seeds "lantern", "a", "b"; 5.3 s each in Release):
    - **The first dump drew rounded block tops,** not the surface. A
      column node's top is rounded to its block size, 1,024 units at a
      root, so land under 512 rounded to 0 and showed as sea. Roots looked
      10–15% land and uniformly high, and the first account here called
      land "mountainous almost everywhere". The maps now show `surface`.
    - **`columnTop`'s material and water now follow the surface** (owner
      question: "should root.png be about 50% land?"). Before, the same
      rounding made low coastal plains gravel sea floor at coarse levels.
    - **Measured over five seeds:** land is 42–49% of a root, exactly the
      share of `landmass` above the coast's 0.025 (`landmass` has mean
      about 0 and spread 0.23), and grass tops match. A test now checks a
      root's land share, its grass and the low land the rounding hid.
    - **Roots show islands and coasts,** green lowlands and brown-grey
      mountain interiors.
    - **Weird regions are rare and patchy:** none on land in "lantern"'s
      root (the weirdest land column is 0.24 weird), one patch at sea in
      "b"'s, and two thirds of "a"'s 8 km overview.
    - **The detail octaves show a fine regular speckle.** That is three
      sinusoids per octave; FastNoise2 replaces them in v0.3.
    - Sea floors, materials, water and caves look as specified.
  - **Measurements** (Release, the HD 620 machine, one thread; requests
    in `--time-cartographer` above):
    - Bytes per result: a root 648 KiB (its fields, about the "few MB"
      for 9 roots), a column node 122 KiB, a cube node 1.36 MiB, of which
      the Brick is up to 128 KiB. All transient but the roots'.
    - Chain to one chunk from the root: 22 ms as a cube, 1.6 ms as a
      column.
    - Certain children: in the bounds test, 28 air and 4 water of 80
      children over land and sea; none solid, the crust being thinner
      than any child tested.
    - Cubic against linear: interpolation is about 3% of a chain's time
      (perf), so linear would save at most about half of that; the
      cubic kernel stays.
    - "Chunk cells decided by bounds" is moot as built: a chunk's level
      holds no caves octave, so its cells come from interpolation and the
      bias, exactly.
  - Checks: ctest passes, Debug (32) and Release (31).
- **Closing** (owner, 2026-11-29):
  - The owner judged the dumps good (acceptance 9).
  - Weird terrain stays rare and patchy, as wanted, so the weird
    thresholds (0.35 and 0.6) stay.
  - `tools/headless_check.sh` passes all 78 runs, and the 58 captures are
    identical to v0.2.8's (`cap-028`): nothing drawn changed.
  - ctest passes, Debug (32) and Release (31).
- **Later, a naming note (owner):** a `_core` library should be one the
  Cartographer can depend on, but `beacon_core` holds world, game and
  meshing code. `beacon_core` can keep its name if the shared, worldgen-safe
  pieces (`beacon_uid`, and the headers the Cartographer is allowed today)
  gather in a `beacon_util` (owner, 2026-11-29). For v0.2.19, or earlier if
  similar issues keep coming up.

## v0.2.12: two trees (closed 2026-12-04)
The build log, step by step through the designs it passed (one tree with
conversion, placeholders, one chunk per column, the 2D in pieces), is in
`attic/v0.2.12-history.md` with the specification as it evolved. What
holds at the close:
- **Choices where the spec left room:** reverse-Z depth = near / z,
  cleared to 0, `GREATER`; a mesh's cells are 2^cellLog2 units, scaled in
  the vertex shaders; column nodes meshed as blocks in slabs of 64 cells
  (6-bit packed positions); roots not meshed (always split within the
  view radius); the Cartographer's chunk-top estimates (`chunkTops`) for
  nodes up to 2¹⁰; a cube node's children start from its own data;
  requests masked to the children wanted; data kept while building capped
  at 128 MiB; replanning at 16 units of movement; 4 ms of building a
  frame after a first frame that builds the 2D in full; captures of
  terrain scenarios wait until the terrain is whole, at most 3,000 frames.
- **Owner decisions (2026-12-03, 2026-12-04):** the 3D is for the look
  only; artifacts assessed before handled (no skirts); two trees, the
  Surveyor marking out and the tree building; the quadtree coarse, cheap
  and far (distance to z = 0, capped at the handover, round far edge); no
  2D-3D transition finer than a column node; holes left to visibility
  (no filling-in); the full headless check only by agreement.
- **Removed on the way:** the Cartographer's conversion
  (`Produce::Convert`, `childKind`, `childZMin/Max`), skirts, placeholders
  and their scenario, the 2D pieces, filling-in, `weirdnessAt`, the
  removed-flags table, `--time-mesh`, and stats nothing read.
- **Measured** (Release, lavapipe; `--time-3d`, `--diag-3d`, captures):
  at `far-field.json`'s camera, marking out about 1.4 ms; 601 column
  nodes, the 2D in 1.1 s over 157 requests; 64 chunks (one per chunk
  column), the 3D in 2.2 s over 35 requests, at most 39 MiB kept while
  building; whole by frame 34 with 61 chunks meshed (120k quads) in about
  30 ms. Over the two test cameras, 88 of 122 chunks have a cell column
  open at the bottom (holes, accepted until v0.2.13). At 1,500 up nothing 3D is made. Earlier, the
  2D far field alone drew in-game at 46–55 fps on the HD 620.
- **Checks:** ctest passes in Debug (33) and Release (32); acceptance
  criteria 1–5 (`versions.md`) pass; 6: the owner judged the look and
  frame time on the HD 620 (mid-50s fps, GPU-bound; view-frustum culling
  moved into v0.2.13 for it). The full headless check was not run (by
  agreement, `BUILD.md`).

## v0.2.13: visibility feedback (closed 2026-12-04)
- **Debug kept playable** (owner, 2026-12-04: Debug runs at 2–3 fps for
  the first 12–15 s, then about 38 fps; no expensive checks in Debug).
  The cause was building: a Cartographer request is never cut short, and
  at -O0 one took 3–14 times its Release time (8 cube chunks: 0.79 s
  against 0.14 s), so every frame that built anything stalled. The
  Cartographer library is now compiled at -O2 in Debug too, with its
  checks and debug info (`CMakeLists.txt`); without contraction its bits
  are unchanged (the composition tests pass against their unoptimised
  reference). 8 cube chunks now take 0.27 s in Debug; under lavapipe a
  Debug `ground-3d.json` is whole by 13 s (was 62 s; Release 12 s).
  Sampled regeneration was already off in the terrain tree. Requests
  longer than the 4 ms budget still drop frames while terrain builds, in
  Release too, until the Dispenser's workers.
- **Guesses** (owner, 2026-12-04): the terrain tree picks the 3D chunks it
  makes before any visibility signal from a set of switchable guesses
  (`Terrain::Guesses`). The seed is on: the 3×3×3 cube of chunks around
  the viewpoint's chunk (`Surveyor::plan` sets the focus). The top chunk
  of each column is kept but off, to be used alongside other guesses.
  When all 27 seed chunks are air (flying), nothing is hidden and the 2D
  shows. Chunks outside the seed are left as gaps within the 256 sphere
  until the signals arrive (`far-field.json` shows one in the foreground).
  `ground-3d.json` makes 16 chunks with mesh, `far-field.json` 9; at
  1,500 up none are made. ctest passes in Debug (33) and Release (32).
- **a. View-frustum culling** (`frustum.h`, `Renderer::buildRecords`): the
  frustum's planes from the view-projection (the infinite far plane
  dropped, leaving 5), each item's box 64 cells a side from its origin at
  its cell size; items wholly outside aren't put in the record list.
  Generic: every mesh, terrain or not. `render.cull: false` (scenario)
  turns it off; `render.records_drawn` and `render.records_culled` are
  gauges. Under lavapipe (Release), with and without culling:
  `far-field.json` 232 of 688 items drawn, G-buffer pass median 129 ms
  against 233 ms; `ground-3d.json` 244 of 695, 233 ms against 287 ms.
  Both captures are identical with and without (0 pixels differ). The
  renderer has no shadow pass, so the main pass is the only one culled.
  Unit tests: inside, outside, straddling each plane, the near plane, no
  far plane. ctest passes in Debug (33) and Release (32). The frame time
  on the HD 620 is the owner's to judge.
- **b. Gap candidates and no 2D below the surface.**
  - **Candidates:** the lighting pass's sky branch (depth still the clear
    value) tests the view ray through the near plane; below the horizon
    it adds 1 to a per-frame counter (an atomic in a host-visible buffer,
    read and zeroed when the frame slot comes round, a barrier to the
    host at the end of the command buffer). The device now requires
    `fragmentStoresAndAtomics` (the HD 620 and lavapipe have it; step c's
    pick needs it too). The gauge `render.gap_candidates` counts pixels,
    ring and far edge included (a measurement, not a gate). The Right
    Alt+G feature `gaps` paints candidates magenta. At `far-field.json`'s
    camera: 227,868 candidates (25% of 1280×720), most of them the
    foreground gap; a thin line at the horizon (the far edge) and
    single-pixel specks in the distant 2D, which look like pinholes
    between column blocks, show too. The normal view is unchanged (0
    pixels differ); Debug under validation reports nothing.
  - **No 2D below the surface's lowest point:** `terra::lowestSurface()`
    is the coast profile's floor (−600) less the detail field's whole
    amplitude: −728. The 2D rounds a top to its node's spacing, so the
    view uses that less half a root's spacing (1,024): from below
    z = −1,752 no column node is drawn (`TerrainView::lowest2DTop`). Unit
    test `testBelow2D`: none drawn just below, some just above.
- **"Gaps", not "holes"** (owner, 2026-12-04, matching Right Alt+G): the
  feature `gaps`, the gauge `render.gap_candidates`, and the v0.2.13
  entry's terms (gap candidates, the gap signal, `gaps.json`).
- **2D skirts restored** (owner, 2026-12-04, after seeing seams; removed
  in the v0.2.12 cleanup): at a column node's edge a side reaches
  `kSkirtCells` (2) below the neighbour's top from the apron, and the
  neighbour's top is lowered by that before the "is it lower" test, so a
  side is drawn unless the neighbour is two or more cells higher (the old
  skirt skipped the side wherever the apron showed the neighbour as high,
  which a coarser neighbour can draw lower). At `far-field.json`'s
  camera the single-pixel specks in the distant 2D are gone; gap
  candidates 227,868 → 222,045; skirt sides now show along the hidden
  2D's edge around the foreground gap. The far edge's line at the
  horizon stays (nothing beyond the view radius). `testColumnMesh`
  checks the skirt at an edge with a level and a lower neighbour.
- **The far edge isn't a gap** (owner, 2026-12-04: dip the critical
  angle): a candidate's ray must drop more than
  `TerrainView::gapSlope(z)` = (z − the 2D's lowest top) / 2¹⁷ per unit
  across, so it reaches that top within the view radius; shallower rays
  may pass the far edge. At `far-field.json`'s 640 up, (640 + 1,752) /
  131,072 ≈ 0.018, about 1.0°; about 5° at 10,000 up; 0 below that top. A push constant (`LightingPush`, now 128 bytes,
  the guaranteed minimum). At `far-field.json`'s camera the line at the
  horizon is gone (126 pixels); gap candidates 222,045 → 221,919.
- **c. Gap picks and readback** (`gap_picks.h`): tiles of 40 pixels
  (32×18 at 1280×720, room for 8,192 tiles); per tile the lighting pass
  keeps the largest key among its gap candidates, a key being a per-pixel
  hash of a per-frame seed above the pixel's place in its tile and a kind
  bit (boundary faces join in step d), so the pick is uniform. The
  frame's gap buffer (count, seed, tile counts, picks, and the latest
  picks to show; 64 KiB) is read when its slot comes round and reset
  then; `Renderer::takeGapPicks()` gives the pixels with that frame's
  camera and inverse view-projection, for step d's ray walk. The `gaps`
  view (Right Alt+G) paints the latest picks yellow, 3×3 pixels, 2 frames
  late: the CPU writes them back into the buffer it reset (no extra pass).
  Gauge `render.gap_picks` (tiles). At `far-field.json`'s camera: 188 of
  576 tiles hold a pick; `ground-3d.json`: 26. A few picks land on
  pinholes in the distant 2D that the skirts didn't close. Unit test:
  the key's encoding. Debug under validation reports nothing; ctest
  passes in Debug (33) and Release (32).
- **c revised: 8×6 picks** (owner, 2026-12-04: no need for 576 when the CPU
  walks 16 a frame): a fixed grid at any resolution; the key holds 12
  random bits above a valid bit, the kind and an 18-bit pixel index
  XORed with a per-frame scramble (ties fall anywhere in the tile). The
  shown picks are written back as pixels.
- **d. Signals and the wanted set.**
  - **Boundary faces:** `Renderer::setSignal(item, flags)` (bit 0 a 3D
    chunk, bits 1–6 a neighbour known per face direction) rides in the
    G-buffer push's flags word; the G-buffer shader writes an unmasked
    boundary face's direction + 1 into GB2's alpha (unused till now); the
    lighting pass offers those pixels as face picks (and tints them in
    the `gaps` view). `TerrainView::signalFlags` recomputes the masks
    only when the tree or the items changed.
  - **The walk** (`chunk_walk.h`, Amanatides and Woo over 64-unit chunks)
    serves both kinds: the first unmade chunk on the ray, passing made,
    air, water and outside chunks, stopped by a certain solid node or
    256 (a face's walk a chunk's diagonal further). `Terrain::chunkState`
    descends from the cube root.
  - **Throttle:** 16 walks a frame, rotating; exponential backoff to 64
    frames when a batch wants nothing, reset by 4 units of camera motion
    or a chunk made (owner, 2026-12-04). Under lavapipe a batch takes
    about 17 µs (`terrain.signal_us`).
  - **The wanted set** (`Terrain::want`, `expireWanted`): renewed when
    named again, dropped after 3 s, at most 256; a made chunk is tagged
    by what wanted it (`Terrain::madeBy`; gauges `terrain.made_by.*`,
    `terrain.wanted`, `terrain.signal_interval`).
  - **At `far-field.json`'s camera** (600 frames, Release, lavapipe):
    gap candidates 221,919 → 13,592; 13 chunks by the seed, 32 by gap
    picks, 1 by a face pick, none untagged. The foreground fills at full
    detail; what stays magenta is beyond 256 (the ring until v0.2.14).
    Picks that keep finding nothing (investigated with a temporary walk
    log): almost all are gap picks on single-pixel cracks inside the 2D
    beyond 256, the ray passing made chunks and leaving the sphere; most
    likely T-junction cracks in the 2D's block meshes (merged tops beside
    unmerged sides), which skirts don't reach. Left alone (owner,
    2026-12-04): the backoff keeps them to about one batch a second, a
    tile's pick is uniform so they rarely displace a real gap, and
    v0.2.15's far surfaces replace those meshes. A few face picks found
    nothing in one early frame (masks a frame or two stale).
  - **Tests:** the walk (order, solid, reach, the camera's own chunk);
    `testSignals` (states, want, renew, expiry, tags, masks). ctest
    passes in Debug (33) and Release (32); Debug under validation
    reports nothing.
- **Eager and retiring** (owner, 2026-12-04: the Surveyor marks what must
  be loaded and what should go; the tree does the making and unmaking).
  - **State:** `TerrainNode::detail` (`Detail::Full` or `None`; the coarse
    rungs join in v0.2.14) and `eager`, set by `Surveyor::markCubes` on
    every cube node each plan. `Guesses::nearCube` is gone: the 3×3×3
    seed is the Surveyor's eager marking, made first and tagged `Eager`
    (gauge `terrain.made_by.eager`).
  - **Retiring:** a node out of range is merged at once only if no chunk
    under it is made, else marked `None`; `Terrain::release` (called by
    the view before each plan, cheap when nothing is retiring) removes a
    retiring root, merges a node, or unmakes a chunk (its box kept), once
    nothing under it is drawn or eager. Retiring chunks aren't wanted and
    count as known in the face masks. `SurveyorRules::retireMargin`
    exists, 0.
  - **The swap:** a retiring chunk is drawn until the 2D under its column
    is (no Full chunk over that column node, and the node installed),
    then both change in one frame. A consequence: with the 2D next to
    the sphere in 512-unit column nodes, a retiring chunk that shares a
    column node with Full chunks waits until you move about a column
    node away (the test walk: on average about 23 retiring chunks drawn
    a frame at a 96-unit sphere, none released until a 2,048-unit move,
    then 27 released). v0.2.14's coarse 3D makes the swap prompt (a
    retiring chunk's replacement is a coarse chunk, not the hidden 2D).
  - **Tests:** `testView` checks every frame that a retiring chunk with an
    installed mesh is never undrawn while the 2D under it is too, and
    after a long move that retiring nodes are released; the settled shape
    is compared without retiring nodes. `testOctree` releases the old
    roots after a move. `far-field.json` is unchanged (0 pixels differ).
    ctest passes in Debug (33) and Release (32).
- **Retiring chunks released at once** (owner, 2026-12-04: no effort on
  the middle-distance gap before v0.2.14): the swap with the 2D is gone; a
  retiring chunk isn't drawn and `Terrain::release` (its `held` test kept
  for v0.2.14's coarse swap) releases it at the next update. The test
  walk: 190 retiring nodes released, none ever drawn. `far-field.json`
  unchanged; ctest passes in Debug (33) and Release (32).
- **f. The claim check and measurements.**
  - **`--check-gaps`** (`GapsCheck`, `harness_checks.h`): from the first
    frame, the signals must go quiet within 15 s (a second of batches
    finding nothing, nothing wanted, the tree idle), with no untagged
    chunk and none made twice (`Terrain::remade`). Timed from the first
    frame: the signals start while the eager chunks are being made, so
    the tree's first idle comes only after the gaps are filled.
    `scenarios/terrain/gaps.json` is `far-field.json`'s view at 640×360.
    It fails as it should with a 3 s limit.
  - **ctest `gaps_check`** (`tests/check_gaps.py`, Release only): starts
    Xvfb on a display it picks (`-displayfd`), runs the check on
    lavapipe, prints the check's line (and the log's tail on failure);
    exit 77, skipped, without Xvfb or lavapipe. `RUN_SERIAL`: under
    `ctest -j8` beside the other tests lavapipe slowed it to 23.7 s and
    it failed; alone it takes 9.5–15.4 s. Release ctest now has 33
    tests. Once, it failed at once (0.0 s) with no output captured; 27
    runs since passed, and the wrapper now prints the run's output on
    failure.
  - **Measurements** (Release, lavapipe):
    - Culling (step a): `far-field.json` 232 of 688 items drawn, the
      G-buffer pass's median 129 ms against 233 ms; `ground-3d.json` 244
      of 695, 233 ms against 287 ms.
    - `gaps.json`: the last chunk wanted 7.4–8.2 s after the first frame,
      quiet at 9.1–10.0 s; 39 3D requests; chunks made: 13 eager, 33 by
      gap picks, 1 by a face pick, none untagged, none twice.
    - Gap candidates at `far-field.json` (1280×720): 221,919 with the
      seed alone, 13,592 once the signals are quiet (what is left is
      beyond 256, and pinholes in the 2D).
    - A batch of 16 walks: about 17 µs (max 45 µs); backed off to one
      batch every 64 frames once nothing is found.
- **Checks at close:** ctest passes in Debug (33) and Release (33,
  `gaps_check` included); acceptance criteria 1–7 (`versions.md`) pass;
  8 and 9: the owner judged Debug playable (40–55 fps), Release mostly
  60 fps standing still on the HD 620, and the gaps view and performance
  good. The full headless check (`tools/headless_check.sh`, Debug, by
  agreement): every run passes, and `tools/compare_captures.sh` against
  v0.2.12's set (`build-debug/cap-0212p`) finds all 58 captures
  identical (`build-debug/cap-0213`).

## v0.2.14: coarse 3D to the handover (closed 2026-12-05)
- **a. Rungs and tiles in the Surveyor** (structure only).
  - **Height probes** (`Cartographer::estimateSurface`, `Terrain::heightAt`):
    the surface's octaves of wavelength 16 and up summed at the point
    (21 octaves). A probe isn't a request: it declares no key set and
    asks the key cache region by region, returning missing keys as
    needed. The blend over key regions is computed once per tier. First
    8.3 µs a sample: BLAKE3 over each region's key (18%), hash lookups
    under the key cache's lock (10%), `requiredKeys` (7%) and octave
    preparation, all per call.
  - **Keys set up once** (owner, 2026-12-04: no BLAKE3 or lazy fills
    after a key is retrieved; adjust the layering rather than add
    toy-specific infrastructure): `key_cache.h` (new) holds `KeyCache`,
    `KeyView` and `FieldSampler`, above `toy_noise` in the layering.
    Giving a key builds its region's data (`RegionData`: each field's
    parameters and its tier's octaves prepared) outside the lock, then
    installs it; it never changes, so readers find it under the lock and
    keep the reference (an `unordered_map`'s elements don't move when it
    rehashes, and none is removed). `FieldSampler` uses a region's
    prepared octave when it is the generator's, and prepares any other
    (tests) from the region's parameters. A probe is 1.7 µs, with no cache
    of its own. **Accuracy:** against a
    made 512-unit column node's tops, mean 17 and worst 59 units off. The
    coarse fields match to within 0.03; `detail` departs because the
    pyramid bins its 512-unit octave (amplitude 64) at 256-unit spacing,
    two samples a wavelength, where the 4-point interpolation reproduces
    a sinusoid poorly. The probe follows the noise; the drawn terrain
    departs from it. A planning estimate (owner, 2026-12-04); the test's
    tolerance is that octave's amplitude plus rounding, 68.
  - **The 2D's distance** for splitting is to the node's square at its
    centre's probed height; `inView2D` (the round far edge, asked every
    frame by the view) stays at z = 0. About 600 probes a plan (about
    1.1 ms). A plan at `far-field.json`'s camera now takes about 3 ms
    (`--time-replan`: marking out at worst 5–7 ms), the rest mostly the
    octree's marking out to 2,048.
  - **The 3D by node centres:** `Detail` gains `Coarse2`, `Coarse4`,
    `Coarse8`; cube roots are the 1,024 cubes whose centres are within
    `rung8` (2,048); a node of 128, 256, 512 or 1,024 splits while its
    centre is within `realBlocks`, `rung2`, `handover` or `rung8` (or
    toward the eager chunks); a leaf's detail is its size's rung. A node
    whose parent no longer splits has its children merged, or retired if
    a chunk under them is made. Coarse leaves are boxes only until step c.
  - **Tiles** (`SurveyorRules::tiles`, off until step c, so the 2D stays
    where nothing coarse replaces it yet): the 512-unit column nodes; a
    tile is 3D if the ground at its centre is within the handover. Its
    column node gets `Detail::None` (not made by `step2D`, released if
    made, covered and undrawn in the view's mosaic). Cube nodes wholly
    under 2D tiles are `None`, except where they meet the eager chunks
    (a cave: eager overrides the tiles).
  - **Rung radii as settings:** `terrain.rungs` (scenario), and an F3
    Terrain tab (logarithmic sliders 32–8,192, applied on release, each
    kept at least the one inside it; `TerrainView::setRules` re-plans).
  - **Tests:** `testProbes`; `testRungs` (288 Full, 220 2-unit, 224
    4-unit, 40 8-unit leaves at a ground viewpoint; splits only within
    radius; leaves at their rung; None only under 2D tiles; eager 27
    Full; a radius change re-plans to a fresh plan's shape); `testTiles`
    (12 of 64 tiles 3D on the ground, classed by centre ground, their
    column nodes None and never made or drawn; from 3,000 above, none 3D
    and nothing 3D made); scenario parsing of `terrain.rungs`. ctest
    passes in Debug (33) and Release (33). `far-field.json` with tiles
    off looks as in v0.2.13 (the 2D's detail now follows the ground).
- **b. Coarse Bricks and the material rule.**
  - `Terrain::makeLeaf` / `makeToward` make a leaf of any rung, its
    column root first; `makeChildren` sets `Request::coarseBricks` when a
    child being made is a coarse leaf. `TerrainView::makeLeaf` meshes
    coarse cube leaves with `WorldMesh::cellLog2 = log2Size − 6`. Nothing
    builds coarse leaves on its own until step c.
  - **Materials at the cell** (owner, 2026-12-04, recorded as
    `worldgen/local-generation` in `design/worldgen.md`): `buildBrick`
    passes the column's `surface` to `terra::material` instead of
    searching the column for its topmost solid cell. Grass within a unit
    of `surface` or above it, dirt to 4, stone below. This changes Full
    chunks too: at `far-field.json` (200 frames) 762 of 921,600 pixels
    differ, all where dirt specks on step sides are now grass. Grass under
    a cave cut just below the surface becomes stone.
  - **Tests:** `testCoarseBricks`: coarse meshes at their leaf's origin
    and cell size (8 meshes); 11,980 of 11,980 land columns in 6 coarse
    Bricks grass-topped (columns topped by stone or gravel are skipped as
    cuts or sea floor, so the check catches dirt tops only); 2,912 have
    two grass cells, reported, not checked. ctest passes in Debug (33)
    and Release (33).
  - **Cost per rung** (`--time-3d`, the 16 nearest leaves of each rung at
    `far-field.json`'s camera, made directly, Release, llvmpipe machine):

    | rung | drawn | ms/leaf | quads/leaf |
    |---|---|---|---|
    | 2-unit | 8 of 16 | 124 | 2,705 |
    | 4-unit | 10 of 16 | 139 | 5,747 |
    | 8-unit | 6 of 16 | 107 | 7,231 |
- **c. Building and signals across the rungs.**
  - **The tree:** `chunkState` is now `leafAt(x, y, z)`, the state of the
    drawable leaf at a point (a chunk at Full or a coarse rung's leaf,
    `TerrainNode::drawable`) and its box. The wanted set, the made-by
    counts and the claim check's "made twice" key on a leaf's box with its
    size. `step3D` makes eager, guessed or wanted drawable leaves of any
    rung, eager first, then nearest, one request at a time (no separate
    share). `release` unmakes a retiring leaf of any rung, and
    `anyLeafMade` (was `anyChunkMade`) counts coarse leaves.
  - **The walk** (`chunk_walk.h` unchanged but for its notes) still steps
    64-unit cells; the view asks for the leaf at each cell's centre, which
    every cell lies wholly in. Its reach is `rung8` (2,048), and a face's
    walk reaches an 8-unit leaf's diagonal (887) further.
  - **Face masks:** per face, the leaf just across the face's centre; the
    bit is set unless that leaf is unmade. The shader's boundary test is in
    cells (0 or 63), so coarse meshes needed no change there.
  - **Tiles on** (`SurveyorRules::tiles` defaults to true). With tiles the
    2D's "hidden under a drawn chunk" rule is replaced: a column node whose
    footprint holds a 3D tile is hidden whole, so a coarser node waiting
    for its children never draws over the 3D (a gap shows until they are
    ready). With tiles off the old rule stays.
  - **Drawn:** a 3D item only while its node is still a drawable leaf.
  - **Left for step d** (both only when the plan changes): a node made as
    an inner node that later becomes a coarse leaf has no Brick and is
    skipped as made; a coarse leaf that splits keeps its mesh, undrawn,
    until it is merged or retired.
  - **Tests:** `testCoarseSignals`: rays toward the nearest unmade coarse
    leaves stop at an unmade leaf with nothing unmade or solid before it
    (checked at half-unit steps), coarse leaves reached; a coarse leaf
    wanted by two points in it is one entry, made and tagged Gap; its
    mask follows the leaves across its face centres, which touch the
    faces. `testSignals` reads chunks through `leafAt`. `testView` and
    `checkQuadtree` count column nodes inside 3D tiles (None, never made)
    as the 3D's area, and check that no 2D is drawn over a 3D tile. ctest
    passes in Debug (33) and Release (33).
  - **`gaps_check`** (`gaps.json`, lavapipe, 640×360): quiet at 18.7 s
    after 71 3D requests (13 eager, 68 gap, 4 face, none untagged or made
    twice); the run takes about 20 s. The limit (`kWithin`) is raised
    from 15 to 30 s (owner, 2026-12-05: OK for now), to be set from
    measurement in step g (was f; water became step f).
  - **Look** (`far-field.json`, 400 frames): coarse 3D out to the
    handover, the plan staged by frame 73 (79 leaves meshed, 249,550
    quads). The lakes about 2.4 km out no longer show their water, though
    the 2D node over them is drawn with both its items. The owner reports
    water only showing within a fixed radius since before this step
    (2026-12-05), so this is that existing problem, not investigated here.
- **d. Motion between the rungs.**
  - **Upgrade** (a made coarse leaf now split): `addChildren` releases its
    meshes at once (`TerrainNode::leafData`: made as a drawable leaf); it
    stays made, as its children's parent.
  - **Downgrade** (finer leaves under a node that is now a coarse leaf):
    the Surveyor merges at once if no leaf under it is made, else retires
    the children; `release` then merges the coarse node once all its
    children are retired and released (they would otherwise be left as
    `None` under a node that isn't drawable: a hole until the next plan).
    `merge` unmakes a node left a drawable leaf that wasn't made as one
    (made as an inner node, so its data had no Brick for it), so it is
    made again as a leaf when wanted.
  - **Tests:** `testMotion`: leaves made near two points 256 units apart,
    the viewpoint moved from one to the other and back: 5 upgrades and
    44 downgrades; no split node holds meshes, every made drawable leaf
    was made as one, no coarse node is left with only retired children,
    only drawable leaves are drawn. Each of the three fixes, disabled
    alone, trips its check. It adds about 9 s to `terrain_tree` in Debug
    (69 s alone) and 8 s in Release.
  - **Gaps while walking** (`ground-3d.json` at 640×360, W held for 600
    frames, Release, lavapipe; about 230 ms a frame, so about 550 units at
    4 units a second): a new per-frame histogram,
    `render.gap_candidates_frame`. Of 643 frames, 66% had at least one gap
    candidate pixel (p50 2 pixels: slivers), 3.6% at least 100 and 1.4%
    about 10,000 or more (about 4% of the screen; max 65,535). Nothing was
    made untagged and there were no errors. The signals made 127 gap and
    83 face leaves along the way.
  - **Debug, noticed on the way** (owner, 2026-12-05: look for simplifying
    optimizations): a plan took 17.7 ms in Debug (3.8 Release), two-thirds
    of it the 2D's 2:1 balance, which looked up 20 border points per leaf,
    each walking a `std::set` from the root. Now: a leaf is unbalanced when
    an adjacent tile of its size is split with a split child touching it,
    at most 3 lookups per neighbour. The same plans at 40 random
    viewpoints (hashed and compared); a plan is now 4.7 ms in Debug (3.0
    Release), most of it the height probes. Per frame in Debug,
    `drawFlags` takes 0.6 ms, a build with nothing to make 0.3 ms and the
    signals' 16 walks 0.1 ms, so they were left alone.
- **e.** Skipped (owner, 2026-12-05).
- **f. Water.**
  - **Why far water vanished:** the translucent pass integrates
    absorbance only to `kOitFar`, then 128 units. Now 384 (full detail
    reaches about 370), an engine limit. The `--check-absorbance` cases
    are exact at 128 and 512 alike (totals don't depend on the warp).
  - **Blocks:** `static_water` (translucent, absorption 0.30, 0.08, 0.035
    per unit, roughness 0.05, a fully transparent face `clear.png`: no frames) and
    opaque water by depth band, `opaque_water_1` to `_5` (owner,
    2026-12-05: coarse water looked flat; bands as materials). Coarse
    Bricks and the 2D hold `kWaterBands[b]` by the water's depth straight
    down (sea level less the column's own surface): under 2, 6, 14, 30,
    then deeper; chunks hold plain `kWater` (static water). One
    translation: Terra's palette names each band's block. The colours run
    from a floor-tinted teal to a deep blue-black: (92, 124, 118), (58,
    98, 108), (32, 66, 86), (20, 46, 66), (13, 30, 44), roughness 0.05 as
    static water's so the shine matches (owner, 2026-12-05: deepest
    darker, close to the translucent water; static water a little lighter;
    good for now). A column's band runs its whole height, so side faces
    beside translucent water share the top's colour. At `coast.json` the shallows around islands read in the middle
    distance as stepped contours.
  - **Water in cells:** not solid, below sea level and above `surface`
    less the column's crust depth (`terra::material`'s new argument).
    `classify` calls a cavern certain air only where its part below sea
    level is deeper than that.
  - **The 2D's sea:** `columnTop` gives sea samples a top at sea level
    whose material (and the one beneath) is water; `ColumnTop::water` is
    gone, and the 2D mesher draws nothing translucent.
  - **Open sea at full detail:** a cube node certain to be water whose
    detail is Full gets a uniform static-water mesh straight from its box
    (no Brick; `TerrainView::syncWaterBoxes`, after a plan, a build that
    made nodes or a release), retired when it no longer is Full. Certain
    nodes now take the rung at their centre's distance (never None inside
    a wanted root) instead of their size's; `TerrainNode::drawable()`
    excludes certain nodes and `atLeafRung()` is the rung test alone.
  - **Tests:** materials (water within the crust depth, dry below, under
    a beach); the 2D mesh test's sea (an opaque water top at sea level,
    nothing translucent); `testWaterBoxes` (8 boxes over deep sea, more
    than 200 down, translucent at their cell size; none kept 6,000 units
    away); shape and bounds tests read the surface instead of the top
    grid at sea; `testProbes` descends toward lowland (its old node is
    now sea): mean 13.7, worst 37.3 units off. ctest passes in Debug (33)
    and Release (33).
  - **`coast.json`** (scenarios/terrain): water near, middle and far.
- **g. The claim check and measurements.**
  - **The top-chunk guess removed** (owner, 2026-12-05: unused, and
    obsoleted by coarse terrain and the signals): `Terrain::Guesses`,
    `guessed`, `topChunk` and the per-column estimates, the
    Cartographer's `chunkTops` (and `kChunkTopsMaxLog2`), `Why::Guess`
    and the `terrain.made_by.guess` gauge. Chunks are made because they
    are eager or a signal wants them. `testOctree` loses its top-chunk
    case.
  - **The growth guess's slot removed** (owner, 2026-12-05: step e was
    skipped; beyond the visibility signals, terrain is more likely to be
    asked for by the Surveyor than guessed in the tree): `Why::Growth`
    and the `terrain.made_by.growth` gauge, always 0.
  - **`gaps_check`'s limit** (`gaps.json`, Release, lavapipe, 640×360,
    alone): quiet at 17.5, 17.6, 17.6, 17.9 and 18.4 s in five runs,
    always after 73 3D requests (13 eager, 69 gap, 6 face; none
    untagged or made twice); the whole run takes 19.4–20.3 s. `kWithin`
    is now 22 s (was 30). The time is the requests, one a frame at
    about 230 ms a frame. The check now also logs the drawable leaves
    made by rung: 36 full, 23 2-unit, 20 4-unit, none 8-unit (79 of the
    88 made; the other 9 came back certain).
  - **`far-field.json`** (1280×720, 300 frames): the same 87 leaves (13
    eager, 70 gap, 4 face), at about 320 ms a frame; it isn't quiet
    within 22 s at this size, so the check stays at 640×360. The mesh
    pool holds 12.6 MiB (19.7% of its one 64 MiB buffer, 2D and 3D
    together; 8 bytes a quad). From step b's quads per leaf, the coarse
    rungs' share is about 0.5 MiB at 2 units (23 leaves) and 0.9 MiB at
    4 (20 leaves).
  - **A walk across the rungs** (`scenarios/terrain/walk.json`): W held
    for 600 frames, about 550 units. Release: 640 frames, 170 ms a frame
    (p50); gap candidate pixels in 64% of frames (p50 3), at least 100
    in 2.2% and at least 10,000 in 1.9% (max 28,671, about 12% of the
    screen); 44 eager, 98 gap and 85 face leaves made, none untagged.
    Debug with validation: completes with no validation message, 182 ms
    a frame (p50); none untagged.
  - **`gaps_check` over 20 s** (owner, 2026-12-05: OK for now).
- **Checks at close:** ctest passes in Debug (33) and Release (33,
  `gaps_check` included); acceptance criteria 1–8 (`versions.md`) pass;
  9 and 10: the owner judged Debug usable (especially once planning
  settles) and the look and frame time on the HD 620 good. The full
  headless check (`tools/headless_check.sh`, Debug, by agreement): every
  run passes (78). `tools/compare_captures.sh` against v0.2.13's set
  (`build-debug/cap-0213`) finds 12 identical and 46 with small visible
  differences (at most 15/255) in lit translucent pixels
  (`build-debug/cap-0214`). They come from `kOitFar` (128 → 384, step f):
  with it set back to 128, `walls`, `translucency`, `shovel` and
  `xghost` match v0.2.13's exactly. The buffer views (albedo, depth,
  normal) are identical.

## v0.2.15: far surfaces (closed 2026-12-09)
- **a. Haze.**
  - **In present** (`present.frag`), after the translucency composite
    and before tone mapping: `h = (1 − e^(−r/L)) / (1 − e^(−F/L))`, 1 from
    F on, r the distance along the view ray from the depth buffer (view
    depth n / d times the ray's length through the pixel). The image
    mixes toward the blurred copy by `h ×` the blur strength, then toward
    the sky colour (`kBackground`) by `h ×` the tint strength. Sky pixels
    are left alone.
  - **The blur:** dual-Kawase (`blur_down.frag`, `blur_up.frag`) of the
    HDR image down to ½, ¼, ⅛ and back up to ½ (three images,
    `GBuffer::haze`), five passes, none when the blur strength is 0. A
    first version blurred a separate translucency composite in its own
    pass, as specified; it cost a full-size pass (8.4 ms of lavapipe's
    GPU time at 1280×720, more than the blur's down ½) for no visible
    difference: translucency only draws within `kOitFar` (384), where h
    is about 0.002. Removed; the captures are identical.
  - **Settings:** `HazeSettings` (`haze_settings.h`): F = 1.25 × 2¹⁷
    (163,840), L = 2¹⁷ / 3 / ln 2 (63,030), tint 1, blur 1; the F3 tab
    "haze" (sliders, h at four distances, defaults); scenarios'
    `render.haze`. `gaps.json` turns the blur off: on lavapipe the blur
    shares the CPU with generation and pushed the signals past the
    limit (quiet at about 21.8 s, against 18.8 with it off).
  - **Checks:** `far-field.json` with F = 2,000 and L = 700: terrain past
    2,000 is the sky's exact colour (42, 54, 72). With the defaults the
    horizon fades into the sky and nothing near changes visibly.
  - **Cost** (lavapipe, `far-field.json`, 1280×720, p50; the machine was
    loaded, so only roughly): the blur's passes 6.5, 2.4, 0.7, 2.6 and
    8.4 ms against the lighting pass's 13.5 to 19 ms; at 640×360 about
    5 ms in all, the lighting pass 4.5. On lavapipe the blur costs about
    as much as the lighting pass; the HD 620's numbers are the owner's.
    ctest passes in Debug (33) and Release (33).
  - **The owner's look on the HD 620** (2026-12-05): every pass under
    1 ms; the defaults good (F barely changes anything moved out past
    1.25 × the view radius; L and the tint in the right range, to tune
    later). Then:
    - **A daytime sky** (to judge realism): `kBackground`, the sky and
      the haze colour, is now (0.068, 0.372, 1.377), about sRGB (120,
      165, 216) through AgX (was a dark slate, (42, 54, 72) on screen).
      Every capture with sky in it changes.
    - **Two blur levels** (the blur was stronger than needed): down to ½
      and ¼, up to ½; the ⅛ level and its two passes are gone. On
      lavapipe at 1280×720 the blur is now 12.5 ms (p50) in all.
    - **GPU totals:** `render.gpu.all_passes_us` (every timed pass) and
      `render.gpu.haze_blur_us` (the blur's passes), in the F3 stats
      screen beside the passes.
  - **On the HD 620** (owner, 2026-12-05): the blur is 0.75 ms at p50,
    0.91 at p99. The sky and haze colours are right; the blur still
    looks good without the ⅛ level. Whether the haze pays for itself
    depends on how much simpler far geometry saves (steps b and d); it
    stays, as it looks good.
  - **Water under the blue sky** looks near-black (nothing lights it
    from the sky: a constant ambient, no sky reflection). Deferred
    (owner, 2026-12-05: doesn't look too bad).
- **b. Baseline** (done, owner 2026-12-05).
  - **Quads** (`beacon_tests --time-drawn-far-field`, new: the view at
    `far-field.json`'s camera built in full on the CPU, its 3D the
    eager seed only; each drawn node's quads by distance to its square
    at z = 0; 8 bytes a quad):

    | drawn | nodes | quads | MiB |
    |---|---|---|---|
    | 2D within 2,048 (stays blocks) | 48 | 199,870 | 1.52 |
    | 2D 2,048 to 8,192 | 96 | 310,262 | 2.37 |
    | 2D 8,192 to 32,768 | 130 | 264,661 | 2.02 |
    | 2D beyond 32,768 | 132 | 256,584 | 1.96 |
    | 3D (eager seed) | 9 | 19,372 | 0.15 |

    The 2D beyond 2,048, which triangles would replace: 831,507 quads
    (6.35 MiB), about 1.66 million triangles. Nodes of 1,024 to 16,384
    hold 2,000 to 3,500 quads each, so every band from 2,048 out holds a
    similar count. The whole 2D meshes in about 150 ms.
  - **The HD 620** (owner's machine idle; `far-field.json` at 1280×720,
    Release, 600 frames standing still, p50 over the last 483): the
    frame 16.6 ms (vsync); every GPU pass 11.5 ms (p99 14.1), of which
    the G-buffer pass 8.1 (p99 10.0), lighting 1.4, present 1.3, the
    blur 0.75 (p99 1.8). With the blur off: 11.0 ms in all. The 3D was
    88 leaves (13 eager, 71 gap, 4 face), the pool 19.7% full (12.6 MiB).
  - **Dev features to hide the 2D** (owner, 2026-12-05: durably
    useful): "no far 2D" (right Alt + F) draws no 2D beyond the 8-unit
    rung (2,048), "no 2D" (right Alt + D) none at all. While either is
    on, no pixel is a gap candidate (the hidden 2D's pixels would
    otherwise all be, and their atomics took the lighting pass from 1.4
    to 7.5 ms), so a run turns the feature on once the 3D has filled
    in.
  - **The far 2D's share** (the HD 620, `far-field.json`, 1,500 frames,
    the feature on from frame 285; p50 over 1,383 frames, about 170 of
    them before the switch):

    | drawn | every pass | G-buffer | lighting | present | blur |
    |---|---|---|---|---|---|
    | all (baseline) | 11.5 | 8.1 | 1.4 | 1.3 | 0.75 |
    | no 2D beyond 2,048 | 9.0 | 5.5 | 1.4 | 1.2 | 0.69 |
    | no 2D | 8.1 | 4.5 | 1.4 | 1.2 | 0.69 |

    The 831,507 quads beyond 2,048 cost about 2.6 ms of the G-buffer
    pass; the 199,870 within it about 1.0 ms more. The G-buffer pass
    left (4.5 ms) is the 3D and the sky. Triangles beyond 2,048 can save
    at most the 2.6 ms, against the blur's 0.75.
- **c. A triangle format and pipeline** (done, owner 2026-12-05: the
  far field looks better than the blocks did, and the plain shading
  looks great).
  - **Built:** `surface_mesh.h` (format and the whole-grid builder from
    the node's unrounded surface, now kept in `ColumnTop::surface`);
    `shaders/surface.vert`, `surface.frag` and `surface_lines.vert`. A
    mesh's range holds its quads, then the surface's appearances,
    vertices and indices (`meshWordOffsets`); pool buffers are index
    buffers too. Column nodes with a spacing above 8 (1,024 units and up:
    the 2D beyond 2,048, but for 4 of 512 units just past it) are
    surfaces, the rest blocks. Surfaces are drawn last in the G-buffer
    pass, culled by their own height.
  - **Size** (`--time-drawn-far-field`): beyond 2,048, 2,899,968
    triangles (8,192 a node) and about 28 MiB (81 KiB a node: 4,225
    vertices of 8 bytes, 24,576 indices of 2), against 831,507 quads and
    6.35 MiB of blocks. The 2D meshes in 98 ms (was about 150).
  - **The HD 620** (`far-field.json`, 600 frames, p50 over the last 483,
    as b): every pass 11.0 ms (p99 13.1; was 11.5), the G-buffer pass
    7.3 (was 8.1; 5.5 with no far 2D), lighting 1.4, present 1.3, the
    blur 0.75. So the whole grid's 2.9 million triangles cost about
    1.8 ms where the blocks' 1.66 million cost 2.6. The pool is 71% of
    its first 64 MiB buffer (was 20%).
  - **Checks:** unit tests of the whole-grid mesh (every sample a vertex
    at its height within half a step, the triangles tiling the square
    counter-clockwise, materials and normals) and of staging a surface's
    arrays; validation clean on lavapipe (Debug, `far-field.json`).
- **d. Far surfaces by right-triangle bisection** (done, owner
  2026-12-05: "It generally looks really good"; 4 pixels the default).
  - **Built:** `meshColumnSurface` bisects the node's grid (RTIN) to a
    tolerance in units; `far_tolerance.h` sets it and the Surveyor's
    early stop. Choices made while building, for the owner to confirm:
    - **An exact bound:** a midpoint's error is the most the grid strays
      from either triangle it halves, at every sample the triangle
      covers (about 110,000 sample tests a node), not the classic
      estimate from the midpoint alone, which can add up across levels.
      Still crack-free within a node (a split forces the triangle across
      the long edge). The unit test checks the bound at every sample.
    - **The tolerance from the node's size alone:** the nearest a node
      is drawn is the level rule's (spacing × 125) or the early stop's,
      whichever is nearer, so the mesh doesn't depend on the viewpoint.
      Pixels at render/terrain's reference (1,600 a radian), divided by
      the default haze's contrast (1 − h, floored at 5%).
    - **4 reference pixels** (`terrain.farPixels`, new; about 2 pixels
      at the HD 620's 1,280 across; owner, 2026-12-05: as good as 2 to
      the eye, fullscreen, in half the memory; built at 2 first). At 1 pixel little simplifies: a node's
      finest octave is about a quarter of its spacing tall, about 3
      reference pixels at its nearest.
    - **Materials don't split triangles:** splitting until each
      triangle's samples share a material doubled the triangles (1.51
      million against 0.70 at 2 pixels). Instead a vertex keeps its
      sample's material and the colour is interpolated across the
      triangle (sampled in the vertex shader), so material edges blur as
      the geometry does; the material id is the provoking vertex's.
    - **The early stop only where the children would be surfaces too**
      (2,048-unit nodes and up): at 4 pixels it let 1,024-unit surfaces
      in to about 1,500, inside the blocks' 2,048.
    - **The bisection at -O2 in Debug** (as the Cartographer): at -O0
      the far field meshed in 2.2 s; now 0.41 s (Release 0.36 s, was
      0.10 s for the whole grid).
  - **Size** (`--time-drawn-far-field`, `far-field.json`'s camera):

    | beyond 2,048 | column nodes (4 of them blocks) | triangles | surfaces' MiB |
    |---|---|---|---|
    | whole grid (c) | 358 | 2,899,968 | 28.0 |
    | 1 pixel | 355 | 1,114,952 | 10.8 |
    | 2 pixels (as first built) | 319 | 700,920 | 6.8 |
    | 2 pixels, materials splitting | 319 | 1,509,765 | 14.6 |
    | **4 pixels (default)** | 206 | 298,925 | 2.9 |

    At 2 pixels by node size: 1,024-unit nodes 4,400 triangles each
    (tolerance 2.6 units), 4,096-unit 1,750 (11.5), 32,768-unit 240
    (128, early-stopped from about 45,000). Open sea is two triangles
    a node.
  - **The HD 620** (as b and c): every pass 9.5 ms (p99 11.5; c 11.0,
    b 11.5), the G-buffer pass 5.8 (c 7.3, b 8.1; 5.5 with no far 2D),
    lighting 1.5, present 1.3, the blur 0.75. The far field now costs
    about 0.3 ms of the G-buffer pass, from 2.6 as blocks. At 4 pixels
    the same (5.8, 9.5): only memory differs. The pool is 21% full (12%
    at 4 pixels; c 71%).
  - **Far memory** (acceptance 4, checked in `testView`): settled, only
    the column roots hold data. The tree is 6.79 MiB, of which the 9
    column roots' generation data 6.60 MiB (children are made from
    them); the far field's own metadata about 0.19 MiB, within the
    1 MB target.
  - **Checks:** the bisected mesh within its tolerance at every sample
    (plus half a height step), the square tiled counter-clockwise, no
    vertex inside another triangle's edge, a flat sea tile in two
    triangles; the tolerance's rules (`testFarTolerance`);
    `terrain.farPixels` parsed; validation clean on lavapipe (Debug).
- **d2. Slope normals for coarse blocks** (done, owner 2026-12-05: "It
  looks great"; the F3 ramp sliders stay, at their defaults of 256 and
  1,024 units).
  - **Built:** in a mesh coarser than 1 unit, an opaque or cutout
    quad's bits 33–40 hold a 4 + 4-bit octahedral slope normal
    (`slope_normal.h`); a per-draw flag (bit 9 of `originCell.w`) tells
    the G-buffer pass, which blends a face's lighting normal from its
    axis toward the slope by smoothstep from 256 to 1,024 units (F3
    "slope normals from" and "full at"; scenario `render.slopeNormals`).
    A coarse mesh with frame bits is fatal. The 2D blocks' normals are
    central differences of the unrounded surface; the coarse 3D's a
    summed-area occupancy gradient over 7 cells
    (`slope::ofBrick`, -O2 in Debug).
  - **Merging (owner, 2026-12-05):** normals never split a merge; a
    merged quad carries its cells' average. Splitting on unequal codes,
    as first built, cost 48% more quads within 2,048 (296,473 against
    199,870); averaged, the counts are exactly the plain mesher's
    (199,870 within 2,048; 245,193 3D quads at the far-field camera,
    194,215 at the mountain), and the unit test checks the quads equal
    the plain ones but for their codes.
  - **Look** (lavapipe, a peak near (2,048, 245,760)): the mid-distance
    hills' vertical luminance gradient falls from 4.4 to 1.8 per pixel
    and they lighten from 58 to 66 (of 255), toward the triangles
    beyond; nearer than 256 units the image is unchanged.
  - **Cost:** the HD 620's passes unchanged (every pass 9.5 ms p50,
    G-buffer 5.8, as d). 3D meshing at the far-field camera 107–121 ms
    against d's 59–62 (78 chunks; Release, lavapipe running): `ofBrick`
    about 0.7 ms a chunk after a rewrite (bit rows, the indices
    exported once, a per-thread summed-area table; first 179 ms, same
    image). 2D meshing unchanged (209 ms).
  - **Seen, not caused by d2:** at the mountain camera, holes showing
    sky near the peak, the same at d's commit. Not overhangs (caves never
    reach the surface in this version): terrain above eye level in the
    distance, where no 3D is drawn to trigger its load-in (owner,
    2026-12-05).
  - **Checks:** encode and decode, a flat and a ramped Brick's codes,
    the merge equality above, the 2D mesher's codes (the sea straight
    up), `render.slopeNormals` parsed; ctest 33 of 33 in both builds;
    validation clean on lavapipe (Debug).
- **Evaluation: triangles for all the 2D** (decided, owner 2026-12-05:
  triangles from 1,024 out, now the default, `blockSpacingMax` 4. "It
  doesn't look quite as good but that's with extremely uniform
  single-texture terrain which is not what we'll have in practice, and
  the cost savings are material.")
  - **Built:** `SurveyorRules::blockSpacingMax` (scenario
    `terrain.blockSpacingMax`, 4 or 8; default 8, blocks to the 8-unit
    rung; now 4). At 4 the 8-unit rung's 512-unit nodes, from the handover
    (1,024) to 2,048, are far surfaces too; the early stop and the
    tolerance follow it, so 1,024-unit nodes may now stop early too.
    `beacon_tests --time-drawn-far-field 4` measures it.
  - **Size** (`far-field.json`'s camera):

    | | 2D within 1,024 | 1,024 to 2,048 | 2,048 to 8,192 | all 2D | 2D meshing |
    |---|---|---|---|---|---|
    | blocks to 8 (as d) | 17,369 quads | 182,501 quads, 1.39 MiB | 15,332 quads + 190,516 triangles | 4.55 MiB | 239 ms |
    | triangles from 1,024 | 9,189 triangles | 91,178 triangles, 0.89 MiB | 244,862 triangles | 4.41 MiB | 263 ms |

    Within 2,048: 199,870 quads (1.52 MiB) become 100,367 triangles
    (0.98 MiB). Beyond it, 1,024-unit nodes stand from 1,463 units
    (early-stopped) instead of 2,000, at a tolerance of 3.75 units
    instead of 5.17, so that band gains 54,346 triangles; memory overall
    3% less.
  - **The HD 620** (p50, 600 frames): `far-field.json` every pass 9.5 to
    8.4 ms, the G-buffer pass 5.8 to 5.0; the mountain camera 9.0 to
    8.4, the G-buffer 5.5 to 4.7. Lighting unchanged.
  - **Look** (lavapipe): at the far-field camera 7,378 pixels change, by
    7.8 levels of 255 on average, in the band where the 3D ends; at the
    mountain camera most of the change is in the holes near the peak
    (above), which triangles don't fix.
  - **Checks:** `gaps_check` passes at 4 and 8; ctest 33 of 33 in both
    builds; validation clean on lavapipe (Debug) at 4.
- **e. Sampling on demand, assessed** (done, owner 2026-12-05:
  recommendation accepted, not built). The owner's priority (2026-12-05): for far terrain,
  rendering matters much more than meshing or generation speed, since
  distant terrain is rarely remade once loaded. Measured with
  `beacon_tests --assess-on-demand` (far-field.json's camera, the 2D
  alone: 263 far surface leaves) and `perf` on `--time-far-field`.
  - **Where generation goes:** octave evaluation is 77% of the far
    field's build (the toy noise's `sin` alone 39%, key blending 16%);
    the parent's interpolation 3%; `columnTop` and `surfaceBounds` about
    6% each. The roots are 54% (every coarse octave, 128² grids), the
    other levels 45%; a level below the roots adds at most one octave.
  - **Bit-identical samples are possible:** a sample is its parent's
    field interpolated (4 × 4 parent samples, cheap) plus its own bin's
    octaves at that point, so a sample read alone equals the grid's.
    That isn't the obstacle.
  - **The obstacle is the error test.** Step d's exact bound reads every
    sample a triangle covers, so it needs the whole grid. Sampling on
    demand needs a test from the samples it reads, the classic
    midpoint-only one, which misses detail between midpoints:

    | | triangles | worst true error over the tolerance | samples read a node (of 4,761) |
    |---|---|---|---|
    | exact bound (d) | 484,323 | at most 1 | all |
    | classic, at the tolerance | 82,893 | 7 to 32 | 119 to 1,566 |
    | classic, at half of it | 287,182 | 6 to 22 | 331 to 2,913 |
    | classic, at a quarter | 605,569 | 4 to 15 | 717 to 3,764 |

    (By node size, 512 to 65,536; crack-free by forced splits; samples
    read include the vertices' normal neighbours.) At any tolerance the
    classic test either strays several times the tolerance or draws more
    triangles than the exact bound, and still strays: worse for
    rendering either way.
  - **What it could save:** at most the far-leaf sibling sets' requests,
    18–25% of the build (290–360 ms of 1.1–1.9 s, the machine loaded),
    times the share of samples not read; once per location.
  - **Recommendation: don't build it.** Keep the exact bound for its
    triangles. If generation time matters later, faster noise
    (FastNoise2, SIMD) speeds every level, near terrain included, which
    is where it counts.
- **e2. FastNoise2 replaces the toy noise** (built; owner 2026-12-05:
  "vendor FastNoise2 now and try it out", for the toy's artifacts at 120°
  and its regular frequency bands).
  - **Vendored:** FastNoise2 v1.1.1 (`903c1f2d`) and the FastSIMD commit
    it pins (`16450dae`), unmodified (`third_party/vendor.json`). CMake
    points CPM's FastSIMD at the vendored copy, so configuring needs no
    network; FastNoise2's tools, tests and utilities are off; its
    targets build at -O2 in Debug, like the rest of generation.
  - **Strict floating point** (`FASTNOISE2_STRICT_FP`, owner: worth
    10–30% for the same bits on every machine). Measured on
    `--time-far-field`: 511–525 ms strict against 483–535 ms relaxed, a
    few percent at most.
  - **Noise by field** (owner): SuperSimplex for `landmass`, `uplift`,
    `erosion`, `overhang` and `weirdness`; Simplex for `detail` and
    `caves` (`terra::noiseKind`). Each octave keeps its key point's frame
    (`worldgen/seed-keys`), its own seed (the field's plus the octave
    index) and a random offset. Simplex octaves also get their own
    rotation; SuperSimplex octaves don't, since it is close to isotropic
    (owner).
  - **The toy noise is gone** (owner: replaced outright, no toggle).
    `noise.h/.cpp` replace `toy_noise.h/.cpp`, and only `noise.cpp`
    includes FastNoise2's headers. A point alone takes the same batched
    call as a grid, so its bits match. `FieldSampler::addOctave` makes
    one call per key point for a whole node's samples.
  - **Bounds:** they rely on each octave staying in [−1, 1], which
    FastNoise2's documentation states for both kinds (owner); `testNoise`
    checks it. The toy's slope bound was never used by the bounds.
  - **Speed** (Release, this machine), toy → FastNoise2:

    | | toy | FastNoise2 |
    |---|---|---|
    | `--time-far-field`, three viewpoints | 1,060–1,188 ms | 370–489 ms |
    | root request | 72 ms | 25 ms |
    | cube 2⁹ (3D chain of 5) | 82 ms | 40 ms |
    | 8 cube chunks | 135 ms | 81 ms |

    The terrain differs, so the viewpoints' contents differ too. On the
    HD 620, `far-field.json` now takes 6.5 ms p50 of GPU time (G-buffer
    3.0) against the toy's 8.4 (5.0), because it frames a different
    scene, not because anything draws faster.
  - **Tests:** `testNoise` replaces `testToyNoise`. It checks the range,
    mean and variance, that a point alone equals a batch, identical
    bits at every SIMD level the CPU has (SSE2, SSE4.1, AVX2 here),
    determinism, and that 2D ignores z. The steepest change it sees is
    8.93 per wavelength (a sine's is 2π); the sampler's continuity bound
    uses 1.25 times that. Tests that relied on the toy's terrain now find
    their spots: a deep sea for the sea test, land for the cube at the
    surface, and land 100 up for the viewpoints. The coarse-Brick test
    takes leaves the probed surface crosses; the nearest ones were air
    under a peak's bound. Grass versus gravel follows the unrounded
    surface, as generation does: a surface just above 0 rounds to a top
    at sea level and grows grass. The probe's tolerance grew with the
    noise's slope, from 64 + 4 to 64 × 1.42 + 4 (measured 74; the toy's
    was 57).
  - **Looks** (lavapipe, `/tmp/fn2`): irregular coastlines and ridges,
    no visible lattice directions or regular banding. The old mountain
    camera now looks over sea, so captures to rebaseline wait for the
    claim check.
- **f. Direct sampling, `landmass` alone** (done, owner 2026-12-05:
  "close out f").
  - **Sampling:** every node samples its own grid points, apron included,
    with each field's octaves of wavelength at least 4 times its spacing
    (`terra::finestSampled`). A tier's octaves are one FastNoise2 FBm call
    per key (lacunarity 2), blended over 4 keys (2D) or 8 (3D) in the
    transitions. A point alone (the planning probe, `estimateSurface`)
    makes the same additions in the same order as a grid, so the probe is
    exact; `testFieldSampler` and the reference check compare bits.
  - **Gone:** the sampler and its interpolation, octave binning, the
    composition chain from parent data, and the kept transient data
    (`transientBytes`, `kTransientCap`, `dropKept`). The Cartographer's
    `compose` samples each field once over the union of a request's boxes
    and cuts each box's block from it.
  - **A continental tier** (`Tier::Continental`): 524,288 to 131,072, one
    world-wide key, not blended.
  - **Fields:** `landmass` and `caves` only; `uplift`, `erosion`, `detail`,
    `weirdness` and `overhang` are off, and the height is `landmass`
    itself, symmetric about sea level (no coast profile).
  - **The spectrum** (owner, by eye and measurement): λ/64 an octave was
    too low near the ground; 3× that made the 65,536 octave the largest of
    all. As built: λ/32 from 65,536 down to 16, and the continental tier
    at 4,000 with gain 0.8 (4,000, 3,200, 2,560), so amplitude falls at
    every octave. Peaks near 10,000 (4.2 million units square, four
    seeds: mean max 9,650, worst 9,986). More drama is to come from
    fields that multiply it (g, h).
  - **Buffers** (owner's questions while building): per-thread scratch
    buffers that persist and are never zeroed (`ScratchBuffer`); no
    double point arrays (a per-axis `evaluate`); no stored blend slots,
    weights or per-point blend sums (regions visited in each point's term
    order, each term added straight into the sum). Coordinates come from
    per-axis tables in glm's own order, and the 2D no longer fills z.
    Measured: tiling a 69³ batch into cache-sized pieces changes nothing
    (11.41 ms whole, 11.46–11.57 tiled), so memory traffic isn't the cost.
  - **A Surveyor fix:** a tile split only for 2:1 balance now lets its
    children ask to split. The steeper terrain showed leaves under such
    tiles that wanted splitting.
  - **Speed** (Release, this machine), e2 → f:

    | | e2 | f |
    |---|---|---|
    | root request | 25 ms | 1.3 ms |
    | column chunk | — | 0.34 ms |
    | cube 2⁹ | 40 ms | 17 ms |
    | cube chunk | about 13 ms | 21 ms |
    | 8 cube chunks | 81 ms | 179 ms |
    | `--time-far-field`, building, three viewpoints | 370–489 ms in all | 214, 222 and 47 ms |

    The 2D is far cheaper. A chunk is slower: it now samples all 69³
    points with 7 octaves (about 9.3 ms of noise alone, as measured
    beforehand) where e2 composed from its parent's data; FastNoise2 is
    44% of the time, `buildBrick` 16%. Rendering performance comes first
    for far terrain, so this stays as is for now.
  - **Tests:** `testOctaves` replaces `testBinning`; the transient checks
    became "only the roots hold data"; the dump writes `octaves.txt` in
    place of `bins.txt`; a check that blend terms come in ascending order;
    the octave table checks amplitudes fall throughout. Release and Debug
    pass 33/33, and a Debug lavapipe run of `far-field.json` under
    validation is clean.
  - **Exploring:** J jumps 50,000 ahead and L lands the camera 5 above the
    ground (owner).
  - **Noted for v0.2.16** (owner): `columnTop` should sit between noise
    generation and the meshers.
  - **Looks** (lavapipe, `/tmp/fn2`): islands with highland interiors at
    root scale; from the ground, rolling grassland with ridges behind.
    Everything is grass-topped, as material depends only on depth.
- **g. The 2D height to 4, and carve-only caves** (built, to judge by
  eye; owner 2026-12-05).
  - **`landmass` down to 4:** the near band runs 32 to 4 (four octaves at
    λ/32), so a chunk's height is the 2D field with its finest octaves.
    No separate `detail` field. The mid band (256 to 64) is at gain 0.7
    for now (owner: to see the effect; 8, 5.6, 3.9).
  - **Caves only carve:** nothing is solid above `surface`
    (`terra::solidAt`); below it the bias is the crust (1.5) to 8 down,
    falling to the floor 0.15 by 40 (owner: bigger, more common caves).
    The caves field runs 512 down to 4 at gain 0.6, its 512 octave in the
    far tier, so every cube node takes far-tier key cells. The bias's
    ramp above the surface and `SurfaceBounds::ramp` are gone.
  - **The 3D sampled only below the surface:** `sampleField` takes the
    caves only at each column's points below `surface` (a z count per
    column through `FieldSampler::addBand` and `evaluate`), the rest left
    at 0 and never read. `classify` treats unsampled points as anywhere in
    the caves' bound. Nothing relies on the crust (owner: caves are buried
    only briefly).
  - **Speed** (Release, this machine): a chunk across the ground (13% of
    its points below the surface) takes 9.9 ms, against 23 ms for one
    wholly underground; 8 chunks across the ground (41%) 134 ms, against
    187 ms underground. `--time-cartographer` now times both.
  - **Tests:** the bias test checks carving (nothing solid above the
    surface, cutting under −floor deep down); the key test expects
    far-tier cells for every cube; the octave table expects `landmass` to
    4 and caves from 512; the reference check expects 0 above the surface.
    Release and Debug pass 33/33.
  - **Looks** (`/tmp/fn2`): `dumpg/slice-4.png` and `slice-16.png` show
    the chambers under an unbroken crust, fewer and larger at 16-unit
    cells, which sample only the octaves of 64 and up; from the ground
    (`land_g.png`) much as before, a little rougher near at hand.
  - **Tuning from a scenario** (owner: many combinations to judge by
    eye): `terrain.gains` sets `landmass`'s gain per tier (`near`, `mid`,
    `far`, `continental`, each in (0, 1]) and `terrain.caveFloor` the
    caves' floor. `terra::tune` takes them once, before the tables are
    built, and is fatal after, so nothing is read per sample; the dump
    tool keeps the defaults.
- **3D under the 2D, planned for caves** (owner, 2026-12-05: "something
  is conceptually wrong").
  - **The bug:** under 2D tiles no cube node was wanted, so a cave saw no
    3D beyond the 27 eager chunks and its gaps never filled. The tile
    gate answered two questions with one answer: which representation
    draws the surface, and whether 3D exists there.
  - **The fix:** under 2D tiles a cube node wholly below the surface's
    lowest is planned by distance like any node, and its leaves are made
    only when a gap or face signal asks for them (`leafAt` finds them).
    One reaching into the surface's range is kept only as structure while
    it splits; one above that isn't wanted, as before. The lowest is
    `Surveyor::surfaceLowOver`: the height at the box's centre less
    `probeReach` (the 2D's omitted amplitude below the probe's 4 spacing,
    plus how far it can move across the box's half-diagonal), a pure
    function of the box. Using the made column nodes' bounds was tried
    first and dropped: plans changed as the 2D was made.
  - **Measured** (lavapipe, Release): above ground, the same 51 chunks are
    made as before and the capture is byte-identical; planning takes a
    median 1.40 ms against 1.29 ms. In the cave at (63598, 69632, 1386),
    478 below the surface, signals make buried leaves, but gaps remain:
    a ray crossing a cave into a certain-solid node sees a face nobody
    draws (certain nodes aren't meshed). Next: reclassify such a node
    when a ray sees it.
  - **Test:** `testUnderground`: at ground level 8 leaves are planned
    under 2D tiles, all below the surface, and none is made; 1,500 down,
    669 are, and one 300 away is unmade until wanted, then made. Release
    and Debug pass 33/33.
- **Solid nodes a ray sees, reclassified** (owner, 2026-12-05: "if we can
  see the node, our certain-solid classification is broken since we
  don't draw it").
  - **The bug:** a certain solid node is solid throughout, but the tree
    took it as never seen, so never drawn. Beside a cave, its face toward
    the cave was drawn by nobody (each chunk draws only its own faces), and
    a gap's walk stopped at it with nothing to make.
  - **The fix:** `walkRay` (`chunk_walk.h`) reports where a walk ends,
    unmade or solid, and whether every cell before was made or certain
    air. A gap's walk that reaches a solid node that way, not from inside
    it, calls `Terrain::reveal`: the node is marked `seen`, unmade, wanted
    if it is a drawable leaf, and the next plan may split it. A seen node
    stays Mixed when made again, and is made by a Node request of its own
    (`makeSeen`), which builds its Brick despite its certainty; its
    meshes are then drawn like any leaf's. A face's walk never reveals
    (it may run past the face it saw); a walk through an unmarked cell
    doesn't (the ray isn't known empty), so nothing is revealed from
    above ground. Meshing stays independent of neighbours (owner).
  - **Measured** (lavapipe, Release): in the cave view the magenta and the
    sky seen through the missing faces are gone, a stone wall in their
    place (35 chunks made, against 33); above ground the capture is
    byte-identical, the same 51 chunks.
  - **Tests:** `testReveal` (from that cave): a revealed solid chunk is
    made with its Brick; a larger solid node is drawn as a leaf with its
    Brick after its reveals; nothing counts as a remake. The walk test
    checks the end state and `clear` (unmarked cells and the camera's own
    node aren't clear). Release and Debug pass 33/33.
  - **Not fixed** (owner: a longstanding issue, no fix yet): pixels above
    the horizon aren't gap candidates, so from underground an empty upward
    ray doesn't signal.
- **"Vanilla" terrain by default** (owner, 2026-12-05: a neutral,
  naturalistic start for nonlinear transformations, smooth at the fine end
  since its detail shows under magnification).
  - **Gains:** continental 0.6, far, mid and near 0.5 (were 0.8 and 0.7
    for mid). The tops already follow λ/32, so at 0.5 the spectrum from
    65,536 down to 4 is one uniform line (every octave's steepest slope
    about 0.28). The continental tier sits under it, gentle continents with
    the terrain "on top"; its finest octave (1,440 at 131,072) is under
    the far tier's 2,048, the one rise in the spectrum.
  - **Peaks** (`/tmp/fnbench/spectrum2`, 4.2 million units square, four
    seeds): mean max 8,424, worst 8,683, against 9,650 and 9,986 at
    continental 0.8; the amplitudes sum to 11,936 (was 13,856).
  - **Tests:** the octave table checks λ/32 for every octave from 65,536
    down and the continental tier under it, falling within each tier (no
    longer all the way). `testOctree`'s replan check plans once more
    first: on this terrain a 128 node split toward the eager chunks is
    made certain air, and the next plan merges its unmade children, as
    designed; after that nothing changes. Release and Debug pass 33/33.
  - **Looks** (`/tmp/fn2/land_vanilla.png`): smooth rolling hills under
    lower, broad relief.
- **A lamp for caves** (owner, 2026-12-05): L toggles a warm point light
  at the camera (`cameraLamp`, intensity 300, radius 48, placeholders by
  eye), put first among the frame's lights so the 16-light limit never
  drops it. Land moves to `=` (scenario key name `"="`). On open ground,
  looking down, the lamp raises the mean brightness from 0.22 to 0.36. The
  input test checks both keys. Release and Debug pass 33/33.
  In the owner's cave (43843, 173767, −176) it lights the walls a few
  dozen units off (west: mean 0.09 to 0.33); the nearest come out a little
  bright.
- **Facing on F1's World tab** (owner, 2026-12-05): yaw in degrees from
  east toward north with a compass point, pitch, and the point 100 ahead,
  ready as a scenario's `look`.
- **h. `erosion`: nonlinear weathering of the bands** (built, being tuned;
  owner, 2026-12-05: "this actually looks really good"). Two approaches
  were tried and rolled back first: a per-octave sigmoid steered by
  `relief` and `reliefScale` fields (scarps along noise contours: "it just
  looks weird"), and a progressive domain warp held under folding (at 0.5
  strength no visible change; at the no-fold limit streaked ridges, with a
  slope bound of about 210 times: "no dice").
  - **The field:** `erosion` (id 2), 2D, far tier, two octaves from
    16,384 at gain 0.5. From its value x, the percentile of |x|,
    u = 2Φ(|x| / 0.44) − 1 (0.44 its measured sd), so u ≤ knee covers
    `knee` of the area.
  - **The bands:** each of far, mid and near is summed apart and added
    times its factor (continental untouched). A band's curve holds its
    `max` up to the shared knee, then falls by a smoothstep to its `floor`
    at u = 1. The far band's input is u; mid's and near's are
    |sin(π · rounds · u)|, so they cycle as u rises (a stopgap for taking
    three values from one; to replace, owner). Defaults: knee 0.1, far
    1 → 0.1, mid 2 → 0.2 (3 rounds), near 3 → 0.3 (5 rounds).
  - **Bounds:** a band's octaves count at its `max` (amplitudes, totals,
    peaks); `betweenSamples` adds each factor's steepest change
    (1.5 (max − floor) / (1 − knee) per unit of input, 2φ(0) / σ per unit
    x, π · rounds for the sine) times the band's unscaled amplitude, never
    past max − floor. The far max is capped at 1: far tiles store heights
    in eighths in 16 bits (8,192 of span), and the unscaled far band
    already spans up to about 8,160 (a ×3 trial overflowed it).
  - **Tuning:** `terrain.erosion {knee, far {floor, max}, mid {floor, max,
    rounds}, near {floor, max, rounds}}`, each key optional.
  - **Tests:** none of its own yet (owner: validate and tweak first). The
    existing ones follow it: the octave table checks λ/32 times each
    band's erosion max; the test `Reference` scales each band by its
    factor as sampling does; `testUnderground`'s deep case picks the
    nearest unmade planned leaf past 150 (the plan no longer holds one at
    a fixed 300). Its ground case now plans no leaves under 2D tiles
    (was 8): the wider bounds lower the surface's guaranteed lowest, so
    fewer cube nodes are certainly below it; to revisit when the field is
    locked down. Release and Debug pass 33/33.
- **`erosion` split, and fixes found on the way** (owner, 2026-12-05).
  - **Two one-octave fields:** `erosion` (n₀, 16,384) and `erosionDetail`
    (n₁, id 3, 8,192), the noise of the two-octave field they replace
    (owner: at least three values from one field's cost, no harmonic
    functions). Mixed orthogonally: s = n₀ + n₁ / 2 (as before) drives the
    far band, r = n₁ − n₀ / 2, uncorrelated with it, the mid and near
    bands, so their patterns no longer follow the far band's contours.
    Mid and near cycle by a triangle wave, tri(rounds · u), not
    |sin(π · rounds · u)|: its corners fall where the curve is flat (under
    the knee, and at 1 under the smoothstep); its bound per round is 2,
    not π.
  - **A bound gap closed:** at coarse spacings the erosion field dropped
    its 8,192 octave, so its factors there could differ from full detail's
    by up to max − floor (thousands of units on the far band), unbounded
    by `omittedAmplitude`. The erosion fields are now sampled in full at
    every spacing (`sampledInFull`; their keys always required), so the
    factors are the same at every level of detail.
  - **Wants left under a certain node:** a coarse leaf wanted while its
    ancestors were unmade was served by making its topmost unmade
    ancestor; found certain, nothing under it is made and `leafAt` reads
    the leaf certain, but the want stayed (`wantedCount` above 0 with the
    terrain idle) until it expired, holding one of the 256 slots.
    `Terrain::install` now drops the wants under a node found certain.
    `testCoarseSignals` wants candidates in turn (the nearest the rays
    went toward, then ones the surface crosses) until one is made itself;
    each found certain first must leave no want (it failed before the
    fix: 8 such here).
  - **Certain solid only at chunk size** (owner: not worth handling
    otherwise). A 128 node is certain solid only if every sample clears
    the deep floor by its caves margin (+0.05; +0.17 at 256): 0 of 768
    nodes of 128 and of 256 tried at 150, 400 and 1,000 below the ground,
    against 33 of 432 chunks. `classify` returns Mixed for larger ones,
    so `Terrain::reveal` only ever reveals chunks (its plan-split branch
    and `makeSeen`'s coarse Bricks removed; a larger one is fatal).
    `testReveal` checks that the plan holds certain solid chunks only (8
    there) and reveals one; its larger-node part is gone.
  - **Fixtures:** `landViewpoint` looks only in a root's middle half (the
    terrain put its start at a root's corner, where the walk's first step
    brings the next root into view, made and split before it has a mesh:
    a gap at the far edge, not new); the omitted-amplitude check expects
    nothing omitted for the erosion fields.
  - **Found, not fixed:** caves near the surface under 2D tiles are never
    planned (owner: "caves just stop drawing"). Cube nodes there must lie
    below the probed surface minus `probeReach`, which erosion's loose
    factor bound widened about fivefold (923 at a chunk, 5,485 at 1,024;
    172 and 1,748 before); cells in nodes dropped for it are Outside, which
    gap walks pass. To be replaced by the 2D's own sampled minimum (next).
    Release and Debug pass 33/33.
- **3D under 2D tiles planned by distance alone** (owner, 2026-12-05:
  "3D underground should not have that much knowledge of the surface";
  the plan stays a pure function of the viewpoint). Caves near the
  surface stopped drawing: cube nodes under 2D tiles had to lie below the
  probed surface less `probeReach`, and cells in those dropped for it were
  Outside, which gap walks pass (923 at a chunk, 5,485 at 1,024 with
  erosion's loose factor bound). That condition, `surfaceLowOver` and
  `probeReach` are gone; where a 3D leaf and a 2D mesh both exist, both
  are drawn (owner: visual glitches deferred until the code stabilises; a
  fix in `TerrainView::drawFlags` is noted for later in versions.md, with
  the Outside walks and the erosion bound). Tried first and reverted: the
  bound from the drawn 2D's own lowest sample, which made the plan depend
  on what 2D was made. `testUnderground` plans 224 leaves under 2D tiles at
  the ground (0 before) and 817 1,500 down (37); the rung test expects no
  None nodes. Release and Debug pass 33/33.
- **Erosion's sampling, simplified** (owner, 2026-12-05: cleanups,
  whatever they save). The two percentiles (u_s for the far band, u_r for
  mid and near) are computed once a column (`terra::erosionAt`), not once
  a band; `erosionGain` applies a band's curve to them. Each band's terms
  are scaled by its factor as they are added (`FieldSampler::addBand`'s
  per-column factor, the lone point's the same), so no band is summed
  apart into a temporary and added again; the sums differ from before only
  by rounding. Measured on the way: a plan probes the surface 424–596
  times (`Terrain::heightAt`, about 10–11 µs each: 5–6.5 ms of its 8);
  walking, 97–99% of probes repeat a point an earlier plan probed.
  Release and Debug pass 33/33.
- **The Surveyor's probe cache** (owner, 2026-12-05: a wrapped 2D array,
  no hashing). A plan probes the surface at tile centres, 424–596 times
  (`Terrain::heightAt`, about 10 µs each); 94–99% repeat a tile an
  earlier plan probed. `Surveyor::groundAt` keeps, per tile size (2^7 to
  2^17), a 64 × 64 array indexed by the tile's coordinates modulo 64 (a
  clipmap), each slot tagged with its tile, about 720 KiB at most: no
  hashing, no eviction (new tiles overwrite old ones as the viewpoint
  moves), and the values `heightAt`'s own, so plans stay a pure function
  of the viewpoint. `PlanStats` counts probes and hits; the benchmarks
  print them.
  - **Measured:** the same plan again takes every probe from the cache
    (no tile size overflows 64 within a plan); walking and flying, 99.9%
    of probes hit. Marking out: 0.72–0.85 ms a plan on average along the
    walks, 1.7 ms at worst (was 7.6–8.3 ms at worst); a first plan still
    8.5–10.5 ms. Busy frames' medians barely move (26–34 ms): building
    dominates them.
  Release and Debug pass 33/33.
- **Erosion made cheaper after profiling** (owner, 2026-12-05; Tracy,
  `--time-far-field`, 441 column requests). Erosion was 43% of a column
  request: its percentiles 19% (two `erf`s a column), its fields 14%, its
  factors 11% (a tuning lookup and a `floor` call per band and column).
  - **erf** by Abramowitz and Stegun 7.1.27 (`erosionAt`): within
    4.7 × 10⁻⁴, its steepest 1.1226 under erf's 1.1284, so the bound's
    constant stands.
  - **A band's curve read once a band** (`ErosionCurve`, the gain inline in
    terra_toy.h); the triangle wave's floor by truncation (its input is
    never negative).
  - **Measured:** percentiles 673 → 274 µs a request, factors 207 → 91
    µs; a column request 3.62 → 2.53 ms on average (generation 1,596 →
    1,102 ms over the benchmark). Erosion is now about 33% of a column
    request, its two fields' noise the most of it (400 µs; one pass over
    their regions for both octaves, deferred). Walking (`--time-replan`),
    building is 99% of `update()`, and the caves' noise 64% of building;
    erosion 3% (owner: the caves keep their fine noise).
  - **Zones** added for it (empty without `BEACON_PROFILING`):
    `sample.erosionFields`, `.erosionPercentiles`, `.erosionFactors`,
    `.band`, `.noise`, and `content.bounds`, `.columnTop`, `.classify`.
  Release and Debug pass 33/33.
- **Erosion locked down** (owner, 2026-12-05: the current defaults).
  - `testErosion` (pure): the defaults (knee 0.1; far 1 → 0.1; mid 2 →
    0.2, 3 rounds; near 3 → 0.3, 5 rounds) and the bands' maxima; the
    percentile within 4.7 × 10⁻⁴ of 2Φ(|v| / σ) − 1, rising, symmetric,
    in [0, 1), its steepest 1.804 under the bound's 1.813; each band's
    curve within [floor, max], its max up to the knee (the triangle wave's
    input reaches it at knee / (2 · rounds)), its floor where its input is
    1 (the far band's at u = 1, the others' troughs at (k + ½) / rounds,
    their peaks at k / rounds), never steeper than `betweenSamples`
    assumes; continental ×1.
  - `testErosionFields` (sampled, a 64 km square): the mixes' sd 0.465
    and 0.426 against σ = 0.44, correlation 0.034, 8.1% of the area under
    the knee (checked within 0.05, 0.1 and 0.04); both fields the same at
    every spacing; `landmass` at spacings 1 to 1,024 within its omitted
    amplitude of full detail at 1,800 points (closest 76%), and pairs
    within `betweenSamples` (closest 24%).
  - Scenario: `terrain.erosion` parsed, each key optional; out-of-range
    and unknown keys named in the error.
  Release and Debug pass 33/33 (Debug 58 s, was 54).
- **Mountain ranges** (built, being tuned; owner, 2026-12-05: ranges about
  6 miles apart, their own ridged crests, a max of the terrain and the
  mountains rather than an uplift, cliffs from the start, "adventurous").
  - **Fields:** `ranges` (id 6, one octave at 65,536, sampled in full) and
    `mountains` (id 7, ridged: FastNoise2's FractalRidged, 1 − 2|n| an
    octave; 32,768 to 512 in the far tier, 256 to 64 in the mid);
    `kFieldIdCount` 8.
  - **The height:** h = base + b × min(f(M − base), cliffCap). b, the
    belt, is 1 within `width` of `ranges`' zero lines and falls by a
    smoothstep over `edge`: a narrow edge is an escarpment. M is the ridged
    sum shaped to (r / A + 1)² / 4 × height (sharp crests, concave flanks),
    then terraced (steps of `step`, risers a `riser` of a step, mixed in by
    `terrace`): cliff bands. f is a smooth ramp, the max of base and M
    with a concave apron `talus` wide at the foot. Defaults (bold): height
    8,000, width 0.12, edge 0.01, talus 300, cliffCap 6,000, step 250,
    riser 0.1, terrace 0.7. Peaks stay within height + terrace × step.
  - **Bounds:** h's sensitivities to base and M are each in [0, 1] and sum
    to at most 1, so h moves at most max(base's, M's) plus cliffCap times
    b's change. M's change: the smaller of the terrace's steepest (10.8)
    × R's and R's + terrace × step. Globally (`omittedAmplitude`,
    `betweenSamples`) a belt edge is assumed anywhere; a node's own bounds
    are local (`terra::localSurfaceMargin`, from its `ranges` values,
    sampled in `composeNodes`): the base's alone outside belts, and the
    escarpment term only where they meet an edge. The global bound alone
    widened every column node's bounds by up to 6,000 (the sky above
    16,384 no longer certain air, no open sea).
  - **Tests adjusted:** the view test's 2D may now be drawn under the
    eager chunks (a steep face near the camera can leave its tile 2D; the
    overlap is the deferred one), never over a 3D tile. The existing
    checks of landmass against its bounds at every spacing pass with the
    mountains (closest 65% and 33%).
  - **Tuning:** `terrain.mountains {height, width, edge, talus, cliffCap,
    step, riser, terrace}`, each optional (height 0: none).
  - **Looks** (`/tmp/fn2/m_grid.png`, four views from 12,000): massifs
    behind sheer escarpments, jagged crests, plateaus with cliff edges.
  Release and Debug pass 33/33 (Debug 74 s, was 58).
- **Travel keys** (owner, 2026-12-05):
  - **J** now jumps to the terrain under the crosshairs: the camera goes
    to eye height above the point the view ray first meets the standing
    surface (the ground, or the sea's top), keeping its view. Nothing
    happens if the ray meets nothing within the view radius (2¹⁷ across)
    or starts at or below the surface. `TerrainView::groundAlong`
    marches the ray against `Terrain::heightAt` in steps of a quarter of
    its height above the surface (at least 2 units and 0.2% of the
    distance), then bisects, so it stands in for the drawn meshes; the
    3D (caves, overhangs) is not tested. The old 50,000-unit jump ahead
    is gone.
  - **?** (Shift + /, by key position, so the US layout's) teleports to
    a random x and y, uniform within ±1,000,000,000, as high above the
    new ground as the camera was above the old (at least eye height).
    Each run differs; a run with scripted events uses a fixed seed. Both
    keys log where they went. Scenario key name `"/"` (with
    `"shift": true`).
  - **Tests:** the input test checks J, Shift + / and that plain / does
    nothing; `testGroundAlong` checks straight down, a slanting ray (on
    the ray, on the ground, clear of the ground before it; 0.2 ms),
    upward rays and rays from under the ground.
  - **By hand** (lavapipe, from the 12,000-up mountain view): J landed at
    (64000, 68544, 587) on the slope under the crosshairs; ? went to
    (−126923000, 609076755) at the same height above the ground.
  Release and Debug pass 33/33.
- **Ridged mountains everywhere, blended with the base** (owner,
  2026-12-05: belts dropped for now, kept in the code; commit and fix
  forward). `terrain.mountains.belts` false by default; cliffCap back to
  6,000 for when they return.
  - **Weighted ridged octaves:** FastNoise2's weighted strength 0.5
    (`strength`): detail stays on the crests and thins in the troughs.
    Its bound adds strength × each octave's amplitude × the change of the
    octaves above it in its band.
  - **Two coasts mixed by w** (a smoothstep of `ranges` over ±`coast`
    0.3): [a] the base makes the coast: M over the land and its mirror
    (× `trench` 0.5) under the sea, each damped to nothing within `shelf`
    (1,000) of the shore; [b] M makes the coast: M' = M − w × `depth`
    (2,000), the max above sea level and the min below, each faded in over
    `fade` (2,000), so valleys flood as fjords. h = [a] + w ([b] − [a]);
    depth moving with w tilts [b]'s waterline across the mix (owner,
    2026-12-05).
  - **Less of the world mountains, slopes kept:** an exponent of 4 on u
    (tried) made spires, so it is back to 2 (`exponent`). Instead a
    one-octave `massifs` field (id 1, 65,536, in full: the far tier's
    largest clean wavelength) takes an offset P = `drop` (6,000) ×
    smoothstep((`at` − n) / `spread` + ½) off the raising, `at` 0,
    `spread` 0.4: an offset leaves the slopes, and where P is 0 the
    height. P never cuts ([b]'s trenches still follow M').
  - **Bounds:** correct but loose (global, the fades bounded at their
    worst: up to about 10× the base's change). Highest and lowest surfaces
    follow the mountains and trenches.
  - **Looks** (`/tmp/fn2/e_grid.png`, `p_grid.png`, `v_grid.png`): ridged
    peaks with lowlands, lakes and coasts between, much variety; the
    terracing still at one height (250).
  - **Tests:** the octave table's omitted-amplitude and lowest-surface
    identities now allow the mountains' extra. **Known failing, to fix
    forward** (the loose bounds and the new terrain): the bounds test
    (no open sea found, the sky above 16,384 not certain air), the far
    tolerance and octree checks, water boxes, reveal, and gaps_check (the
    signals don't go quiet in 22 s). Release 29/33; Debug not run.
- **Ridged to a few feet, M purely ridged, a terraces field** (owner,
  2026-12-05: three kinds of terrain, each full scale: fBm, ridged and
  terraces; a checkpoint).
  - `mountains` gains a near band (32 down to 4); M's terrace mix is 0 by
    default (the belts' code keeps it), which also tightens M's bounds.
  - `terraces` (id 4): fBm with landmass's bands and λ/32 amplitudes (no
    continental tier), each band quantised on its own
    (`terra::terraceBand`: far steps 1,000, mid 8, near as it is; risers
    5% of a step), mixed in by 0.05 to 1 from an erosion percentile (far
    u_r, mid u_s), so riser heights vary over the world. T less P_T
    (`strata`, id 8, one octave at 32,768, in full) enters by the smooth
    max after the mountains, over land and sea. Tuning
    `terrain.terraces {farStep, midStep, riser, mixLo, mixHi, drop, at,
    spread}`. Grid, point estimate and the tests' reference agree to the
    bit.
  - **Looks** (`/tmp/fn2/t_grid.png`, `lo_grid.png` from 3,500): T wins
    the max at about 29% of samples, mostly in low ground: flat treads
    fill valleys (a lake, a fjord covered) rather than mesas standing up;
    long low walls (the mid band's 8-unit steps, 3–4 blocks) run for
    hundreds of blocks and look artificial. Terraces as a separate kind in
    the max isn't the answer (owner, 2026-12-05): next, a flavour mixed
    into the other two.
  - **Tests:** `beacon_tests` passes again (M's tighter bounds);
    `cartographer_composition`, `terrain_tree` and `gaps_check` still fail
    as before (the loose bounds and the new terrain). Release 30/33; Debug
    not run.
- **The per-octave engine** (owner, 2026-12-05; design/worldgen.md,
  worldgen/terrain-shaping): `landmass` (F), `mountains` (R) and the
  terrace control `terraces` (C, no longer a height; `strata` gone) are
  evaluated octave by octave, coarsest first, each octave blended over key
  regions before it is shaped (`terra::schedule`, `terra::shape`,
  `FieldSampler::addOctave`, `evaluateOctaveAt`).
  - **F:** erosion per octave, its curves interpolated in log₂ wavelength:
    far down to 512 (so no far octave passes the far max of 1, the far
    tiles' 16-bit span), far to mid by 128, mid to near by 11.
  - **R:** FastNoise2's ridged weighting (strength 0.5) run across all the
    octaves rather than restarting per band; u clamped to [0, 1].
  - **Terracing:** after every far, mid and near octave of F and R, Q(z) =
    z + m (stair − z) with step k × the octave's amplitude (`k` 0.5,
    `riser` 0.1): cliffs from the far octaves' hundreds of feet to the mid
    octaves' few. F's mix from C/σ (`atF` 0.7, `spreadF` 0.5), R's apart
    from a triangle wave of C/σ (0.75 cycles a σ; `atR` 0.75, `spreadR`
    0.2); σ C's sd down to the octave. Tuning `terrain.terraces {k,
    riser, atF, spreadF, atR, spreadR}`.
  - **Bounds:** walked over the schedule (`shapedBound`): each octave's
    change, then its quantisation error's, at most min(m × max(1, 1.5 /
    riser − 1) × the change so far, 2 m step), plus step × the mix's
    change; omitted octaves at their largest plus m step. The highest and
    lowest surfaces allow riser × step up and (1 − riser) × step down an
    octave.
  - **Speed:** grid, point estimate and the tests' reference run the same
    arithmetic (bit-identical). Coordinates and blend weights are found
    once a band and region (`OctavePlan`), each octave's source has
    feature scale 2⁻ⁱ so FastNoise2 scales positions in its SIMD loop,
    the shaping loops are one array a quantity (`ShapeGrid`) and
    branch-free (a vectorisable floor; terracing skipped in blocks of 64
    with no mix), and R's mix needs no erf. On `--time-cartographer`'s
    fixed requests (`perf stat`): instructions 2.94e9 against 2.99e9,
    cycles 1.14× (the 2D sampling about 130 against 110 million cycles;
    the owner's session ran alongside, so wall times were noisy).
  - **Looks** (`/tmp/fn2/o_grid.png`): from 3,500, stairstepped cliff
    bands and plateaus on the uplands, rock promontories and a spire on a
    ridge; from 12,000, grooved and stepped mountain flanks.
  - **Tests:** the octave-table checks allow erosion's interpolated max
    and the shaping's omitted terms. Release 31/33 (`gaps_check` passes
    again; `cartographer_composition`, `terrain_tree` as before); Debug
    31/33 in 135 s (was 74; measured with the owner's session running).
- **Ridged weighting 0.25** (owner, 2026-12-05: tried by scenario, better
  than 0.5: peaks less needle-like). Release 30/33: `gaps_check` fails
  again on this terrain (the signals don't go quiet in 22 s), with
  `cartographer_composition` and `terrain_tree` as before.
- **Less of the world mountains** (owner, 2026-12-05): `massifs`' `drop`
  8,000 (the mountains' height, so where the drop is full no mountain
  shows) and `at` 0.25 (about 14% of the world full mountain country, 31%
  between, 55% without; `massifs` sd 0.42, `spread` 0.4). Looks
  (`/tmp/fn2/d_grid.png`): fewer ranges, the base's own land and water
  between them; where mountains had stood on low ground, sea or lakes now.
  Release 31/33 (`cartographer_composition`, `terrain_tree` as before).
- **Terracing as an overlay** (owner, 2026-12-05: no net lowering): the
  stair stands (1 − riser) / 2 of a step above its step's foot, so over a
  step stair − z averages 0 (200,000 samples at step 1,024: mean −464 before,
  −3 after; extremes ±462, half a tread). The highest and lowest surfaces
  allow (1 + riser) / 2 and (1 − riser) / 2 of a step an octave; the
  error's bounds are as before. Looks (`/tmp/fn2/z_grid.png`, before on the
  left): terraced ground now stands as often above the smooth surface as
  below it: flat-topped mesas and a tall butte standing out of the land,
  stepped cliffs. Release 31/33 as before.
- **C's gain a setting** (owner, 2026-12-05): `terrain.terraces.gain`
  (0, 1], 0.5 by default (no change); C's bands' amplitudes follow it
  (gain^first, the series unbroken across bands), and σ and the bounds
  with them. At 0.5 the octaves from 8,192 down carry about 12% of C's
  spread and the mid and near bands 0.4%, so every octave's mix is nearly
  the same; higher, the finer octaves weigh more. Release 31/33 as before.
- **Per-octave quantisation, erosion as a field, C's decay** (owner,
  2026-12-05):
  - **Quantisation:** each far, mid and near octave's own contribution is
    quantised before it is added (F += eᵢ Q(aᵢ nᵢ), R += Q(bᵢ wᵢ rᵢ)), not
    the running sum: no strict strata, and no octave re-quantising a
    coarser one's cliffs. A cliff is m × step tall along its octave's
    contour. Looks (`/tmp/fn2/p8_grid.png`, cumulative on the left): a
    mix, eroded and rugged clifftops rather than mesas, and cliffs whose
    height varies only slowly along the contour.
  - **E:** `erosion` (id 2) is a full-scale field at landmass's far, mid
    and near wavelengths, each octave weighing 1, read as a decaying sum
    Eᵢ = decay × Eᵢ₋₁ + nᵢ (`decay` 0.6). Each landmass octave, after its
    terracing, is scaled by floorᵢ + (maxᵢ − floorᵢ) × smoothstep((Eᵢ/σᵢ −
    at) / spread + ½) (`at` 0, `spread` 2.5; far {0.1, 1}, mid {0.2, 2},
    near {0.3, 3}, interpolated in log₂ wavelength as before). Gone:
    `erosionDetail` (id 3 unused), the percentiles, erf, the triangle
    waves, `knee` and `rounds`. Tuning `terrain.erosion {decay, at,
    spread, far/mid/near {floor, max}}`.
  - **C:** a decaying sum Cᵢ = decay × Cᵢ₋₁ + nᵢ (`terrain.terraces.decay`
    0.6) in place of the gain; σ = 0.42 × √(Σ decay²ʲ).
  - **Looks** (`/tmp/fn2/e2_grid.png`, p8 on the left): a sheer tower
    becomes a rugged massif with short cliff bands at several heights;
    plateau cliffs vary in height along their length and fade into
    slopes. The mesa look is gone. Ridged peaks unchanged (E is on
    landmass only).
  - **Tests:** `testErosion` rewritten, `testShapedBounds` in place of
    `testErosionFields`, the scenario parsing updated. Release 31/33 and
    Debug 31/33 in 188 s (was 135; `cartographer_composition`,
    `terrain_tree` as before).
- **Two key tiers, 262,144 the top octave** (owner, 2026-12-05; found by
  straight lines in the terrain at (963283176, 904476677)):
  - **The cause:** the continental tier's one region, centred on the
    origin, gave its octaves coordinates of about 2,400 top wavelengths
    there, where a float steps 128 and 32 units: its octaves were constant
    over rotated 128 × 32 rectangles, a few units' steps between them.
  - **Tiers:** near (2¹³, octaves 512 down to 4, every field) and far
    (2²⁰, 262,144 down to 1,024); mid and continental gone. A region's
    coordinates stay within about 0.5625 × its spacing of the centre, so
    f32 holds them to about spacing × 2⁻²⁴: 0.0005 near, 0.06 far. Near is
    the least a 2¹³ cube node allows (it samples the 512 octave); far is 4
    top wavelengths a region, wider than its release radius (accepted).
    Grid offsets: near 3,011, far 2¹⁹ + 1 (48,611 first: the origin inside
    a far blend band on both axes, every far octave evaluated four times,
    column requests there about twice as slow).
  - **Noise frames:** no region offset (regions are independent by seed and
    rotation; one offset for all of a band's octaves can't keep nesting
    lattices apart); rotations kept.
  - **Bands:** landmass one series at gain ½ from 262,144 (top 2,000)
    down to 4; the 524,288 octave and the 0.6 continental series gone.
    erosion and terraces from 262,144 too, every octave shaped by one rule
    (owner: E and C on the top octaves as on the rest). mountains and
    caves regrouped, amplitudes unchanged; all of caves in near.
  - **Settings:** erosion's far, mid and near are curve points by
    wavelength, not tiers (unchanged); `terrain.gains` is {near, far}.
  - **Tests:** tier lists, the key rule (near columns once 512 is sampled,
    near cells for every cube node, no far cells), offsets; `testNoise`
    probes each tier's own wavelengths (the far tier's down to 1,024: 4 in
    a 2²⁰ region was 1.5% of a wavelength a float step, inflating its
    slope); the field sampler walks mid-region in y; the key test's root
    straddles a far boundary; the land and sea search widened (areas tens
    of miles across); the deep-viewpoint check 3,000 down (steep ground
    beside the old spot). Release 31/33, `cartographer_composition` and
    `terrain_tree` failing only checks that failed before.
  - **Measured** (1024² samples at 4,096 spacing, octaves to 16,384; seed
    "lantern"): with the far offset at 48,611, landmass alone peaked at
    2,692 (0.67 of its summed amplitude), land 50%.
- **Landmass peaking near 4,000** (owner, 2026-12-05: height from the
  ridged mountains): the top amplitude 3,000 (from 2,000). Measured as
  above, on the final grid: landmass alone 4,237 at most, −4,521 at least,
  land 49.8%; with the mountains, the highest 6,898 (the mountains set the
  peaks), land 53.1%, deeper than 200 37.5%: no change to sea level or the
  massifs. The land and sea areas: lobes about 15 to 30 miles across,
  joined irregularly. Looks (`/tmp/fn3/t3_grid.png`, last round's terrain
  on the left): from 3,500, broad gentle lowland near sea level with rugged
  mountains on the horizon; from 12,000, mountain country more broken up.
  Speed (`--time-cartographer`, `perf stat`; not like for like, the
  terrain differs): 0.62 × 10⁹ cycles against 1.42 × 10⁹ before the
  tiers, most of it the 3D requests (the caves blend one tier's regions,
  not three).
  Release 31/33 and Debug 31/33 in 90 s (was 188; `cartographer_composition`
  and `terrain_tree` failing only checks that failed before).
- **The level rule's K 128** (owner, 2026-12-05: from 125, a power of two):
  beyond the handover a grid's spacing may be d / 128, so an octave is
  sampled out to 32λ and every switch distance is a power of two (the
  near tier's 512 released within 2¹⁴); sampling 2.4% coarser at a given
  distance, about 5% fewer nodes. The 3D cap is now exactly 8 at the
  handover (8.19 before; the same splits). Release and Debug 31/33 (Debug
  118 s, the machine loaded; `cartographer_composition`'s sky check fails
  again with landmass at 3,000, as it did before the tiers: its bounds are
  loose).
- **i. No bounds derived from the generator's formulas** (owner,
  2026-12-05; `world/octave-pyramid`'s decision, built):
  - **Declared surface range:** `surface` is clamped to −8,192 to 8,192
    (`terra::kSurfaceFloor`, `kSurfaceCeiling`), with the contract that
    nothing is solid above it (`kNothingSolidAboveSurface`). The view's gap
    walk and the 2D tiles' lowest top read the floor.
  - **Classification from samples:** a cube node is air, water or (chunks
    only) solid when all its own cells are, the same cells its Brick is
    made from, walked with an early stop where no Brick is wanted. It is
    `certain` (proven) at chunk size, where cells are voxels, and as air
    above the ceiling. A node uniform but unproven carries a flag and no
    data, isn't drawn, and splits by distance (`TerrainNode::uniform` and
    `certain`; `leafAt` answers with the nearest uniform ancestor where
    nothing finer is made; water boxes only on unsplit water nodes).
  - **Certain Air from the surface's exact extremes:** a node's sampled
    surface range is exact at spacing 1; chunk-sized nodes record theirs
    per 64-unit square, and a square's extremes, once its four quarters'
    are known, go up to 2¹³. A uniform cube node wholly above the highest
    surface over its footprint is proven air (water, wholly below sea
    level) when made and as the Surveyor plans. Kept for the session.
  - **The early stop by density and haze:** a far surface node stops where
    its spacing is within the level rule's (d / 128) over the haze's
    contrast at its distance; `surfaceStillToCome` gone.
  - **Removed:** `surfaceMargin`, `cavesMargin`, `omittedAmplitude`,
    `betweenSamples`, `shapedBound`, `localSurfaceMargin`, `highestSurface`,
    `lowestSurface`, the terrace slope, the octave table's erosion-max
    scaling, `ranges` sampled for margins, `testShapedBounds`.
  - **Tests:** `testBounds` became `testClassification`: a node's flag is
    its own cells', a chunk's is its Brick's and proven, nothing coarser is
    proven but air above the ceiling, guesses against full detail reported
    (0 wrong of 62). It also runs under three random tunings
    (`classification_tuning_1` to `3`, `--classification-tuning=N`: gains,
    caves floor, mountains to 9,000 past the ceiling, terraces, erosion); 0
    wrong guesses in each. `testFarTolerance` for the new stop. Release and
    Debug 36/36 (Debug 86 s, the machine loaded): `cartographer_composition`
    and `terrain_tree` pass in full for the first time since step h began.
  - **Measured** (against the previous commit): the drawn far field
    (`--time-drawn-far-field`) 253 nodes beyond 2,048 against 384, 105,719
    triangles against 119,234, 1.04 MiB against 1.18 (large nodes drawn
    nearer, small ones fewer); `--time-3d` at `ground-3d.json`: 2D 721 ms
    in 112 requests against 1,040 in 159, 3D 198 ms in 24 against 247 in
    24 (from 1,500 up: 23 chunks made against 27). Captures
    (`/tmp/fn3/i_grid.png`): the same views, the far field's triangles a
    little different.
  - **Noted:** whether a node is proven now depends on what was made
    before (remembered extremes), not on the viewpoint alone; the extremes
    aren't evicted yet (owner, 2026-12-05: remembering is fine; to be
    invalidated where a chunk is altered).
- **Right Alt+N's 2D boxes** (owner, 2026-12-05): a column node's outline is
  now a box from its surface's lowest to its highest over the footprint (as
  sampled), up to sea level where any of it is under the sea, in place of a
  square at the top; thin slabs over plains, tall boxes in the mountains.
- **j. Terrain tuning: the ridged mountains** (owner, 2026-12-05):
  - **No exponent:** M = height × u (u = (R / A + 1) / 2, A the ridged
    octaves' summed amplitude), in place of height × u² (owner: it looks
    better). Measured (1024² samples at 4,096 spacing, octaves to 16,384,
    seed "lantern"; u² in brackets): land 57.4% (53.1), above 1,000 25.7%
    (18.2), above 3,000 7.4% (1.8); median 139 (52), 90th percentile 2,572
    (1,633), 99th 4,850 (3,413), highest 7,420 (6,898), under the declared
    ceiling.
  - **The cliff bands on M gone** (`step`, `riser`, `terrace` from
    `terrain.mountains`; inactive since the engine's per-octave terracing,
    `terrace` 0). Release 36/36.
  - **Inland ranges higher** (owner, 2026-12-05): M = height × (R / A + 1) /
    2 + landmass's first `lift` octaves (`terrain.mountains.lift`, 2: the
    262,144 and 131,072 octaves, amplitudes 3,000 and 1,500), which still
    shape the base too. Linear, so the engine accumulates M itself coarsest
    first, with no intermediate: it starts at height / 2, gains F once
    landmass's `lift`th octave is in, and each ridged octave adds height /
    2A of its own (terraced in those units); `withMountains` takes M as it
    is (u's clamp gone). `height` 5,500 (from 8,000; owner). Measured as
    above (height and lift: land, above 1,000, above 3,000, 99th, 99.9th
    percentile, samples at the ceiling of 1,048,576): 8,000 / 0: 57.4%,
    25.7%, 7.4%, 4,850, 6,180, 0; 8,000 / 2: 56.3%, 24.9%, 8.3%, 6,180,
    7,923, 627; 6,000 / 2: 54.2%, 20.6%, 4.0%, 4,873, 6,429, 11; **5,500 /
    2: 53.5%, 19.3%, 3.3%, 4,551, 6,066, 3**; 5,000 / 2: 52.7%, 17.9%,
    2.8%, 4,233, 5,702, 0 (highest 8,015).
  - **Clamped, never fatal** (owner, 2026-12-05: rare statistical extremes
    mustn't crash the game): the surface was already clamped to the
    declared range; a far surface tile spanning more than its 16-bit
    heights hold (8,191.875: the sea at 0 and a peak at the ceiling) was
    fatal, and now keeps its top and clamps its lowest up (checked by
    `testColumnSurface`). Release 36/36.

  - **Two triggers in place of the massifs** (owner, 2026-12-05: two kinds
    of mountain; no filter fading them in, their edges a contour of a
    many-octave sum). The `massifs` filter (and P, `drop`, `at`, `spread`)
    gone. The ridged sum gains the 65,536 octave and is centred (no height
    / 2 start), and an offset on M's raising only decides where mountains
    stand: the larger of the triggers on (0 turns one off; both off, M
    unoffset).
    - **Ranges:** βD, D = (1 − 2|T|) − `triggerLevel`, T the `trigger`
      field (Field id 1, renamed from `massifs`): 2 octaves at 131,072 and
      65,536 (owner, 2026-12-05: up an octave from 65,536 and 32,768, the
      same coverage gathered in bands about twice as far apart). β
      `triggerHeight` 3,000, level 0.8; D's raise is at most β(1 − level),
      600.
    - **Continental:** γ min(L − `continentLevel`, 0), L landmass's first
      `lift` octaves (`ShapeGrid::l`), so mountains stand on the high
      ground and are buried below it. γ `continentGain` 4, level 1,100
      (about L's 80th percentile on land). Never raised: γ(L − level)
      unbounded lifted the high ground's peaks to the ceiling (γ 2, level
      1,100: 1,656 samples clamped of 1,048,576).
    - The coasts' cuts (the trench, [b]'s min) from M + height / 2, M as it
      stood before it was centred, so the coasts stay close to as they
      were (the agent's choice; to be redone).
    - Measured as above (the share of land raised more than 50 over the
      map without mountains, above 1,000, above 3,000, 99th percentile,
      samples at the ceiling): no mountains: land 49.8%, 11.9% above
      1,000, 99th 2,424; ranges only (β 3,000, level 0.8): 32.8%, 17.4%,
      2.3%, 3,782, 0 (level 0.7: 38.0%; β 2,000: 39.0%); continental only
      (γ 4, level 1,100): 24.0%, 14.8%, 3.8%, 4,418, 0 (γ 2: 35.0%);
      **both: 41.8%, 18.5%, 4.3%, 4,517, 0** (owner, 2026-12-05: not too
      mountainous overall). Scenario keys `terrain.mountains.continentGain`
      [0, 20] and `continentLevel` [−20,000, 20,000]. Release and Debug
      36/36.
- **j. Terrain tuning: the landmass** (owner, 2026-12-05):
  - **Erosion's contrast by octave** in place of the far, mid and near curve
    points: each landmass octave's factor runs from 1 − dᵢ to 1 + dᵢ along
    the same smoothstep of E, so with `at` 0 its mean is 1 and erosion
    moves relief around without changing its amount. The old far point
    (0.1 to 1) averaged 0.55, halving every octave from 512 up, the
    continental ones too: most of the flattening seen since the retiering.
    Defaults: 0 at 262,144 and 131,072 (untouched), 0.5 at 65,536, 0.86
    from 32,768 to 4,096 (the hills, one octave below the ridged
    mountains' top), 0.75 at 2,048, 0.7 at 1,024, 0.9 from 512 down.
    Scenario: `terrain.erosion.contrast {"<wavelength>": d}`, d in [0, 1);
    the `far`, `mid` and `near` keys gone, and with them the far max's cap
    of 1 (the far tiles clamp now).
  - **Landmass top 2,800** (from 3,000; owner: a bit of clamping allowed),
    the continental mountains' level 1,025 (from 1,100, scaled with it).
    Measured (1024² samples at 4,096 spacing, octaves to 16,384, seed
    "lantern"; before the contrast, at a1dab01, in brackets): without
    mountains land 49.6% (49.8), above 1,000 24.0% (11.9), above 3,000
    0.8% (0.2), median land 967 (470), 99th percentile 2,927 (2,424);
    with them land 50.5% (51.5), above 1,000 30.9% (18.5), above 3,000
    9.3% (4.3), 99th 5,154 (4,517), 3 samples of 1,048,576 at the ceiling
    (0). The mountains raise 53.0% of land (41.8%), L₂ being larger.
  - **Rough in places** (owner, 2026-12-05: rougher in some places than
    others): E stops at 1,024 (its near band gone, 8 fewer octaves), so
    the finer octaves read E as it stands there and vary by patches, not
    at their own scale; the near tier's gain 0.65 (from 0.5) so the rough
    patches show. Measured (8 spacing, 3 sites of 1024², no mountains):
    octaves 512 to 32 per 512-foot block, sd 0.96 at the 10th percentile,
    3.18 median, 5.20 at the 90th, 5.4× (before: 1.81, 2.70, 3.72, 2.1×).
    The octave table's test now holds the far octaves (and the near band's
    first) to the fixed slope. Release and Debug 36/36.
- **j. Terrain tuning: terracing** (owner, 2026-12-05):
  - **The stair only takes away:** its tread at the step's foot (the
    centred overlay's lips stood half a step above the surface past every
    riser, so walls marched along the step contours). Rising above the
    smooth surface only in a sliver at a riser's top. Terracing from
    `terraces.top` down (65,536; owner): with every octave terraced the
    lowering took land from 49.6% to 41.5% of the map (mean −316); from
    65,536, 47.7% (mean −68), measured at 4,096 spacing without mountains.
  - **Winding** (owner: cliffs' size from their octave, their line from
    finer ones, so they don't run long and straight): an octave's stair is
    taken of its contribution plus the next `winding` finer octaves' of its
    field (landmass and ridged apart), so the cliff follows that sum's
    contour; its step still its own. In the one pass each terraced octave
    waits in a ring for those octaves; `terra::finish` settles what waits
    for octaves not sampled at the spacing (compose, the point estimate and
    the tests' reference call it). Winding 0 matches the earlier terracing
    to float rounding (8 of 1,048,576 samples). At a mountainous spot
    (64 spacing) ridged terracing at winding 0 left straight blades and
    streaks (the shark fins: a crest's V top in a riser's band); winding
    2 bent most into curved, connected lines, the cliffs steeper (3.3% of
    the area past 2:1, from 2.4%).
  - **Styles** (owner: cliffs and winding not everywhere, one style mostly
    in view): two independent fields, `landStyle` and `ridgeStyle` (ids 3
    and 8; 262,144 and 131,072, gain ½), scheduled first. Landmass winds by
    thirds of its style (`windingF` [0, 2, 3]); the ridged octaves are
    untraced below their style's median and wind by `windingR` [0, 1] over
    the quarters above; borders mixed linearly over ±`blend` (0.1σ), so no
    seam. The borders are the style's measured quantiles (S/σ ±0.484 and
    0.756: a million points over 400 far regions, sd 1.016; the normal's
    gave 35/30/35% and 23/27%). Regions about 20 to 60 miles across. Cost
    within the timings' noise. Scenario: `terrain.terraces.top`,
    `windingF`, `windingR`, `blend` (`winding` gone).
  - **Tests:** the octave order holds each field's place (the styles
    first); scenario parsing of the new keys; the coarse-signals test's
    "touching" check skips a certain ancestor holding the leaf (made, it
    proved its 256 parent air, which then answered across its faces).
    Release and Debug 36/36. Flats by truncation designed, not built
    (design/worldgen.md).
- **j. Terrain tuning: coasts from the mountains** (owner, 2026-12-05):
  - **One rule:** h = base + ramp(M − P − base), land and sea alike, ramp
    the talus-wide soft max. Gone: the two coasts mixed by the `ranges`
    field (and the field, id 6 unused), the shelf's smoothstep damping,
    trenches, `depth`, `fade` and the cuts' M + height / 2; the belt mode
    with them. `terrain.mountains` keeps height, talus, strength,
    triggerHeight, triggerLevel, continentGain, continentLevel, lift.
  - **The ranges buried at sea:** with the sea floor taking the max, the
    ranges' offset (at most 2,400 below M then) left them standing over it
    as often as over land; their offset now adds γ min(L, 0), the
    continental rate below sea level, so they drown off the coasts.
  - **Fewer ranges** (owner: fewer, not lower): T at 262,144 and 131,072
    (from 131,072 and 65,536), triggerLevel 0.9 (from 0.8), β 6,000 (from
    3,000; β(1 − level) still 600). **The continental level 2,000** (from
    1,025; the shelf fade had been holding them off the coasts).
  - Measured (1024² samples at 1,024 spacing, about 200 miles, seed
    "lantern"; land, land raised more than 50 ft by mountains, above
    1,000, above 3,000, coastline with mountains raised 200 ft within
    2,048 ft, islands of at most 15 sq mi per 1,000 sq mi of sea): the old
    coasts 48.9%, 54.4%, 29.9%, 8.3%, 37.6%, 26; one rule unburied 64.7%
    land, 81.2% mountainous coast, 49 islands; buried 54.0%, 74.4%, 39.4%,
    15.8%, 63.3%, 22; fewer ranges 51.2%, 67.5%, 35.4%, 14.5%, 46.0%, 18
    (the continental ones alone 61.4% raised); **level 2,000: 50.6%,
    42.0%, 29.4%, 8.0%, 33.6%, 18** (alone 21.1%; 1,500: 53.9% raised,
    11.2% above 3,000). The 99th percentile 5,278, one sample at the
    ceiling.
- **The default start** (owner, 2026-12-05): `beacon` without
  `--scenario` runs `scenarios/start.json`, the toy terrain from a new seed
  each run (`world.randomSeed`: a ULID, its text the seed, logged as
  `terrain seed "…"`) and teleported to a random spot standing on it
  (`camera.teleport`: as `?`, logged as `started at x y z`; open sea about
  half the time, standing on the water). The v0.1 scene is
  `--scenario scenarios/v0.1-scene.json`, as the tests and headless checks
  already name it.
- **`.`, "here"** (owner, 2026-12-05): logs the seed and the camera's
  position and look (100 ahead, as F1's) as a scenario's `world` and
  `camera` fields, to paste (checked on lavapipe: the line parses as JSON
  in braces); only the camera in the v0.1 world. `design/input.md`'s key
  table also had Land on L: it is `=` (L the lamp). Release and Debug
  36/36.
- **No default camera** (owner, 2026-12-05): a scenario without
  `camera.pos` used to get the v0.1 start view, (10, 10, 19), under the
  ground on the terrain. Now on the toy terrain it starts at random,
  teleported as `?` does, east and level (a scripted run, one with events,
  the same each run, as `?`'s); the chunk world requires `camera.pos` (a
  file without it fails to load, naming it; `v0.1-scene.json` and every
  scenario including it give it). `camera.teleport` is gone (no camera is
  the random start); `start.json` is the seed and the window. The start
  position is logged on terrain whichever way it came. Release and Debug
  36/36.
- **k. The claim check** (owner, 2026-12-05):
  - **Viewpoints on seed "beacon"** (owner: testing the engine, not the
    game; found with `.`): `far-field.json` (and `gaps.json`), `coast.json`,
    `ground-3d.json` (and `walk.json`), and a new `mountains.json`; the
    measurement tools (`--time-drawn-far-field`, `--time-3d`, the on-demand
    assessment, `--diag-3d`) at those cameras. The old cameras on
    "lantern" had terrain grown up around them (`far-field.json`'s against
    a mountain). ctest's own tests stay on "lantern" (they find their
    spots).
  - **Criteria:** 1, ctest 36/36 in both builds, no warnings; 2, haze
    (full at 2,000 from a camera 5,000 up): 716,728 of 716,800 pixels
    above the HUD the sky's exact colour, the rest the crosshair; 3 and 4,
    the mesh and far-memory unit tests; 5, `gaps_check` (on the new view);
    6 and 7, the owner (Debug playable; haze and far field good).
  - **The full headless check** (Debug, by agreement): every run passes
    (78). `tools/compare_captures.sh` against v0.2.14's set
    (`build-debug/cap-0214`) finds 12 identical, 1 invisible and 45
    visible (`build-debug/cap-0215`), all from step a's daytime sky:
    with the sky's own pixels and blends toward it set aside, what is left
    is the sky seen through glass and the translucent HUD panels (red
    glass dark red before, purple now).
  - **On the HD 620** (Release, 1280×720, 900 frames each, the GPU's mean
    over the last 780, the machine idle; `--gpu-report`,
    `--dump-telemetry`):

    | view | all passes | G-buffer | lighting | absorbance + translucent | haze blur | present | frame p50 / p99 |
    |---|---|---|---|---|---|---|---|
    | far field | 9.9 ms | 6.4 | 1.5 | 0.05 | 0.65 | 1.3 | 16.6 / 20.2 ms |
    | mountains | 10.8 ms | 7.1 | 1.6 | 0.06 | 0.75 | 1.3 | 16.6 / 19.7 ms |
    | coast | 23.8 ms | 6.2 | 1.5 | 13.4 | 0.71 | 2.0 | 24.8 / 27.9 ms |
    | ground | 9.3 ms | 5.8 | 1.4 | 0.05 | 0.74 | 1.3 | 16.6 / 20.2 ms |

    Device memory 302 MiB in each (budget 7.3 GiB), the mesh pool 8 to
    17% occupied. Vsync holds the frame at 16.6 ms except at the coast,
    where near water costs 13.4 ms (noted for later in `versions.md`).
  - **Headless measurements** (this machine, Release, at
    `far-field.json`'s camera): the 2D 135,482 triangles (1.34 MiB), the
    eager 3D 91,509 quads; the tree 2.64 MiB on the CPU (the column roots'
    data 2.43); 2D meshing 258 ms; requests: column 2¹⁰ 2.2 ms, column
    chunk 2.6, cube 2⁹ 17, cube chunk 23, 8 cube chunks 186.
  - **Closed** (owner, 2026-12-09): `project(beacon VERSION 0.2.15)`;
    the spire from ridged terracing deferred (versions.md).

## v0.2.16: motion (closed 2026-12-19)
- **a. Hysteresis** (owner, 2026-12-09: first, while the swapping is
  plain to see).
  - **`SurveyorRules::hysteresis`** (h, a fraction, replacing the absolute
    `retireMargin`, which was 0): a node that split stays split until the
    viewpoint is (1 + h) times the distance it split at. It applies to
    every distance decision the plan makes: cube nodes at each rung's
    radius, cube roots at rung8, column nodes under the level rule and its
    early stop (judged as if (1 + h) times nearer while split), and 3D
    tiles at the handover. Default h = 1/8, a placeholder to tune by eye.
    The plan now depends on what is split, not on the viewpoint alone.
  - **Measured** (`beacon_tests --time-swaps [h]`, new: ground-3d.json's
    camera on "beacon", walked back and forth along x at 4 units a
    second, settling at each end; per round trip after the first, nodes
    merged and split; headless the 3D is made only by the GPU's signals,
    so few chunks are made and this is the plan's churn, not every mesh):

    | span of the trip | h 0 | h 1/16 | h 1/8 | h 1/4 |
    |---|---|---|---|---|
    | 24 | 7 / 7 | 0 | 0 | 0 |
    | 48 | 20 / 20 | 6 / 6 | 1 / 1 | 0 |
    | 96 | 34 / 37 | 19 / 19 | 10 / 10 | 2 / 2 |
    | 192 | 64 / 72 | 45 / 46 | 32 / 32 | 22 / 22 |

    The cost: live nodes at the end 1,536–1,552 at h 0, 1,592–1,723 at
    1/8 (3–12% more), the tree's bytes unchanged (2,422–2,432 KiB).
  - **Tests:** `testHysteresis` (acceptance 2): swinging ±12 inside one
    chunk at the first spot where it changes the plan with no hysteresis
    (62 changes there), after one swing to each end, changes nothing with
    the default. `testView` and `testRungs` compare a re-planned tree with
    a fresh plan's shape, which holds only for a plan that is a pure
    function of the viewpoint, so they run with h 0. Release and Debug
    36/36.
- **b. The trees' states** (owner, 2026-12-09: one model for both trees
  and the draw rule over them, with great care; eight sub-steps, b1 to
  b8, with b6, the upgrade's candidates, added by the owner on 2026-12-09).
  - **The model:** `design/terrain-states.md` (a working draft, to be cut
    to design intent before the release closes): owners by field (the
    Surveyor shape and intent, a node's maker its generated state, the view
    its meshes); "made" decomposed into flags (classified, proven, meshed,
    installed, drawn, seen; later Brick kept and edited); hidden column
    nodes keeping their meshes; the point query's answers one per meaning;
    invariants as invalid state combinations; transitions with holding;
    the draw rule (draw both; the 3D draws the surface where its box holds
    the surface's range; a column node hidden only when covered; the 2D
    sunk by its error so the 3D wins); "request" for what is asynchronous,
    `make` for what isn't.
  - **b1, the cases as tests** (owner: tests of the behaviour wanted,
    expected failures until fixed): `EXPECT_UNTIL(step, …)` in `check.h`,
    an expected failure that fails the run once it holds; a `Rig` driving
    the view by hand (updates, installs, draw flags, the 3D asked for where
    the GPU's signals would). `beacon_tests --only-terrain-states`, ctest
    `terrain_states` (71 s Release, 83 s Debug). Holding today: cases 1, 3,
    5, 15, 16 (and 12 to 14 in existing tests). Expected failures (7): the
    upgrade and downgrade gaps (b4: every point of the split node drawn by
    nobody the frame after), a node merged back unmade (b2), tiles given
    back not drawn at once (b4: 4 of 10), retiring leaving gaps (b4: 336 of
    676 points), the point query (b6), ground in 3D tiles outside every
    cube root drawn by nobody (b5: 1,024 points among mountains with the
    reach cut to the handover). Found: a certain eager chunk beyond the
    real blocks takes a coarse detail (invariant 5, to decide). Release
    and Debug 37/37.
  - **b2, renames and flags** (no change of behaviour: every number the
    states tests print is the same): the Cartographer's `Certainty`
    became `Content` (`contentName`, `.content`, `content()`); a node's
    `made` became `classified` and `leafData` `meshed`; `atLeafRung`
    became `atDrawSize` (a draw node); `drawable()` was written out as
    `atDrawSize() && !uniform()` where it was used; `Terrain::want` became
    `request` (its queue `requests_`, `kMaxRequests`, `kRequestExpiry`,
    `requestCount`, `expireRequests`, its record `MakeRequest`, since
    `Request` is the Cartographer's); `unmake` became `discard`. Case 8 (a
    node merged back keeps its classification) moved to b4, since keeping
    it changes what the build makes. Release and Debug 37/37.
  - **b3, the back channel and the kept draw state:**
    `TerrainView::drawFlags` keeps each item's drawn state and returns only
    the changes (the renderer keeps its own); it checks for installs only
    among the items in flight (a version not yet installed), and works the
    state out again only after an event that changes it (an install, an
    item made or retired, a plan, a build or release that changed the
    trees, the developer features, the viewpoint crossing the 2D's lowest
    top). The view radius and the "within rung8" filter follow the
    viewpoint as it plans (every 16 units), not every frame. Each node's
    installed and drawn are reported back to the tree
    (`Terrain::reportDraw`, `TerrainNode::installed`, `drawn`), which holding
    (b4) needs. `drawFlagsFull` keeps the old working-out; `testView` checks
    every frame that the kept state equals it (179 frames, partial
    installs) and that the tree's drawn flags agree. No other change:
    `testView`'s, `testMotion`'s and the coarse signals' output identical
    to b2's; the states tests' too.
  - **Measured** (`beacon_tests --time-draw-pass`, new: ground-3d.json's
    camera on "beacon", 356 nodes drawn, 600 frames each): worked out
    every frame 179 µs a frame standing (worst 1.2 ms) and 178 walking
    (worst 1.5 ms); kept, 0.0 standing and 2.6 walking (worst 0.34 ms, a
    frame with an event). Release and Debug 37/37.
  - **b4, holding** (the 3D as the 2D: what was drawn stays drawn until its
    replacement is):
    - **Upgrade:** a split keeps the node's meshes; the view draws it, its
      descendants hidden, until its children all cover its area (drawn, or
      nothing to draw), then swaps in one frame and drops its meshes
      (`Terrain::reportUnmeshed`).
    - **Downgrade:** a node at its rung's size whose children all retire
      is a replacement: meshed while they are still drawn (a Node request
      for its own Brick at its cell size, `Terrain::makeMesh`); until it is
      drawn its retiring descendants stay drawn, and `release` frees them
      only once the view reports them not drawn (its "held" callback, which
      used to answer "not held" always).
    - **Merged back** to its draw size, a node keeps its classification;
      only its mesh is made again (the point query answers Unmade for it,
      so a signal asks; `makeMesh`), and a re-mesh isn't counted as a second
      making.
    - **Completing a swap:** a held node draws its area, so no signal finds
      a gap under it; the build itself makes the draw nodes under a held
      node and a downgrade's replacement, recorded as `Why::Swap` (a new
      reason, in telemetry and `gaps_check`). Found by `testMotion`: without
      it an upgrade never finished.
    - **Hidden column nodes:** a 3D tile marks its column node hidden, not
      None; it is made, keeps its mesh, and is drawn again at once when the
      tile is 2D again.
    - `TerrainNode::atRungSize()` (its size the one its detail draws), so
      a replacement is meshed before it is a leaf; `atDrawSize()` is a leaf
      at its rung's size.
  - **Cases:** 6, 7, 8, 9/19 and 10 now hold, as checks: no ground point of
    the split node drawn by nobody on the upgrade or the downgrade (225 of
    225 before), every tile given back drawn at once (4 of 10 weren't), and
    none of 676 ground points drawn by nobody the frame after moving (336
    were). Expected failures left: case 11 (b6) and 17 (b5).
  - **Tests changed** to the holding rules: `testMotion` runs the draw pass
    every frame, as the game does (a swap completes through the view's
    reports), and allows a draw node classified but not meshed if it isn't
    drawn and the point query asks for it; `testView` allows a retiring node
    drawn while a replacement above isn't; `testTiles` checks hidden, not
    None. `testMotion`: 9 upgrades and 33 downgrades (1 and 33 before).
  - **Checked:** `gaps_check` (27 eager, 69 gap, 0 swap, 0 untagged, none
    made twice); `walk.json` on lavapipe in Debug, validation clean;
    `--time-swaps` unchanged; the draw pass's full working-out 234 µs (from
    179: it now walks every cube node), kept 0.0 standing and 3.1 walking.
    Release and Debug 37/37.
  - **What holding costs** (`beacon_tests --time-held`, new: mesh bytes as
    the pool stores them, at ground-3d.json's camera on "beacon"): standing,
    all live meshes 5,439 KiB, drawn 4,046, hidden column nodes 154 (about
    3%), a swap's 0; walking 300 units at 8 a second, peaks 5,863, 4,333,
    179 and 62 (a swap in progress on 4 of 2,250 frames). Not new: about
    1.2 MiB more is live but undrawn, mostly 2D inner nodes keeping their
    own meshes while their children are drawn (since v0.2.12, so a merge
    draws the parent at once).
  - **The 2D keeps its inner nodes' meshes** (owner, 2026-12-09: left as
    it is): about 4/3 of the drawn 2D's memory, for a mesh already made and
    a merge drawn at once; the 3D, where memory needs much more care, drops
    a split node's meshes once its children cover it.
  - **b5, the draw rule between the trees** (owner, 2026-12-09: draw both,
    then find out whether the 3D draws the surface, without clipping the
    2D):
    - **Covered:** a drawn 3D node draws the surface over its footprint when
      its box's height range holds its surface's range there, each node
      judged on its own, as the design has it; a chunk column under one that does is
      covered. A column node is hidden only when its whole footprint
      is covered; partly covered, it is drawn sunk by its own error (half a
      cell at block spacing, `far_tolerance::forNode` for a far surface),
      `Renderer::setSink`, so the 3D's surface wins the depth test. The 3D
      is never hidden. Worked out with the rest of the kept draw state, on
      events; `drawFlags` returns the sinks that changed.
    - **Tiles decide only what is made.** A column node in a 3D tile is
      still hidden (its mesh kept), but drawn where the 3D doesn't cover it.
    - **Off the plan, reverted** (owner, 2026-12-09): the 2D in a 3D tile
      offered as gap picks (a signal flag and shader changes), and the
      surface's range clamped up to sea level. Open: the 3D in a tile
      beyond the eager chunks is made only when a gap pick sees it, and the
      2D drawn there now hides that gap.
    - **Cases:** 2, 3 (restated: no column node drawn whose whole footprint
      the 3D covers), 4, 17 and 18 hold. `testStatesBoth` (2, 4): 9 column
      nodes partly covered, each sunk by its error; 3,549 ground points
      drawn by both, each one's 2D sunk. `testStatesAboveGround` (18;
      nothing floats today, so a cliff's chunks among mountains): 199 chunk
      columns with a drawn 3D node above their ground, every ground drawn.
      Case 17: 0 of 1,024 points drawn by nobody (all before). Expected
      failure left: case 11 (b6).
    - **Tests changed:** `testView`, `testTiles` and `testStatesTiles` check
      coverage (worked out in the test from the tree) instead of tiles;
      `testView` also checks every drawn column node is sunk exactly when
      partly covered, and that the kept sinks equal the full working-out's;
      `testStatesTileBack` counts a tile drawn by either tree.
    - **Checked:** the draw pass's full working-out 305 µs (from 234), kept
      0.0 standing and 3.6 walking (worst 0.46 ms, an event's frame);
      `walk.json`, `ground-3d.json` and `mountains.json` on lavapipe in
      Debug, validation clean, mountains 2,300 of 921,600 pixels different
      from b4, no step or fighting seen at the 3D's edge. Not measured: the
      overdraw. Release and Debug 37/37.
    - **Stacking reverted** (owner, 2026-12-09: the rule as planned; raise
      going off script, the 2D against the 3D needing great care): the
      first version let 3D nodes stacked in z cover a column together (their
      spans sorted and joined per column), which the plan didn't have. Per
      node, at the states tests' viewpoint: 705 chunk columns covered (889
      stacked), 9 column nodes partly covered (6), 3,549 ground points drawn
      by both (2,478); every case still holds. The full working-out 296 µs
      (305 stacked): the sorts were not where the time went.
  - **b6, the upgrade's candidates** (owner, 2026-12-09: swap finer for
    coarser meshes without a seam, not defeat the visibility feedback):
    - **Why:** b4's holding made every unmade draw node under a held node,
      seen or not, in one Cartographer request (`makeToward` batches every
      wanted sibling): on the walk in Release, five requests of all 8
      children, the longest 246 ms after the first plan (Tracy, Debug: up
      to 370).
    - **Guesses:** a cube node above chunk size, classified, also gives a
      guess per child (`cartographer::Guess`: mixed, air, water, buried;
      `ChildGuesses`, outputBoxes' order; `childGuesses`) from the surface
      over the child's columns alone, by `forEachCell`'s rule: air or water
      (by height) where every cell lies above the surface, buried where
      every cell lies below it, else mixed. Kept on the node
      (`TerrainNode::guessed`, `guesses`). First built from the cells
      (one pass over each octant), which read every cell of a surface node
      (an octant all air never ends the pass) and, for a node with a
      Brick, read them twice; replaced the same day (owner: nothing is
      solid above the surface, the `overhang` field carving, built and
      floating things apart from worldgen). Measured (`--time-3d`, three
      runs each, the coarse rungs at far-field.json's camera: 4-unit and
      8-unit leaves made directly, ms): before b6 218–228 and 224–240;
      from the cells 247–257 and 248–253; from the surface 210–219 and
      217–234. The three viewpoints' 3D and `--time-cartographer` within
      run-to-run noise in all three.
  - **b7, what the trees answer about a point and along a ray** (owner,
    2026-12-09: two questions, two queries, defined by meaning, not by the
    octree's shape):
    - **`Terrain::plannedAt`** (replacing `leafAt` and `ChunkState`): the
      node the current plan means to draw at a point, down the wanted
      path to the first node at its rung's size (a draw node, or a
      downgrade's replacement) or uniform at its level, and its answer
      (`PlannedAnswer`): Drawn (meshed, drawn or installing), Pending,
      Empty, Solid, NotRepresented, NotPlanned. Nodes below it never change
      it. A child missing on the way down is a fatal check.
    - **`Terrain::drawnAt`:** the node drawn at a point now, by the view's
      reports, whatever the plan wants (a held parent, a replacement, a
      retiring node still held).
    - **`Terrain::firstAlong`:** callers pass the ray. The first cell the
      plan wants made, or the first certain solid, and whether the ray was
      clear: a cell keeps it clear if the plan's answer is Empty or Drawn
      or something is drawn there; NotPlanned and NotRepresented with
      nothing drawn are passed, not clear (asking the Surveyor is for
      later). Built on the two point queries a cell at a time;
      `chunk_walk.h` is now a grid walk over the caller's `CellPass`
      (Clear, Unclear, Want, Solid).
    - **Callers:** `request` on Pending only, for that node; `reveal` on
      Solid only; a boundary face signalled only where its neighbour is
      Pending.
    - **The one change in behaviour:** inside a drawn downgrade's
      replacement the plan's answer is the replacement (Drawn or Pending),
      not Outside from a retiring child.
    - **Case 11** holds, restated (in a downgrade, 225 of 225 ground points
      drawn by retiring chunks: the plan's answer the coarse node, the
      drawn one finer; outside every root, nothing planned or drawn). No
      expected failures left. `gaps_check` as in b6 (27 eager, 48 gap, 14
      face, quiet at 6.4 s). Release and Debug 37/37.
  - **b8, the invariants as checks:**
    - **Fatal in every build, at their transitions** (each O(1)):
      drawn ⇒ installed ⇒ meshed ⇒ classified (`reportDraw`); proven ⇒
      uniform (`install`); seen ⇒ a chunk-sized leaf (`reveal`); no
      children for a node not wanted, nor a wanted node under one not
      wanted, nor eager and not wanted (`setIntent`, `addChildren`);
      nothing solid above the surface (`install`). The chunk-sized split
      and the cube roots' column roots were fatal already.
    - **Tests walk both trees after every update** (`checkInvariants`, in
      the `Rig` and `testView`): invariants 1 to 9 over every node.
    - **Found and fixed:** a discard left `proven` set on a node no longer
      classified; a column node was never `meshed`, though installed and
      drawn (now meshed when its data goes to the view); a node whose
      meshes went (an upgrade done, an eviction) stayed reported installed
      and drawn until the next draw pass (the view now reports it neither
      at once).
    - **Restated, the code's facts against the doc:** invariant 7 ("a node
      above Certain Air is Certain Air") is false in caves (a chunk wholly
      in a cave is Certain Air, rock above it), so it is now "a cube node
      wholly above its footprint's surface is air or water", which is the
      rule itself; a split node found certain by the build is a valid state
      (owner: the next plan merges it; the tests check for invalid state,
      not for configurations the planning doesn't produce); invariant 9
      allows a retiring node until its release.
    - **Measured** (three runs each, interleaved with b7's): `--time-3d`
      and the draw pass within run-to-run noise. Release and Debug 37/37;
      `walk.json` and `mountains.json` on lavapipe in Debug, no fatal
      check fired, validation clean.
- **c1, indirect draws from the CPU's list:**
  - **Draw items:** each record's draw data (its arrays' addresses, its
    origin as an integer cell and the offset within it, the sink
    included, its cell size, its flags) in a per-frame buffer
    (`GpuItem`, `shaders/draw_items.glsl`), read by the vertex shaders at
    `gl_InstanceIndex`; the preview ghosts' origin is an item too.
  - **Coordinates:** the camera split once a frame into its cell and its
    f32 offset, pushed once a pass; the vertex shader subtracts the cells
    in integers, so no f64 reaches the GPU and no f32 holds a large
    coordinate. The fragment shaders' cell and flags come from the vertex
    shader (flat).
  - **Draws:** one `drawIndexedIndirect` a pass and kind (opaque, cutout,
    translucent in each of its two passes), far surfaces one per pool
    buffer with its indices bound. The CPU still builds the list each
    frame with its frustum test. `multiDrawIndirect` and
    `drawIndirectFirstInstance` now required (the HD 620 and lavapipe have
    both). The debug line views stay per item.
  - **Checked:** captures against the previous binary on lavapipe (ground-3d,
    coast, far-field, the v0.1 scene, ghosts, glass, cutout, OIT,
    overlays, quads): differences single pixels, at most 5/255, none in a
    cluster of 4 once 1/255 is tolerated, from the positions' different
    rounding; the one larger, a one-pixel crack in the sea at the coast's
    horizon (sky between two meshes), was there before, its length
    changed. The headless check not run (by agreement only). Release and
    Debug 37/37.
  - **Measured** (HD 620, Tracy builds, ground-3d, 900 frames standing,
    1,080 walking, before → after):

    | run | `recording` | late frames | G-buffer GPU | GPU, all passes |
    |---|---|---|---|---|
    | standing, Debug | 9.6 → 3.9 ms | 27.7 → 20.8% | 6.9 → 7.0 ms | 11.8 → 11.7 ms |
    | walking, Debug | 12.3 → 5.0 ms | 38.1 → 28.4% | 6.0 → 7.1 ms | 10.2 → 11.8 ms |
    | standing, Release | 2.3 → 2.1 ms | 21.4 → 21.3% | 6.1 → 6.9 ms | 10.0 → 10.6 ms |
    | walking, Release | 2.4 → 2.0 ms | 22.1 → 21.9% | 6.3 → 7.1 ms | 10.2 → 10.8 ms |

    The draws' recording cost in Debug is about 6 to 7 ms less; what is
    left of `recording` (about 2 ms in Release) is the rest of the frame's
    recording (lights, ghosts, the dev UI, the other passes). The
    G-buffer pass costs about 0.1 to 1.1 ms more on the GPU (single runs).
  - **The G-buffer pass's extra GPU cost, chased** (owner, 2026-12-09:
    before c2; Release, ground-3d, three interleaved runs of each, the
    G-buffer pass standing / walking, ms): before c1 5.9 / 6.1; c1 7.1 /
    7.3. The causes tried, one at a time:
    - **Kept:** each field of the item read alone (6.9 / 7.1, from loading
      the whole 80-byte item); the item's origin and arrays as per-instance
      vertex attributes, fetched by the vertex fetch with each command's
      firstInstance (6.6 / 6.8); the quads and the surfaces' vertices found
      through their pool buffer's address, pushed once a draw, and each
      command's vertexOffset, not through the item (no change measured,
      kept: one dependent read fewer); surfaces drawn in the records' order,
      a draw per run in one pool buffer (no change measured, kept: the
      order early depth testing saw before).
    - **Not the cause:** indirect drawing itself (direct draws of the same
      shaders: about 0.1 ms less); host-cached memory for the items (no
      change); `gl_BaseInstance` instead of `gl_InstanceIndex` (no change;
      now used only by the preview ghosts); the fragment shaders' register
      use (`INTEL_DEBUG=fs`: the same instructions and SIMD16 as before);
      reading the item in the fragment shader instead of passing it (0.2 ms
      worse).
    - **What is left:** about 0.6 ms in the G-buffer pass (GPU total 10.1 /
      10.4, from 9.5 / 9.7; c1 10.6 / 10.9), about half of it per pixel (at
      a quarter of the pixels the difference is 0.6 of 0.95). (First
      written "mostly in the 2D", from a run with the 2D hidden: wrong,
      since hiding a tree turns the gap picks off, so that run made 21,338
      3D quads, not 345,311; see the 2D's cost below.) Eight flat
      values passed to the fragment shader cost about 0.47 ms here
      (measured by adding eight more); the G-buffer's fragment shader now
      takes eight (its origin cell and flags, its camera-relative origin and
      cell size), which before c1 came from push constants.
    - **Packing them into three** (owner, 2026-12-09: tried): the origin
      cell less the camera's in 16 bits an axis, the flags and the cell
      size's log2 above, the sink's offset in z: 6.6 / 6.9, no better than
      eight (6.6 / 6.8); the unpacking per pixel costs about what the
      fewer inputs save, so eight more inputs' 0.47 ms was not the inputs
      alone. Not kept.
- **c2, the draw list resident and built on the GPU:**
  - **The item table:** one 128-byte entry per render-item id (`GpuItem`),
    device-local and kept across frames, written only when an item changes
    (installed, moved, shown or hidden, sunk, signalled: `markItem`),
    through a per-frame staging buffer: 1.4 entries copied a frame on
    average standing at ground-3d. The CPU's list (`record list`, 0.2 ms in
    Release, 0.85 in Debug) is gone; one is built only for the wireframe's
    lines.
  - **The draw list** (owner, 2026-12-09: fixed slots, no compaction): a
    compute pass, `draws` (0.03 ms on the HD 620), writes each id's slot in
    every command array, empty (instance count 0) where its item doesn't
    draw that kind there; each array is one `drawIndexedIndirect` over every
    id in use, in item-id order (deterministic, as before), far surfaces one
    per pool buffer. The quads read their arrays' addresses from the item's
    per-instance attributes again (owner: not grouped by pool buffer, so
    they stay one array a kind, sortable later; the grouping had measured
    no gain).
  - **Stats** from the draw list's counters, read back once the frame's
    fence has signalled; `render.records_culled` is 0 until c3.
  - **No culling** (owner, 2026-12-09: c3 apart, the slowdown expected):
    every resident item not hidden is drawn, 414 standing at ground-3d
    against 180.
  - **Checked:** captures on lavapipe in Debug under validation identical
    to c1's (none of its differences from before c1 changed, no
    validation error); Release and Debug 37/37.
  - **The frame slot's check** compares with the timeline value last
    waited for instead of querying the timeline, which cost 0.25 ms a
    frame under the validation layers (the same guarantee).
  - **Measured** (HD 620, Tracy builds, ground-3d, c0 → c1 → c2):

    | run | `recording` | `record list` | G-buffer GPU | GPU, all passes |
    |---|---|---|---|---|
    | standing, Debug | 9.6 → 3.9 → 6.3 ms | 0.85 → 0.94 → 0.005 | 6.9 → 7.0 → 7.5 | 11.8 → 11.7 → 12.3 |
    | walking, Debug | 12.3 → 5.0 → 6.3 ms | 0.81 → 1.14 → 0.004 | 6.0 → 7.1 → 8.1 | 10.2 → 11.8 → 12.9 |
    | standing, Release | 2.3 → 2.1 → 1.9 ms | 0.22 → 0.20 → 0.003 | 6.1 → 6.9 → 7.3 | 10.0 → 10.6 → 11.0 |
    | walking, Release | 2.4 → 2.0 → 1.8 ms | 0.22 → 0.19 → 0.002 | 6.3 → 7.1 → 7.7 | 10.2 → 10.8 → 11.5 |

    The GPU's extra 0.4 to 1 ms is the culled items now drawn. Debug's
    recording rose from c1's: the draw list's pass records about 0.65 ms of
    commands under validation (its barriers, the stats' fill, the
    dispatch, the table's copy), and single Debug runs vary by about a
    millisecond (a run with zones in it measured 4.8 to 5.1).
  - **The draw list's barriers** name the buffers they order (the
    commands, the table, the stats) instead of being global, and the
    host zeroes the stats with a memset instead of a `fillBuffer`
    (owner, 2026-12-09: the buffer is host-visible; the extra Debug cost
    accepted). Captures on lavapipe are identical to before, with no
    validation error; Release and Debug 37/37. Profiling builds now time
    each pass's recording as a CPU zone. Measured in Debug on the HD 620,
    at ground-3d, with three interleaved runs of each, recording by pass
    (ms a frame):

    | run | `recording` | `draws` | `gbuffer` | `lighting` | `absorbance` | `translucent` | `present` | `ui` |
    |---|---|---|---|---|---|---|---|---|
    | standing, c1 | 4.12 | 0 | 0.71 | 0.29 | 0.11 | 0.11 | 0.34 | 0.64 |
    | standing, c2 | 5.81 | 0.49 | 1.35 | 0.56 | 0.21 | 0.17 | 0.44 | 0.82 |
    | standing, c2 + barriers | 6.07 | 0.42 | 1.41 | 0.63 | 0.24 | 0.21 | 0.46 | 0.81 |
    | walking, c1 | 4.44 | 0 | 0.78 | 0.32 | 0.13 | 0.12 | 0.37 | 0.69 |
    | walking, c2 | 6.32 | 0.50 | 1.42 | 0.66 | 0.26 | 0.22 | 0.48 | 0.86 |
    | walking, c2 + barriers | 6.31 | 0.40 | 1.42 | 0.69 | 0.27 | 0.23 | 0.49 | 0.85 |

    The buffer barriers save about 0.1 ms in `draws` and nothing overall
    (single runs vary by up to 0.8 ms). Most of c2's extra Debug
    recording is not in its own pass: every later pass records about
    twice as slowly as in c1, though their commands did not change. The
    cause is not yet known; the synchronization validation is enabled in
    Debug.
- **c3, frustum culling in the draw list's pass:** each item's box (64
  cells wide, its `extentZ` or 64 cells high, in the entry's spare word)
  is tested against the frustum's five planes, which are pushed with the
  camera's cell, the camera's fraction folded into each plane's w. The box
  is placed relative to the camera's cell in integer cell math, as the
  vertex shader places vertices; the test is `frustum.h`'s, conservative
  near the corners. A culled item's slots are empty commands; the ninth
  counter is `render.records_culled` again, and `render.cull: false`
  still turns culling off. Each command array's length became the
  shader's specialization constant, so the push constants fit in 128
  bytes. At ground-3d standing, 180 items are drawn and 234 culled (c1's
  CPU test drew 180).
  - **Checked:** captures on lavapipe in Debug under validation (ground-3d,
    coast) identical to c2's, no validation error; Release and Debug
    37/37.
  - **Measured** (HD 620, Tracy builds, ground-3d, two interleaved runs
    of each, c2 → c3):

    | run | `recording` | G-buffer GPU | GPU, all passes | late frames |
    |---|---|---|---|---|
    | standing, Debug | 5.39 → 4.68 ms | 7.52 → 6.30 | 12.33 → 10.53 | 23.6 → 22.7% |
    | walking, Debug | 6.03 → 4.56 ms | 7.96 → 6.58 | 12.78 → 10.84 | 25.1 → 24.7% |
    | standing, Release | 2.02 → 2.03 ms | 7.15 → 6.50 | 10.84 → 10.26 | 20.7 → 20.3% |
    | walking, Release | 1.93 → 1.87 ms | 7.59 → 6.74 | 11.28 → 10.47 | 21.0 → 21.8% |

    The draw list's pass takes 0.022 ms on the GPU with the test and
    without it. The G-buffer pass is now below c1's (6.9 ms standing in
    Release) and the GPU's total below c1's (10.6). Debug's recording fell
    by 0.7 to 1.5 ms, with the G-buffer pass's own recording at 1.1 ms
    against 1.35: the later passes record faster when fewer items draw,
    though their commands are the same, which fits the cost being the
    validation's. In Debug that is still about 0.5 ms above c1's 4.1.
- **c4a, the depth pyramid and the occlusion test, measured** (owner,
  2026-12-11; nothing culled by it yet):
  - **The pyramid** (`hiz`, `shaders/hiz.comp`): an R32F mip chain after
    the G-buffer pass, from the frame's whole depth, each texel the
    farthest (least) depth of the 2×2 below. Level 0 is a power of two at
    least half the depth's size, so each level halves exactly (Vulkan's
    mip sizes); texels past the depth's edge repeat its edge's. One
    dispatch a level, a barrier between. The render graph now has compute
    reads (sampled) and storage images (GENERAL).
  - **The test** (`occlusion`, `shaders/occlusion.comp`): each item the
    draw list drew, its box projected (corners in camera-cell math); a box
    crossing the near plane passes; the corners' rectangle read at the
    first level where it spans at most 2×2 texels; occluded if the box's
    nearest depth, with a 10⁻⁵ margin, is farther than the farthest there.
    It counts what it would cull (`render.occluded.items`, `quads`,
    `surface_triangles`) and sets each visible item's bit; the bits are
    read back after the frame's fence (`Renderer::itemVisible`,
    `visibilitySubmission`; fatal before the first). The item table's
    GLSL is shared (`shaders/item_table.glsl`).
  - **Checked:** captures on lavapipe in Debug under validation (ground-3d,
    coast, mountains) with no validation error, ground-3d identical to
    c3's; Release and Debug 37/37.
  - **Measured** (HD 620, standing, 900 frames):

    | scene | items drawn | occluded | quads occluded | surface triangles occluded | `hiz` GPU | `occlusion` GPU |
    |---|---|---|---|---|---|---|
    | ground-3d, Release | 180 | 1 | 0 of 345,311 | 424 of 88,402 | 0.77 ms | 0.031 ms |
    | coast, Release | 160 | 0 | 0 of 360,724 | 0 of 47,995 | 1.03 ms | 0.037 ms |
    | mountains, Release | 158 | 0 | 0 of 319,877 | 0 of 227,680 | 0.84 ms | 0.031 ms |

    Debug's counts are the same. The pyramid's pass is new cost (the
    lighting pass, which sampled the depth first before, is unchanged at
    1.48 ms); it is not yet optimized (11 dispatches, level 0 padded to a
    power of two).
  - **Why so little:** a 3D item's box is its whole 64-cell cube (its
    `extentZ` is 0), mostly air above the ground, so from the ground its
    top is rarely hidden. Reading the rectangle exactly instead of 2×2
    texels (a diagnostic, not kept: a level where it spans at most 16×16)
    finds little more: at ground-3d 12 items, 3,470 quads (1%), 5,279
    surface triangles (6%); at mountains 4 items, no quads, 6,055 surface
    triangles (3%). The boxes, not the test's coarseness, are most of it.
  - **The pyramid unpadded** (owner, 2026-12-11; its timing and
    refinement after c4b): level 0 is the depth's size over
    `GBuffer::kHiZDivisor` (2: 640×360 at 1280×720, which had been padded
    to 1024×512), each level above Vulkan's mip size (half, rounded down).
    Each texel takes the farthest depth over every texel below its
    footprint touches, so odd sizes and any level-0 ratio stay
    conservative; the occlusion test finds a pixel's texel level by level
    by the same ratios. The footprints are `shaders/hiz_footprint.glsl`,
    valid GLSL and C++, shared by both shaders and a test (every texel
    below covered, every pixel under a texel whose footprint holds it,
    monotonically, over sizes 1 to 700 at six ratios; two broken variants
    of the formulas checked to fail it). Captures and counts as before.
- **c4b, occlusion culling in two passes** (owner, 2026-12-11: no item
  missing for a frame):
  - **The frame:** `draws` writes the G-buffer arrays for the items in the
    frustum that were visible last frame; the first G-buffer pass draws
    them; `hiz` builds the pyramid from that depth; `occlusion` tests every
    item in the frustum against it, which gives the visible set (for next
    frame, and the bits read back), and rewrites the same slots: empty for
    the items already drawn, filled for the newly visible ones, and the
    translucent array for every visible item; `gbuffer2` draws them over
    the first pass's targets and depth (the render graph's depth attachment
    can now load). Each item's state (visible, in the frustum, drawn first)
    is a resident word, cleared once by the first frame; the frustum's
    planes, the camera's cell and the matrix are a per-frame buffer both
    compute passes read (`CullFrame`), so both share one push block. The
    first frame, or a jump, draws everything in the second pass; nothing is
    missing for a frame. `render.cull: false` turns frustum and occlusion
    culling off together; `render.drawn.items_second_pass` counts the newly
    visible items, and `render.occluded.*` now counts what was culled.
  - **Checked:** captures on lavapipe in Debug under validation (ground-3d,
    coast, mountains) with no validation error and identical to c3's, and
    identical with culling off; Release and Debug 37/37. One ground-3d run
    and one coast run differed, the terrain's plan staging fewer 3D chunks
    (66 against 80); runs under deliberate CPU load reproduce it with c4a,
    which culls nothing by occlusion (66 to 67 chunks), so it is the
    Terrain's sensitivity to wall-clock time under load, not c4b.
  - **Measured** (HD 620, Tracy builds, two interleaved runs of each,
    c4a → c4b, ms a frame):

    | run | `recording` | `gbuffer` | `gbuffer2` | `hiz` | GPU, all passes | items occluded |
    |---|---|---|---|---|---|---|
    | ground-3d standing, Debug | 6.45 → 8.47 | 6.64 → 6.71 | 0.10 | 0.74 | 12.47 → 12.60 | 1 |
    | ground-3d walking, Debug | 7.32 → 8.14 | 6.88 → 7.06 | 0.11 | 0.75 | 12.67 → 12.86 | 1 |
    | coast, Debug | 7.56 → 7.64 | 6.41 → 6.93 | 0.08 | 0.87 | 22.39 → 24.23 | 0 |
    | mountains, Debug | 9.14 → 9.87 | 7.99 → 8.28 | 0.13 | 0.86 | 14.01 → 14.21 | 0 |
    | ground-3d standing, Release | 2.10 → 2.41 | 6.40 → 6.47 | 0.09 | 0.60 | 10.81 → 10.98 | 1 |
    | ground-3d walking, Release | 1.74 → 2.17 | 6.88 → 6.66 | 0.09 | 0.60 | 11.33 → 11.16 | 1 |
    | coast, Release | 2.02 → 1.87 | 7.02 → 7.23 | 0.09 | 0.84 | 23.92 → 24.24 | 0 |
    | mountains, Release | 1.97 → 2.44 | 6.89 → 6.87 | 0.08 | 0.67 | 11.49 → 11.56 | 0 |

    At these viewpoints almost nothing is occluded (c4a's finding), so c4b
    is cost alone: the second G-buffer pass about 0.1 ms on the GPU,
    empty, and its recording; Debug's coast runs vary by up to 7 ms. The
    pyramid (0.6 to 0.9 ms) is the larger cost, its timing and refinement
    next (owner, 2026-12-11).
- **Culling boxes from the meshes' bounds** (owner, 2026-12-11): each
  mesh's exact extent from its origin (`meshBounds`: every quad's corners
  as `quadCorner` places them, every far-surface vertex) is computed where
  every mesh is staged (`stageMesh`), so every mesher's meshes carry it
  without each recording it, and it replaces `WorldMesh::extentZ` and the
  64-cell cube. The culling box pads it by a cell of the mesh on every side
  (owner: room for a shader's nudge, no depth ties at the box's faces;
  `Renderer::cullBox`, for the GPU's tests and the wireframe's). The item
  entry is 160 bytes (the box as two vec4s). Captures on lavapipe in Debug
  under validation identical to c3's at ground-3d, coast and mountains;
  Release and Debug 37/37, with a test of the bounds (quads by direction
  and size at a coarse cell, surface vertices, an empty mesh). The frustum
  culls a little more (mountains: 237 items culled against 231); from the
  ground almost nothing is occluded still.
- **F1's GPU performance tab** (owner, 2026-12-11): the frame tab
  ("frame & GPU" before) keeps the frame's metrics and the GPU's total; a
  new "GPU performance" tab shows each pass's time in the pipeline's order
  (`render.gpu.*`) and the draws (`render.records_*`, `render.drawn.*`,
  `render.occluded.*`). The number columns have fixed widths and the
  numbers are right-aligned at a fixed width, whole gauges in full, and
  the names' column is as wide as the longest registered name, so no
  column moves as values change and every table lines up.
- **Scenarios select tabs** (owner, 2026-12-11): `view.tabs`, a screen's
  tab to show, e.g. `{"stats": "GPU performance"}`, selected once at the
  start. Each screen's tabs are one list (`dev_views.cpp tabsOf`), which
  the screens draw by and the parser checks against (an unknown screen or
  tab, a screen with no tabs or not in `view.screens`: an error naming the
  field); the run fails if the tab was never drawn, as for screens and
  features (the tuning screen's terrain tab without a terrain).
- **Column roots keep no data** (owner, 2026-12-11): `Terrain` kept each
  made column root's whole Cartographer result (`rootData_`) while it was
  loaded, for the composition chain that v0.2.15 step f removed; nothing
  but tests and the memory count read it since. Gone, with `rootData` and
  `TerrainTestAccess::nodesHoldingData` (which listed only those); the
  tests that read a root's fields take them from the tree's visitor, as
  for every other node, and the checks that only roots held data are gone
  with the data. The comments saying a root's fields are kept, or that
  cube requests read them, now say what is so.
- **A held upgrade no longer outlives its retirement** (owner,
  2026-12-11): a split node still holding its meshes (an upgrade held, b4)
  was drawn whether or not it was retiring; retired with nothing above to
  replace it (a teleport, or an area left before its upgrade completed),
  its children never covered it, so it stayed drawn and `release` never
  freed it, nor its cube root, nor the column root under that. Now a
  retiring held node is drawn only as a retiring leaf is, under a
  replacement still to come. Found by reading the draw rule; a teleport
  test, and a second possible leak, are in the owner's octree plan.
  Release and Debug 37/37; ground-3d, coast and mountains captures
  identical.
- **d, step 1: the worldwide noise field's kernels** (`src/noise`; not yet
  used by the Cartographer):
  - **Kernels** (`lattice_simd.inl`): Simplex 2D, SuperSimplex 2D and
    Simplex 3D, ported from FastNoise2's, in a FastSIMD dispatch library of
    our own (`BeaconNoiseSIMD`: SSE2, SSE4.1, AVX2, AVX-512, strict
    floating point). The lattice floor is of a point's offset from its
    anchor, the anchor's global indices added; each corner's global indices
    give its primed hash input and its owner; each corner is hashed with its
    owner's seed by FastNoise2's prime hash.
  - **Preparation** (`lattice.cpp`): each point's anchor from its anchor
    block (2D one cell, from a per-box table; 3D 3 cells, separable, exact
    offsets) and its f32 offset; who owns the corners: one seed where the
    box's points are farther than the kernel's reach (and 2⁻¹⁰ of a cell)
    from every region boundary, else per corner, by a function of the
    corner's global indices alone (3D exact in integers, 5i − j − k against
    the boundary; 2D in f32, coarse parts' terms from f64 once per box, to
    about 2⁻¹⁶ of a cell).
  - **Tests** (`tests_lattice_noise.cpp`, `--only-lattice-noise`): every
    SIMD level the same bits, at one seed and per corner; a point the same
    bits in overlapping boxes and alone; the per-corner path the one-seed
    path's bits where both apply; locality, the security argument's: a
    region's seed changes no value farther than the kernel's reach from the
    region, and changes those within it; continuity across a boundary and
    smoothness at 10⁹ (a step of 1/256 of a cell still changes the value);
    values in [−1, 1] (sd 0.54 Simplex 2D, 0.42 SuperSimplex 2D, 0.43
    Simplex 3D); a 3D column's first zCount points as the full grid's.
    Three broken variants checked to fail them (ownership ignored; a 2D
    anchor from the box; a 3D anchor different for a lone point). Release
    and Debug 37/37.
- **d, step 2: the Cartographer on the worldwide field** (the terrain
  differs everywhere from here):
  - **Seeds:** a key region derives, when its key is given, a seed per
    field and octave of its tier (`octaveSeed`: BLAKE3 keyed by the region's
    key over a label of the field, the grid and the octave). No rotations,
    no blending: `blendAt`, `axisBlend`, the transition band and
    `fieldParams` are gone, with `src/cartographer/noise.*` and the
    Cartographer's FastNoise2 dependency (FastNoise2 stays vendored, step
    4's reference).
  - **Sampling:** `FieldSampler` makes one call to `src/noise` an octave
    over a whole grid; a band is FastNoise2's FBm's sum, Σ gainⁱ ×
    noiseᵢ (ridged for the mountains). Kinds (owner, 2026-12-11):
    SuperSimplex 2D for landmass and the mountains, Simplex 2D for the
    other 2D fields, Simplex 3D for the caves.
  - **Keys:** `requiredKeys` widens a box by the noise's own margin at each
    band's coarsest octave (`noise::regionPad`), and the probe declares the
    same around its point (`probeKeys`, only the tiers whose octaves it
    samples), so the declared keys cover every region generation reads.
  - **The probe** (`estimateSurface`) samples through `FieldSampler`'s point
    methods, a grid's bits exactly (the composition test checks it).
  - **Tests:** the blend and rotation tests became region and octave-seed
    tests; `requiredKeys` checked against the noise's margin; the field
    sampler across a boundary without blending; the old noise's test gone
    (src/noise's cover it). Two tests had leaned on the old terrain: the
    search for land along a row (now rows until land) and the point
    query's ground (now only that inside the node it picked). Three
    terrain-states checks marked as expected failures (owner,
    2026-12-11): cases 17 and 18, whose camera (mountains.json's) has no
    steep mountains now, until step 3's new mountain place; case 4, where
    the surface at its viewpoint straddles two stacked 3D nodes, neither
    holding its whole range, so the 2D is drawn unsunk under them (b5's
    per-node rule), until the octree overhaul. Release and Debug 37/37.
- **d, step 3: new scenario places** (owner, 2026-12-11, chosen on the
  worldwide field; each place has its own seed now):
  - **mountains.json:** seed `01M9N6VRF00QFP59ZJ7EM5Q9WH`, camera
    (-119613561.9, 485084345.6, 6152.1), on a ridge among mountains.
  - **ground-3d.json:** seed `01M9N6XMC0MY4VZ3EWDP56B229`, camera
    (-508492483.8, -97106744.0, 533.8), terraced ground up close with
    mountains behind.
  - **coast.json:** seed `01M9N6ZMD6X6TQRSZXM473QDZH`, camera
    (-199242865.2, 254659390.4, 9.2), a shore across water to a peak.
  - far-field.json and gaps.json keep seed "beacon" and their camera.
  - **Tests:** the terrain tests take the places from `kGround3dSeed`,
    `kGround3dCamera`, `kMountainsSeed` and `kMountainsCamera` (the
    states tests and the `--time-*` routines that used the old cameras).
    Cases 17 and 18 hold again at the new mountain place (290 chunk
    columns with a drawn 3D node above their ground, 256 ground points
    beyond the 3D's reach, none drawn by nobody), so they are checks
    again; case 4 stays expected until the octree overhaul.
  - **Captures** (lavapipe, Debug, validation on, 1280×720): whole plan
    staged by frame 91 at mountains (87 3D chunks, 619,396 quads), 19 at
    ground-3d (11, 31,174), 17 at coast (15, 59,982); no validation
    errors. Release and Debug 37/37.
  - **far-field.json** (owner, 2026-12-11): seed
    `01M9N8NPZVA756HVM63HKC42RN`, camera (-934699316.2, 660644754.7,
    3940.4), on a mountainside looking east over a wide valley; the tests
    take it from `kFarFieldSeed` and `kFarFieldCamera`. Capture (lavapipe,
    Debug): whole plan staged by frame 93 (53 3D chunks, 385,613 quads),
    no validation errors. The scenarios' README describes the new places.
  - **gaps.json has its own place** (owner, 2026-12-11): seed
    `01M9N9FPMJG73ZZFCWNC3ZVEHA`, camera (-602731009.9, 449561509.6,
    1094.9), 640×360, no longer far-field's view. At far-field's new view
    the signals wanted chunks until 22.2 s (27 eager, 55 gap, 27 face, 72
    3D requests; the steep slope beside the camera keeps showing faces),
    past the 22 s limit.
  - **The gaps check counts no candidates as quiet** (owner, 2026-12-11:
    it relied on pinholes being left, so it would push against fixing
    them): at the new view every gap was filled by 4–6 s, then the screen
    had no gap candidates, so `signal` ran no batch and the check, which
    needed a batch that found nothing, timed out. `SignalStats::noPicks`
    (a batch was due but there was nothing to walk) now counts as a quiet
    batch; the rest is unchanged (a second with nothing found, nothing
    wanted, the tree idle). Quiet at 5.1 s (last chunk wanted at 4.1 s,
    46 3D requests; chunks made: 27 eager, 7 gap, 9 face); five runs
    passed in 6.9–10.5 s.
- **d, step 4: the noise measured** (owner, 2026-12-11: the library in
  isolation beside real runs in Tracy; no end-to-end replay of the old
  path, whose field values differ). i7-7600U (2 cores, 4 threads; SSE2,
  SSE4.1, AVX2, no AVX-512), Release.
  - **Tools:** `BEACON_NOISE_SIMD=sse2|sse41|avx2|avx512` (the app and
    `beacon_tests`; `noise::forceSimdLevel`) runs every call that asks for
    the best level at that one. `beacon_tests --time-noise`
    (`tests/time_noise.cpp`; beacon_tests links stock FastNoise2 for it)
    times each kind at each level on a column node's grid (69 × 69) and
    a cube chunk's (69³). In profiling builds `noise.evaluate` (text: kind,
    points, ownership path) holds `noise.kernel`, and `sample.noise` has
    the field and octave as text (`tracy-csvexport -u`).
  - **In isolation** (ns a sample, best of repeated calls, 4 samples a
    lattice cell; a quarter cell across the box is 0.3–0.5 less):

    | kind, level | ours, one seed | ours, per corner | stock grid | stock array |
    |---|---|---|---|---|
    | Simplex 2D, SSE2 | 12.66 | 14.84 | 5.86 | 5.59 |
    | Simplex 2D, SSE4.1 | 10.84 | 13.08 | 4.91 | 4.61 |
    | Simplex 2D, AVX2 | 8.74 | 9.49 | 2.37 | 2.23 |
    | SuperSimplex 2D, SSE2 | 14.42 | 17.06 | 7.76 | 7.06 |
    | SuperSimplex 2D, SSE4.1 | 12.69 | 15.48 | 6.41 | 6.29 |
    | SuperSimplex 2D, AVX2 | 9.26 | 10.37 | 2.85 | 2.69 |
    | Simplex 3D, SSE2 | 19.80 | 25.72 | 10.19 | 9.65 |
    | Simplex 3D, SSE4.1 | 16.56 | 21.71 | 7.86 | 8.49 |
    | Simplex 3D, AVX2 | 13.05 | 15.69 | 4.35 | 4.01 |

    Our kernels alone (a temporary timer around the kernel call, not
    kept) run at stock's speed: Simplex 2D 5.82, 4.06 and 1.95 ns at
    SSE2, SSE4.1 and AVX2; SuperSimplex 2D 7.54, 6.03, 2.45; Simplex 3D
    10.85, 7.80, 4.06. The rest of our cost is the scalar preparation in
    `evaluate` (anchors, offsets, scratch), about 7 ns a sample in 2D and
    9 in 3D at every level: at AVX2 it is three quarters of the call, and
    ours is 3.3–3.7× stock. SuperSimplex 2D's kernel costs about a quarter
    more than Simplex 2D's. Stock's position array is 5–8% faster than its
    grid, except 3D at SSE4.1 (8% slower).
  - **In real runs** (Tracy, `build-release-prof`, each scenario from start
    to its capture, at each level; the same 31,765–36,851 noise calls at
    every level):
    - The noise is 58–64% of `cartographer.generate` at AVX2 (68–76% at
      SSE2); the kernel 27–34% of the noise at AVX2 (50–58% at SSE2).
      Generation at AVX2 against SSE2: ground-3d 4,292 ms against 5,265,
      mountains 8,872 against 13,965, far-field 6,150 against 7,196, coast
      4,421 against 5,757, gaps 4,922 against 6,186.
    - Per sample at AVX2: Simplex 2D 13.5–14.7 ns, SuperSimplex 2D
      14.4–15.7, Simplex 3D 19.4–22.2 on one seed (2D calls average
      2,500–3,700 points); the per-corner path 25–40% more.
    - Per-corner ownership: 3.7–17.5% of calls, 8.6–36.4% of points (the
      most where large 3D calls lie near a boundary: coast 99 of its 114
      cave calls).
    - By field: the caves are 34–64% of the noise (ground-3d 34%, far-field
      46%, mountains 64%), each of their first five octaves 5–12%; then
      landmass, terraces and the mountains, 8–16% each; erosion 6–11%; the
      trigger and the styles 1.4–3% each.
  - **Whole requests** (one run each): `--time-3d` at AVX2 against SSE2,
    the 2D 1,587 ms against 2,061 (far-field), 1,813 against 2,446
    (ground-3d), 1,518 against 2,036 (mountains); the 3D 281 against 327,
    1,285 against 1,665, 963 against 1,363. `--time-cartographer`: 8 cube
    chunks 453 ms against 586, a cube chunk 64 against 81, the root 11.8
    against 20.5.
- **d: one path in the noise's loop** (owner, 2026-12-12: no non-uniform
  path in the SIMD loop):
  - **Ownership:** every corner of every box goes through the same owner
    tests (the one-seed path and `forcePerCornerOwnership` gone), exact
    integers on indices relative to the box's origin (`Ownership`: an
    origin, a threshold per axis, 8 seeds): 3D 6 ri − (ri + rj + rk) ≥ t,
    no coarse slots (exact, so any origin decides alike); 2D Q ri − P (ri +
    rj) ≥ t with P/Q = 413403/1956244 ≈ G₂ (a convergent; the ownership
    line within 3.3e-4 of a cell of the true boundary at |i + j| = 2³¹,
    inside `regionPad`'s 1/1024), thresholds exact in 128-bit integers. An
    axis without a boundary has a threshold no corner reaches.
  - **Seeds:** the owner index rx + 2 ry + 4 rz from the tests' masks;
    one permute (`_mm256_permutevar8x32_epi32`, `_mm512_permutexvar_epi32`,
    the 8 seeds in one register) on AVX2 and AVX-512, a select tree on SSE.
    The select tree on AVX2 cost more (kernel 2.91, 3.69 and 6.66 ns
    against the permute's 2.51, 3.34 and 5.20: 14 live registers, 28 ymm,
    spilled).
  - **Splitting:** the kernels take at most 2 regions an axis; a box across
    more (found at once: a 2D grid of 133 samples 128 apart, 16,896 units,
    at the near tier's 512-unit octave) is split through the middle of its
    second region, each part evaluated alone and the values put back in
    order (z splits keep each column's leading points under `zCount`).
  - **Tests:** `testOwnershipPaths` became `testOwnershipAcross` (a box
    across a boundary on every axis gives a box inside either region's
    bits); `testSplitBoxes` (2D and 3D with z counts across 3–4 regions,
    each point's bits as alone; it fails on a broken reassembly). The
    terrain changes in the 2D's last bits near boundaries only where a
    corner within 3.3e-4 of a cell changes side. Release and Debug 37/37.
  - **`--time-noise`** now times a box inside a region and one with a
    boundary through its middle on every axis (the old "per corner" column
    had no boundary in the box). ns a sample at AVX2, 4 samples a cell,
    inside / across (the kernel alone by a temporary timer):

    | kind | before (one seed) | now | kernel before, now | stock array |
    |---|---|---|---|---|
    | Simplex 2D | 8.74 | 9.24 / 9.24 | 1.95, 2.51 | 2.29 |
    | SuperSimplex 2D | 9.26 | 10.06 / 10.06 | 2.45, 3.34 | 2.72 |
    | Simplex 3D | 13.05 | 14.8 / 14.1 | 4.06, 5.20 | 3.99 |

    SSE2 and SSE4.1 lose more (kernels 5.5–15.7 ns, stock 4.6–9.9: their
    integer multiplies are slow or emulated, and no permute).
  - **Real runs** (Tracy, AVX2, each place once): a box across a boundary
    now costs about what one inside does (3D 20.2–22.4 ns a point against
    20.0–22.6; before 25–30 against 19–22); generation 3,987 ms at coast
    (4,421), 8,658 at mountains (8,872), 6,247 at far-field (6,150), 4,502
    at ground-3d (4,292), 5,000 at gaps (4,922). The kernel is 29–31% of
    the noise; the scalar preparation is the rest.
- **d: the noise's preparation** (owner, 2026-12-12: after the uniform
  loop, the scalar preparation was about 70% of the noise). The same f64
  arithmetic per point (a point's anchor, its offset from it in f64 then
  to f32), so every bit is as before: a temporary checksum over 690,000
  values (each kind; 2D and 3D, with and without z counts, near the
  origin, across boundaries and near 10⁹, from 4 cells a unit to 1/8,192)
  was the same before and after, at SSE2, SSE4.1 and AVX2.
  - **What changed:** buffers reused and never cleared (only a kernel
    call's padding is zeroed); 3D anchors from per-axis parts (4 bx + by +
    bz and turns), a row a plain loop; 2D anchors from a table made at once
    over the blocks the axes use (no lazy fill), and a row filled by runs
    of one block (ascending coordinates: the y offset and the anchor
    constant along a run); index range checks and the anchors' range per
    axis or table entry, not per point; the kernel run a chunk at a time
    (whole rows, about 1,024 points), so its inputs stay in cache (a 69³
    grid wrote about 9 MB before the kernel read it back), and straight
    into the caller's values where whole registers fit.
  - **`--time-noise`** (AVX2, ns a sample, inside / across, against stock
    FastNoise2's grid):

    | kind, cells a sample | before | now | stock |
    |---|---|---|---|
    | Simplex 2D, 0.25 | 9.24 | 4.88 / 4.81 | 2.38 |
    | Simplex 2D, 1/256 | 8.70 | 3.11 / 3.12 | 2.37 |
    | SuperSimplex 2D, 0.25 | 10.06 | 5.80 / 5.72 | 2.97 |
    | SuperSimplex 2D, 1/256 | 9.54 | 4.00 / 4.01 | 2.96 |
    | Simplex 3D, 0.25 | 14.8 | 6.00 / 6.01 | 4.05 |

    At 4 samples a cell 2.05×, 1.95× and 1.48× stock (weighted by the real
    runs' points, about 40/30/30: 1.85×); at coarser octaves 1.3–1.35× in
    2D. Steps: the per-point rewrite took Simplex 2D 9.24 → 5.09 and 3D
    14.5 → 8.54; chunking 3D to 6.28 (2D unchanged, its arrays already in
    cache); runs of one block 2D to 4.88 (at 1/256, 4.44 → 3.11).
  - **Real runs** (Tracy, AVX2, each place once): generation 2,438 ms at
    coast (3,987 with the uniform loop alone), 5,451 at mountains (8,658),
    4,138 at far-field (6,247), 2,708 at ground-3d (4,502), 3,115 at gaps
    (5,000); the noise 39–46% of `cartographer.generate` (58–64%), the
    kernel 63–67% of the noise (29–31%). Release and Debug 37/37.
- **What is drawn, by kind** (owner, 2026-12-09: the 2D's cost; gauges
  `render.drawn.items_3d`, `quads_3d`, `items_other`, `quads_other`,
  `items_surface`, `surface_triangles`, `surface_vertices`): at ground-3d
  standing (HD 620, Release), the 3D 69 items, 345,311 quads (690,622
  triangles); the 2D only far surfaces, 111 items, 88,402 triangles,
  46,965 vertices; no block-spacing column node drawn. The G-buffer pass
  6.6 ms with both, 1.5 with the 3D hidden (the 2D whole: 125 surfaces,
  95,554 triangles). With the 2D hidden it is 2.4, but that run is not the
  3D alone: hiding either tree turns the gap picks off, so only 21,338 3D
  quads were made. So the 3D, at about eight times the 2D's triangles, is
  most of the pass, not the 2D, as was concluded earlier from that run.
- **GPU pass metrics** (owner, 2026-12-09): the haze's blur passes are one
  metric, `render.gpu.blur_us` (was `render.gpu.haze_blur_us`, beside one
  metric per blur pass, which are gone). `--gpu-report`'s total had
  counted every pass twice since v0.2.15 step a (it summed the per-pass
  metrics and the two sums the renderer records beside them); it is now
  the passes' sum alone. Earlier tables quote `all_passes`, which was
  right.
- **The trees' dev features** (owner, 2026-12-09): Right Alt + 2 hides the
  2D and Right Alt + 3 the 3D (`no2D`, `no3D`), replacing v0.2.15's "no far
  2D" (F) and "no 2D" (D), whose near/far distinction is gone. Only what
  reaches the renderer changes: the trees, their reports and what is made
  go on as if both were drawn; a hidden 3D covers none of the 2D. With
  either hidden, no gap candidates (sky below the horizon is by design).
    - **Candidates** (`Terrain::swapCandidate`): an unmade child at its draw
      size under a held node, whose guess isn't air or buried, whose z range
      meets the visible opaque surface's range over the smallest
      classified column node holding its footprint (above chunk size the
      higher of the ground and sea level; at chunk size the ground, water
      like air), and that has a face toward the focus bordering air (a
      sibling guessed air inside the parent; across its boundary a
      classified cube node of air, or above the visible opaque surface).
      Nothing is sampled for it.
    - **The swap waits for candidates and eager chunks only**
      (`swapWants`): the build makes those (`Why::Swap`), each alone; the
      view counts an unmade draw node under a held node that the swap
      doesn't want as covering, so the held node is dropped once the
      others are drawn.
    - **Refinement one rung at a time** (owner): `markCubes` splits a
      drawn node by distance one level a plan (`PlanStats::refined`,
      `refinementLeft`); toward the eager chunks it still splits as far
      as needed. The view plans again `kRefineWait` (0.5 s, owner) after a
      plan that left refinement (`update`'s new `now`, the app's frame
      time; none given, as tests do: at the next update), and isn't
      settled until none is left.
    - **Cases:** 6 restated (once swapped, every ground point in the eager
      children and candidates drawn by the 3D: 4 of 8 children made, all
      1,024 points drawn), 20 (a child left unmade, seen, pulled in by a
      gap's request), 21 (one rung a plan), 22 (guesses on every cube node
      above chunk size made; 9 of 9 made children guessed air or water
      are, none of 20 guessed buried is air).
    - **Measured** (walk on the HD 620, Release, `makeChildren` timed by a
      temporary log line; after the first plan is staged): b4 11 requests,
      828 ms, longest 182 ms, four of 8 children; b6 18 requests, 868 ms,
      longest 142 ms, none of 8. Swap-made chunks 6 (b4 26); face-made 64
      (52): the feedback pulling in what is seen. The longest requests
      left are signals' and eager batches of 5 children (unchanged since
      v0.2.14). `gaps_check`: 27 eager, 48 gap, 14 face (68 gap, 0 face
      before), quiet at 6.1 s (5.8). The draw pass's full working-out
      294 µs, kept 3.6 walking (unchanged). `walk.json` on lavapipe in
      Debug, validation clean. Release and Debug 37/37.
- **j. The transition-table audit and the claim check** (2026-12-19).
  - **The audit:** recorded in `versions.md` (j). Three bugs found and
    fixed: retirements between updates never reached the renderer (dropped
    meshes stayed on the GPU until their item was reused); seen was
    forgotten on a retreat, so moving back toward terrain just seen stood
    probes over it (an octant now counts as seen if any of it was:
    `testStatesSeenAfterRetreat`, 0 of 8 seen children kept before, 8
    after); a node no longer always fine kept never-seen sub-cubes fine
    until the next readback. `design/terrain-states.md` trimmed to the
    model.
  - **Acceptance 1:** Clang 19, `-Werror`, no warnings; Release and Debug
    37/37.
  - **Acceptance 2 to 4:** `testHysteresis`; the transition table, each
    transition likely to break tested, the invariants checked every update
    (the view's bookkeeping, 14, 16 and 17 added) and each fatal check
    reachable through the tree's calls made to fire (`testFatalChecks`);
    the draw-rule cases 1 to 36, all holding.
  - **Acceptance 5:** `seen_check` passes (6.2 s). The gap telemetry went
    with the gap picks (octree 6e), so holes while walking were counted
    on captures instead: `walk.json` and `walk-mountains` (the mountains'
    viewpoint walked, speeding up), every 30 frames from 150 to 750 on the
    fixed clock, a pixel of the sky's colour below terrain in its column
    and below the horizon: none in 42 frames. (Sky between tree canopy
    overhead, and below mid-screen from a summit, are not holes.)
  - **Swaps** (`--time-swaps`, merges and splits per round trip, h 1/8):
    span 24, 0 (0 at the start of v0.2.16); 48, 0 (1 and 1); 96, 4 and 6
    (10 and 10); 192, 13 and 21 (32 and 32). Per 100 units walked, about
    5 at span 96 and 9 at 192 (10 and 17 at v0.2.16's start, 35 with no
    hysteresis). None standing (`testHysteresis`).
  - **Walking on the HD 620** (wall clock, `walk.json`, `walk-mountains`,
    `walk-ground-3d`): frame p50 16.6 ms (vsync), p99 47 to 69 ms, max
    86 to 221 ms, as before the audit's changes (p99 63 to 87); the plan
    1.5 to 2.9 ms; request to made p50 2.7 to 3.9 s, p99 6.7 to 13.4 s.
    Held during the walks: 0 to 4 nodes; the sub-cubes' meshes off the GPU
    1.0 to 3.7 MB; device memory 292 to 302 MiB.
- **Closed** 2026-12-19, criteria 6 and 7 met on the owner's side:
  `project(beacon VERSION 0.2.16)`.

## v0.2.17: the moving sun (closed 2026-12-19)
- **Replaces the sky and joining** planned for v0.2.17 earlier (owner,
  2026-12-19).
- **`Sun`** (`src/sun.h`, `src/sun.cpp`): fixed or moving. Moving, its
  place on its circle is an angle growing at 2π a cycle from an anchor,
  so the direction depends on world time alone, not on frames before. The
  circle is the sun's path at a latitude (radius 90° − latitude), its
  centre raised over the north so the lowest point stands `low` above the
  horizon: it never sets and goes round east, south, west, north.
  Defaults (placeholders, chosen by eye): a 10-minute cycle, latitude
  32.5°, `low` 5°, a 60° peak over the south. New settings re-anchor at
  the current angle, so the sun doesn't jump. Fixed, it is the light the
  renderer always had (`kLightDir`, removed from `renderer_internal.h`;
  now `Sun::kFixedToLight`, about 60° high).
- **World time:** the terrain's clock renamed and shared: seconds since
  the run began (it was GLFW's time since start-up), or the frame count
  at 60 a second on `--fixed-clock`. The app sets
  `LightingSettings::toLight` each frame; the lighting and translucent
  passes take it in place of the constant.
- **Settings:** `render.sun` (`mode`, `cycleMinutes` 0.1 to 1,440,
  `latitude` 0 to 85, `low` −45 to 45; unset, the sun moves). Every
  scenario with compared captures or checks fixes it: the headless
  `cutout` and `glass_corners`, `v0.1-scene`, and the terrain scenarios
  (`coast`, `far-field`, `ground-3d`, `mountains`, `ocean-horizon`,
  `seen`, `underground`). F3's Lighting tab: moving, the cycle, latitude
  and lowest point, and the sun's height and bearing.
- **Acceptance 1:** Clang, `-Werror`, no warnings; Release and Debug
  37/37.
- **Acceptance 2:** `testSunPath` (unit; lowest 5° over the north and
  highest 60° over the south at the defaults, within 0.01°; east and west
  either side of the peak; the same time the same direction) and `testSunSettings` (no jump on new
  settings, a quarter of a new 60 s cycle in 15 s, fixed never moves and
  stands 60.1° high); `render.sun` parsed and its errors named
  (`testScenarioParse`).
- **Acceptance 3:** the five terrain baseline captures identical to
  before the change (a first run differed in `ocean-horizon` and
  `standing-far-field`: the mouse moved during it).
- **Acceptance 4:** the owner judged the moving sun good.

## v0.2.18: operations: terrain inspectors and capture curation (closed 2026-12-20)
- **a. Capture curation** (owner, 2026-12-19 and 20; `attic/test-scene.md`).
  - **`scenarios/test-scene.json`:** the whole 64³ chunk, sun fixed,
    every block type players see but `probe`: the gallery, the glass
    garden, the lamp hall, noise hills and a cave (`scenarios/README.md`
    has the layout). Written once by a generator script, not kept: value
    noise with fixed seeds baked into fills, not the engine's terrain
    generator (retuned often). The hills run from 4 below the ground to
    about 11 above, flat at their region's edges and on the ghost's pad;
    the cave is blobs along a winding path, their surface roughened by 3D
    noise, open only at its mouth in the south face (checked by flood
    fill), never through the hall's floor. The absorbance cases moved
    here, on the garden's glass. A first draft's flat ground and box cave
    were replaced at the owner's review, and its workbench and the
    scripted placements capture dropped (the captures are for rendering).
  - **Seven stored captures** (`scenarios/captures/`): overview, gallery,
    garden, hall (resized at frame 60), ghost under glass, ghost on
    glass, cave. Each 2.77 MB uncompressed, 19 MB a set.
  - **`scenarios/headless/` rebuilt:** 22 unstored runs, each including a
    capture: the order, ghost order, variant and quad comparisons, the
    mesh moved every frame, and the buffer views and overlays (the
    overlays at ghost on glass, where the orientation overlay has a block
    in reach). The old 57-capture set on the v0.1 scene is gone but
    `xghost.json` (a unit test loads it).
  - **The camera event** (`{"frame", "camera": {"pos", "look"}}`), parsed
    and tested in `testScenarioParse`.
  - **`tools/capture_baseline.sh`:** the newest `baseline/captures-N` (or
    a given tag) in a detached worktree under `build-capture/worktrees/`,
    built in Release, its own captures run into `build-capture/<tag>/`;
    `provenance.txt` (tag, commit, clang, Mesa) skips the rebuild when
    nothing changed. Its Xvfb picks a free display (`-displayfd`).
  - **`baseline/captures-1`** on `a0d2847`: clang 19.1.7, Mesa
    25.0.7-2+deb13u1 (lavapipe), Release.
- **b. Lightweight statistics in place of histograms** (owner,
  2026-12-19; `attic/stats.md`).
  - **`telemetry::Summary`** in place of `Histogram`, and the stat kind
    (`Registry::stat`, `StatId`) in place of the histogram kind: per
    window, count, sum, min, max and a 128-bit sum of squares, so mean
    and standard deviation exactly (population σ, from n·Σx² − (Σx)²).
    A thread's records are single-writer running totals, merged by
    difference each frame; min and max are compare-exchanged by the
    writer and exchanged back by the merger, so a value recorded during
    a merge can put its extreme in one frame and its count in the next
    (the run window is exact). A frame's sum of squares must stay under
    2⁶⁴ per thread (65,536 values of 2²⁴).
  - **Windows:** frame, last second, run; the minute window, its
    5-second blocks and ring are gone (nothing read them).
  - **Limits:** up to 4 per stat, given at registration. Now:
    `engine.frame_us` over 16,667 and 33,333 µs,
    `mesh.upload.latency_fit_frames` over 1 frame.
  - **Smoothing:** the merger keeps each stat's exponentially weighted
    count, sum and sum of squares, decayed by e^(−Δt/τ) each merge
    (τ = 0.5 s, `kNowTauSeconds`), giving a smoothed mean and sd
    (`Registry::now`, `nowStddev`), not dumped. Every value counts at its
    own weight; with no values both stay put. A first version smoothed
    each frame's mean (an EWMA), which weighted frames, not values.
  - **F1:** columns now (the smoothed mean), sd (smoothed), max and over
    (each limit's count in the last second), unit. The smoothed columns,
    and every metric's "now", refresh 6 times a second. The header: fps
    from the smoothed frame time, the last second's worst frame and
    frames over 16.7 ms (in place of the "1% low" from p99). The τ and
    refresh sliders used to judge them on the HD 620 are gone (owner:
    6 Hz good; τ 0.5 s, about the 1-second mean's information, smoothly).
  - **Dumps** (version 2): a stat's count, sum, min, max, mean, stddev and
    `over` (limit and count). `telemetry_dump.py --verify` checks each
    stat's consistency; `--soak` reports frame time mean, sd, max and the
    count over 16.7 ms. The soak's own report likewise; its criterion
    (`latency_fit_frames` max ≤ 1, no allocations) is unchanged.
  - **Measured** (`ocean-horizon` baseline run, Release, 1,200 frames):
    99 metrics, 32 of them stats, **64 KiB** (1,217 KiB with
    histograms; the threads' slots now dominate); the merge 34.3 µs a
    frame (44.3), its capture identical to the reference.
    `beacon_tests --time-telemetry`: a summary record 3.5 ns; through the
    registry 12 to 14 ns (8 ns with histograms at v0.2.7: the writer now
    updates sum, sum of squares, min and max); a frame's records and merge
    for 20 stats, 10 counters and 10 gauges 0.9 µs (4 µs); 31 KiB for
    them.
  - **Release and Debug 37/37.**
- **c. The terrain tab on F1** (owner, 2026-12-19).
  - **Tabs:** "GPU performance" renamed "render" (`view.tabs` names it so
    now); "terrain" added before "input".
  - **Memory** (`TerrainView::memory`, worked out by walking the trees at
    most twice a second while the tab shows): a row per tree and node
    size, largest first, the 2D's then the 3D's (a cube node's cell size
    beside its size; octant nodes at their own size): live nodes, their
    records' and occupancy grids' bytes, the sub-cube meshes the view
    holds under the cube node they draw, fine and coarse (held nodes'
    too), the probes standing for it, and the mesh pool's bytes for its
    render items and probes (`Renderer::itemBytes`, as asked, before
    alignment); then a total, the tree's slabs (every slot) and the
    Cartographer's key cache (`KeyCache::bytes`, regions and buckets).
    Roots keep no fields since v0.2.16, so there is no line for them.
    On `seen.json`'s view on lavapipe after 120 frames: 1,111 nodes in 15
    rows, 130 KiB of records, 100 KiB of occupancy, 911 KiB fine and
    232 KiB coarse meshes, 6.5 MiB in the mesh pool; slabs 144 KiB; 157
    key regions, 184 KiB.
  - **Cartographer requests:** `worldgen.request.size<N>_us`, time to run
    by node size, beside the time by kind, and
    `worldgen.request.needs_keys`, requests answered "needs keys". The tab
    shows the run window's count, mean, sd and max of each; its "reset"
    restarts every metric's run window (`Registry::restartRun`).
  - **The terrain's metrics:** `terrain.*`, on no tab before, below them.
  - **No hole count** (nothing cheap and noninvasive measures it).
  - **Checks:** `testTerrainMemory` (the states suite): the table against
    a walk of the view's public reads, per row (nodes, records,
    occupancy, fine and coarse bytes), the probes and every item's VRAM
    (a stand-in renderer counting 1 byte an item; 15 rows, 91 probes,
    1,311 items); `headless_check.sh` opens the tab by name over
    `scenarios/views/terrain_tab.json`.
- **Acceptance 1:** Clang, `-Werror`, no warnings; Release and Debug
  37/37.
- **Acceptance 2:** `tools/headless_check.sh` passes, Release and Debug
  (a first Debug run started its Xvfb before the Release run's had gone,
  and failed to open a window: rerun, 51 passes); `tools/capture_baseline.sh`
  built `baseline/captures-1` and all seven captures are identical to the
  Release check's. The absorbance check passes on the new scene.
- **Acceptance 3 and 4:** statistics as `attic/stats.md` decides (b);
  `testTerrainMemory` and the tab opened by name (c).
- **Acceptance 5:** the owner judged the scene and captures good ("a
  microcosm of the game in its v0.2 state") and the terrain tab on the
  HD 620.

## v0.2.19: cleanup of arc 2 (closed 2026-12-20)
- **The split** (owner, 2026-12-20): tests wanting a realistic pocket of
  the game use `scenarios/test-scene.json`; tests of one mechanism use
  narrow scenes of their own, inline (`parseScenario` on a string) or in
  `tests/fixtures/`.
- **a. To the test scene:** `perf-1080p.json` (the overview camera,
  1920 × 1080); `views/all_views.json` (the ghost-on-glass camera, which
  has a block in reach for the orientation and targeting features: 13
  views drawn, as before); `measurements.cpp`'s bulk-fill report and
  `--time-meshers` case; `testNoInterningAfterLoad`, aimed straight down
  at the chunk's middle rather than at a coordinate of the scene's.
- **b. Fixtures:**
  - `testScenarioIncludeAndScene`: `tests/fixtures/include_base.json`
    and an inline scenario including it (scene appended, camera pos
    overridden with look kept, features and events replaced, the checks
    inherited; overwrites in order, a rotated log). It also loads every
    `scenarios/captures/*.json` now, beside `headless/`.
  - `testPinnedDigests`: an inline fill, digest 1470303258590204361 (the
    v0.1 scene's was 1243621874014904966).
  - `testFrameBitsFromMasks`: inline glass shapes (an L, a ring, a box
    with a hollow, colours touching, glass against dirt, glow under glass,
    glass beside the grate) beside the random blob.
  - `testBulkFill`: grass and a first glass overwritten in the fill, so
    exactly 4 live entries (air, stone, dirt, glass_blue).
  - `soak-short.json` (and `soak-long`, `soak-1080p[-host]`, which
    include it): a 32 × 32 scene of its own, 8 × 8 patches of grass and
    gravel on stone, walls, logs and furnaces in every orientation, glass,
    a lamp and glow. Sized by measurement against the v0.1 scene's soak
    (patches of 2, 4, 8 and 16 tried): uploads mean 15.4 KiB a frame
    (15.3), occupancy max 53.0% (52.6%), worst-buffer contiguity min
    0.158 (0.167), 2 buffers (2).
  - `one-frame.json`: one stone block.
- **c.** `scenarios/v0.1-scene.json` and `headless/xghost.json` deleted;
  the missing-`camera.pos` error now suggests `test-scene.json`.
- **`--time-meshers`, the test scene** (Release, lavapipe machine): greedy
  1.38 ms, 1,914 quads (213 translucent), 16.6 KiB, 9.75 faces a quad;
  unmerged 1.10 ms and per-cell 8.42 ms, 19,852 quads. Translucent: 808
  unmerged, 203 merged without the side constraint, 213 with it (+4.9%).
  Coplanar neighbouring opaque faces: 32,997 mergeable, 2 split by
  orientation, 8 by material only, 844 different textures.
- **Acceptance 1:** Clang, `-Werror`, no warnings; Release and Debug
  37/37.
- **Acceptance 2:** nothing outside the history loads `v0.1-scene.json`;
  no fixture test reads `test-scene.json`.
- **Acceptance 3:** `tools/headless_check.sh` passes, Release (50) and
  Debug (51, with the validation-layer check); the seven captures are
  identical to `baseline/captures-1`.
- **Acceptance 4, the new `perf-1080p` baseline** (owner, 2026-12-20, HD
  620, Mesa 25.0.7, `--gpu-report`, mean over 1,380 frames after 120 of
  warm-up; the scene of `baseline/captures-1`, the overview camera):

  | Pass | ms |
  |---|---|
  | draws | 0.016 |
  | gbuffer | 1.451 |
  | hiz | 1.505 |
  | occlusion | 0.022 |
  | gbuffer2 | 0.012 |
  | lighting | 3.055 |
  | absorbance | 0.171 |
  | translucent | 0.120 |
  | blur | 1.288 |
  | present | 2.459 |
  | ui | 0.063 |
  | **total** | **10.163** |

  Not comparable with the v0.1 scene's: the last recorded on it are
  v0.2.5's (11.3 ms in all, a pass list without hiz, occlusion or blur;
  `attic/releases-v0.2-arc1.md`), and the overview sees the whole chunk
  from outside where the v0.1 view stood inside a 32 × 32 corner.
