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

## v0.2.11: the Cartographer API and the toy pyramid (in progress)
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
    amplitude of 1) and `detail` (A = λ/8, about 144 units in all, down
    to 2.6 units); 3D `weirdness` (regional, folded into the roots, rising
    weakly with height) and `caves` (256 down to 4.2 units).
  - **Lacunarity 1.8,** not the spec's "about 1.9": at 1.9 each field's
    octaves fell one per bin, and no bin held two of a field's octaves.
    At 1.8, `detail` and `caves` each have a bin with two, and the levels
    just below the roots hold none.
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
    landmass        0      65536.0      0.5079           131072  far
    landmass        1      36408.9      0.2540           131072  far
    landmass        2      20227.2      0.1270           131072  far
    landmass        3      11237.3      0.0635           131072  far
    landmass        4       6243.0      0.0317           131072  far
    landmass        5       3468.3      0.0159           131072  far
    uplift          0      32768.0      0.5079           131072  far
    uplift          1      18204.4      0.2540           131072  far
    uplift          2      10113.6      0.1270           131072  far
    uplift          3       5618.7      0.0635           131072  far
    uplift          4       3121.5      0.0317           131072  far
    uplift          5       1734.2      0.0159            32768  far
    erosion         0      16384.0      0.5079           131072  far
    erosion         1       9102.2      0.2540           131072  far
    erosion         2       5056.8      0.1270           131072  far
    erosion         3       2809.3      0.0635           131072  far
    erosion         4       1560.7      0.0317            32768  far
    erosion         5        867.1      0.0159            16384  far
    detail          0        512.0     64.0000            16384  far
    detail          1        284.4     35.5556             8192  mid
    detail          2        158.0     19.7531             4096  mid
    detail          3         87.8     10.9739             2048  mid
    detail          4         48.8      6.0966             1024  near
    detail          5         27.1      3.3870              512  near
    detail          6         15.1      1.8817              256  near
    detail          7          8.4      1.0454              256  near
    detail          8          4.6      0.5808              128  near
    detail          9          2.6      0.3226               64  near
    weirdness       0     131072.0      0.5161           131072  far
    weirdness       1      72817.8      0.2581           131072  far
    weirdness       2      40454.3      0.1290           131072  far
    weirdness       3      22474.6      0.0645           131072  far
    weirdness       4      12485.9      0.0323           131072  far
    caves           0        256.0      0.4068             8192  mid
    caves           1        142.2      0.2441             4096  mid
    caves           2         79.0      0.1465             2048  mid
    caves           3         43.9      0.0879             1024  near
    caves           4         24.4      0.0527              512  near
    caves           5         13.5      0.0316              256  near
    caves           6          7.5      0.0190              128  near
    caves           7          4.2      0.0114              128  near
    ```
  - Checks: ctest passes, Debug (30) and Release (29).
- **Later, a naming note (owner):** a `_core` library should be one the
  Cartographer can depend on, but `beacon_core` holds world, game and
  meshing code. `beacon_core` can keep its name if the shared, worldgen-safe
  pieces (`beacon_uid`, and the headers the Cartographer is allowed today)
  gather in a `beacon_util` (owner, 2026-11-29). For v0.2.19, or earlier if
  similar issues keep coming up.

