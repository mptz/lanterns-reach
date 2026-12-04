# Release notes — v0.2 arc 1, the chunk payload (history)

The release notes of arc 1 (v0.2.0–v0.2.8), in two parts: the short
summary of each release and v0.2.8's notes, moved from `RELEASES.md` (now
`releases.md`) on 2026-12-04; then the detailed notes for v0.2.0–v0.2.7
(every choice, check and measurement), moved from `RELEASES.md` on
2026-11-29. Release numbers in the detailed notes past v0.2.7 are the
roadmap's old numbering (`versions-v0.2-arc1.md`). Not authoritative: see
`README.md`.

# Part 1: summaries

## v0.2.0 to v0.2.7: the chunk payload (closed 2026-11-29)
The detailed notes (every choice, check and measurement) are in
Part 2 below.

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
  moved verbatim to Part 2 below.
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


# Part 2: the detailed notes, v0.2.0 to v0.2.7

Moved from `RELEASES.md` on 2026-11-29, unchanged, when the chunk payload's
releases (v0.2.0 to v0.2.7) closed; `RELEASES.md` keeps a short summary of
each. These are the build-time notes: every choice where `versions.md` left
something open, the verification results and the measurements. Release
numbers past v0.2.7 are the roadmap's old numbering (see `versions.md`,
"Roadmap"). Not authoritative: see `attic/README.md`.

## v0.2.0 (built 2026-11-05)

### Flags
A run is a scenario (`scenarios/README.md`). Remaining flags: `--scenario`,
`--capture`, `--gpu-report`, `--check-absorbance`, `--blocks`,
`--check-blocks`. The 27 others are rejected, naming the field that replaced
them. `ctest` ran 8 tests (Debug), 7 (Release).

