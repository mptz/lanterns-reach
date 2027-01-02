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

## v0.2.10 to v0.2.19: arc 2, terrain coarse to fine (closed 2026-12-20)
The detailed notes for v0.2.10–v0.2.19 (every choice, check and
measurement) are in `attic/releases-v0.2-arc2.md`, the specifications in
`attic/versions-v0.2-arc2.md`. The terrain as built is in
`design/world-trees.md`, `design/terrain-states.md`, `design/render.md`,
`design/surveyor.md`, `design/cartographer.md` and `design/worldgen.md`.
What still holds from them:
- **Captures** (v0.2.18): seven lit views of `scenarios/test-scene.json`
  are stored as scenarios (`scenarios/captures/`). The images
  aren't stored: the newest annotated `baseline/captures-N` tag names the
  reference commit, its message the provenance, and
  `tools/capture_baseline.sh` builds it in Release into
  `build-capture/<tag>/`. A rebaseline is reviewed images, then a new tag.
  `baseline/captures-1` is on `a0d2847` (clang 19.1.7, Mesa 25.0.7
  lavapipe); `baseline/captures-2` on `18a0d60` (v0.2.40: the textures at
  12×12; the same compiler and Mesa); `baseline/captures-3` on `0908a8f`
  (v0.2.41: grasses, soils, stone and gravel).
- **Test scenes** (v0.2.19): tests wanting a realistic pocket of the game
  use the test scene; tests of one mechanism use narrow fixtures of their
  own, inline or in `tests/fixtures/`. A change to the test scene is a
  rebaseline of the captures and the `perf-1080p` baseline.
