# Release notes

Per point release: the choices made where `versions.md` left something open
(the simplest reversible option each time, so revisit freely), the results of
verification, and measurements. How to build and run is `BUILD.md`; what a
release is meant to do is `versions.md`. Once a group of releases closes,
its detailed notes move to `attic/` and a short summary of each release
stays here.

## Tagging a release
A point release is tagged `vX.Y.Z` (annotated, `git tag -a`) on the commit
that closes it. That commit sets `project(beacon VERSION X.Y.Z)` in
`CMakeLists.txt`, so the window title, the F1 overlay and the Vulkan app
version match the tag, and marks the release closed in `versions.md` and
here. Documentation commits after it aren't tagged. The tag message is the
release's title and claim from `versions.md`. Tags are pushed only when the
owner says so.

## v0.1 (closed 2026-11-04)
The build notes for v0.1 through v0.1.9 are history in
`attic/build-notes-v0.1.md`.

## v0.2.0 to v0.2.7: the chunk payload (closed 2026-11-29)
The detailed notes (every choice, check and measurement) are in
`attic/releases-v0.2.0-v0.2.7.md`.

### v0.2.0: groundwork (2026-11-05)
- A run is a scenario file (`scenarios/README.md`): unknown fields are
  errors naming their path; `include` makes another file the defaults.
  Most command-line flags were removed, each rejected with the field that
  replaced it.
- The v0.1 world became data, `scenarios/v0.1-scene.json`.
- `main.cpp` and the renderer were split into files of under 500 lines.
- Shift+click falls back to an item's primary action; only the wrench has a
  secondary one.

### v0.2.1: one chunk (2026-11-26)
- Clang is the only supported compiler, with `-Werror`, `-Wthread-safety`
  and `-ffp-contract=off`.
- The world is one 64³ chunk held as a palette Brick (`brick.h`, `chunk.h`)
  behind `WorldQuery`; meshes are per chunk, relative to its corner.

### v0.2.2: uniform, palette widths and the digest (2026-11-26)
- A chunk is a uniform Brick or a palette Brick with 1- to 32-bit indices.
  A Brick is never resized: a change builds a new one and swaps the
  pointer. Growth happens only when an edit needs it; compaction only at a
  bulk fill or on request (low-water rule: live entries at most 7/8).
- The reverse lookup is a scalar scan up to 8 entries, then a hash table.
- The chunk digest (`data/content-digest`) is maintained per edit and
  unchanged by any representation change.
- A randomized equivalence test against a plain-array oracle runs in
  `ctest`.
- Cleanup after it: the emitter set is kept per edit, `chunk_coord.h` split
  out, one `mix64`.

### v0.2.3: greedy meshing per representation (2026-11-27)
- The bitmask mesher (`bitmask_mesh.cpp`) reads a Brick's packed words
  directly, one instantiation per index width, and merges coplanar faces
  of equal appearance id. Uniform Bricks have their own cases. Its working
  state is one `thread_local` struct; re-entry is fatal.
- `render.mesher` chooses `greedy` (default), `unmerged` or `per-cell`, the
  reference.
- Greedy meshes cover the same unit faces as per-cell ones; isolated
  pinhole cracks at T-junctions on lavapipe were accepted (owner).
- The v0.1 scene meshes in 0.63 ms against 2.55 ms per-cell.

### v0.2.4: block definitions with ULIDs, and state hashes (2026-11-27)
- Every block definition has a ULID; state hashes are BLAKE3 `derive_key`
  over the definition ULID and canonical property values (`world/block-states`).
- Properties are optional or mandatory, never defaulted; reordering a
  domain or adding an optional property keeps every hash.
- The state table (append-only, interned at load) gives 32-bit state ids,
  each with six appearance ids; palettes hold state ids. `BlockState` is
  gone; `ChunkData` became `Chunk`.
- Every build has frame pointers, so `perf` call graphs work.
- The open items from v0.2.1 to v0.2.3 each got a disposition.

### v0.2.5: packed quads, translucent merging and a cutout block (2026-11-27)
- A quad is one 64-bit word (`packed_quad.h`, `shaders/quad.glsl`): cell,
  extents, direction, side and corner bits, a 23-bit appearance id.
  Meshes are 1/33 of their old size. Shaders pull quads and appearances
  through buffer device addresses (now required).
- Translucent faces merge; frames and inner corners are chosen per
  fragment from the quad's side and corner bits.
- The cutout class: only opaque cells hide faces; cutout quads are a third
  array, drawn by an alpha-tested second G-buffer pass. The grate is the
  first cutout block.
- Captures are pixel-checked: `imgdiff.py --tolerant 1 --cluster 4` and
  `tools/compare_captures.sh` judge visible difference.
- `--check-quads` checks the shaders' unpacking against the C++.

### v0.2.6: the mesh pool (2026-11-27)
- One timeline semaphore; replaced resources are freed through release
  queues when the frame that last read them completes.
- Meshes go through 64 KB staging blocks into device-local pool buffers
  (64 MB, up to 8, VMA virtual blocks, generation-checked handles), within
  a 4 MB per-frame copy budget (a larger mesh goes alone).
- The record list is rebuilt every frame and drawn by a CPU loop.
- The mesh path checks itself with fatal checks in every build;
  `--inject-fault` makes each mistake on purpose.