### Choices
- **Schema** (`scenarios/README.md`): `include`, `world`, `scene`, `camera`,
  `window`, `view`, `render`, `tools`, `events`, `frames`, `checks`, all
  optional. Unknown fields are errors at every level, with the field's path;
  numbers are typed by the JSON parser (Q8's unchecked parsing is gone).
  The F2 view and overlays are named (`"variant"`, `"editSet"`), not
  numbered.
- **`include` semantics:** the included file's fields are the defaults;
  `scene` appends (a shot can add blocks), `camera`, `window`, `view`,
  `render`, `tools` override field by field, `events`, `frames`, `checks`,
  `world` replace. Each headless shot includes `../v0.1-scene.json`
  (by reference, so the scene lives in one file).
- **The v0.1 scene is data:** `scenarios/v0.1-scene.json`, 58 operations
  (fills and placements; rotation indices computed from the old
  `rotationAbout` calls). Before deleting `fillTestWorld`, a one-off check
  compared the two worlds cell by cell: 0 differences.
- **Run length** is the engine's rule (`Scenario::runFrames`): `frames` if
  given; with `--capture`, 20 frames past the last press (60 past a resize),
  at least 60; otherwise interactive.
- **The absorbance cases** live in the v0.1 scene's `checks`; the two
  pairwise criteria use the first four cases (documented), and the 3-vs-1
  ratio takes σ from case 0's glass instead of a hard-coded type.
- **`main.cpp` split** (Q2): `main.cpp` (flags, block definitions, the
  scenario, validation; 175 lines), `app.cpp` (the loop), `app_input.cpp`
  (window management and GLFW callbacks), `dev_overlays.cpp` (HUD and
  F1–F10), `game.cpp` (the game glue and loadout), `harness_checks.cpp`
  (absorbance check, merged-quad region), `frame_stats.h` (F1 timing).
  `src/scene.cpp` keeps only `lightsFromEmitters`.
- **`renderer.cpp` split** at its natural seam: `renderer_setup.cpp`
  (shaders, layouts, pools, pipelines, materials, targets) and
  `renderer.cpp` (mesh upload, timestamps, per-frame recording), sharing
  `renderer_internal.h` (push blocks, GPU structs, tuning constants).
  Largest source file now 481 lines (`dev_overlays.cpp`).
- **`grid_confined_to_setup`** follows the split: `DenseGrid` may appear in
  `app.cpp` (construction) and `dev_overlays.*` (F10's bounds) only.
- **`check_validation_missing.py`** runs `scenarios/one-frame.json`, so it
  can't hang if the binary ever starts without the layer.
- No test-only API or representation was added.

### Results (lavapipe/Xvfb, Debug, sync validation on)
- `ctest` 8/8 (Debug) and 7/7 (Release); zero warnings in either.
- New unit tests: every scenario section, event expansion and ordering, the
  run-length rule, ten malformed scenarios rejected naming the field, key
  names, include overrides, the v0.1 scene's content, a missing block type,
  every shipped scenario loads.
- Headless suite from scenarios: 64 runs pass in 188 s, zero validation
  errors; `--check-absorbance` passes from the scenario's checks. Against
  the final v0.1.9 captures: 49 of 54 pixel-identical; the other 5 differ
  only inside the F1 window (live timings) and F7's "seconds ago" column.

### Acceptance status (v0.2.0)
| # | Criterion | Status |
|---|---|---|
| 1 | Debug and Release, `-Werror`, zero warnings, ctest | ✅ |
| 2 | Every v0.1.9 capture from a scenario, identical but F1/F7 text; zero validation errors; absorbance from `checks` | ✅ |
| 3 | Removed flags rejected naming the field; unknown field, key or button an error | ✅ |
| 4 | No source file over ~1,000 lines; `main()` only parses, loads and runs | ✅ (max 481) |
| 5 | `--scenario scenarios/v0.1-scene.json` opens the v0.1 world, play unchanged | ✅ owner ("no changes detected") |
- **Shift+click falls back to the primary action** (owner, 2026-11-05; a
  bug since v0.1.7, not from v0.2.0): with X held, Shift+wheel tips the ghost,
  but a click with Shift still held went to the block stack's (nonexistent)
  secondary action and did nothing. Now only the wrench has a secondary
  action (`hasSecondaryAction`); every other item treats Shift+click as its
  primary, in `planEdit` and `afterCommit`. A Shift+click still fires once
  (no hold-to-repeat), as secondary uses did. Recorded in
  `input/per-hand-use`. Tests: `testSecondaryFallsBack`; headless
  `xghost_shift_place` (X held, Shift+wheel tip, Shift+right-click places
  the tipped furnace).

## v0.2.1 (closed 2026-11-26)

### Toolchain switch (`deps/toolchain`)
Done in two steps so a capture change has one cause. Captures are from
`tools/headless_check.sh` (lavapipe/Xvfb, Debug), 65 runs each, all passing.
- **Baseline** (GCC 14.2, before any change) vs **step 1** (GCC,
  `-ffp-contract=off`): 60 of 65 captures pixel-identical. The other five
  (`hotbar`, `lighting`, `lit`, `overlays`, `resize`) differ only in the F1
  timing window (x 19–311, y 37–242) and, for `hotbar`, the F7 "seconds ago"
  column: live text, as in v0.2.0's exceptions.
- **Step 1 vs step 2** (Clang 19.1.7, libstdc++, `-Werror`, `-Wthread-safety`):
  the same 60 pixel-identical and the same five differ, max 207–218/255 only
  inside those live-text regions. No other pixel changed.
- **Clang build fixes:** Clang's `-Wconversion` includes `-Wsign-conversion`
  (GCC's doesn't). It flagged eight `int` array indices in
  `src/orientation.cpp`, now `std::size_t`. Nothing else.
- **Compiler choice (owner, 2026-11):** Clang is the only supported
  compiler; GCC support is removed. `CMakeLists.txt` defaults to
  `clang`/`clang++` and fails configuration for any other compiler. The compilers are the OS
  packages (Debian `clang`, 19.1.7), not pinned. `-Wthread-safety` is on for
  Clang; nothing is annotated yet.
- **Reference:** the owner inspected the Clang captures (`build-debug/cap`) (and played
  interactively) and accepted it. Those Clang captures are the reference for
  the chunk work. Existing GCC build trees need a fresh directory.

### One chunk
- **New files:** `brick.h` (the `Brick<Entry>` template: 16-bit indices into
  a palette, capacity 2¹⁶ asserted, layout `x + 64·y + 64²·z` behind
  `brickCellIndex`; `kChunkSize` = 64 lives here), `chunk.h/.cpp`
  (`floorDiv`/`floorMod`, `ChunkCoord`, `ChunkId` = dimension + coord,
  `chunkOf`/`localOf`, and `ChunkData`, which owns its Brick through a
  `unique_ptr` and does the linear-scan reverse lookup), `chunk_world.h/.cpp`
  (`ChunkWorld`, the `WorldQuery` implementation, from `grid_world.*` by
  `git mv`). `DenseGrid` is gone; `tests/check_no_dense_grid.py` (CTest
  `no_dense_grid`) replaces `grid_confined_to_setup`.
- **Seam change:** `buildMesh()` became `dirtyChunks()` plus
  `buildMesh(const ChunkId&)`. Building a chunk's mesh clears its
  dirtiness, so `buildMesh` is non-const. `app.cpp` remembers which chunks
  it has meshed so an F9 face reorder re-meshes them all. Mesh positions
  are relative to the chunk's minimum corner (the mesh origin); positional
  hashes use world cells.
- **Renderer:** unchanged; it holds one mesh, which is the one chunk's. It
  becomes a mesh per chunk when a second chunk exists (v0.2.24).
- **F10 bounds** now draws the chunk's 64³ box. No capture shows it
  differently (the box edges beyond 32 fall outside the `overlays` view).
- **Scenario:** `world.generator` (only `empty`); `world.grid` is rejected
  naming `world.generator`. `scenarios/v0.1-scene.json` and the README
  follow.
- **Tests:** `tests/sandbox_tests.cpp` is now `main()` only; the tests are
  split into `tests_{coords,chunk,orientation,blocks,shading,world,
  placement,input,translucency,tools,scenario}.cpp` with shared helpers in
  `test_support.*`. Every old test function is kept (diffed by name);
  `testGridEditsMeshEmitters` became `testChunkEditsMeshEmitters`, with
  boundaries at 0 and 63/64. New: `tests_chunk.cpp` (floor division and
  local indices at negative, zero and boundary coordinates and at ±10⁹;
  palette reuse and append; copies are independent; probes and edits at all
  8 corners and 6 face centres; every just-outside neighbour rejected).

### Measurement: meshing a full 64³ chunk
`build-release/sandbox_tests --time-mesh` (median of 7, per-cell rule,
Clang 19 Release, on the Dell Latitude 7480, `engine/reference-hardware`):

| World | Time | Faces |
|---|---|---|
| solid stone (shell faces only) | 18.1 ms | 24,576 |
| 3-D checkerboard (the most faces: 6 per solid cell) | 134.1 ms | 786,432 |
| v0.1 scene | 1.4 ms | 4,890 |

### Results (Clang, lavapipe/Xvfb)
- `ctest`: 8/8 Debug, 7/7 Release; zero warnings, `-Werror`.
- Headless suite on the chunk world: 65 runs pass, zero validation errors.
  Against the Clang reference, 60 captures are pixel-identical; the same
  five (`hotbar`, `lighting`, `lit`, `overlays`, `resize`) differ only in
  the live F1 timing window and F7 column. `--check-absorbance` passes.

### Acceptance status (v0.2.1)
| # | Criterion | Status |
|---|---|---|
| 1 | Build + ctest, Debug and Release, `-Werror`, zero warnings | ✅ |
| 2 | Captures identical (fp-contract step; Clang within tolerance, inspected; chunk identical to Clang reference); absorbance | ✅ |
| 3 | Unit tests: floor division/local indices, face and corner probes and edits, outside rejected, palette reuse and append | ✅ |
| 4 | `DenseGrid` gone; `world.grid` rejected naming `world.generator` | ✅ |
| 5 | The v0.1 world plays unchanged | ✅ owner (interactive use, 2026-11-26) |

## v0.2.2 (closed 2026-11-26)

Uniform, palette widths 1–32 bits, growth, compaction and the content digest,
behind the chunk's interface. The prototypes (`attic/prototypes/brick/`) were the
starting point; the spec won where they differ (their `NOTES.md` lists where).

### Choices
- **Files:** `brick.h` (rewritten: abstract `Brick<E>` with `UniformBrick`
  and `PaletteBrickAt<E, B>`, one instantiation per width; a palette Brick
  is built, never resized, and `widened()` returns the next-width Brick),
  `reverse_lookup.h` (the owner's lookup), `digest.h`, `fatal.h`
  (always-on fatal checks with a throwing test handler), `chunk_mesh.h/.cpp`
  (the per-cell mesher, moved out of `ChunkWorld` and run over any
  `ChunkData`), `chunk.h/.cpp` (`ChunkData`: the representation pointer, the
  reverse lookup, the lazy digest).
- **The representation pointer is the Brick pointer** `ChunkData` already
  held. A change builds the new Brick from the old, swaps the pointer and
  frees the old one directly. Reads go through one virtual call per cell
  (the mesher and raycasts), which cost the per-cell mesh 13–42% (below);
  v0.2.3's bitmask meshing doesn't read cell by cell.
- **Palette capacity is independent of the index width** (owner,
  2026-11-26; first built as capacity = the width's range, which sized the
  reverse table at 512 KiB for any 16-bit chunk). A palette is one array
  allocated at its capacity and never a vector: the capacity is the next
  power of two at or above its entries, at least 16 (a placeholder), at
  most what the width can name (2ʷ). A full palette is replaced by a new
  Brick with twice the capacity at the same width, or, once the capacity
  equals the width's range, at the next width; the old Brick is retired
  (here freed at the swap) and is never written after it. So the 1-, 2- and
  4-bit widths hold 2, 4 and 16 entries and never double, and an 8-bit
  palette swaps at 32, 64 and 128 entries before widening at 256.
- **Growth is the fallback only:** it happens when an edit needs a new
  entry and the palette is full. There is no high-water mark and no
  discretionary compaction (chunk actors, v0.2.23).
- **Compaction** (bulk fills and the test API) picks uniform if one state
  is live, else the narrowest width with live entries at most 7/8 of
  capacity, so two live states take 2 bits, not 1 (width 1 comes from
  promotion, or is forced). The v0.1 scene's 20 states take 8 bits.
- **A bulk fill** is `ChunkWorld::applyBulk`: the edits through the normal
  path, then compaction, ending where a fill from scratch would. The
  `empty` generator is a uniform air chunk. `app.cpp` applies the scenario's
  scene with it.
- **The reverse lookup** is a scalar scan up to 8 entries, then a table
  sized to the palette's capacity (at most about twice its entries),
  built lazily and dropped on any swap or compaction (rebuilt from the
  palette, O(entries)). The prototypes' SIMD scan (threshold 32) needs
  4-byte entries with no padding, which `BlockState` doesn't promise; not
  done. The owner agreed to the scalar scan and to revisit it.
- **The digest:** `H(s)` hashes `type << 8 | orientation` (the stand-in
  until v0.2.4), through a domain-separated SplitMix64 finaliser reduced
  mod p; `W` and the arithmetic are as `data/content-digest` defines them.
  Lazy per chunk, maintained per edit, kept across any change of
  representation. `K` is computed once per process on first use (0.7 ms).
- **Test-only APIs:** `ChunkTestAccess` (`chunk.h`: representation, width,
  palette size and capacity, live entries, force a width, compact, drop the
  digest, whether the table is built, growth count, bytes) and
  `ChunkWorldTestAccess` (the world's `ChunkData`). `ChunkWorld::paletteSize`
  is gone. `gReverseScanMax` can be changed by measurements only.

### Tests
- **Digest** (`tests_digest.cpp`): modular arithmetic at the edges and
  against 128-bit division; all 2¹⁸ weights nonzero and on coordinates; `K`;
  `mix64(0)` pinned; uniform digest `H(s)·K` in every width; incremental
  equals recomputation after 20,000 random edits; any width or compaction
  leaves it unchanged.
- **Representations** (`tests_representation.cpp`): promotion; growth at
  every width boundary 1→2→4→8→16→32; capacity doubling within a width,
  32 → 64 → 128 → 256, then widening; the palette array never moves and the
  retired Brick stays intact; a full palette with a dead entry grows; a
  dead entry is reused; no edit compacts; the low-water width rule and the
  build capacity; bulk
  fill (the v0.1 scene, uniform, two states); uniform air and solid meshes;
  the reverse lookup either side of its threshold; a 32-bit palette past
  2¹⁸ entries by sixteen doublings from 16; the fatal checks.
- **Randomized equivalence** (`tests_equivalence.cpp`): per seed, copies by
  bulk fill, by single edits from uniform air, with a lazy digest, and
  forced to every width that holds the content, against a plain-array
  oracle: probes after every edit, and at checkpoints the corners, a
  random 4096 cells (every cell at the last one), 24 raycasts (an
  independent DDA), the digest, and the per-cell mesh as a sorted quad list
  (bulk fill against the widest copy, every fourth checkpoint). Phases:
  random edits, growth across width boundaries, a full palette with a dead
  entry, explicit compactions, a bulk fill of new content, collapse to one
  state and compaction to uniform, promotion again. Six fixed seeds run in
  `ctest` (about 3 s Release, 25 s Debug); `sandbox_tests --long` adds 24
  seeds of 20,000 edits (16 s Release).
- **Mutation checks** (by hand, each caught): skipping the incremental
  digest, dropping the last cell when widening, off-by-one renumbering in
  compaction, the lookup missing an entry, a wrong low-water rule.

### Measurements (this machine, Release, Clang 19)
`build-release/sandbox_tests --time-chunk`; runs vary by about ±30%.
Only one reference machine was measured (the owner did not gate the release
on the second).

| Per-edit cost, ns (random cell, random existing state) | lookup | ns |
|---|---|---|
| 1 bit, 2 entries | scan | 16 |
| 2 bits, 4 entries | scan | 19 |
| 4 bits, 16 entries | table | 19 |
| 8 bits, 32 / 33 / 200 entries | table | 19 / 17 / 20 |
| 16 bits, 32 / 200 / 5000 / 65000 entries | table | 20 / 19 / 23 / 42 |
| 32 bits, 32 / 200 / 5000 / 70000 entries | table | 22 / 20 / 20 / 43 |

- **Scan against table** (width 8, table sized to capacity): the scan is 19
  ns at 2 entries, 22 at 8, 26 at 16, 54 at 32 and 79 at 64; the table is
  18–20 ns throughout. The scalar scan's crossover is 2–8 entries, so the
  threshold is 8 (it was 32 with the prototypes' SIMD scan).
- **Growth to the next width** (a repacking edit): about 0.5–0.65 ms up to
  16 bits, 1.1 ms for 16→32 (65,536 entries).
- **Capacity doubling within a width** (a copy of the indices and palette):
  0.013 ms at 8 bits (32→64), 0.055 ms (128→256), 0.04 ms at 16 bits
  (1,024→2,048), 0.32 ms (32,768→65,536), 1.9 ms at 32 bits
  (131,072→262,144).
- **Explicit compaction:** 0.6–1.0 ms.
- **Full digest:** 1.2 ms for a palette chunk. The weights alone cost 0.69 ms
  computed and 0.30 ms from a precomputed 2 MiB table: the table would save
  about 0.4 ms of the 1.2 per full pass, which happens once per chunk
  lifetime; not worth 2 MiB, not adopted. A uniform digest is O(1) after `K`
  (computed once per process, 0.7 ms).
- **Memory** (indices + palette array + reverse table, KiB): 32 (1 bit),
  64 (2), 128 (4), 256 (8 bits, 32 entries: 256.4; 256 entries: 259),
  518 (16 bits, 300 entries: 512 + 2 + 4), 1,280 (16 bits, full: 512 + 256 +
  512), 2,560 (32 bits, 70,000 entries: 1,024 + 512 + 1,024). Uniform: 4
  bytes. (The first build sized the table to the width's range: 1,026 KiB
  for the 300-entry 16-bit chunk, 5,632 for the 70,000-entry 32-bit one.)
- **The v0.1 scene chunk:** width 8, palette 20, live 20 (capacity 32).
- **Per-cell meshing** is slower through the virtual `at`: 23.8 ms solid,
  151 ms checkerboard, 2.0 ms for the v0.1 scene (v0.2.1: 18, 134, 1.4).

### Acceptance status (v0.2.2)
| # | Criterion | Status |
|---|---|---|
| 1 | Build + ctest, Debug and Release, Clang, `-Werror`, zero warnings | ✅ (Debug 8 tests, 26 s; Release 7, 4 s) |
| 2 | Every v0.2.1 capture identical; absorbance | ✅ (65 runs pass; the same five differ only in live F1/F7 text) |
| 3 | Equivalence test in `ctest` for fixed seeds; a longer run once | ✅ (`--long`: 24 more seeds, passes) |
| 4 | Digest unit tests | ✅ |
| 5 | Representation unit tests | ✅ |
| 6 | The v0.1 world plays unchanged | ✅ owner on `a83b9c6` (2026-11-26); the palette-capacity change after it re-checked by the 65 headless runs |

## Cleanup between v0.2.2 and v0.2.3 (2026-11-26)
No behaviour change: the 65 headless captures match v0.2.2's, and the tests pass.
- **`ChunkWorld::emitters()` is O(emitters):** the world keeps the set of
  emitting cells, updated in `apply` from the old and new state of each
  changed cell (z, y, x order, as the scan gave). It had scanned all 262,144
  cells on every edit, a v0.1 dense-grid method carried over. A test compares
  it with a brute-force scan across random edits, bulk applies and copies.
- **`chunk_coord.h`** holds `ChunkCoord`, `ChunkId`, `chunkOf` and `localOf`;
  `world_query.h` includes it instead of `chunk.h`, so tools, placement and
  the renderer no longer pull in the Brick, the digest and the lookup.
- **`hash.h`** has the one `mix64`; `tools.cpp`'s copy is gone (same function,
  so the container captures match). `kDigestK` is a literal that the digest
  test checks against the sum of the weights.
- **The scan threshold** is a member of the lookup, set through
  `ChunkTestAccess`, not a global.
- **Measurements** moved to `tests/measurements.cpp`.
- **`ctest`** has `sandbox_equivalence` apart from `sandbox_tests`, so they run
  together under `-j` (Debug: 24 s instead of 28). `no_dense_grid` is retired.
- **`prototypes/` moved to `attic/prototypes/`.**

## v0.2.3 (closed 2026-11-27)

Greedy bitmask meshing per representation, `render.mesher`, and the
merged-quad harness retired.

### Choices
- **The mesher is chunk code, `BlockState`-specific, inside the palette
  representation** (owner, 2026-11-26): `bitmask_mesh.cpp` is instantiated
  per index width and reads the Brick's packed words directly (one virtual
  dispatch per mesh, none per cell). Making it entry-agnostic for coarse
  Bricks is dispositioned in v0.2.4. Measured before choosing, for the
  opaque mask alone: a virtual call per cell 0.43–0.47 ms, export to an
  array 0.21–0.26, a fused loop per width 0.09–0.18.
- **Dispatch** (`ChunkData::meshInto`, append-only): `per-cell` reads cells
  through the chunk's interface (the reference); otherwise uniform air
  emits nothing and touches no working state, uniform opaque emits six
  64×64 quads with no masks, uniform translucent runs the translucent pass
  with an all-ones group mask, and a palette runs the bitmask mesher.
- **Appearance ids** (`appearance.h`): every registry type × 24
  orientations × 6 faces, interned once per `ChunkWorld` over the payload
  (layer, material, packed texInfo). A stand-in until v0.2.4's state table.
- **Translucent faces** are emitted one quad per face in the per-cell rule's
  order: per row, every group's six face words are combined and the set
  bits visited in ascending x, each cell's faces in face order. Frame bits
  come from the masks, not from `frameBits`. Translucent output is
  byte-identical to the per-cell rule's.
- **What "byte-identical" covers:** origin, vertices, indices, translucent
  vertices and indices, and edge lines, in order. It holds across every
  representation and width for one mesher. The per-cell and bitmask meshers
  order opaque quads differently (cell order against direction, slice,
  row), so between meshers the opaque comparison is the unit-face multiset.
- **Uniform translucent** emits 24,576 unit quads (one per boundary face),
  as its palette form does.
- **Quad geometry:** a quad's four vertices follow the unit cube's corner
  order scaled along the face's bit and row axes, so a 1×1 quad is exactly
  the per-cell rule's face (the `unmerged` captures are pixel-identical).
- **Working state:** one `thread_local` struct (masks, ±x planes, per-entry
  tables, group masks), grown only for a larger palette or more groups;
  198 KB after the measurement cases. Re-entry on one thread is fatal.
  `MeshTimings` is an optional per-thread hook for the phase breakdown.
- **`render.mesher`** (`greedy` default, `unmerged`, `per-cell`) is a field
  of `ChunkWorld`, not of the `WorldQuery` seam. `render.mergedQuad` is
  rejected naming it; `mergeTopFaces` and its region constants are gone; the
  `quad_*` pairs compare `per-cell` against `greedy`.
- **`tools/headless_check.sh` takes a mesher** as a third argument and runs
  every scenario under it through a wrapper that includes the real one.

### Deviations from the spec, with the owner's decisions
- **Pinhole cracks at T-junctions** in `greedy` captures: isolated pixels,
  1–22 per capture on lavapipe, where the sky or a surface behind shows
  through. The `quad_*` pairs differ in 5 pixels (variant view) and 6 over
  1/255 (lit, up to 61/255). Not perceptible to the owner on the GPU
  machine. Owner's choice (2026-11-27): defer the fix (enlarging merged or
  all opaque quads) until more of the architecture is in place, and
  disposition it in v0.2.4. The `quad_*` comparisons therefore allow a
  recorded budget of 16 pixels over their tolerance (`imgdiff.py --allow`),
  so a real regression still fails.
- **`log_columns`: 216 pixels over 1/255** with `greedy`. The `unmerged`
  capture matches the reference exactly, and the differing pixels sit where
  the reference has high local contrast (median neighbour contrast 13
  against 5 for random geometry pixels). That is consistent with merged
  quads interpolating position across cell boundaries, so that `floor(pos)`
  picks the neighbouring cell's matched bark tile. Cause not fully
  confirmed; dispositioned in v0.2.4.

### Tests
- **Face sets** (`tests_meshing.cpp`): faces at every corner and face centre
  against outside air; runs at bit 0, bit 63 and the full width, rows 0 and
  63; a 64×64 plane to one quad; a checkerboard to one quad per face; two
  log orientations with different turns not merging; `random` and `matched`
  faces merging; glass against stone; frame bits from masks equal the
  per-cell rule's on the v0.1 scene and a three-glass blob; the transpose.
  Two cases are vacuous on shipped blocks and say so when run: no two
  distinct states share a face payload, and no two block types share a face
  texture (materials are per type).
- **Uniform fast paths, working state, a second `std::thread`, append-only
  output** (acceptance 6–8).
- **Mesh equivalence and rep-swap invariance**
  (`tests_mesh_equivalence.cpp`): eight fixed cases (sparse, medium, dense,
  terrain, boxes, uniform solid and glass, two states), each in the widths
  that hold it, built by edits (dead entries) and with renumbered entries,
  before and after random edits. Greedy and unmerged equal the per-cell
  rule's unit faces and translucent bytes, and every copy meshes to the
  bulk fill's bytes. Each case is its own `ctest` entry
  (`mesh_equivalence_N`, timeout 600 s); `sandbox_tests --mesh-case=N` runs
  one. `--long` adds 24 random cases at every width.
- **A slow test that was a bug:** the first version of case 7 asked for 300
  distinct states from a registry of about 100, and its loop drawing them
  never ended (the suite ran 30 minutes before it was stopped). Found by
  running each case alone in parallel under a timeout, then taking gdb
  stack samples (`tools/sample_stacks.sh`). Fixed by capping the draw at the
  registry's size; dense content is now a corner region.

### Measurements (this machine, Release, Clang 19; `sandbox_tests --time-meshers`)
| Case | greedy ms | unmerged ms | per-cell ms | greedy quads (+ translucent) | unit faces per quad |
|---|---|---|---|---|---|
| v0.1 scene | 0.63 | 1.12 | 2.55 | 163 (+132) | 17.0 |
| uniform solid | 0.002 | 3.9 | 17.9 | 6 | 4,096 |
| heightmap (stone, dirt, grass) | 1.63 | 3.27 | 11.2 | 6,880 | 2.97 |
| checkerboard | 152 | 147 | 154 | 786,432 | 1.00 |
| random, many states | 71 | 76 | 83 | 330,674 (+50,418) | 1.01 |

- **Phases** (greedy, ms): v0.1 scene masks 0.37, culling 0.22, transposes
  0.04, merging 0.03, emission 0.12; heightmap 0.52 / 0.10 / 0.05 / 0.37 /
  0.83. In the worst cases emission dominates (checkerboard 161 of about
  190 ms with timers on): about 200 ns per quad, growing the four-vertex,
  28-byte-per-vertex output and its outline lines (130 MB for the
  checkerboard). That is the cost v0.2.5's 8-byte packed quads address;
  masks and culling stay under 2 ms in every case.
- **Bytes per mesh:** 48 KiB greedy against 824 KiB unmerged for the v0.1
  scene; 1 KiB against 4 MiB for a uniform solid.
- **Working state:** 198 KB after all cases.
- **v0.1 scene, coplanar neighbouring opaque faces:** 8,792 with equal
  payload, 0 split by orientation, 0 by material alone, 230 with different
  textures. The scene has no rotated blocks side by side, so it doesn't test
  `world/block-orientation`'s expectation.
- Only one reference machine was measured.

### Reference captures
The owner accepted the `greedy` captures (`build-debug/cap-023`), cracks and
`log_columns` flips included, as the reference for later releases.

### Acceptance status (v0.2.3)
| # | Criterion | Status |
|---|---|---|
| 1 | Build + ctest, Debug and Release, Clang, `-Werror`, zero warnings | ✅ (16 tests Debug, 31 s with `-j8`; 15 Release, 6 s) |
| 2 | `per-cell` and `unmerged` identical to v0.2.2; `greedy` within 1/255 on diagonals and F3 outlines; absorbance with every mesher | ✅ for `per-cell`, `unmerged` and absorbance; `greedy` also shows the deferred cracks and the `log_columns` flips (above) |
| 3 | Face-set equivalence, fixed seeds in ctest and a longer run | ✅ (`--long` passes) |
| 4 | Rep-swap invariance | ✅ |
| 5 | Unit tests | ✅ (two vacuous on shipped blocks, noted) |
| 6 | Uniform fast paths | ✅ |
| 7 | Working state; a second thread | ✅ |
| 8 | Append-only | ✅ |
| 9 | `render.mergedQuad` rejected; `quad_*` comparisons | ✅ rejected; comparisons pass within the recorded crack budget |
| 10 | Plays unchanged; F3 shows merged quads | ✅ owner (stripes across the floor, large merged surfaces) |
| 11 | No cracks or sparkles at T-junctions | ✅ owner: not perceptible interactively |

## v0.2.4 (closed 2026-11-27)

### Dispositions (owner, 2026-11-27)
The open items listed at the head of v0.2.4 in `versions.md`, each decided.

| Item | Disposition |
|---|---|
| The owner's review of the Brick and chunk designs | **Done (design):** units rather than feet in engine docs; the chunk or terrain node is the abstraction boundary, the Brick only storage; superclasses are blocks and never obtainable; no chunk-data type, `Chunk` is the actor and owns its Brick. **Code in v0.2.4:** `ChunkData` becomes `Chunk`; raycasting and the emitter set move into it. |
| Mesher layering (entry-agnostic for coarse Bricks) | **Dropped:** palettes hold block states at every level, so the mesher's entry type is always `BlockState`. Meshing at a coarse cell size stays v0.2.9's. |
| T-junction cracks; `log_columns` tile flips | **Tile flips scheduled to v0.2.5**, whose packed quads rewrite that shader path. **Cracks deferred** until they show on GPU hardware (owner, 2026-11-27; first recorded as scheduled to v0.2.5). |
| Merge key and materials | **Deferred** until materials are their own definitions; open in `render/block-textures`, not yet scheduled. The two vacuous merge tests keep printing their notice. |
| Reverse lookup: SIMD scan, 16-bit table slots | **Dropped:** the scalar scan is accepted (16–43 ns per edit), and the table is at most about twice the entries. Revisit only if a profile shows edits. |
| Sub-byte widths (1, 2, 4 bits) | **Scheduled to v0.3**, when real chunks show where palettes sit. |
| Per-cell reads through a virtual call | **Dropped:** no hot path reads per cell any more (the mesher reads the Brick directly, emitters are maintained, the per-cell mesher is only the reference). |
| Discretionary compaction | **Decided:** compaction is never automatic, since neither the Brick nor its owner has the context to schedule it. It runs at a save or a bulk fill, or when a caller asks through an explicit operation that nothing uses yet (`world/brick`). |
| Measurements on a second reference machine | **Dropped:** releases are not validated on several machines. Measurements name the machine they ran on (`engine/reference-hardware`). Every v0.2.x number so far is from a Dell Latitude 7480: Intel Core i7-7600U (2 cores, 4 threads, 2.8–3.9 GHz, 4 MiB L3), 16 GB, Intel HD 620 (Kaby Lake GT2), Debian 13. |
| Profiling call graphs | **Done in v0.2.4:** frame pointers in every build, so `perf record --call-graph fp` works. |

### Choices (built 2026-11-27)
- **`Uid`** (`uid.h`) is the one 128-bit value type, with the aliases
  `Ulid` (minted) and `StateHash` (derived). The spec named the type `Ulid`;
  a state hash isn't a ULID (glossary), so the shared type has a neutral
  name, `Uid` (owner, 2026-11-27: uniqueness matters more than the width). Crockford text is strict: upper case out, either case in, `I`, `L`,
  `O`, `U`, wrong lengths and a first character above `7` rejected.
- **BLAKE3 1.8.8**, its portable C files only, built as a static library
  with every SIMD path compiled out (`deps/hashing`); checked against five
  of its published `derive_key` vectors. Context string
  `"lanterns-reach 2026-11-27 block state v1"`.
- **No value is a designated default** (owner, 2026-11-27, during the
  build): properties are optional (absent, or one of their values; a flag
  is optional with the one value `true`) or mandatory (always written).
  JSON: `"flag"`, a list (optional), or `{"values": [...], "mandatory":
  true}`, with `"initial"` naming each mandatory property's starting value.
  The spec's "first value is the default" and its reordering test are
  replaced: reordering a domain never changes a hash, adding an optional
  property never does, adding a mandatory one always does.
- **The state table** is owned by `BlockRegistry` (`registry.states()`,
  append-only, so a const registry can still intern). Registry type t is
  the table's definition t + 1; air is definition 0 and `StateId{0}`, with a
  built-in ULID (`01M8F3N35FMTBBXQ1NFX22HGFS`). A row holds the hash, the
  digest term, the definition, the dense index, the rotation, the
  visibility class and six appearance ids; property values are decoded
  from the dense index. Every shipped state (42) is interned at load.
- **The dense index** is orientation slot (canonical rotations ascending)
  then properties in name order, mixed radix; `withOrientation`, `with` and
  `without` are lookups in it, interning only a state never seen.
- **`H(s)`** is stored per row (`digestTerm`); the stand-in
  `digestStateHash` is gone. The Brick's `fullDigest` takes the term as a
  function from its owner, and its reverse lookup hashes `lookupKey`
  (the `StateId` itself).
- **Callers:** `BlockState` is gone. `registry.state(type, rotation)`
  gives a `StateId`; reads go through the table (`type`, `orientation`,
  `definition`, `appearance`, `visibility`). `afterCommit` and
  `targetingOverlay` gained a `StateTable&` parameter (they had no
  registry). Air checks compare with `kAirState`.
- **`Chunk`** holds `const StateTable&`, its id, its emitter set (moved from
  `ChunkWorld`) and raycasting; `meshInto` uses the chunk's own id.
- **Test states past the registry** are states of synthetic definitions in
  the shared table (one mandatory property of 2¹⁰ values each), interned
  on first sight, so the representation tests' 2¹⁹ distinct states are real
  table rows; the lazy interning path carries them.
- **The minting tool** is `tools/mint_ulid.py`; every shipped definition
  and negative fixture got its ULID from it. `--add` inserts the field
  after the opening brace.
- **Frame pointers** (`-fno-omit-frame-pointer -mno-omit-leaf-frame-pointer`)
  in every target. `perf record --call-graph fp` needs
  `kernel.perf_event_paranoid` at 1 or below on this kernel (at 2 it refuses
  even user-only call chains); the owner set it to 1, and `BUILD.md` says
  how.

### Tests
- **Identifiers** (`tests_identity.cpp`): Crockford text at 0, the maximum,
  pinned values and 2,000 random ones, lower case, every rejection; BLAKE3's
  vectors at lengths 0, 1, 1023, 1024, 1025.
- **States** (`tests_states.cpp`): air; canonical texts pinned exactly
  (`<ULID>[color=red,orientation=+y+x,stage=b]`) and two hashes pinned;
  evolution (an added optional property keeps all 48 fixture hashes, an
  added mandatory one keeps none, reordered domains and another initial
  value keep all); orientation texts for all 11 symmetries (equal exactly
  for equal cosets, the identity writes nothing, each parses back); round
  trips of every shipped and fixture state through intern, hash, text,
  dense index and named values; no two hashes equal; 13 malformed texts
  rejected; lazy interning; fatal checks (duplicate ULID, over 2¹⁰ states,
  a value outside its domain, `without` on a mandatory property); pinned
  digests (v0.1 scene 1243621874014904966, uniform stone
  1879917277027827065); and nothing interns after load (scene, three
  meshers, emitters, a raycast, every tool's plan).
- **Loader** (`ctest`): missing, malformed, duplicate and air's ULID, a
  reserved property name, a one-value mandatory domain, a mandatory
  property without an initial value, 1,032 states; the minting tool.
- The v0.2.2 and v0.2.3 equivalence and meshing tests pass with `StateId`
  palette entries; `--long` passes.

### Measurements (Dell Latitude 7480, Release; `sandbox_tests --time-states`)
- **Interning a new state:** about 520 ns (BLAKE3 over a 26–60 byte text,
  the row, the maps); **an existing one:** about 12 ns.
- **Loading the 16 shipped definitions with textures and interning their
  42 states:** 0.9 ms.
- **The state table:** about 168 bytes per state (row, hash map, dense
  index), so 2¹⁹ states would take about 84 MB.
- **States per definition:** furnace 24, log 3, every other block 1.
- **Interning after load:** none (a test counts it).

### Acceptance status (v0.2.4)
| # | Criterion | Status |
|---|---|---|
| 1 | Build + ctest, Debug and Release, Clang, `-Werror`, zero warnings, frame pointers | ✅ (25 tests Debug, 32 s with `-j8`; 24 Release, 5 s) |
| 2 | Every v0.2.3 capture identical; `quad_*` within budget; absorbance | ✅ (65 runs; only the live F1/F7 text differs) |
| 3 | Identifier and BLAKE3 tests | ✅ |
| 4 | State-hash tests | ✅ (with the owner's optional/mandatory rule in place of first-value defaults) |
| 5 | Round trips | ✅ |
| 6 | Loader rejections | ✅ (8 fixtures) |
| 7 | Pinned digests; equivalence tests with `StateId` | ✅ |
| 8 | The minting tool | ✅ |
| 9 | `ChunkData` and `BlockState` gone; raycast and emitters are `Chunk`'s | ✅ |
| 10 | The v0.1 world plays unchanged | ✅ owner (interactive use) |

## v0.2.5 (closed 2026-11-27)
Built in steps, each committed with its own checks (owner, 2026-11-27):
**a** packed quads and vertex pulling with no visible change; **b** the
fragment's cell from its quad (`log_columns`); **c** inner-corner bits;
**d** constrained translucent merging; **e** the cutout class and grate.

### v0.2.5a: packed quads, pulled (built 2026-11-27)
#### Choices
- **`packed_quad.h`** defines the bits (`quad::Quad`, `pack`, `unpack`, the
  face axes and `kRightAlongBit`); `shaders/quad.glsl` mirrors it. Side bits
  are in the face frame, −R, +R, −U, +U (connectedTile's frame-bit order);
  corner bits (−R−U), (+R−U), (−R+U), (+R+U). Appearance ids past 2²³ − 1
  are fatal in the state table.
- **Buffer device addresses**, not descriptor sets: each draw pushes the
  address of its quads and of the appearance table, so a mesh replaced at
  any time needs no descriptor allocated or freed. `bufferDeviceAddress`
  (Vulkan 1.2 core) is now required; lavapipe has it and so does the HD 620.
- **Push constants stay within 128 bytes:** the translucency passes'
  frame-wide constants (light direction, sun, near/far, light count, the
  frames switch, the MBOIT bias and overestimation) moved to a per-frame
  uniform buffer beside the frame's lights (set 1, binding 1), and the
  absorbance pass now binds that set too. Its push block is the matrix, the
  mesh offset, the mesh origin's cell and the two addresses (112 bytes).
- **The appearance table** is `uvec4` per id (layer, material, texture
  info, unused): 16 bytes, uploaded whole when the state table has more
  payloads than were uploaded. The shipped blocks have 87 (largest id 86;
  1,392 bytes).
- **One static index buffer** (0 1 2 0 2 3 per quad), grown by doubling to
  the largest mesh drawn; retired buffers stay alive with the meshes that
  use them.
- **Translucent faces** carry their appearance id (the state's, so no CPU
  tile resolution) and, when framed (a connected set on an absorbing block,
  `framedFace`), their frame bits as side bits. The fragment shader picks
  the connected tile from the side bits at the fragment's cell (clamped to
  the quad) and random or matched tiles from the cell plus the mesh origin,
  so translucent faces now need the origin cell too. Opaque random and
  matched tiles still hash the unclamped `floor(pos − n/2)` cell, as in
  v0.2.4; step b changes that.
- **Ghosts** keep `MeshVertex` (moved to `block_mesh.h`) and get their own
  vertex shader, `ghost.vert`, and two pipelines sharing the translucency
  fragment shaders.
- **F3 outlines** come from a pulled line pipeline (`quad_lines.vert`, 8
  vertices per quad) over both quad arrays; `WorldMesh::edgeLines` is gone.
- **The bitmask mesher's API** lost its `ChunkId` (positions are
  chunk-local and translucent tiles are no longer resolved on the CPU).

#### Results
- `ctest` passes, Debug (25) and Release (24), zero warnings.
- **Captures** (`cap-025a`, greedy): all 65 runs pass, and every capture is
  pixel-identical to `cap-024` except the five with live F1/F7 text
  (hotbar, lighting, lit, overlays, resize), whose differences all lie in
  the text panels.
  With `unmerged` (`cap-025a-unmerged`) and `per-cell`
  (`cap-025a-percell`), 59 runs each (the `quad_*` pairs run only with the
  default mesher) pass and match `cap-023-unmerged` and `cap-023-percell`
  (which v0.2.4 left unchanged) with the same five exceptions.
  `--check-absorbance` passes with all three meshers, as do the
  order-invariance comparisons.
- **Tests:** the pack round trip at every field's extremes and each field's
  bit position; `R` along the bit axis as `variants.glsl` has it; the unit
  face decomposition now includes each unit face's frame bits, so the
  equivalence tests compare frames as well as payloads.

#### Measurements (Dell Latitude 7480, Release; `sandbox_tests --time-meshers`)
| Case | greedy ms (v0.2.3) | greedy KiB | same quads in v0.2.4's layout, KiB |
|---|---|---|---|
| v0.1 scene | 0.56 (0.63) | 2.3 | 76 |
| uniform solid | 0.002 (0.002) | 0.05 | 1.5 |
| heightmap | 0.66 (1.63) | 54 | 1,774 |
| checkerboard | 10.8 (152) | 6,144 | 202,752 |
| random, many states | 9.0 (71) | 2,977 | 98,250 |

The v0.2.4 layout cost 264 bytes per quad (4 vertices of 36 bytes, 6
indices, an 8-point outline); a packed quad is 8, so every mesh is 1/33 of
its v0.2.4 size. Emission no longer dominates: the checkerboard's greedy
mesh fell from 152 ms to 11.

- **On the HD 620** (owner, 2026-11-27): the v0.1 world draws and meshes,
  F3 included, through edits and block placement.
- **GPU time, `perf-1080p` on the HD 620** (`--gpu-report`, mean over 1,377
  frames; the `v0.2.4` tag built in a worktree against `b3f61e0`, two
  alternating runs each, on the owner's display with no input; a third
  pair, disturbed by mouse movement, was discarded):

  | Pass | v0.2.4 ms | v0.2.5a ms |
  |---|---|---|
  | gbuffer | 3.16, 3.12 | 3.16, 3.16 |
  | lighting | 4.70, 4.60 | 4.69, 4.60 |
  | absorbance | 0.45, 0.46 | 0.47, 0.48 |
  | translucent | 0.39, 0.38 | 0.46, 0.46 |
  | present | 2.55, 2.53 | 2.53, 2.50 |
  | total | 11.33, 11.16 | 11.37, 11.27 |

  Vertex pulling costs nothing measurable in the G-buffer pass (295 quads
  for the v0.1 scene). The translucent pass is 0.07–0.08 ms slower (about
  20%), and absorbance about 0.02 ms. Both now unpack the quad and choose
  the tile per fragment, and they read their frame constants from a
  uniform buffer rather than push constants. Total frame time is within
  0.1 ms.

### v0.2.5b: the fragment's cell from its quad (tried, reverted)
- **Tried:** the G-buffer fragment shader took the cell a random or matched
  tile hashes from the quad (its corner plus the floor of the position
  within it, clamped to the quad) rather than `floor(pos − n/2)`.
- **Result:** the meshers agreed less. Greedy against per-cell in
  `log_columns` went from 217 pixels over 1/255 to 270, and the `quad_*`
  variant-view pair from 5 to 465, failing its budget. With the clamp, every
  1×1 face keeps its own tile on each cell edge (the rasterizer decides which
  face owns a pixel there), while a merged quad's interior edges still go
  by `floor`, so the two meshers break ties differently. Nudging the sample
  point by a fraction of a pixel in each of four screen directions changed
  nothing measurable; rasterizer tie-breaking is up to the driver anyway.
- **What the `log_columns` pixels are:** none is on the logs. They lie on
  the grass floor (its far edges and short diagonal runs) and along the
  glass boxes. In 180 of the 217 the greedy colour is the per-cell image's
  colour at a neighbouring pixel: texel-seam rounding. A position
  interpolated across a quad up to 64 cells wide rounds differently from one
  across a single cell, and where a seam runs nearly through pixel centres
  a run of pixels lands one texel over. The rest are isolated, consistent
  with cell-edge ties and silhouette pixels (not confirmed one by one).
  v0.2.3's "tile flips" (merged quads picking a neighbour's bark tile) is
  withdrawn, and the count is 217 (v0.2.3 recorded 216).
- **Disposition (owner, 2026-11-27):** reverted; opaque faces hash
  `floor(pos − n/2)` as in v0.2.4 (translucent faces keep the clamp, which
  frames need). The `log_columns` pixels are sub-pixel merge artifacts like
  the T-junction pinholes: not visible on the HD 620, not pursued.

### Capture comparison by visible difference (owner, 2026-11-27)
Pixel identity stays what a regression shows first, but the gate for
captures is now **visible difference**, so sub-pixel artifacts stop costing
investigation (step b was one).
- **`imgdiff.py --tolerant R`** excuses a pixel over `--max` (default 1)
  when its colour is within `--max` of a pixel of the other image at most R
  pixels away, checked both ways. A seam or edge moved by a pixel shows a
  colour already there nearby; a wrong tile or tint, a missing face, or
  sky through a crack doesn't. What's left is grouped into 8-connected
  clusters, and **`--cluster N`** fails on any of N pixels or more.
  **`--mask`** ignores a rectangle.
- **The gate is `--tolerant 1 --cluster 4`.** The `quad_*` pairs use it in
  place of `--max 0/1 --allow 16`. On the v0.2.5a captures they leave 3 and
  5 single pixels (the pinholes). The order-invariance comparisons (1/255)
  and the variant runs (exact, for determinism) are unchanged, as is the
  OIT moment bias (owner).
- **`tools/compare_captures.sh REF NEW`** compares a run with a reference
  capture by capture (`identical`, `invisible`, `VISIBLE`, with exact
  counts), masking the F1 panel (lit, lighting, overlays, resize) and the
  F7 panel (hotbar). `cap-024` against `cap-025a`: all identical once
  masked. `cap-025a` against step b's captures: 5 visible (`log_columns`,
  the four `quad_*`, with clusters of up to 18 pixels in 1-pixel rows), so
  the gate would have caught step b.
- **Self-test** (`ctest imgdiff_visible`): on synthetic images a seam moved
  by a pixel and isolated pinholes pass; a wrong 8×8 block, a 40-pixel
  crack line and a tint 8/255 off fail; a mask hides the block.
- **ꟻLIP** (a perceptual metric) is not adopted yet (owner: premature);
  open to it later.
- **"Pixel-checked" replaces "pixel-identical"** in the shared rules and
  v0.2.5's criteria 2 and 3 (`versions.md`, glossary): identical captures
  are still reported, and any `invisible` difference is listed, not
  investigated. Closed releases keep their wording.
- **Image-reproduction criteria by cost and benefit** (owner, 2026-11-27;
  `versions.md`, shared rules): only the criteria asking for near
  pixel-for-pixel reproduction of a scene (pixel-checked captures, and
  comparisons between captures of one view). A failure there is resolved by
  a fix or by an accepted disposition, and doesn't by itself call for a fix;
  imperceptible or barely perceptible differences are weighed against what
  fixing them costs. Every other criterion is a gate as stated.

### v0.2.5c: inner corners of glass frames (built 2026-11-27)
#### Choices
- **Corner bits** are computed beside the frame bits, by the per-cell rule
  (`frameBitsAt`) and the bitmask mesher (`frameBitsFromMasks`) alike: bit
  k of (−R−U), (+R−U), (−R+U), (+R+U) is set when both of the face's edges at
  that corner continue the surface and the diagonal in-plane neighbour
  doesn't. Only framed faces (connected, absorbing, showing the surface
  layer) have them.