- **`perf-1080p` baseline** (v0.2.19, HD 620, the test scene's overview):
  10.16 ms a frame on the GPU (lighting 3.06, present 2.46, hiz 1.51,
  gbuffer 1.45, blur 1.29). Not comparable with earlier baselines on the
  v0.1 scene. On 2026-12-27 the same v0.2.19 build measured 10.71 and
  10.75 ms (the G-buffer 1.79 and 1.87), as today's build does: the host
  moves between days, so compare builds run side by side, alternating.
- **Terrain scenarios** (`scenarios/terrain/README.md`) stand far from the
  origin with their own seeds and test the engine, not the game.
  `--fixed-clock` makes runs repeat exactly on one machine and build;
  `tools/terrain_baseline.sh` runs the five terrain baselines for changes
  that should move nothing. They aren't among the stored captures.
- **Every compared scenario fixes the sun** (`render.sun.mode: "fixed"`);
  the sun's defaults (a 10-minute cycle, latitude 32.5°) are placeholders.
- **The noise is our own** (`src/noise`, v0.2.16 d): one worldwide field
  per octave, each lattice corner hashed with its key region's seed, no
  blending or rotation, the same bits at every SIMD level. FastNoise2 stays
  vendored as the reference for tests and `--time-noise`.
- **Debug stays playable**: the Cartographer, the noise, the
  surface mesher and the slope normals build at -O2 in Debug. Requests
  over the 4 ms build budget still drop frames until the Dispenser's
  workers.
- **Telemetry** (v0.2.18 b) keeps summaries, not histograms
  (`engine/telemetry`); F1 has render and terrain tabs.
- **The octree overhaul's branch** is the tag `archive/octree`; its record
  is in `attic/octree-overhaul.md` and `attic/octree-overhaul-history.md`.

## v0.2.20 to v0.2.26: arc 3, goals and the Dispenser (closed 2026-12-26)
The detailed notes for v0.2.20–v0.2.26 (every choice, check and
measurement) are in `attic/releases-v0.2-arc3.md`, the specifications in
`attic/versions-v0.2-arc3.md`. The work as built is in
`design/goal-source.md`, `design/dispenser.md`, `design/concurrency.md`
(`sim/concurrency-model`), `design/surveyor.md` and
`design/terrain-states.md`. What still holds from them:
- **Goal actors and the Dispenser:** each Cartographer request is a goal
  actor of the terrain's build, registered with its dependencies,
  withdrawn when the plan stops wanting it, its result dropped at install
  if withdrawn after it completed. One Dispenser a process, reached
  through role headers (`tools/check_dispenser_headers.py` checks who
  includes which), with System's pause and shutdown; the app runs its one
  worker in lockstep until v0.2.31. Turns run under the worker marker.
  Goal actors' cleanups free after a QSBR grace period.
- **Verification:** exact equality only of each node's generated data,
  between any configurations (`--write-world`, `tools/compare_worlds.py`);
  the rest by invariants (`--validate-every`, `--check-world`) and
  metrics. Whole-run digests are a check on demand for refactors: with
  `--fixed-clock`, `--no-mouse` and (from v0.2.31) `--lockstep`, runs repeat in
  practice, not by promise. On the HD 620 the references were walk `trees
  948187aac6ecd598 meshes 6458037479f4b143` and jump `trees
  c06ddba2d88285b9 meshes 2bfcc6612be50cc7` until v0.2.35 (since then
  walk `trees 73832304eeb7e83e meshes c4d2e6409a6185b4`, jump `trees
  b0accc0c68d96941 meshes 02630cf5ce10575f`: the sweep builds as it
  goes), with the five baselines of
  `tools/terrain_baseline.sh`.
- **Lockstep** is reduced concurrency for refactor checks and reading
  bugs, not a reference; tests run in one mode each.
- **The frame baseline** (v0.2.20 f, HD 620, `tools/frame_baseline.sh`):
  walk 16.7 ms mean, 86.3 max; standing 16.9, 195.8; jump 17.9, 158.8;
  the worst frames are generation on the frame thread, which arc 4's
  workers are to remove.
- **Tests:** the terrain cases share built scenes in a set order, each
  checking what it relies on (v0.2.26); the terrain entries are split for
  `ctest -j`; ThreadSanitizer covers the threaded tests (`ctest -R tsan`
  in its own build); TLA+ models of QSBR, GoalSource and the halts are in
  `model/`.
- **F1's goals tab** (v0.2.25): goal actors by state, wasted work,
  reclamation's age, as telemetry too.
- **The design** captures our intentions at the time it was written,
  adapted as building teaches us, by discussion (`versions.md`, "How to
  read this file").

## v0.2.30 to v0.2.36: arc 4, concurrency (closed 2026-12-28)
The detailed notes for v0.2.31–v0.2.36 (every choice, check and
measurement) are in `attic/releases-v0.2-arc4.md`, the specifications
(v0.2.30's notes with them) in `attic/versions-v0.2-arc4.md`. The work as
built is in `design/dispenser.md`, `design/frame-thread.md`,
`design/concurrency.md` (`sim/concurrency-model`) and `design/surveyor.md`.
What still holds from them:
- **Workers:** free-running by default (`dispenser::defaultWorkers`:
  hardware threads − 2 below 6, − 3 from 6; two on the HD 620's host;
  `--workers N`), at nice 5 (`--worker-nice N`). The build registers what
  is wanted once a turn and workers pull it, ranked against the published
  viewpoint; results install within 1 ms a turn for every two workers.
  The sweep, the lowest class, builds only while nothing else is wanted,
  with at most `max(1, workers − 1)` chains out. Workers wake on an
  eventcount (`model/Eventcount.tla`).
- **The Surveyor's turn** is a mail actor on the Dispenser's urgent
  worker: each frame the frame thread takes the last finished output and
  posts the next mail (the viewpoint, the seen samples, the installs),
  never waiting for a turn. P pauses every worker, the Surveyor's too.
- **Lockstep** (`--lockstep`): the turn handed to the urgent worker and
  waited for, each request handed to the one pool worker by a baton. With
  `--fixed-clock` and `--no-mouse` it is the "nothing moved" check; it
  doesn't cover the free-running scheduling. The references on the HD 620
  since v0.2.35: walk `trees 73832304eeb7e83e meshes c4d2e6409a6185b4`,
  jump `trees b0accc0c68d96941 meshes 02630cf5ce10575f`, with the five
  baselines of `tools/terrain_baseline.sh`.
- **The frame on the HD 620:** no frame over 33.3 ms in walk, standing or
  jump since v0.2.32; the slow intervals left are presentation's pacing.
  Fullscreen at native 1920 × 1080 is GPU-bound (19 to 21.5 ms a frame);
  at 1280 × 720 it has about a third fewer slow frames than windowed.
- **Telemetry for it:** the frame's phases (`frame.phase.*`, the slow
  intervals' `frame.slow.*`), the turns (`terrain.turn_us`,
  `terrain.turn_start_wait_us`, `terrain.turn_lag_frames`), the hand-off
  (`terrain.hand_off_us`), each worker's duty cycle
  (`dispenser.*.busy_pct`, F1's goals tab); `tools/frame_baseline.sh`
  prints them.
- **Tests:** ThreadSanitizer over the free-running tests (`ctest -R tsan`,
  3 to 10 minutes); the Surveyor's actor in lockstep equals inline turns.
- **Controls:** F11 toggles fullscreen; F3's movement tab sets fly speed
  (1× to 10×).

---

## v0.2.40 — 12×12 textures (closed 2026-12-28)
Status: closed 2026-12-28, tagged `v0.2.40`. Arc 5's first release; the
arc is designed as it goes.
- **Built:** every block texture at 12×12 (16×16 before), generated by
  `tools/gen_block_texture.py`, whose recipes now scale with the size (at
  16 they reproduce the old textures byte for byte; gravel's pebbles keep
  their size, their places scale); `kTextureSize` and the shader's
  `kTexelsPerFace` 12; hotbar icons at 4 points a texel, the same 48. The
  mip chain is 12, 6, 3, 1: an odd side is now an area average, so the
  3 → 1 step averages all nine texels (a 2 × 2 box there read four, and
  the far surfaces take their colour from that level).
- **Choices:** the textures are the old recipes at the new size, not yet
  judged as art (grass's sides, with edge matching, come next); the
  furnace's test glyphs crowd at 12 (the top's arrow touches its letter)
  and still identify the faces. The `not16` fixture is `wrong_size`.
- **Checked:** nothing moved at 16 before the switch (baselines,
  captures, walk, jump on the HD 620); after it, the terrain digests,
  walk and jump identical and every textured capture changed; ctest 41/41
  Release and Debug; the mip test at 12 fails with the old 2 × 2 step. The
  headless check on lavapipe 51/51 Release and 52/52 Debug; the seven
  stored captures reviewed beside `baseline/captures-1` and tagged
  `baseline/captures-2` on 18a0d60.

---

## v0.2.41 — Grasses, soils and stone (closed 2026-12-29)
Status: closed 2026-12-29, tagged `v0.2.41`. The world's natural blocks
for the global worldgen palette, made procedurally; worldgen still places
only the defaults (meadow grass, loam, grey stone, mixed gravel).
- **Built:** procedural assets by material family: `tools/textures/`
  holds the shared code (size, hashing, noise, atlases, a grain
  generator, the PNG writer; every texture's seed fixed with it) and a
  generator per family, each documenting its blocks (conditions, what
  they stand for, why they look as they do) and writing their
  definitions beside their textures under `assets/blocks/<family>/`. The
  loader reads subdirectories.
  - **Grass, 8:** `grass_meadow` (the default; `grass` before), `sward`,
    `prairie`, `steppe`, `savanna`, `desert`, `tundra`, `moor`, from the
    plants catalogue's ground-cover grasses by climate. Each is grass
    through (`column`): a speckled top and bottom, sides of vertical
    streaks matched at top and bottom and staggered side to side.
  - **Soils, 10:** five topsoils (`soil_loam`, the default, `dirt`
    before; `black_earth`, `podzol`, `peat`, `desert`) and five subsoils
    (`subsoil_clay`, `laterite`, `rust`, `gley`, `caliche`), and the
    profiles they make with the grasses.
  - **Stone, 8:** appearance superclasses, the coarse-LOD stand-ins for
    the specific rocks to come (`stone_grey`, the default, `stone`
    before; white, cream, tan, red, charcoal, olive, rose); low contrast
    but for olive and rose, deliberately speckled.
  - **Gravel 9, sand 5, clay 3:** gravel follows the rock (one per
    superclass, angular, and `gravel_mixed`, the default, `gravel`
    before, worn round), a jumble of packed, overlapping pebbles at
    random tilts; sand follows the minerals that survive (`sand_quartz`,
    the default; red, grey, black, carbonate); clay follows weathering
    (red, kaolin, grey).
- **Choices:** 43 natural blocks in the global palette (about 49 with
  water); rarer kinds for chunk palettes. Rock is independent of present
  climate (`geology/generation-sketch`). The texture layer budget is 2048
  (`render/block-textures`); 492 used. The shovel's soft materials are
  the grass, soil, subsoil, gravel, sand and clay families. Not yet
  enforced: superclasses unobtainable.
- **Checked:** ctest 41/41 Release and Debug; the trees' digests
  unchanged throughout, the meshes' and captures moved with the blocks
  and repeat (walk `trees 73832304eeb7e83e meshes 746b668e3c06987e`, jump
  `trees b0accc0c68d96941 meshes ecba8315c1fdc461`, accepted); the
  headless check on lavapipe 51/51 Release and 52/52 Debug, the stored
  captures reviewed and tagged `baseline/captures-3`.

## v0.2.42 — Stony peaks and cliffs (closed 2026-12-31)
Status: closed 2026-12-31, tagged `v0.2.42`. Soil, subsoil and gravel by
slope and elevation, so steep ground and the highest peaks are bare stone,
the 2D matching the 3D; every natural terrain normal from worldgen; the
caves' bias replaced by a crust that thins on steep, rugged ground. The
design is `design/crust.md`; the options weighed and each stage's record
are `attic/surface-fields.md`.
- **Built:**
  - **Surface fields** (`worldgen/surface-fields`): `surface`'s gradient
    and openness (`erosion`'s E/σ from the landmass pass) in every node's
    fields; the 2D's normals from them.
  - **The caves' safe band** (`worldgen/crust-strength`): the caves
    sampled only where they can cut, per column.
  - **Layers** (`worldgen/soil-layers`): soil (1.5 units, 25° to 35°),
    subsoil (2.5, 30° to 40°) and gravel (4.5, 37° to 47°) over stone,
    each thinning over its own slope band and through the stone line
    (3,000 ± 300 by the new `stoneLine` field); grass on the soil's top
    cell; steep means bare by slope; scree at the feet of steep ground;
    `gravel_grey` on land, under the sea and in the hotbar (the v0.2.41
    note). Scenario keys `terrain.layers`, `taper`, `scree`,
    `stoneLine`.
  - **The nearest surface point** (`worldgen/nearest-surface`): each
    cell's block from the surface point nearest it under an anisotropic
    metric (its own top, a neighbour's top, or an exposed side carrying
    the height field's normal) and the nearby normals blended; computed
    per column before the fill, which reads no neighbour; the 2D's sides
    from the same search. Replaces the face rule built first.
  - **The crust** (`worldgen/crust-strength`): solid where crust strength
    + caves > 0, the strength the old profile read at the distance to the
    nearest surface over a thinning factor from the blended normal's
    steepness and openness; about 2 units always remain (no mouths:
    entrances are to be carved, `worldgen/cave-entrances`); sea floors
    sealed; the deep floor the caves' abundance (`terrain.caveAbundance`,
    from `caveFloor`).
  - **Terrain normals** (`worldgen/terrain-normals`): the surface's from
    the height field, cave walls' from the density's gradient, water
    flat; `slope::Field` kept for edits.
  - **The wider 2D apron** (`kApron2D` 5; the 3D's 2), the run fill (the
    cells in the Brick's own order), and the 2D's block sides as runs of
    materials down the profile.
- **Choices:** levels of detail need visual continuity, not identical
  rules: world-space patterns and the shape in units, the materials inside
  the solid in cells (`worldgen/crust-levels-of-detail`). Not built: noise
  in the layers (set aside: the noise fields saved for stone types),
  whole-node decisions (measured: no saving left), colluvium, natural cave
  mouths (k 1 tried: veils of loose blocks). Shortcuts kept only where
  exact; a tighter safe band dropped (exact for solidity, not for
  cave-wall lighting, and caves are far from final).
- **Checked:** ctest 41/41 Release and Debug; the trees' digests unchanged
  throughout, the meshes' and the terrain baselines' moved with each stage
  and repeat (walk `trees 73832304eeb7e83e meshes 3f4905fed3cbbf42`, jump
  `trees b0accc0c68d96941 meshes 6c8e4a344a42ad69`); Debug and Release
  terrain digests equal (underground baseline, walk). No headless check
  (an arc's) and no stored-capture review: the next changes move them.
- **Measured** (`beacon_tests --time-cartographer`, Release, the reference
  laptop): 8 chunks across the ground about 100 → 130–155 ms (the
  nearest-surface search's blend; accepted), underground 326–340 →
  365–383 ms, column nodes 0.5 to 2 ms more; a chunk's content pass 3 →
  1.5 ms from the run fill; the safe band cut a surface chunk 26% at
  stage a.

## v0.2.43 — Rock in play (closed 2026-12-31)
Status: closed 2026-12-31, tagged `v0.2.43`. The eight stone superclasses
and their gravels placed by geology: whole ridges of one rock, sharp
contacts, layers that cut across the terrain; the soil and grass layers as
in v0.2.42. The design is `design/geology.md`, `geology/rock-selection`.
- **Built:**
  - **The geology fields:** `geoSetting` and `geoComposition` (3D, the far
    tier, 16,384 and 8,192 units) and `coverBase` (2D, 32,768 and 16,384),
    with the mountain belts' weight from the trigger.
  - **A world-aligned lattice** for them: spacing four times the node's,
    from 64 to 2,048 units, sampled once per request over its boxes (not
    stored) and interpolated per cell; every drawn 3D rung on the one
    64-unit lattice; the seed keys reaching its points (column nodes'
    too).
  - **The rock:** each cell's the superclass with the highest score over
    the inputs (the belts, the two fields, the height above the cover's
    base, an elevation of its own); scores linear in the inputs, so a
    lattice cell whose corners agree is one rock throughout, decided
    once. Stone, the gravel layer and scree by rock; the sea floor's
    gravel `gravel_mixed`; the 2D's tops and sides by the rock at their
    surface points; all eight stones and gravels in the worldgen palette.
- **Choices:** rock reads the terrain's shaping fields (the belts), not the
  reverse (rock-specific landforms later, as shaping styles both read);
  the cover's contact an elevation of its own, so layers intersect the
  surface; superclasses as stand-ins for the specific rocks. Shares tuned
  with the owner: grey above 10% of the land surface, basement about
  23.5%.
- **Checked:** ctest 41/41 Release and Debug; a test that rock agrees across
  nodes and levels (524 points) and that all eight appear; the trees'
  digests unchanged, the meshes' and captures moved and repeat (walk
  `trees 73832304eeb7e83e meshes 1fa33a049b002983`, jump `trees
  b0accc0c68d96941 meshes 9845abdc8d5dca9a`). No headless check (an
  arc's) and no stored-capture review.
- **Measured** (the composition test over column nodes of 2^12 across
  ±2^17; `beacon_tests --time-cartographer`, Release, the reference
  laptop): shares at the land surface grey 10.7%, white 13.2%, cream
  24.1%, tan 24.5%, red 14.8%, charcoal 6.2%, olive 3.8%, rose 2.8%; a
  run of one rock along the surface about 3,400 units; 57 of 78 nodes
  with over 1,000 units of relief show a contact. Underground 8 chunks
  365–383 → 410–417 ms (each stone cell's rock); the rest within noise of
  v0.2.42 (the lattice at the node's own spacing had made coarse nodes
  3 to 7 times slower; four times it fixed that).

## v0.2.44 — Specific rocks (closed 2026-12-31)
Status: closed 2026-12-31, tagged `v0.2.44`. Up close, the eight
superclasses resolve into 35 specific rocks, each chunk using a few of
them, with no cutoffs at chunk faces; a volcanic tier; shale in the
cover. The design is `design/geology.md` (`geology/rock-selection`,
`geology/rock-superclasses`) and `proposals/chunk-variety.md` ("Rocks").
- **Built:**
  - **The rocks' blocks** (38 raw rocks, `tools/textures/rock.py`;
    kimberlite, carbonatite and chert not placed yet): bedded and foliated
    rocks are `column` blocks whose sides match east–west, the new
    `matched` `ew` set (4 tiles), so laminae and bands continue along a
    bed; `tools/texture_sheet.py` draws contact sheets of each superclass
    beside its rocks.
  - **The volcanic tier:** on top of the cover and the basement, its base
    an elevation of its own; provinces as arcs on the mountain belts'
    flanks and rifts and hotspots from a new slow field (`volcanic`);
    basalt, andesite, rhyolite, tuff, pumice and trachyte.
  - **Shale in the cover:** grey competes in the clastic branch.
  - **The specific rocks at 1× and 2×:** each chunk's set (the top 2 of
    each tier's and superclass's rocks at its centre; a 1× chunk's within
    its 2× parent's), the corners' lists what all 8 chunks around them
    have, presence trilinear over the chunk, each rock's preference linear
    in the geology's inputs, the metamorphic grade and a new variety field
    (1,024 and 512 units); (tier, superclass, rock) decided once per
    lattice cell where its corners agree. Coarser levels keep the
    superclasses.
- **Choices:** the superclass fields' wavelengths doubled (32,768 and
  16,384; the mountains read as a patchwork); the rarest superclasses
  lifted; tuff and pumice lifted; in the belts' cores white and olive
  read the setting field, so grey's and charcoal's metamorphic rocks
  show. `terra_toy` became `terra` and `world.generator` "toy" became
  "terra" (owner: Terra's generator is the real one, evolving).
- **Checked:** ctest 41/41 Release and Debug; tests that rocks agree on
  chunk faces (5,202 points), that a 1× chunk's set lies within its
  parent's and each corner's within its set, and that rocks outside a
  set are only their group's base; the trees' digests unchanged, the
  meshes' and captures moved and repeat (walk `trees 73832304eeb7e83e
  meshes dfde175ac17962c0`, jump `trees b0accc0c68d96941 meshes
  26a0f6ba31e4d39f`); the owner's look (no staircases along the chunk
  grid). The test scene shows no rock, so no stored-capture run; no
  headless check (an arc's).
- **Measured** (the composition test; `beacon_tests --time-cartographer`,
  Release, the reference laptop): the land surface basement 21.0%, cover
  66.5%, volcanic 12.5%; superclasses grey 24.2%, white 9.6%, cream
  17.1%, tan 19.3%, red 12.3%, charcoal 10.3%, olive 3.1%, rose 3.9%; a
  run of one rock along the surface about 3,700 units; 1.24 rocks a 1×
  chunk (450 of 578 one), 2 falling back, none wider than 8 bits; the
  rocks' shares within their superclasses in `versions.md`. Underground 8
  chunks 417 → 402–430 ms, within noise.

## v0.2.45 — Voxel ambient occlusion (closed 2026-12-31)
Status: closed 2026-12-31, tagged `v0.2.45`. Corner AO computed per
fragment, so worldgen's shapes read better under alpha-quality lighting,
with nothing baked into the meshes' vertices. The design is
`render/voxel-ao`.
- **Built:**
  - **Masks:** for each cell of each opaque quad, one byte, which of the 8
    cells around the one its face looks into occlude, made with the mesh
    (terrain at 1× and 2×, the chunk world); the quads untouched, so greedy
    meshing merges as before. The vertex shader reads its quad's masks'
    place (none for a quad with no occluded cell), the fragment one word.
  - **Across node borders:** the Cartographer gives each cube node the
    solidity of a shell one cell thick around it (`shellSolidity`), by the
    neighbour's own rule, so AO agrees across borders with no neighbour's
    data.
  - **Shading:** AO in GB0's alpha; ambient × AO, direct diffuse ×
    mix(1, AO, 0.9), specular untouched; faded out from 320 to 448 units,
    before the 4× band; `render.ao`, `--no-ao`, and the tuning screen's
    checkbox and strength.
- **Choices:** masks in place of per-fragment occupancy bits (those cost
  about 2 ms on the HD 620); the Cartographer's shell in place of a GPU
  table of neighbours; the direct-light strength 0.9 (the owner, after a
  look; 0.5 first), meant to fall as sky light and shadows improve; an
  occupancy clipmap kept as a later option.
- **Checked:** ctest 41/41 Release and Debug; the fragment's AO against
  each cell's corner AO on a greedy mesh (17,904 points) and the shell
  against the neighbours' cells (304,224 cells); the terrain baselines'
  and walk/jump digests unchanged (shading only), their captures moved and
  repeat; the headless check (Release); the stored captures reviewed by
  the owner and re-tagged `baseline/captures-4`.
- **Measured** (`--gpu-report`, the reference laptop's HD 620, 1280×720,
  AO on / off): the G-buffer pass standing-ground-3d 5.4–5.7 / 4.9–5.0
  ms, underground 8.3 / 7.2, standing-mountains 7.6 / 6.9.