- The soak: no steady-state allocation on the mesh path, one fragmentation
  refusal in 80,000 allocations, compaction not needed. Meshes in
  host-visible memory cost nothing measurable (HD 620; GTX 1050 in v0.2.7).

### v0.2.7: operations (2026-11-29)
- Third-party sources are vendored in `third_party/`, pinned in
  `vendor.json`; the build needs no network.
- One logger (levels, channels, a ring, stderr and `--log FILE`, per-site
  rate limits); every print goes through it. Fatal checks report the
  check, location, frame and thread; a device loss adds
  `VK_EXT_device_fault`'s description where the driver has it.
- The telemetry registry: counters, gauges and log-linear histograms,
  merged once a frame into frame, second, minute and run windows. F1,
  `--gpu-report` and the soak read it; `--dump-telemetry` writes it as JSON.
- Tracy behind `SANDBOX_PROFILING` (on demand, localhost only): CPU and GPU
  zones, locks, plots. Free with no viewer connected; about 13% of GPU time
  with one.
- The Vulkan device: a discrete GPU first; `SANDBOX_GPU` picks by name.
- Developer views in two tiers: F-keys open screens (stats, tuning,
  inspector, launcher), Right Alt + a letter toggles features; scenarios
  name them. Compared captures show no text panels, and no script holds
  mask coordinates.

## v0.2.8: cleanup of arc 1 (closed 2026-11-29)
- **The roadmap in arcs** (`versions.md`): each later arc starts at a
  multiple of ten, with preparation, operations and cleanup releases.
- **Release notes:** v0.2.0–v0.2.7 summarized here; the detailed notes
  moved verbatim to `attic/releases-v0.2.0-v0.2.7.md`.
- **Design docs reconciled with the code** (owner: code wins):
  - the mesh path's invariants are fatal checks in every build;
  - the mesher's working state grows with the palette;
  - appearance ids are 23 bits;
  - fragmentation is judged per buffer, and compaction is a primitive with
    no policy;
  - logging goes to stderr and the log file, not a UI screen;
  - new or extended entries for the packed quad and the mesh's three
    arrays, buffer device addresses, the cutout draw, `engine/scenarios`,
    device selection and Tracy's localhost-only client, with smaller fixes.
- **The engine is Beacon** (owner, 2026-11-29); the game and the project
  stay Lantern's Reach.
  - The engine itself: the binaries are `beacon` and `beacon_tests`, the
    CMake project and libraries `beacon_*`, the log prefix `[beacon]`, and
    the window title and Vulkan application name "Beacon".
  - Identifiers and docs: macros, `-DBEACON_PROFILING` and the environment
    variables are `BEACON_*`. `DESIGN.md` is titled "Lantern's Reach —
    Design". "Sandbox" as the game's genre, and history, are unchanged.
  - Safeguards: a build directory with `SANDBOX_PROFILING=ON` cached stops
    at configure and says how to carry it over (one with it off drops it
    quietly); a `SANDBOX_GPU` or `SANDBOX_GLFW_PLATFORM` still set is
    ignored with a warning naming its replacement.
  - Checks: ctest passes in all four builds (28 Debug, 27 Release,
    profiling off and on, Tracy still compiled into both profiling builds
    after their reconfigure); `headless_check.sh` passes all 78 runs; the 58
    captures are identical to `cap-027d`.
- **Closed without a rebuild** (owner): the commit that sets the version
  to 0.2.8 changes nothing else, and the checks above ran on the code it
  tags.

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