- **The square** is drawn in the fragment shader (`translucent_surface.glsl`)
  in the corner's quadrant of the quad's corner cell: its coverage is the
  lesser of the two one-edge tiles' coverage at that texel (exactly the
  overlap of the two bands, whatever their width), its colour the fully
  framed tile's, and it replaces the face's own tile where it covers more.
  The 16 edge tiles stay. The extra samples use derivatives taken before
  the branch (`blockFaceGrad`), since derivatives are undefined in
  non-uniform control flow.
- **A new scenario, `glass_corners`**, shows the case on a stone floor: an
  L, a 3×3 ring and a 5×5 slab with a hole and a notch. No existing capture
  has an inner corner: every tint region in the v0.1 scene is a straight
  run.

#### Results
- `ctest` passes, Debug (26), zero warnings. A new test (`testInnerCorners`):
  an L carries one corner bit, at its inside corner; a ring carries one at
  each corner cell, pointing at the hole, and none at its edge cells; glass
  under stone has none; all three meshers give the same unit faces,
  corners included.
- `ctest` Release (25) passes too.
- **Captures:** `cap-025c` (greedy, 65 runs, before `glass_corners` was
  added), `cap-025c-unmerged` and `cap-025c-percell` (60 runs each, with
  it) all pass, and every capture they share with `cap-025a` is identical. `glass_corners` against the same scene built
  without step c: 8 clusters of 12–14 pixels differ (up to 74/255), one per
  expected corner (1 in the L, 4 in the ring, 3 around the slab's hole; the
  hole's fourth corner cell is in the notch), each a square of the frame's
  grey filling the gap where two bands met. Its `per-cell` and `unmerged`
  captures are pixel-checked against it (no cluster).

- **Owner, 2026-11-27:** `glass_corners` checked on the HD 620; the corners
  look right.

### v0.2.5d: translucent faces merge (built 2026-11-27)
#### Choices
- **`mergeTranslucent`** (bitmask mesher, `greedy` only) runs the opaque
  merge's shape per translucent group, direction and slice, on the group's
  face planes (±x transposed as for opaque faces). The key is the
  appearance id plus the surface-layer flag, which only framed faces carry.
  With the side constraint, a run grows along the bits only while every
  cell's −U and +U frame edges match the first cell's, and a row is added
  only if its cells' +U edges agree and its end cells' R-side edges match
  the quad's. The quad's side bits come from its first cell (low bit side
  and −U), its last column (high bit side) and its top row (+U); its corner
  bits from its four corner cells. Interior edges always continue (one
  group, all showing the surface or none), so they need no check.
- **`unmerged`** keeps one quad per face in the per-cell rule's order, so its
  translucent quads are still byte-identical to the reference's; greedy's
  translucent quads are compared as unit faces (frames and corners
  included), and their order is now by group, direction and slice.
- **A measurement hook**, `setTranslucentSideConstraint(false)`, merges by
  key alone so `--time-meshers` can count what the constraint costs.
- **A new measurement case, "glass lake":** the heightmap with tinted glass
  (water's stand-in) filling it to z = 26, a large flat surface with a
  jagged shore.

#### Results
- `ctest` passes, Debug (26) and Release (25), zero warnings. Tests: a slab
  merges to six quads, each with all four sides framed; an L and a holed
  square merge to fewer than half as many quads as faces and match the
  per-cell frames and corners; an interface between two tints is framed
  once (the lower type id's face); glass on stone gives one 6×6 bottom quad,
  unframed. The random equivalence cases now cover merged translucent faces.
- **Captures** (`cap-025d`, greedy, 66 runs with `glass_corners`): all pass;
  `--check-absorbance` and the order-invariance comparisons pass. Against
  `cap-025c` every capture pixel-checks except the two with F3 outlines
  (overlays, resize), whose outlines now show the merged translucent quads,
  as expected. The rest are `invisible`: single pixels, at most 7 per
  capture and up to 94/255, at T-junctions of the merged glass (the specks
  the spec anticipated; recorded, not pursued). Against `cap-025c-percell`
  the translucent surfaces pixel-check too (at most 13 single pixels per
  capture); the only other visible differences are the F3 outlines and one
  13-pixel row in `floor_far` that greedy and per-cell already differed by
  in step c (opaque).
- `compare_captures.sh` masks a larger F1 panel (460×300): its width follows
  its text, which differs between meshers ("world mesh: N faces").

#### Measurements (Dell Latitude 7480, Release; `sandbox_tests --time-meshers`)
| Case | translucent quads: unmerged | merged by key alone | with the side constraint | greedy ms (v0.2.5a) |
|---|---|---|---|---|
| v0.1 scene | 132 | 74 | 74 (+0%) | 0.77 (0.56) |
| glass lake | 9,296 | 4,087 | 4,297 (+5.1%) | 1.42 (new) |
| random, many states | 50,418 | 49,861 | 49,862 (+0%) | 12.3 (9.0) |

The constraint costs 5% more quads on the lake's jagged shore and nothing
elsewhere. Merging translucent faces costs mesh time: about 0.2 ms more for
the v0.1 scene (culling and merging the group planes), 3 ms more for the
random case, where almost nothing merges.

- **Owner, 2026-11-27 (display checks 9, part, and 10):** merged glass
  looks right on the HD 620; no off-tint specks close up, at grazing angles
  or at distance.

### v0.2.5e: the cutout class and a grate (built 2026-11-27)
#### Choices
- **`"cutout": true`** in a definition (excludes `translucency`; a new
  negative fixture, `cutout_translucent`) gives its states the visibility
  class `Cutout`. `StateTable::occludes` (opaque only) is what hides a
  neighbour's face now, so neither meshing rule has to list the classes
  that don't.
- **A third mesh array, `WorldMesh::cutoutQuads`** (the spec has opaque and
  cutout in one array). Cutout faces are drawn by a second G-buffer draw
  whose fragment shader alpha-tests (`gbuffer_cutout.frag`, the opaque
  shader with `GBUFFER_CUTOUT` defined; both include `gbuffer_body.glsl`),
  so the opaque draw has no `discard` and keeps early depth testing.
  Back faces are culled, as for opaque faces.
- **The bitmask mesher** gives each cutout type present a group slot, like
  a translucent group (marked cutout), and meshes it with the opaque
  machinery: faces C & ~(O | C) shifted, merged by appearance id
  (`solidFaces`, now shared with the opaque faces). Cutout slots are skipped
  by the translucent passes, and count as opaque for glass frames (no
  surface layer against a cutout cell), as in the per-cell rule. A uniform
  cutout chunk takes the opaque uniform path into the cutout array.
- **The grate** (`assets/blocks/grate.json`, ULID minted): an iron lattice
  from the texture generator's new `grate` recipe (bars two texels wide at
  the edges and through the middle, holes alpha 0), appended last so every
  other texture's seed is unchanged; metallic, roughness 0.45. It sorts
  between grass and gravel, so the block types after it (gravel to
  stone_brick) moved up by one: their material ids too, which is why the
  `material` capture changed (below).
- **Cutout tests use a fixture registry** (`tests/blocks_cutout/`: one
  opaque block, one glass, two cutout types), since only one cutout type
  ships. `unitFaces` takes the registry's state table.

#### Results
- `ctest` passes, Debug (27) and Release (26), zero warnings. Tests: a
  cutout cell against each class on all six sides (air, opaque, glass, its
  own type, another cutout type): its face is hidden by an opaque neighbour
  and its own type only, the neighbour's face toward it is kept except
  between two of one type, and cutout faces land in the cutout array; a row
  of eight merges to six quads; two types side by side keep the faces
  between them and don't merge; a uniform cutout chunk is six 64×64 quads,
  as its palette form is with every mesher; glass against a grate keeps an
  unframed face. Every case agrees across the three meshers.
- **Captures** (`cap-025e`, greedy, 67 runs with `cutout`): all pass with
  zero validation errors. Against `cap-025d` every capture pixel-checks
  except `material`, the material-id view, whose colours changed for the
  blocks that moved up (a sound change: ids are indices, not identity).
  `cutout`'s `per-cell` and `unmerged` captures pixel-check against its
  greedy one (5 single pixels).
- **Appearance table:** 91 payloads (largest id 90), 1,456 bytes.
- **Mesh time:** the v0.1 scene's greedy mesh measured 0.86–0.94 ms in
  three runs (0.77 in step d); not investigated.

- **Owner, 2026-11-27 (display check 9, part):** the grate's holes show
  what is behind it. Two-sided cutout and cutout with tint are deferred to
  foliage (open in `render/transparency`).

### Shader unpacking against the C++ (acceptance 5's readback)
- **`sandbox --check-quads`** creates the device, runs `quad.glsl` in a
  compute shader (`quad_check.comp`) over 1,288 quads (every field at its
  extremes: cells 0 and 63, extents 1 and 64, every direction, side and
  corner bits, appearance ids 0, 1 and 2²³ − 1; then 1,000 seeded random
  words), reads back each quad's fields and four corners, and compares them
  with `quad::unpack` and with the unit cube's corners scaled along the
  face's axes (the v0.2.4 vertices). It draws no frame. The spec's
  "2²⁴ − 1" was a slip for the 23-bit maximum.
- **Result:** PASS on lavapipe, 0 of 1,288 differ. With the corner bits'
  shift deliberately off by one in `quad.glsl`, it fails (1,141 differ), so
  the comparison bites. `headless_check.sh` runs it (68 runs, all pass;
  every capture identical to `cap-025e`).

### GPU time at close (HD 620, `perf-1080p`, `--gpu-report`, 1,377 frames)
The `v0.2.4` tag against `bac9c12`, two alternating runs each, on the
owner's display with no input:

| Pass | v0.2.4 ms | v0.2.5 ms |
|---|---|---|
| gbuffer | 3.22, 3.16 | 3.16, 3.18 |
| lighting | 4.62, 4.56 | 4.56, 4.57 |
| absorbance | 0.48, 0.44 | 0.47, 0.49 |
| translucent | 0.39, 0.39 | 0.45, 0.45 |
| present | 2.61, 2.60 | 2.60, 2.61 |
| total | 11.38, 11.20 | 11.29, 11.37 |

As at step a: the G-buffer pass is unchanged, the translucent pass about
0.07 ms slower (it now chooses tiles per fragment and samples the corner
tiles; merging its quads, 132 to 74, didn't change that), and the frame
within 0.1 ms.

### Acceptance status (v0.2.5)
| # | Criterion | Status |
|---|---|---|
| 1 | Build + ctest, Debug and Release, Clang, `-Werror`, zero warnings | ✅ (27 tests Debug; 26 Release) |
| 2 | Captures pixel-checked with every mesher; glass inner corners the visible change; absorbance; order invariance | ✅ (68 runs; differences listed under steps a–e: inner corners, merged glass's single-pixel specks, F3 outlines, the material view's shifted ids) |
| 3 | `quad_*` pairs pixel-checked; `log_columns` reported | ✅ (cell-from-quad tried and reverted; 217 pixels of texel-seam rounding) |
| 4 | Face-set equivalence and rep-swap tests on packed quads, merged translucent faces, frames and corners | ✅ |
| 5 | Pack round trip at every field's extremes; shader unpacking against the C++ | ✅ (`--check-quads`, 1,288 quads) |
| 6 | Translucent merging tests | ✅ |
| 7 | Cutout tests; `cutout` scenario, zero validation errors | ✅ (a fixture registry with two cutout types) |
| 8 | Every `--time-meshers` mesh at most a tenth of its v0.2.4 bytes | ✅ (1/33) |
| 9 | The v0.1 world plays; merged glass in F3, closed inner corners; the grate's holes | ✅ owner |
| 10 | No visible off-tint specks at translucent T-junctions | ✅ owner |

## v0.2.6 (closed 2026-11-27)
Built in steps (versions.md): **a** timeline semaphore and deferred
release; **b** staging into device-local memory; **c** the pool and the
record list; **d** the soak test.

### v0.2.6a: the timeline semaphore and deferred release (built 2026-11-27)
#### Choices
- **One timeline semaphore** (`Renderer::timeline_`, Vulkan 1.2's
  `timelineSemaphore`, now required) numbers submissions: frame N signals
  N, beside the swapchain's binary semaphores, which stay for acquire and
  present. The per-frame fences are gone; a frame slot waits for the value
  its last submission signalled, which also covers its readbacks.
- **`ReleaseQueue<T>`** (`release_queue.h`, CPU only): retired items carry
  the value of the last submission that could read them (a replaced mesh:
  the last submitted value), and are freed when the counter, read once a
  frame, reaches it. The frame-number bookkeeping (`retiredMeshes_`) is gone.
- **Built-in checks in every build:** a submission's value is the previous
  plus one; values are retired in order; the completed value never goes
  backwards or past the last submission; a timeline wait has a 2 s timeout
  (a placeholder) and is fatal past it, reporting the awaited, completed and
  submitted values. **`VMA_ASSERT` is the engine's fatal check**
  (`thirdparty_impl.cpp`), so VMA's own checks, leak checks at shutdown
  included, run in Release too; `VMA_HEAVY_ASSERT` stays off. None fired.
- **`--inject-fault NAME`** (tests only): makes the mistake a check guards
  against; `timeline-wait` waits for a value never signalled.
  `headless_check.sh` expects the fatal report.
- **The one-shot uploads** (`VkContext::submitOnce`, textures at startup)
  and `--check-quads` keep their own fence: they wait once, outside frames.

#### Results
- `ctest` passes, Debug (27) and Release (26), zero warnings. Tests: the
  release queue frees nothing before its value and everything at it, in
  order; each of its checks fires.
- **Captures:** greedy (69 runs), unmerged and per-cell (63 each) all pass,
  synchronisation validation included, and every capture is identical to
  v0.2.5's for the same mesher (`cap-025`, and `cap-025-unmerged` and
  `cap-025-percell`, made from the `v0.2.5` tag in a worktree). The timeline
  fault check fires in 2.5 s.
- `perf-1080p` on the HD 620: pending, with step b's (owner's display).

### v0.2.6b: staging into device-local memory (built 2026-11-27)
#### Choices
- **`StagingPool`** (`staging.h`, CPU only; memory from a callback, so tests
  use plain memory): blocks of 64 KB, 16 at startup, more between frames
  when producers fell short or fewer than 8 are free, up to a cap of 256
  (16 MB); a mutex-guarded free stack; one state byte per block (free,
  filling, handed, in flight) checked on every transition in every build,
  with running counts per state that a spot check recounts at most once a
  second. The renderer's blocks are host-visible, sequential-write, mapped
  VMA buffers (`HostAccess::SequentialWrite`), flushed by the frame thread
  before their copy.
- **`stageMesh`** (the producer, today the main thread): takes all the
  blocks a mesh needs or none (a shortage records how many were missing,
  for the frame thread to grow toward; a mesh over the whole cap is fatal),
  writes the opaque, translucent and cutout quads one after another, and
  pushes a `MeshDescriptor` (render item, version, chain, counts, origin)
  to the `DescriptorQueue`. `Renderer::submitMesh` replaces `setWorldMesh`;
  the app keeps a mesh it couldn't stage and offers it again next frame,
  with a version per build.
- **The frame thread** (`installMeshes`, after a successful acquire): gives
  back completed and superseded blocks, grows the pool, spot-checks it,
  swaps out the descriptors with `try_lock`, keeps the newest, retires the
  installed mesh by timeline value, makes the new mesh's device-local
  buffers (`DeviceBuffer`, one per array in this step), and records the
  copies first in the frame's command buffer, one region per block share
  of an array, then a barrier from copies to vertex-shader storage reads.
  The chains go on a second release queue with the frame's value.
- **Built-in checks** added: block transitions; a mesh over the cap; a
  descriptor not newer than the installed mesh
  (`invariant/concurrency/mesh-never-older`); an array's quad count against
  its buffer's size; a copy past its chain; the spot check's recount.
- **The appearance table and the quad index buffer** stay host-visible:
  they change rarely and aren't meshes; step c leaves them as they are.
- **A memory report at startup:** every heap and memory type, and the types
  staging and meshes landed in. On lavapipe there is one type
  (device-local, host-visible, coherent, cached), so both share it.

#### Results
- `ctest` passes, Debug (27) and Release (26), zero warnings. Tests
  (`tests_staging.cpp`): a block through every state with its counts;
  seven illegal transitions, a mesh over the cap and a corrupted count are
  fatal; a shortage takes nothing and reports its shortfall; a mesh staged
  across two blocks has every quad where its copy regions read it.
- **Captures:** greedy (69 runs), unmerged and per-cell (63 each) pass with
  synchronisation validation on, and every capture is identical to
  v0.2.5's for its mesher.
- **On the HD 620** (`perf-1080p`, `--gpu-report`, 1,377 frames, the
  `v0.2.5` tag against `bee48e8`, alternating, on the owner's display with
  no input): no change, as expected on one memory.

  | Pass | v0.2.5 ms | v0.2.6b ms |
  |---|---|---|
  | gbuffer | 3.17, 3.16 | 3.17, 3.16 |
  | lighting | 4.53, 4.47 | 4.47, 4.44 |
  | absorbance | 0.52, 0.48 | 0.50, 0.48 |
  | translucent | 0.45, 0.45 | 0.46, 0.45 |
  | total | 11.30, 11.23 | 11.23, 11.18 |

  **Its memory:** one heap (7,942 MiB of system RAM, device-local) and six
  types, three of them repeated: device-local; device-local, host-visible
  and coherent; and that plus host-cached. VMA put staging in type 1
  (host-visible, coherent, uncached: write-combined, as asked) and meshes
  in type 0 (device-local only).

### v0.2.6c: the pool and the record list (built 2026-11-27)
#### Choices
- **`MeshPool`** (`mesh_pool.h`, its own library so the tests link it):
  pool buffers of 64 MB (a placeholder), created on demand up to 8, each
  with a VMA virtual block (TLSF); ranges aligned to 16 bytes. A range is a
  handle (slot, generation): freeing bumps the slot's generation, so a
  double free or any use of a freed range is fatal in every build, and
  every allocation is checked to lie inside its buffer. VMA's virtual
  blocks need no device, so the bookkeeping is unit-tested; the tests link
  the VMA implementation and the Vulkan loader, but create no instance.
- **A render item's mesh is one range,** its opaque, translucent and cutout
  quads one after another, as its staging chain already was: an upload is
  one copy region per block, a move one region. Per-array device buffers
  (step b) are gone.
- **The render table** (`items_`, by render item: range, counts, origin,
  version, the value whose submission recorded its upload) and **the
  record list**, rebuilt every frame: drawable items with their arrays'
  addresses, drawn by a CPU loop, one draw per item and array, in every
  pass that drew the one mesh before. Its GPU form (40-byte entries, one
  host-visible buffer per frame in flight) is written every frame for
  v0.2.16's culling to read, after a check that the frame's slot has
  completed (`invariant/concurrency/record-buffer-not-shared`).
- **Waiting and the budget:** staged descriptors join a waiting list (per
  item the newest wins); a frame installs them oldest first within a
  4 MB copy budget (a placeholder), and one larger than the whole budget
  goes alone, first in its frame (so the largest chunk meshes, about 6 MB,
  upload at all). A descriptor the pool has no room for also waits. The
  budget is a built-in check.
- **The move primitive:** `requestMove(item)` copies a live range to a new
  one on the GPU within the budget, points the next record at it and frees
  the old by the frame's value. Nothing calls it but tests: a scenario
  field, `render.moveEvery`, moves the world's mesh every n frames, and
  `move_walls` moves it every frame and must equal `walls` exactly.
- **Replaced index and appearance buffers** are freed by timeline value
  (a third release queue), no longer by holding them in each mesh.
- **The health metric and the memory budget in F1:** ranges, buffers,
  occupancy and contiguity (largest free range over free space), refreshed
  once a second; `VK_EXT_memory_budget` is enabled where present and the
  device-local heaps' usage and budget are shown and printed at startup.
- **Spot checks, at most once a second:** staging's counts, the pool's live
  bytes against VMA's, and every record's range alive and uploaded.
- `compare_captures.sh` masks a taller F1 panel (480×360), which has two
  more lines now.

#### Results
- `ctest` passes, Debug (27) and Release (26), zero warnings. Tests
  (`tests_mesh_pool.cpp`): allocation and free, buffers created on
  demand, a second buffer when one is full, waiting at the cap, a freed
  slot reused with a new generation, the health metric on a full pool, on
  every other range freed (contiguity 0.25) and on an empty one; a double
  free, a stale handle, a range larger than a buffer, an invalid handle and
  a corrupted live count are fatal.
- **Captures:** greedy (71 runs), unmerged and per-cell (65 each) pass with
  synchronisation validation on; every capture is identical to v0.2.5's
  for its mesher once the F1 panel is masked, and `move_walls` (a move
  every frame) is identical to `walls` with every mesher.
- On lavapipe the pool buffers share the one memory type; the budget is
  15,884 MiB.

### v0.2.6d: the soak (built 2026-11-27)
#### Choices
- **`render.soak`** (`soak.h`): n render items besides the world's, copies
  of its mesh on a grid of chunks around it, each a seeded fraction (1/16
  to 1) of its quads repeated 2^k times (k up to 6; repeats draw the same
  faces again, hidden by the depth test), so sizes run from about a hundred
  quads to 64 times the world's; on average c items a frame get a new size
  and version, or (one in four) are retired as an empty mesh or revived.
  Churn is per frame, not per second as the spec had it, so runs are
  deterministic on any machine. `poolBufferKiB` shrinks the pool buffers
  so the soak fills them (the world's mesh is 2.3 KB; at the default 64 MiB
  the pool stays under 2% full). With `compact`, eight items a frame are
  moved round-robin while the worst buffer's contiguity is below `floor`.
- **The health metric is judged per buffer:** a range must fit in one
  buffer, so the worst buffer's contiguity (its largest free range over its
  free space) is what fragmentation costs; the overall figure also falls
  when free space is merely split between buffers. Reported beside it:
  **allocations refused for fragmentation alone** (the free bytes were in
  one buffer, not in one range), which is what fragmentation actually cost.
  The soak's verdict is on the hard criteria (no allocation in steady
  state, no mesh the budget had room for held back); the metric against its
  floor is reported, as the criterion asks.
