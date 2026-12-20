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
  lavapipe).
- **Test scenes** (v0.2.19): tests wanting a realistic pocket of the game
  use the test scene; tests of one mechanism use narrow fixtures of their
  own, inline or in `tests/fixtures/`. A change to the test scene is a
  rebaseline of the captures and the `perf-1080p` baseline.
- **`perf-1080p` baseline** (v0.2.19, HD 620, the test scene's overview):
  10.16 ms a frame on the GPU (lighting 3.06, present 2.46, hiz 1.51,
  gbuffer 1.45, blur 1.29). Not comparable with earlier baselines on the
  v0.1 scene.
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
- **Debug stays playable** (owner): the Cartographer, the noise, the
  surface mesher and the slope normals build at -O2 in Debug. Requests
  over the 4 ms build budget still drop frames until the Dispenser's
  workers.
- **Telemetry** (v0.2.18 b) keeps summaries, not histograms
  (`engine/telemetry`); F1 has render and terrain tabs.
- **The octree overhaul's branch** is the tag `archive/octree`; its record
  is in `attic/octree-overhaul.md` and `attic/octree-overhaul-history.md`.