## v0.2.12: TerrainNodes and the mosaic, drawn as blocks (in progress)
- **Step a, the tree** (`terrain_tree.h`) **and the Surveyor**
  (`surveyor.h`), restructured after review (owner, 2026-11-29):
  - **The tree is a store:** it loads and evicts roots, and makes and
    merges nodes, and it decides nothing. Nodes are metadata only, in
    slabs. Only roots keep their data. A node's data goes to a visitor
    (step c's mesher), then is dropped.
  - **Two operations, kept apart** (owner: coupling splitting with going
    3D ruled out configurations such as one chunk-sized 3D node among 2D
    ones):
    - **split:** a column into four half-size columns, a cube into eight
      half-size cubes;
    - **convert:** a column into cubes of its own size, stacked over its
      surface band. The Cartographer gains `Produce::Convert` for it,
      the same chain as children ending one level sooner. It is tested to
      the bit against each cube requested alone.

    So 2D and 3D mix freely at every level. A test converts one
    chunk-sized column among three that stay 2D.
  - **The Surveyor decides:** roots within 2¹⁷ of the viewpoint, detail by
    distance (the rungs within the handover, the level rule d / 125
    beyond), 2:1 balance across column nodes, and conversion to 3D. A
    node converts only if it is at most 1,024 across and its own terrain
    comes within the handover, or it holds the edited chunk; larger nodes
    near the viewpoint keep splitting in 2D. Which way the viewpoint looks
    will order parallel generation later, never change detail (owner).
  - **The first, coupled version** (columns splitting into half-size cubes
    near the viewpoint) would have made the 16 km node holding the
    viewpoint 3D, about 30 km of cubes for a 2 km need. Counting the far
    field showed it.
  - **The 2D far field alone** (owner: one layer at a time), `beacon_tests
    --time-far-field`, Release, one thread, the HD 620 machine. It
    generates every column node the rules ask for out to the view radius,
    leaving 2D the nodes that would convert:

    ```
    land, inside a root, at (77824, 38912, 1026):
      9 roots, 144 splits (0 for balance), 585 nodes; 5 nodes would convert to 3D
      1793 ms in all, 1068 ms in splits (roots: 726 ms); tree memory 5929.3 KiB (88 B a node)
      node size  splits  ms/split  leaves
         131072       9      3.98       0
          65536      22      6.93      14
          32768      22      7.16      66
          16384      22      8.62      66
           8192      22      7.92      66
           4096      20      7.29      68
           2048      16      7.73      64
           1024      11      8.04      53
            512       0      0.00      44
    a coast, at (34304, 18432, 2):
      8 roots, 142 splits (0 for balance), 576 nodes; 7 nodes would convert to 3D
      1726 ms in all, 1058 ms in splits (roots: 668 ms); tree memory 5281.6 KiB (88 B a node)
      node size  splits  ms/split  leaves
         131072       8      4.35       0
          65536      21      6.53      11
          32768      20      7.64      64
          16384      20      7.59      60
           8192      21      7.89      59
           4096      21      7.65      63
           2048      18      8.23      66
           1024      13      8.20      59
            512       0      0.00      52
    a root corner, at (0, 0, 2):
      8 roots, 112 splits (0 for balance), 456 nodes; 8 nodes would convert to 3D
      1460 ms in all, 804 ms in splits (roots: 656 ms); tree memory 5232.2 KiB (88 B a node)
      node size  splits  ms/split  leaves
         131072       8      4.17       0
          65536      16      6.44      16
          32768      16      7.65      48
          16384      16      7.47      48
           8192      16      7.64      48
           4096      16      7.29      48
           2048      16      7.75      48
           1024       8      7.81      56
            512       0      0.00      32
    5,000 units up, at (77824, 38912, 6026):
      9 roots, 107 splits (0 for balance), 437 nodes; 0 nodes would convert to 3D
      1545 ms in all, 803 ms in splits (roots: 742 ms); tree memory 5879.8 KiB (88 B a node)
      node size  splits  ms/split  leaves
         131072       9      3.27       0
          65536      22      6.92      14
          32768      22      7.70      66
          16384      22      8.09      66
           8192      20      8.51      68
           4096      12      8.66      68
           2048       0      0.00      48
    ```
    - **About 1.5–2 s in all:** 0.7–0.9 s for 8 or 9 roots, about 85 ms
      each, and about 1 s for 107–144 splits at 6–9 ms each, nearly the
      same at every size. About 20 splits per size, a ring around the
      viewpoint, so cost grows with the number of sizes, not the area.
    - 437–585 nodes. 2:1 balance never had to split anything: the level
      rule is already balanced.
    - 5–8 nodes by the viewpoint would convert to 3D; none 5,000 units up.
    - **Memory:** 5.2–5.9 MiB, almost all the roots' fields (9 × about
      650 KiB). The nodes are 88 B each, about 50 KiB in all.
  - **Detail by distance to z = 0, the 2D tree planned in full** (owner,
    2026-11-29). A column node's distance is from the viewpoint to its
    square at z = 0. Terrain is at most a couple of miles high, far less
    than distant nodes' extents, so the 2D tree depends on the viewpoint
    alone. The Surveyor plans every 2D split first (`plan2D`: detail by
    distance, then 2:1 balance), with no generated data, then makes them.
    - **3D candidates** (nodes at most 1,024 across within the handover,
      horizontally) stay leaves of the plan. The 3D rules decide them with
      their own heights. Candidacy is horizontal-only so a viewpoint on
      high ground still has candidates (measured to z = 0, a player on a
      1,000-unit plateau had none).
    - **Each level computed once:** a node's data is kept until its
      children are made from it (`Cartographer::generate`'s `self`, the
      node's own data, reused instead of the chain from the root, to the
      bit; sampled regeneration still recomputes from the root).
    - **Depth first, children in their fixed order** (owner: the plan is
      complete, so the order is free; a fixed child order is simplest). Only planned children's data is kept; keeping
      all four children's held leaves' data to the end of the pass.
    - **Direction** (owner): make 2D generation fast enough that its order
      doesn't matter. The priority of progressive generation is the 3D
      layer's concern.
  - **The far field again** (`--time-far-field`, Release):

    ```
    land, inside a root, without reuse: 1810 ms in all, 1075 ms in splits
    land, inside a root, at (77824, 38912, 1026):
      9 roots, 143 splits, 581 nodes; 8 3D candidates, 5 of them would convert
      1722 ms in all, 949 ms in splits (roots: 773 ms); tree memory 5929.3 KiB (88 B a node); data kept within the pass at most 2308.2 KiB
      node size  splits  ms/split  leaves
         131072       9      3.60       0
          65536      22      6.78      14
          32768      22      6.48      66
          16384      22      6.78      66
           8192      21      6.93      67
           4096      20      6.58      64
           2048      16      7.05      64
           1024      11      7.77      53
            512       0      0.00      44
    a coast, without reuse: 1812 ms in all, 1076 ms in splits
    a coast, at (34304, 18432, 2):
      8 roots, 142 splits, 576 nodes; 7 3D candidates, 7 of them would convert
      1540 ms in all, 902 ms in splits (roots: 638 ms); tree memory 5281.6 KiB (88 B a node); data kept within the pass at most 2308.2 KiB
      node size  splits  ms/split  leaves
         131072       8      3.21       0
          65536      21      6.63      11
          32768      20      5.96      64
          16384      20      6.72      60
           8192      21      6.47      59
           4096      21      6.56      63
           2048      18      6.79      66
           1024      13      6.71      59
            512       0      0.00      52
    a root corner, without reuse: 1414 ms in all, 808 ms in splits
    a root corner, at (0, 0, 2):
      8 roots, 112 splits, 456 nodes; 8 3D candidates, 8 of them would convert
      1306 ms in all, 663 ms in splits (roots: 643 ms); tree memory 5232.2 KiB (88 B a node); data kept within the pass at most 2551.2 KiB
      node size  splits  ms/split  leaves
         131072       8      3.54       0
          65536      16      5.84      16
          32768      16      5.59      48
          16384      16      6.27      48
           8192      16      5.99      48
           4096      16      6.63      48
           2048      16      5.97      48
           1024       8      6.71      56
            512       0      0.00      32
    5,000 units up, without reuse: 1487 ms in all, 749 ms in splits
    5,000 units up, at (77824, 38912, 6026):
      9 roots, 106 splits, 433 nodes; 0 3D candidates, 0 of them would convert
      1390 ms in all, 699 ms in splits (roots: 691 ms); tree memory 5879.8 KiB (88 B a node); data kept within the pass at most 1943.8 KiB
      node size  splits  ms/split  leaves
         131072       9      4.02       0
          65536      22      7.00      14
          32768      22      6.80      66
          16384      22      6.80      66
           8192      19      6.81      69
           4096      12      6.67      64
           2048       0      0.00      48
    ```
    - Reuse saves 4–15%: a split's ~7 ms is mostly the new nodes' own
      grids and content, not the chain above.
    - Data kept within a pass peaks at 1.9–2.6 MiB. It was 3–13 MiB before
      keeping only planned children's data.
    - 5,000 units up, 2D detail stops at 2,048-unit nodes, so there are no
      3D candidates.
  - **`overhang`, a 2D terrain field, sets the bias's ramp and crust**
    (owner, 2026-11-29). It replaces `weirdness`, which is overloaded: a
    gameplay field of strangeness (`regions.md`), 3D, and read by a
    64-point lookup at every sample's surface height.
    - It covers where the surface tends to cliffs, shelves, arches and
      cave mouths (karst, sea cliffs, canyons), in patches of about 2 to
      16 km.
    - Its octaves are 16,384 down to 2,048 units, so all of it folds into
      the roots and is exact below them by interpolation, with nothing to
      evaluate and nothing remaining in bounds.
    - It is appended after the existing fields, so their ids, seeds and
      terrain are unchanged.
    - Its thresholds are the ones weird regions had (0.35 and 0.6).
    - It is independent of `weirdness`. Whether weird regions should
      overhang more is to revisit (owner).
    - `weirdness` stays on the roots for gameplay, unused by terrain.
  - With it, splits cost about 5 ms, down from 6.5–7, and roots about 0.1
    s more in all (they compose `overhang`). A first dump shows patches of
    about 1–5 km over land and sea, and a grassy shelf over air at the
    most overhanging land column.

    ```
    land, inside a root, at (77824, 38912, 1026):
      9 roots, 143 splits, 581 nodes; 8 3D candidates, 5 of them would convert
      1138 ms in all, 491 ms in splits (roots: 647 ms); tree memory 6551.9 KiB (88 B a node); data kept within the pass at most 1962.3 KiB
      node size  splits  ms/split  leaves
         131072       9      1.38       0
          65536      22      3.68      14
          32768      22      3.28      66
          16384      22      3.67      66
           8192      21      3.48      67
           4096      20      3.45      64
           2048      16      3.97      64
           1024      11      3.56      53
            512       0      0.00      44
    a coast, at (34304, 18432, 2):
      8 roots, 142 splits, 576 nodes; 7 3D candidates, 7 of them would convert
      1207 ms in all, 600 ms in splits (roots: 607 ms); tree memory 5835.0 KiB (88 B a node); data kept within the pass at most 2382.8 KiB
      node size  splits  ms/split  leaves
         131072       8      1.74       0
          65536      21      4.22      11
          32768      20      4.20      64
          16384      20      4.38      60
           8192      21      4.89      59
           4096      21      4.17      63
           2048      18      4.63      66
           1024      13      3.98      59
            512       0      0.00      52
    a root corner, at (0, 0, 2):
      8 roots, 112 splits, 456 nodes; 8 3D candidates, 8 of them would convert
      938 ms in all, 382 ms in splits (roots: 556 ms); tree memory 5785.6 KiB (88 B a node); data kept within the pass at most 2663.1 KiB
      node size  splits  ms/split  leaves
         131072       8      1.41       0
          65536      16      3.91      16
          32768      16      3.35      48
          16384      16      3.62      48
           8192      16      3.48      48
           4096      16      3.57      48
           2048      16      3.62      48
           1024       8      3.29      56
            512       0      0.00      32
    5,000 units up, at (77824, 38912, 6026):
      9 roots, 106 splits, 433 nodes; 0 3D candidates, 0 of them would convert
      983 ms in all, 353 ms in splits (roots: 630 ms); tree memory 6502.3 KiB (88 B a node); data kept within the pass at most 1681.9 KiB
      node size  splits  ms/split  leaves
         131072       9      1.50       0
          65536      22      3.51      14
          32768      22      3.40      66
          16384      22      3.60      66
           8192      19      3.58      69
           4096      12      3.33      64
           2048       0      0.00      48
    ```
  - Test-only: `TerrainTestAccess::nodesHoldingData`.
  - Checks (`terrain_tree`, its own ctest entry; also: the planned pass
    with data kept gives the same nodes, bounds to the bit, as splitting
    each planned tile from the root):
    - the tree's operations and their fatal misuses, certain children,
      merging, eviction, rule 3's flags, one 3D chunk among 2D ones;
    - the far field at four viewpoints: every root covered exactly once by
      leaves, every leaf within its allowed spacing or one that would
      convert, 2:1 balance, no cube nodes, replanning changes nothing,
      moving by a root refits.
  - Checks: ctest passes, Debug (33) and Release (32).