- **The allocation counter** (`alloc_count.h`): the sandbox replaces the
  global `operator new` and counts allocations made inside scopes on the
  mesh path (staging a mesh, installing, building the record list, the
  submit-time releases). Recording copy commands is not counted: lavapipe
  allocates inside `vkCmdCopyBuffer`. Growth (a new pool buffer, more
  staging blocks) is counted apart, as growth events. Getting to zero took:
  the release queue as a vector used as a queue (a `deque` allocates as it
  pops); recycled chain vectors, each reserved for the longest chain; and
  reserving the per-frame vectors, the pool's slots and the spare chains
  up front (4,096 each, placeholders).
- **Faults for the remaining checks** (`--inject-fault`):
  `upload-over-budget` (the budget shrunk to 1 KiB and not honoured, in the
  soak), `older-descriptor` (the world's mesh resubmitted as version 1, with
  the outdated filter off), `dead-record` (a drawn range freed under its
  record); with `timeline-wait`, all four run in `headless_check.sh`.
- **The placement A/B:** `render.poolMemory` `host` puts the pool buffers
  in host-visible memory instead; `soak-1080p.json` and
  `soak-1080p-host.json` are the pair (`BUILD.md`).
- **Also measured:** frames-in-flight wait time, producer staging time,
  and the frame thread's install-and-records time.

#### Results (lavapipe, Release)
- `ctest` passes, Debug (27) and Release (26), zero warnings. Captures:
  greedy (75 runs), unmerged and per-cell (69 each) pass with
  synchronisation validation on, identical to v0.2.5's for their mesher
  with the F1 panel masked; the soak and all four faults pass in each.
- **Short soak** (`soak-short.json`, 100 items, churn 2, 1 MiB buffers, 279
  frames after warm-up): 890 meshes staged and installed, upload latency 0
  frames, never over the budget, nothing waiting; frames-in-flight waits
  1.4 ms in all (longest 0.01 ms); 0 allocations on the mesh path; pool at
  most 45% full in 2 buffers, worst-buffer contiguity at least 0.17; no
  allocation refused for fragmentation. Lavapipe's frame time (95 ms p50)
  is its rasterising the copies.
- **Long soak** (400 items, churn 4, 4 MiB buffers, 2,879 frames after
  warm-up, about 12 minutes): 12,331 meshes (109 MiB) staged and installed,
  latency 0, never over budget, nothing waiting; waits 10 ms in all, longest
  0.1 ms; staging high-water 79 blocks (5 MB); 0 allocations; producer
  staging at 4.4 GB/s; install and records 0.044 ms a frame (0.5 ms at
  most). **Fragmentation:** at 46–59% occupancy the worst buffer's
  contiguity fell to 0.06, and once in the run an allocation was refused for
  fragmentation alone (the second buffer took it). With `compact` (792
  moves): the same minimum (0.057) and the same single refusal; it ended a
  little better (0.070 against 0.063). So round-robin moving doesn't help;
  a policy, if one is ever needed, would move the ranges next to the
  largest holes, and the evidence doesn't ask for one yet: one refusal in
  12,000 allocations, absorbed by a buffer the pool had room for.