- **Drawing the 2D far field, in progress** (owner: blocks at each tile's
  spacing, option 1, the fast path):
  - **Reverse-Z with an infinite far plane** (camera.h): depth = near / z,
    GREATER tests, cleared to 0. Changed with it: lighting's and
    presentation's sky test (depth 0), lines' and translucency's depth
    discards, and the translucency passes' linear depth (near / d).
    - `headless_check.sh` passes 77 of 78 runs. All 58 captures pass the
      visible-difference check against v0.2.11's: 9 identical, 49
      invisibly different, the largest 2 single pixels in
      `container_sequence`.
    - **The one failure** is "ghost order forward vs reverse", held at
      1/255. One pixel (730, 417), nearly black (7, 20, 9 against 11, 22,
      12), differs by 4/255; the other 8 differ by 1/255, as in v0.2.11.
      It is most likely where moment-based translucency is
      ill-conditioned, and summation order shows. It is invisible.
      Disposition (owner): the check now allows up to 4 pixels over 1/255
      (`headless_check.sh`), so isolated pixels pass and widespread
      differences still fail.
  - **The renderer:** a mesh's cells are 2^cellLog2 units
    (`WorldMesh::cellLog2`, carried by the staging descriptor into the
    render item). The G-buffer matrix scales by it, and the translucent
    vertex shader scales by it (push `originCell.w`). Texture coordinates
    stay in cells, so a coarse face shows its block's texture once,
    stretched. `Renderer::setDrawn` keeps an item resident but undrawn.
  - **The tile mesher** (`terrain_mesh.h`): a column node as blocks at its
    spacing.
    - Top faces and water faces merge greedily where level and alike.
    - Sides go down to each lower neighbour, and two cells further at
      the tile's edge (skirts).
    - Meshes are cut into slabs of 64 cells (6-bit quad positions).
    - The block under the top uses a new `ColumnTop::beneath` material,
      so giant blocks show dirt or stone below a grass top.
    - Tested on a made-up tile with a sea, rolling land and a cliff
      taller than a slab.
  - **Drawn** (`terrain_view.h`, `world.generator: "toy"`, `world.seed`;
    `scenarios/terrain/far-field.json`):
    - The app plans the terrain once around the camera (2D everywhere, the
      Surveyor with the 3D rules off), meshes every tile as it is made
      (the tree's visitor), and uploads the meshes within the staging
      budget, a frame at a time. Leaves are drawn; ancestors stay resident,
      undrawn.
    - Roots aren't meshed: their grids are 128² at 1,024 units, and within
      the view radius every root splits, so none is ever drawn.
    - **First run** (seed "lantern", at (77824, 38912, 640), about 63 units
      above the ground (585 was misread from the root's rounded tops),
      Release; lavapipe for the capture):
      - 665 nodes, 501 of them leaves; 1,094 meshes (64-cell slabs),
        825 drawn;
      - 1.68 M quads, 1.34 M drawn: 10.2 MiB of mesh memory drawn, 12.8
        MiB with ancestors;
      - planning, generating and meshing 1.4 s, meshing 0.21 s of it;
      - every mesh staged by frame 15.

      The capture shows rolling grass in blocks near the camera, a
      mountainous band with stone sides, and the horizon, with no gaps
      seen between tiles.
    - `headless_check.sh`: the 58 captures are identical to the
      reverse-Z-only run; the one ghost-order pixel passes under the
      relaxed check.
    - **Frame rate on the HD 620 laptop** (owner): 46–55 fps on
      `far-field.json`. The owner's verdict: "It looks great!" Every drawn
      mesh is drawn every frame (no culling until v0.2.17's GPU culling):
      1.34 M quads, about 2.7 M triangles, behind the camera too. The
      levers are frustum culling (roughly half for a forward view) and
      v0.2.13's simplified far surfaces.
  - **Replanning as the camera moves** (owner, 2026-11-29: brought forward
    from v0.2.14, without a cache of generated data; `terrain_view.h`):
    - The first plan is made in full before the first frame, as before.
      Afterwards, when the camera is more than 16 units from the last
      complete plan, the Surveyor plans again: it merges what the plan no
      longer splits, then splits within 4 ms of splitting a frame. An
      unfinished pass carries on next frame. Roots load whatever the
      budget (70–85 ms each, when the camera crosses into a new root's
      reach).
    - What is drawn follows what is installed: a parent stays drawn until
      every child's meshes are on the GPU, then they swap in one frame, so
      a split never leaves a gap. A merge is immediate because the parent
      kept its mesh. An evicted node's render items are hidden at once,
      retired with an empty mesh at a newer version, and reused.
    - **Test** (`terrain_tree`): a walk of 40 steps of 50 units, 1 ms of
      splitting a pass, 20 uploads installed a frame. Every frame, no
      drawn node has a drawn ancestor and every root is covered exactly
      once. Settled, the leaves equal a fresh plan at the end point and
      only live leaves' items are drawn (18 splits, 18 merges, 115 items
      retired).
    - **Timing** (`beacon_tests --time-replan`, Release, 60 frames a
      second, straight line from a land viewpoint):

      | speed | distance | passes | splits | merges | worst frame |
      |---|---|---|---|---|---|
      | 4 u/s (walking) | 240 | 15 | 1 | 0 | 8.7 ms |
      | 16 u/s (fast) | 960 | 70 | 12 | 6 | 9.6 ms |
      | 64 u/s | 1,600 | 106 | 14 | 10 | 12.1 ms |
      | 256 u/s | 1,600 | 104 | 14 | 10 | 10.1 ms |

      A pass that changes nothing costs about 1.2 ms (planning the whole
      2D tree from the viewpoint, then walking it). A split costs 5–9 ms
      and its meshing 1.2–2.4 ms, so one split overruns the 4 ms budget by
      itself: a frame that splits takes 7–12 ms. Splits are rare (14 over
      1,600 units) and never queue up, even at 256 u/s. Faster noise
      (the FastNoise2 benchmark) or a worker thread would remove the
      overrun; both are deferred (owner: "happy to wait on the
      performance issues").
    - `headless_check.sh`: 78 runs pass, the captures identical to the
      previous run's. ctest: 33 Debug and 32 Release pass.
  - **3D placeholders** (owner, 2026-11-29: to judge the 3D decision and
    the far field on their own before building the 3D layer):
    - The 2D plan now stops where 3D would start (`stopWhere3D`). Each leaf
      the 3D rules would convert is drawn as one flat square over its
      footprint at its surface's low point, lamp and brick in a
      checkerboard. Its 2D mesh is kept but hidden. Placeholders are
      settled after each complete pass and follow the camera.
    - **Fix found by the walk test:** a node split in 2D before it became
      a 3D candidate (the camera coming nearer) was never merged back, so
      a walked tree kept four 512-unit placeholders where a fresh plan has
      one 1,024-unit node. The merge pass now keeps a candidate split only
      if the 3D rules would split it now.
    - **What it shows** (`far-field.json`, 63 units up: 7 placeholders;
      the new `placeholders-3d.json`, 1,500 up looking down: 2):
      - Every placeholder is 1,024 across. The 2D plan stops at the first
        node no larger than `max3DNode` (1,024) within the handover
        (1,024) horizontally, so 3D starts at 1,024-unit nodes and covers
        a patch 2–3 km across around the camera.
      - The sky shows through under the edges of the 2D tiles around the
        placeholders: the placeholders sit at the low point, and the
        tiles' skirts reach only two cells down. The 3D layer fills this.
    - `--time-replan` with placeholders: worst frame 11–12 ms, a pass
      that changes nothing 1.4 ms.
    - ctest: 33 Debug and 32 Release pass. The headless check wasn't run
      (no renderer or chunk-world change; BUILD.md).
  - **The 3D layer's aim** (owner, 2026-12-03; versions.md): the surface
    only, the fewest 3D nodes without holes, air settled cheaply, no
    simulation; full detail first, coarse cube nodes after; 2D kept until
    3D is installed; the stand-in Vicinity and the edited leaf moved out;
    artifacts assessed before they are handled (no skirts at the 3D seam).
  - **Right Alt+N, terrain nodes** (`terrainNodes`): each drawn node's
    boundary. A column node is a cyan square at its surface's top, a 3D
    placeholder a yellow one at the placeholder, a cube node a magenta
    box. The drawn nodes come from the same pass that sets the draw
    flags, so the overlay shows what is drawn.
  - Checks: ctest 33 Debug and 32 Release; `headless_check.sh` 78 runs
    (every view by name, the new one included), the captures identical
    to the previous run's.
  - **No skirts on the 2D tiles** (owner, 2026-12-03: see the seams
    first). At `far-field.json` and `placeholders-3d.json` about 850
    pixels change, all of them where skirts hung below a tile's edge into
    the 3D patch's hole as dark posts. No crack between 2D tiles shows in
    either view.
  - **3D, step 1: conversion and classification, measured** (`beacon_tests
    --time-3d`, Release; the view stays 2D with placeholders for now):
    - The Surveyor gains `full3D` (every mixed cube node split to chunks,
      whatever the distance), the 3D pass within the frame's split budget
      (an unfinished pass carries on from the cube leaves left), undoing a
      conversion when the 3D rules no longer want it, and reuse of each
      level's data for 3D as in 2D.
    - **At `far-field.json`'s camera** (63 units up, 7 columns of 1,024
      converted): 2,937 cube splits in 546 s. The leaves: 14,879 mixed
      chunks, 2,685 solid and 1,516 air; above chunk size, 498 air nodes
      and 2 solid. A split costs 143 ms at 128 units (8 chunks, so about
      18 ms a chunk), 470 ms at 256 and 512.
    - **Most mixed chunks aren't the surface.** The surface over 7 such
      columns crosses about 3,600 chunks. The rest are below it, where the
      cave noise's margin keeps `classify` from proving them solid.
    - **A bug the first run showed, fixed:** data was kept for chunk-sized
      children, which never split, until the end of the pass: 20 GiB at
      the peak. Now at most 26 MiB.
  - **3D reuse** (owner, 2026-12-03): a cube node's children start the
    density noise from its own grid rather than from the cube ceiling
    (2¹³), as 2D does; tested to the bit against the root, two levels
    down. A profile before the change: about 60% of 3D time in the noise,
    22% in building Bricks and classifying.
    - 128-unit splits (8 chunks) from 143 to 83 ms (about 10 ms a chunk);
      256- and 512-unit splits stay near 400 ms, which still build a
      Brick for every mixed child though each splits again.
  - **3D, one chunk per column** (owner, 2026-12-03: strict, even on
    cliffs; visible filling-in rather than lag spikes; full detail only
    within the real-block radius, 256, nothing drawn beyond it in a
    converted column for now):
    - **The Cartographer** makes only the children a request's mask names
      (`Request::childMask`), its grids covering only their region, the
      same bits as unmasked; builds Bricks only for chunks
      (`Request::coarseBricks` asks for coarser ones, as the dump does);
      and gives column nodes up to 1,024 and mixed cube nodes their chunk
      columns' **top chunks**: the highest chunk the surface, its overhang
      ramp and the node's margin for octaves to come can reach, so all
      above is air.
    - **The Surveyor** (`full3D`) converts a 3D candidate only if some top
      chunk is within 256 units, over the layers those chunks are in, and
      goes depth first to them, each cube node choosing its children by
      its own, finer estimate. Children off the paths are left unmade (the
      tree knows their boxes only); one a later target needs is made by
      itself. What no longer leads to a target merges.
    - **`--time-3d`** (Release, `far-field.json`'s spot; the ground there
      is at 577):

      | camera | 3D work | chunks made | air | cube nodes left unmade |
      |---|---|---|---|---|
      | 640 (63 up) | 3.6 s, 187 splits | 78 | 9 | 227 |
      | 2 above the ground | 3.2 s, 181 splits | 75 | 9 | 188 |
      | 100 above | 3.1 s, 181 splits | 75 | 9 | 188 |

      Against 546 s before. Splits cost 31 ms (conversions, at 1,024),
      80–145 ms (512, 256) and 40 ms (128). The 9 air chunks are where
      the estimate overshot; the filling-in will find the ground below.
      Within the frame budget this is one split a frame, about 3–4 s of
      frames.
    - Tests: a mask's children equal the unmasked ones to the bit; around
      a viewpoint on the ground (`realBlocks` 96 for speed), every chunk
      column with a chunk has exactly one, planning again changes
      nothing, and moving a root away undoes the 3D.
    - Not yet in the view: chunks aren't meshed, so the view stays 2D with
      placeholders.
  - **3D in the view** (chunks meshed, 2D swapped for them):
    - Each chunk made is translated and meshed as a chunk-world chunk is
      (the bitmask mesher). Its sides are meshed as if air lay beyond,
      as for any chunk alone.
    - A converted column keeps drawing its 2D until every chunk of a
      complete pass is installed, then swaps to 3D in one frame and stays
      3D; chunks made later show as they install. Unmaking a chunk
      retires its mesh. The placeholders are gone.
    - The first plan makes the 2D in full before the first frame and the
      3D within 4 ms of splitting a frame after it (`Surveyor::plan`'s
      `budget3DMs`): the first frame now comes at 1.6 s instead of 9 s
      (lavapipe). A `--capture` of a terrain scenario waits until the
      terrain is whole (planned, staged and swapped), at most 3,000
      frames past the scenario's.
    - **What it shows** (`far-field.json` and the new `ground-3d.json`,
      near the ground looking across a lake; Release, lavapipe): 63 and
      60 chunks, 120k and 116k quads, about 40 ms of meshing in all;
      whole by frame 56 and 50. The 3D and the 2D beyond meet with no
      visible gap at these views.
    - **Seams** (`--time-3d` now counts, for each made chunk's four
      sides, the chunk column beside it): at `far-field.json`'s camera,
      194 sides meet a chunk at the same height, 17 pairs differ by one
      chunk, and 40 face no chunk (the edge of reach). One chunk side shows
      in `ground-3d.json` (right of the lake) as a flat wall of stone
      under a strip of dirt, with its vertical edge on the chunk
      boundary: a side meshed as if air lay beyond, where the chunk
      beside it is not drawn. Which neighbour is missing there (one left
      unmade below a higher top chunk, or one the estimate wrongly called
      air) is not yet pinned down. Left as is for the owner's assessment.
  - **Two trees** (owner, 2026-12-04; `versions.md` v0.2.12 "Two trees"):
    the Surveyor only marks out structure and `Terrain::build` makes it.
    - The Surveyor adds and merges unmade boxes and touches no noise:
      marking out takes about 2 ms at each test spot. Every Cartographer
      request is made by the tree, coarse to fine and nearest first.
    - The quadtree splits by horizontal distance (was distance at z = 0),
      down to the spacing allowed at `realBlocks` (2-unit blocks). Without
      the horizontal distance, the 2D under high ground stayed coarse.
    - The octree has 1,024-unit cube roots wherever they meet the sphere
      of `realBlocks` (256) around the camera, and nodes split while they
      meet it, down to chunks. A node found all air, water or solid gets
      no children. Coarser spheres come later.
    - In 3D the tree makes each column's top chunk first, then for any
      chunk with a cell column open at the bottom (air or water all the
      way down) it makes the chunk below. Only the ancestors on the way to
      a wanted chunk are made; the rest stay boxes.
    - The 2D at the cap is meshed in pieces of one chunk column each
      (`ColumnMeshOptions::cutCells`). The view hides a piece while any
      chunk of its column is drawn. No renderer change.
    - **Measured** (`--time-3d`, `--diag-3d`; Release, lavapipe): at
      `far-field.json` and `ground-3d.json`, 111 chunks in 64 chunk
      columns (1.7 a column, 47 asked for from above), 3.7 and 4.1 s of 3D
      in 51 requests, 1.5–1.6 s of 2D in 191. At most 39 MiB kept while
      building. At 1,500 up nothing 3D is made. Every chunk column ends in
      a chunk with no open cell column (before: 46 of 63 chunks had
      holes, 45% of cell columns empty). 8 chunks came out all air, where
      the top estimate overshot; the chunk below fills them.
    - **What it shows**: whole by frame 50 with 108 chunks, 248k quads,
      about 75 ms of meshing. No holes and no 2D through the 3D at
      `ground-3d.json` and `far-field.json`; the wireframe shows boxes
      getting larger with distance.
    - Checks: ctest passes in Debug (33) and Release (32); the headless
      check passes all 78 runs, every capture identical to `cap-0212o`.
  - **Cleanup after two trees** (owner, 2026-12-04: remove the
    placeholders, look for dead code):
    - Removed `placeholders-3d.json`, the Cartographer's conversion
      (`Produce::Convert`, `childKind`, `childZMin/Max`, `kMaxChildStack`),
      skirts in the column mesher (always off since 2026-12-03), the stats
      nothing read (the plan's end-of-plan tree walk, the view's quad
      counts), `weirdnessAt` (unused since the overhang field), and unused
      accessors across the renderer, logger, telemetry and `cube.h`.
    - The Surveyor's two marking loops are one; requests' cost bookkeeping
      is one helper; the app's two terrain updates are one lambda.
    - Stale comments fixed: old key names (F3/F5/F9 for what are now Right
      Alt features or tuning tabs), conversion, the renderer's overview.
    - Checks: ctest passes in Debug (33) and Release (32); `--time-3d`'s
      counts unchanged; `lit.json` and `far-field.json` captures identical
      to the last ones. No full headless check (BUILD.md: nothing drawn
      changed).
    - Then (owner, 2026-12-04): the table of command-line flags removed in
      v0.2.0 is gone (they now get "unknown argument"), and `--time-mesh`
      is folded into `--time-meshers`, which already timed its three
      cases with every mesher. The full headless check runs only when the
      owner and the agent agree to (BUILD.md).
  - **The quadtree, coarse, cheap and far** (owner, 2026-12-04):
    - Distance is to a column node's square at z = 0 again (3D distance,
      no generated heights), for splitting, for roots and for drawing.
      From more than 2¹⁷ up nothing loads; cube roots go only over loaded
      column roots (the octree reads its root's data from them).
    - The cap is the detail at the handover (about 8-unit blocks,
      512-unit nodes) instead of at 256 (2-unit, 128-unit nodes).
    - Column nodes beyond the view radius aren't drawn: the far edge is
      round, not the roots' squares (up to about 370,000 units out at
      their corners).
    - No more pieces: a column node is meshed whole and hidden whole
      while any chunk over its footprint is drawn. Cutting every capped
      node into chunk-column pieces had pushed the drawable items past
      the record list's 4,096 once the cap moved out.
    - At `far-field.json`'s camera: 601 column nodes (was 737), the 2D
      built in 1.1 s (was 1.5–1.6 s); the view test's walk retires 252
      items (was 2,459). Captures whole by frame 50.
  - **No filling-in** (owner, 2026-12-04: holes are later releases' work,
    found by visibility while drawing). Each chunk column gets its top
    chunk only; nothing asks for the chunk below, and air or water cube
    nodes no longer lower the estimates inside them. At `far-field.json`'s
    camera: 64 chunks (was 111), 3D built in 2.2 s (was 2.8 s); 88 of 122
    chunks have a cell column open at the bottom. The holes show as sky
    (e.g. across the lake in `ground-3d.json`).