#### On the HD 620 (owner's display, no input, Release, 2026-11-27)
- **`perf-1080p`, the `v0.2.5` tag against `7649bc3`, alternating:** no
  change (total 11.31, 11.28 ms against 11.26, 11.31; every pass within
  0.03 ms).
- **The 1080p soak** (400 items, churn 4, default 64 MiB buffers, 1,379
  frames), pool in device-local memory (type 0) against host-visible
  memory (type 2, cached), alternating:

  | Pass | device ms | host ms |
  |---|---|---|
  | gbuffer | 4.01, 4.02 | 4.04, 4.01 |
  | absorbance | 4.24, 4.28 | 4.30, 4.30 |
  | translucent | 3.27, 3.29 | 3.28, 3.29 |
  | total | 16.59, 16.65 | 16.69, 16.68 |

  No difference, as expected on one memory: the A/B that can show
  placement is the 1050M's. Frame time p50 17.8 ms, p99 24–25 ms; the
  frames-in-flight wait is about 13 ms a frame here because the GPU, at
  16.6 ms, is the bottleneck (that wait is the one the design allows); the
  pool stayed 6–7% full with contiguity above 0.96; 0 allocations; PASS.
- **The long soak** (`soak-long.json`: 400 items, churn 4, 4 MiB buffers,
  19,879 frames after warm-up, about 5.5 minutes): 80,105 meshes (727 MiB)
  staged and installed with latency 0, never over budget, nothing waiting;
  frame time p50 16.6 ms (vsync), p99 21.9 ms, max 37 ms; frames-in-flight
  waits 1.0 s in all, longest 7.6 ms; install and records 0.16 ms a frame
  on average, 3.5 ms at most; 0 allocations on the mesh path and no growth
  after warm-up. **Fragmentation:** worst-buffer contiguity fell to 0.047 at
  up to 59% occupancy, and once in 80,000 allocations one was refused for
  fragmentation alone (taken by the second buffer); the overall contiguity
  ended at 0.81. Same picture as on lavapipe, over seven times as many
  frames: no compaction policy is called for.

### Acceptance status (v0.2.6)
| # | Criterion | Status |
|---|---|---|
| 1 | Build + ctest, Debug and Release, Clang, `-Werror`, zero warnings | ✅ (27 tests Debug; 26 Release) |
| 2 | After each step, captures pixel-checked against v0.2.5 with every mesher; absorbance, quads, order invariance; sync validation clean | ✅ (identical, F1 panel masked) |
| 3 | Staging: lifecycle checks, every illegal transition fatal, a shortage defers | ✅ |
| 4 | Pool: allocation, free, move (contents kept: `move_walls` equals `walls`), freeing by timeline value, a new buffer when full, the health metric | ✅ |
| 5 | The soak: no wait beyond frames in flight, never over budget, latency within a frame, no steady-state allocation, staging under its cap, the metric recorded | ✅ (worst-buffer contiguity falls to about 0.05 at 59% occupancy; one fragmentation refusal in 80,000; compaction recorded, not needed) |
| 6 | The record list written only to a completed frame's buffer | ✅ (a check in every build) |
| 7 | Every built-in check fires | ✅ (unit tests; four `--inject-fault` runs) |
| 8 | The v0.1 world plays unchanged on the HD 620, edits and F3 included | ✅ owner |
| 9 | The 1050M A/B at soak scale | **Moved to v0.2.7** (owner: no access for now); the HD 620 half done above |

## v0.2.7 (closed 2026-11-29)
Built in steps (versions.md): **0** the third-party sources vendored (owner,
2026-11-29); **a** the logger and fatal-check reports; **b** the registry
and histograms; **c** Tracy; **d** the developer views in two tiers.

### v0.2.7 step 0: third-party sources vendored (built 2026-11-29)
- **Why:** every library was fetched from GitHub on a fresh configure, so a
  repository that moved or disappeared would break a fresh clone (owner).
  `deps/acquisition` had planned vendoring since v0.1.
- **Where:** `third_party/<lib>/`, the conventional name, which GitHub's
  language statistics treat as vendored (`3p/` was considered; GitHub
  doesn't recognise it). Nine libraries: the eight engine dependencies and
  the Tracy client (`public/` only, for step c).
- **How:** `third_party/vendor.json` holds each library's repository, full
  commit SHA (the same pins as before), tag, license and kept paths.
  `tools/vendor.py NAME|--all` imports from upstream at that SHA and checks
  it; `--verify` fetches everything again and reports differences.
- **Pruned** to what the build uses: 14 MB and 685 files, against about
  75 MB for the eight engine libraries whole. Tests, docs, examples and
  unused backends are left out. The keep list is in the manifest, so a
  re-import prunes the same way.
- **CMake:** only GLFW's own CMake runs. GLM, VMA, vk-bootstrap and json get
  the same target names their upstream CMake defined, written in
  `CMakeLists.txt`; stb, ImGui and BLAKE3 were already built from their
  sources. `cmake_minimum_required` is 3.25, for `add_subdirectory(... SYSTEM)`
  (Debian 13 has 3.31).
- **Checks:** a fresh Debug configure and build with no network (in a
  network namespace, `unshare -rn`): 143 steps, zero warnings; ctest 27/27;
  `headless_check.sh` 75 runs pass; all 58 captures identical to
  `cap-026d`.
- **Tracy viewer** (BUILD.md): built separately from the same commit with
  `-DLEGACY=ON` (X11 through GLFW), because the Wayland build needs
  `wl_display_dispatch_timeout` from Wayland 1.24 and Debian 13 has 1.23.
  Its build fetches about 500 MB of its own dependencies; it is a tool, not
  vendored. Debian packages: `libdbus-1-dev`, `libcurl4-openssl-dev`
  (required); `libfreetype-dev`, `libpugixml-dev` (spare it building them).

### v0.2.7a: the logger and fatal-check reports (built 2026-11-29)
- **`src/log.h`, `src/log.cpp`** (library `sandbox_log`, linked by
  everything that prints or checks): levels trace to error, eight channels
  (`engine`, `render`, `vulkan`, `mesh`, `world`, `input`, `scenario`,
  `assets`) each with a threshold (default info), `LOG_INFO(Render, fmt,
  ...)` and the like with printf formats checked by the compiler.
- **Records:** fixed-size, 280 bytes (time, frame, thread, level, channel,
  up to 240 bytes of text), in a ring of 4,096 under one short lock; the
  logger is 1.1 MB of static storage, never freed, so lines from static
  destructors still work. Nothing on the logging path allocates (a test,
  with the v0.2.6 counter).
- **Long messages (a choice beyond the spec):** a message longer than 240
  bytes continues in up to 8 records (1,920 bytes), and only past that is
  it cut and marked `[truncated]`. Validation messages often run to a
  kilobyte, and cutting them at 240 bytes would lose the part that names
  the object. Records stay fixed-size.
- **Sinks:** stderr gets each line as it's made, in one write, with the
  pre-v0.2.7 text (`[sandbox] ...`, `[sandbox] warning: ...`, `[sandbox]
  error: ...`, `[vulkan ERROR] ...`), so the headless scripts' greps are
  unchanged. `--log FILE` gets the same lines plus time, frame, thread,
  level and channel, written from the ring by the frame thread between
  frames (`pump()`, once a frame, in batches outside the ring's lock). If
  the ring wraps past records the file hasn't written, the file says how
  many were lost.
- **Rate limit per call site:** over 20 lines a second, a site's lines are
  dropped; the count is reported before its next line in a later second,
  or by the pump once its second is over.
- **Every direct print in `src/` goes through it** (52 sites in 10 files);
  validation messages go to the `vulkan` channel. A ctest
  (`no_direct_output`, `tests/check_no_direct_output.py`) fails on any
  direct write to stderr or stdout outside `log.cpp` (acceptance 7).
- **Fatal-check reports:** `FATAL_UNLESS` passes its condition's text and
  `std::source_location`; the report is `FATAL: <message>`, `check:
  <condition>`, `at <file>:<line> in <function>`, `frame N, thread T
  (main)`, on stderr and in the file, which is flushed before the abort.
  A second thread failing during a report waits for it. stderr has had
  every record as it was made, so "flushing the ring's tail" is the file's
  pending records.
- **`VK_EXT_device_fault`:** enabled with its `deviceFault` feature where
  the device has it (neither lavapipe nor the HD 620's Mesa driver does;
  the startup log says which). A `vk::DeviceLostError` from the frame loop,
  or `VK_ERROR_DEVICE_LOST` from the timeline wait, logs the driver's
  description, fault addresses and vendor records, then the fatal report.
  `--inject-fault device-lost` throws the error at frame 3 (the fault query
  is skipped, since the device isn't lost).
- **Checks:** Debug and Release build with zero warnings; ctest 28/28
  Debug and 27/27 Release (the logger tests: levels and thresholds,
  continuation and truncation, the ring's wrap, rate limiting and its
  reports, the file against stderr, no allocation; and
  `no_direct_output`). `headless_check.sh` 76 runs pass. Each of the five
  `--inject-fault` runs now writes `--log`, and stderr and the file must
  both hold the message, the location, the frame and the thread. All 58
  captures are identical to `cap-026d`.
- **Build fix:** `mesh_pool` was defined before `SANDBOX_WARNINGS` and the
  directory's compile options, so since v0.2.6 `src/mesh_pool.cpp` had been
  built without the warnings, `-Werror`, `-ffp-contract=off` or frame
  pointers. It is now defined after them, and builds clean. ctest, the
  headless check (76) and the captures (58 identical) pass again.
- **Cost** (`sandbox_tests --time-log`, Release, this machine): a call
  below its threshold 2.7 ns; a record into the ring 128 ns; with its
  stderr line (to `/dev/null`) 209 ns; the file sink adds 915 ns a line,
  paid in the pump between frames.

### v0.2.7b: the telemetry registry (built 2026-11-29)
- **`src/telemetry.h`, `src/telemetry.cpp`** (library `sandbox_telemetry`):
  counters (monotonic), gauges (last value) and histograms, registered
  once by name with a unit (twice is fatal), up to 256 metrics.
- **Histograms:** log-linear, as `engine/telemetry` describes: values below
  S have a bucket each, and above that each power of two has S linear
  buckets, so a bucket is at most 1/S of its values wide. Integer inputs
  (nanoseconds, bytes, counts; fractions as per mille). Values past the
  maximum are clamped into the last bucket and counted. Percentiles are the
  middle of the bucket holding the rank. Each histogram's windows remember
  the buckets touched since they were last cleared, so clearing, reading
  and merging walk only those.
- **Choices of S and range (owner, after a first cut that was too fine):**
  timings in microseconds up to 2^24 µs (17 s, `kMicrosecondsMax`), rounded
  to the nearest µs; frame time S = 32 (641 buckets), the other timings
  S = 16 (337 to 352); sizes and counts S = 16; per-mille samples S = 64.
  The first cut recorded nanoseconds up to 2^36 at S = 32 and 64 (1,025 and
  1,985 buckets) and per mille at S = 1,024, though the soak's histograms
  used 1 to 154 buckets each; the range set the count, 36 powers of two for
  data spanning about 14. Percentiles are now within about 3% (frame time)
  or 6%, half a bucket; means stay exact. The soak's worst contiguity reads
  0.166 against an exact 0.167 (a bucket two per mille wide).
- **Per-thread accumulation:** a thread attaches once, which allocates its
  slot, and then records with single-writer atomics: a load and a store,
  no lock, no allocation (recording unattached is fatal). Gauges are one
  atomic per metric. The frame thread merges every slot once a frame,
  taking each bucket's difference from what it took before.
- **Windows:** this frame; the last second (the last complete one); the
  last minute, a ring of 12 five-second blocks (32-bit counts) with a
  running sum, so it lags by up to five seconds (first built as 60
  one-second histograms: 4.9 MB for the soak's metrics); and the run, which
  `restartRun()` empties after the 120-frame warm-up (`kRunWarmupFrames`,
  the soak's and `--gpu-report`'s). After a pause longer than a minute,
  the second and minute windows are empty.
- **What moved into it** (timings named `*_us`):
  - `Renderer::UploadStats` became `mesh.upload.*` (installs, latency
    histograms, bytes per frame, waiting, frames over budget),
    `mesh.staging.*` (gauges by state, blocks in use), `render.wait_us`,
    `render.install_us` and `pool.fragmentation_refusals`.
  - The GPU pass times became `render.gpu.<pass>_us`, registered the first
    time a pass is timed.
  - The app's `FrameClock`, `GpuTimeStats` and `MeshStats` became
    `engine.frame_us`, `mesh.rebuild_us`, `mesh.rebuilds`, `mesh.faces`,
    the pool's gauges (sampled once a second, now whether F1 is open or
    not) and the device memory budget. `src/frame_stats.h` is gone.
  - The mesh path's allocations and growth are `mesh.alloc.count` and
    `mesh.alloc.growth`, added once a frame.
  - The soak's own figures are `soak.*`, and its samples of the pool are
    `pool.contiguity_worst_permille`, `pool.occupancy_permille` and
    `pool.buffers_sampled`.
- **Readers:** F1 shows the last second's means (and the frame time's
  p99); its layout waits for step d. `--gpu-report` is each pass's mean
  over the run window. The soak's report is read from the registry's run
  window, so every line now covers the frames after the warm-up; before,
  the counts of staged meshes, retries, uploads' maximum and staging's
  high-water included the warm-up's first fill (557 staged against 890).
  The final pool state is the same (76 ranges, contiguity 0.672 overall,
  0.523 in the worst buffer).
- **The dump:** `--dump-telemetry FILE` writes every metric at exit as
  JSON: counters' run value and total, gauges' last value, and
  histograms' run window as [index, count] pairs with their layout and,
  for reading by eye, p50, p90, p99, min and max.
  `tools/telemetry_dump.py` lists a dump, checks the soak's criteria from
  it (`--soak`), and recomputes every histogram's percentiles from the
  bucket counts and compares them with the engine's (`--verify`).
  `headless_check.sh` runs both on the soak's dump.
- **Checks:** ctest 28/28 Debug and 27/27 Release, with the telemetry
  tests:
  - the layout;
  - every percentile of seeded uniform, exponential, bimodal and
    single-value distributions within a bucket's width, at S = 8, 16 and
    64;
  - merging equals recording both;
  - the second and minute windows (seconds into five-second blocks)
    across the ring's wrap, and after a long pause;
  - the frame and run windows, and `restartRun`;
  - registering twice, and recording unattached, are fatal;
  - two threads' records merge to the total while merging runs;
  - the dump read back gives the same percentiles;
  - recording and merging allocate nothing.

  `headless_check.sh` 77 runs pass, the soak from its dump included. All
  58 captures are identical to `cap-026d` (F1's text changed, but under
  its mask).
- **Cost** (`sandbox_tests --time-telemetry`, Release): a histogram
  record 5 ns; through the registry 8 ns; a frame's records and merge with
  20 histograms, 10 counters and 10 gauges, 4 µs. In the engine, the soak
  registers 41 metrics; their merge takes 80 µs a frame in a Debug build
  under lavapipe (606 µs when it walked every bucket, 144 µs with
  nanosecond histograms walking only touched buckets), timed by the engine
  itself as `telemetry.merge_us`.
- **Memory:** 722 KiB for the soak's 41 metrics (20 histograms, 6,206
  buckets), logged at exit; 4.9 MB in the first cut. Each histogram holds
  six full windows (frame, the current second, the last second, the
  current block, the minute, the run), 12 blocks of 32-bit counts and a
  slot per thread.

### v0.2.7c: Tracy (built 2026-11-29)
- **The option:** `-DSANDBOX_PROFILING=ON` builds `third_party/tracy/public/TracyClient.cpp`
  as `tracy_client`, with `TRACY_ENABLE` on every target that links the
  logger (all of ours, so the definition is the same in every translation
  unit). Off, the default, `tracy_client` is headers only and every macro
  is empty. `src/profiling.h` and `src/profiling_vk.h` are the includes.
- **Client settings (choices):** `TRACY_ON_DEMAND`, so a run with no viewer
  records nothing and holds no growing buffer (headless runs of a
  profiling build stay as they were), at the cost of the frames before a
  viewer connects; `TRACY_ONLY_LOCALHOST`, so it listens on 127.0.0.1 only.
- **CPU zones:**
  - The frame loop: input, simulation, meshing, staging, plans and dev UI,
    the soak, the telemetry merge.
  - The renderer: the frames-in-flight wait, install, record list,
    recording, submit, present.
  - The mesher's stages: masks, opaque, cutout and translucent faces, per
    brick. Its laps within a direction are too fine for zones and stay in
    `MeshTimings`.
  - The log's flush to its file (only with `--log`).
  - A frame mark at the end of each frame.
- **GPU zones:** a transient zone per render-graph pass, plus the uploads,
  from a Tracy Vulkan context on the graphics queue, collected at the start
  of each frame's command buffer. The context uses
  `VK_EXT_calibrated_timestamps` where the device has it (lavapipe does),
  enabled only in profiling builds; otherwise Tracy aligns the clocks once
  at startup. Its one-time setup buffer comes from a pool that allows
  resets, since Tracy begins it more than once.
- **Locks:** the staging pool's and the descriptor queue's mutexes are
  `TracyLockable`s.
- **Messages and plots:** warnings and errors from the logger, coloured;
  plots of frame time, upload KiB a frame and pool occupancy.
- **Checks:** with profiling off, ctest 28/28 Debug and 27/27 Release; with
  it on, 28/28 Debug and 27/27 Release, zero warnings in all four.
  `headless_check.sh` on the profiling Debug build (validation on) passes
  all 77 runs, and its 58 captures are identical to `cap-026d`, as are
  those of the default build. A soak capture with Tracy's `tracy-capture`
  connected throughout (Debug, validation on, lavapipe) recorded:
  - 403 frames;
  - every CPU zone above, 400 times each for the frame thread's;
  - GPU zones for gbuffer, lighting, absorbance, translucent, present, ui
    and uploads, 399 each;
  - zero validation errors, and the soak passed, so the zones allocate
    nothing on the mesh path.
- **The viewer** (owner, 2026-11-29): built with
  `tools/build_tracy_tools.sh ~/git/tracy` (after adding `libgl-dev`, which
  GLFW's header needs and BUILD.md had missed), and it connects.
- **Criterion 10 (owner, 2026-11-29, HD 620):** saved traces of the v0.1
  world and the 1080p soak (recorded with `tracy-capture`, opened in the
  viewer; live, the view moves too much to read) show the CPU zones, the
  GPU passes and the frame marks.
- **Tracy's overhead** (owner, 2026-11-29, HD 620, Mesa 25.0.7,
  `perf-1080p --gpu-report`, one run each):

  | Pass | Profiling off | Compiled in, no viewer | Viewer connected |
  |---|---|---|---|
  | gbuffer | 3.094 ms | 3.094 | 3.574 |
  | lighting | 4.728 | 3.813 | 5.095 |
  | absorbance | 0.410 | 0.421 | 0.503 |
  | translucent | 0.447 | 0.457 | 0.507 |
  | present | 2.410 | 2.449 | 2.802 |
  | ui | 0.036 | 0.038 | 0.079 |
  | **total** | **11.125** | **10.272** | **12.559** |

  - Compiled in with no viewer, it costs nothing measurable: five passes
    within 0.04 ms. The lower total is all in lighting (3.81 ms, against
    4.44–4.70 in every earlier release on this machine); no Tracy code runs
    without a viewer, so it is read as a faster GPU clock in that run.
  - With the viewer connected, every pass is slower, by 1.4 ms (13%) in
    all. A likely cause, not confirmed: the client's threads collecting and
    sending keep the CPU busy, which on an integrated GPU costs GPU clock
    (one power budget), plus the extra timestamp queries. GPU times from a
    connected session read high by about that much; `--gpu-report` without
    a viewer is the number to compare.

- **Tracy's tools:** `tools/build_tracy_tools.sh SOURCE [OUT]` builds the
  viewer (`LEGACY=ON`), `tracy-capture` and `tracy-csvexport` from the
  owner's clone of Tracy (`~/git/tracy`, kept outside this repository to
  follow upstream). It only reads the clone, refuses one whose HEAD isn't
  the commit `third_party/vendor.json` pins for the client, and builds into
  `build-tracy/` (gitignored) with the downloaded dependencies in
  `build-tracy/cpm-cache`. It replaces BUILD.md's hand-written clone, which
  repeated the commit (a second pin).

### v0.2.7: the GPU's choice and its driver in the log (2026-11-29)
- **Why:** on the owner's laptop (Intel integrated and a GTX 1050), the
  engine ran on the integrated GPU unless `__NV_PRIME_RENDER_OFFLOAD=1` was
  set. vk-bootstrap's selector allows any device type by default, and then
  takes the first suitable device in Vulkan's list, which there puts the
  integrated GPU first; NVIDIA's variable makes its layer list the NVIDIA
  GPU first.
- **Now:** of the devices that meet the requirements and can present to
  the window, the engine takes a discrete GPU before an integrated one,
  then virtual, then CPU (stable within a kind), and pins the anisotropy
  re-selection to it by name. `SANDBOX_GPU=<part of a name>` overrides it;
  a name that matches nothing is an error. The log lists every candidate
  and the chosen device's driver name, driver info, Vulkan version and raw
  driver version (the owner's GTX 1050 run lacked `VK_EXT_device_fault`,
  and the driver version would say whether it's the driver or the GPU).
- **Checked here** only with lavapipe (on Xvfb the HD 620 can't present, so
  it isn't a candidate): ctest 28/28 Debug.
- **On the laptop (owner, 2026-11-29):** the GTX 1050 is chosen with no
  `__NV_PRIME_RENDER_OFFLOAD`, and `SANDBOX_GPU` selects either GPU.

### The 1050M placement A/B (criterion 11, carried from v0.2.6; owner, 2026-11-29)
The owner's laptop, GTX 1050 (2 GB VRAM, heap 0; 5.8 GB system memory,
heap 1), Release build at v0.2.7b, `__NV_PRIME_RENDER_OFFLOAD=1`, one run
of each 1080p soak (400 items, churn 4, 1,380 frames after the warm-up),
`--gpu-report` means:

| Pass | Meshes in VRAM (type 7) | In host memory (type 9, over PCIe) |
|---|---|---|
| gbuffer | 1.084 ms | 1.094 ms |
| lighting | 0.589 | 0.570 |
| absorbance | 1.840 | 1.761 |
| translucent | 0.696 | 0.773 |
| present | 0.456 | 0.434 |
| ui | 0.031 | 0.031 |
| **total** | **4.696** | **4.663** |

- **No difference** in total (0.7%), as on the HD 620, and here the host
  pool is in system memory across PCIe. The pool held at most 7.4% of a
  64 MB buffer (about 5 MB of quads), so PCIe bandwidth wasn't stressed.
  Per-pass differences up to 11% go both ways; at this total they change
  nothing, so the criterion closes on one pair (owner), not two in
  alternation.
- Frame time was vsync-bound (p50 16.64 ms in every run), so only the GPU
  report compares placements here.
- The short and long soaks pass on it too. The long one matches the HD
  620's v0.2.6 run: worst-buffer contiguity min 0.049, one fragmentation
  refusal, no allocation on the mesh path. The pool's final layout differs
  from lavapipe's (worst buffer 0.329 against 0.523 for the short soak),
  since ranges free as the GPU completes frames, so contiguity compares
  across machines only roughly.
- The driver lacks `VK_EXT_device_fault`; the next run's log will give the
  driver version (now logged).

### v0.2.7d: the developer views in two tiers (built 2026-11-29)
- **`src/dev_views.{h,cpp}`** (CPU only): the one table of screens and
  features, with each one's scenario name, title, key and description, and
  for features whether it draws in the world or as a text panel; and
  `DevViews`, which ones are open, the favourites, and which were drawn.
- **Screens on the function keys:**
  - F1 stats: a dashboard over the registry, with tabs for frame and GPU,
    meshes and pool, world, and input. Each row is a metric: its value now
    (a histogram's mean this frame, a counter's total, a gauge) and, for
    histograms, the last second's p50, p90 and p99. Timings show in ms.
  - F2 stays the buffer view's cycle.
  - F3 tuning: the lighting and translucency panels as tabs. They were F5
    and F9; F9 also cycled the OIT view, which is now the tab's radio
    buttons.
  - F4 inspector: block, cell, chunk, state, orientation and symmetry,
    face, and distance under the crosshair. The targeting readout moved
    here.
  - F5 launcher: every screen and feature, searchable, with toggles, and a
    selector per favourite key F6–F10 (none bound by default; not saved
    between runs).
- **Features on Right Alt + a letter:**
  - W wireframe (was F3), O orientation axes (F4), L light gizmos, H
    heatmap, T targeting, I input readout (F7), E edit set and tools (F8),
    B bounds (F10).
  - L and H were two checkboxes inside the old F5 panel, on by default
    with it. Now each is a feature of its own, and also a checkbox in F3's
    lighting tab.
  - T keeps the world-space part of the old F6: the ray, the hit face, its
    regions. Its text went to F4, the inspector.
  - Holding Right Alt draws the legend: each letter, feature, and on or
    off.
- **Input:** Right Alt is a held modifier, `DevModifier`, which pushes a
  `DevFeatures` context above the orientation context.
  - The letters it binds toggle features. A letter it doesn't bind falls
    through, so Right Alt + A, S, D still move.
  - A key held before Right Alt keeps the meaning it was pressed with, so
    W held, then Right Alt, keeps moving.
  - Keys are GLFW key codes, which are physical, so AltGr's third-level
    characters don't matter.
  - `ToggleOverlay` became `ToggleScreen`, `CycleBufferView` and
    `ToggleFeature`.
- **Scenarios:** `view.screens` and `view.features`, by name. `view.overlays`
  is rejected, and the message says what replaced each name it held. The
  removed v0.2.0 flags' messages name the new fields. Events accept
  `right_alt`.
- **The headless scenarios open no screens and no text features** (owner,
  2026-11-29):
  - `lit`, `resize`, `hotbar`, `container_patch`, `container_sequence` and
    `shovel` lost their panels.
  - `lighting` became `lightGizmos` and `heatmap`.
  - The targeting scenarios keep `targeting`, now lines only.
  - `overlays` became every world-space feature: wireframe, orientation,
    light gizmos, heatmap, targeting and bounds.
  - `compare_captures.sh` lost its mask table; no script holds coordinates.
- **Every view by name (acceptance 8):** at exit the engine logs the screens
  and features it drew, and exits non-zero if the scenario opened one that
  was never drawn. `scenarios/views/all_views.json` opens all 12, holding
  Right Alt for the legend. `headless_check.sh` runs it (12 drawn) and
  writes its capture to `views/`, which `compare_captures.sh` doesn't
  compare (for looking at by eye).
- **Checks:**
  - ctest 28/28 Debug and 27/27 Release. New input tests cover the keys:
    F1, F2 and F7; Right Alt + L and H; W held across Right Alt; Right Alt
    + W not moving; release restoring W and H; the dev UI swallowing the
    letters. New table tests cover unique names and letters, every
    feature and screen bound to its key, and the favourites. New scenario
    tests cover the new fields, `view.overlays`' message and `right_alt`.
  - `headless_check.sh` passes all 78 runs.
  - Against `cap-026d`, 45 captures are identical and 13 differ. In 12 of
    the 13, every differing pixel lies in a removed panel's box: targeting
    x 1037–1269, y 310–408; edit set from (10, 10), 512 wide; input
    x 10–242, y 324–495; F1 x 10–431, y 10–320; lighting x 944–1269,
    y 10–247; translucency x 851–1269, y 431–599.
  - The 13th, `overlays`, gained features. It and `views/all_views.png`
    await the owner's eye. `cap-027d` is the new reference.
- **Every mesher:** `headless_check.sh` with `unmerged` and with
  `per-cell` passes all 72 runs each. Against `cap-026d-unmerged` and
  `cap-026d-percell`, 41 captures are identical and the same 13 differ,
  each in the same box as with the greedy mesher. `cap-027d-unmerged` and
  `cap-027d-percell` are the new references.
- **Criterion 9 (owner, 2026-11-29, HD 620):** every F-key screen, every
  Right Alt feature and the legend, Right Alt with WASD held and with the
  mouse moving. The AltGr layout was not tested: the owner has none, and
  judged it unnecessary for now.

### Acceptance status (v0.2.7)
| # | Criterion | Status |
|---|---|---|
| 1 | Build + ctest, Debug and Release, Clang, `-Werror`, zero warnings, profiling off and on | ✅ (28 Debug, 27 Release, in all four builds) |
| 2 | Captures pixel-check against v0.2.6 with every mesher, profiling out and in; soak, absorbance, quad and fault checks | ✅ (steps 0–c identical, profiling in and out; step d: the 13 captures that lost text panels or, in `overlays`, gained world-space features differ in those boxes only, with all three meshers; the rest identical) |
| 3 | Logger tests | ✅ |
| 4 | Histogram tests | ✅ |
| 5 | Registry tests | ✅ |
| 6 | Fatal reports: check, location, frame, thread, in stderr and the log file | ✅ (five `--inject-fault` runs) |
| 7 | Nothing prints outside the logger | ✅ (`no_direct_output`) |
| 8 | Every feature and screen opens by name; `view.overlays` rejected with its replacement; no text panel in a compared capture, no mask coordinates | ✅ (`all_views`: 12 drawn) |
| 9 | The two tiers on the HD 620 | ✅ owner (AltGr not tested: none at hand, owner) |
| 10 | Tracy: CPU zones, GPU passes and frame marks for the v0.1 world and the 1080p soak | ✅ owner |
| 11 | The 1050M placement A/B | ✅ owner (one pair; no difference) |
