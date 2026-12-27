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
- **Debug stays playable**: the Cartographer, the noise, the
  surface mesher and the slope normals build at -O2 in Debug. Requests
  over the 4 ms build budget still drop frames until the Dispenser's
  workers.
- **Telemetry** (v0.2.18 b) keeps summaries, not histograms
  (`engine/telemetry`); F1 has render and terrain tabs.
- **The octree overhaul's branch** is the tag `archive/octree`; its record
  is in `attic/octree-overhaul.md` and `attic/octree-overhaul-history.md`.

## v0.2.20: preparation for goals (closed 2026-12-20)
- **f. The baseline** (HD 620, Release,
  `tools/frame_baseline.sh`; each stat from frame 120; ms):

  | Case | Frames | Frame mean | Frame max | > 16.7 | > 33.3 | > 66.7 | > 100 | Terrain update mean / max | Cube requests: n, mean, max | Column requests: n, mean, max |
  |---|---|---|---|---|---|---|---|---|---|---|
  | walk | 640 | 16.7 | 86.3 | 299 | 11 | 4 | 0 | 1.0 / 84.8 | 13, 47.5, 78.9 | 0 |
  | standing | 1,080 | 16.9 | 195.8 | 478 | 30 | 10 | 2 | 1.8 / 194.1 | 34, 54.2, 185.5 | 0 |
  | jump | 1,080 | 17.9 | 158.8 | 521 | 42 | 22 | 8 | 3.8 / 157.2 | 60, 52.7, 141.4 | 39, 15.2, 18.4 |

  Each worst frame is its worst terrain update (generation on the frame
  thread). The mean sits at the 60 Hz frame, so the stalls are the frames
  over 33.3 ms and more. `walk.json` moves by wall time, so on the HD 620 it
  covers about a tenth of lavapipe's distance; a walk moved by frame is
  proposed (`attic/goals-for-worldgen.md`, section 2).
  - Tooling: `engine.frame_us` limits at 66.7 and 100 ms too,
    `terrain.update_us` (the frame thread's time in the terrain's update),
    `scenarios/terrain/jump.json`, `tools/frame_baseline.sh`.
- **The plan** (`attic/goals-for-worldgen.md`: enough to
  plan the arcs, expected to change in contact with the code): arc 3 makes
  each Cartographer request a goal actor with the terrain as its client,
  run inline (v0.2.21), then cancelled by replanning (v0.2.22), then on
  one worker in lockstep under System (v0.2.23), with QSBR (v0.2.24); arc
  4 brings real workers, meshes straight into staging and priorities.
  Planning stays on the frame thread through arc 3; whether it moves, and
  who keeps the goal actors' bookkeeping, is v0.2.30's.
- **Found in today's code** (for arc 3): the 4 ms build budget is one
  request (and its meshing) a frame, requests taking 15 to 70 ms on
  average; choosing, generating, installing and meshing are one call, so
  nothing is ever in flight; a first chunk under a root is a chain of up
  to 5 requests; node, sibling set and render item ids are reused at once
  with no generation (seen samples arrive two or more frames later and can
  name a reused item, benign today); no digest of the trees or meshes
  exists.
- **Decided:** a goal actor per request, meshing inside its turn, a
  chain's links as dependencies; install at the start of each frame's
  update from in-flight marks and a list, targets checked by generation;
  generations on stored ids; determinism tried, not committed (digests on
  demand; lockstep as the replay reference).
- **Batching** isn't needed for terrain requests: the cheapest seen took
  5.5 ms on lavapipe, against microseconds to dispatch a goal actor; if
  anything requests are too coarse (up to 200 ms uncancellable), which
  v0.2.22 measures.
- **Acceptance 1–4:** the arcs rewritten; the baseline above; v0.2.21 and
  v0.2.22 agreed (2026-12-20); the only code is the
  baseline's (two frame-time limits, `terrain.update_us`,
  `scenarios/terrain/jump.json`, `tools/frame_baseline.sh`), Release
  ctest 37/37.

## v0.2.21: goal actors for terrain, inline (closed 2026-12-20)
- **a. GoalSource** (`src/goal_source.*`), single-threaded, to the design's
  draft: the four states and the withdrawn flag, registration with
  dependencies (a dependent of a Completed goal actor is listed too, so
  withdrawing it still reaches the dependent), the cascade, cleanups after
  withdrawal (a Running goal actor in a cleanup fatal until v0.2.24), pull
  ranked by effective priority then the client's cost, and `pullRandom` for
  tests. `src/slab.h`: a slab with generations. Tests: chain order, the
  cascade, priority without inversion, the fatal checks, 20 random graphs
  in random orders.
- **b, d, f. Requests as goal actors, inline:** `TerrainRequest` (a root, a
  re-mesh, or a set's masked children) owned by the tree in its slab; the
  target marked in flight (a node's or a set's `inFlight`) and listed; a
  chain registered at once, each link depending on the one above. The
  build installs what has completed before each choice, runs a runnable
  goal actor within the budget, and chooses a target only when nothing is
  runnable (one chain at a time, today's pace and order). The view installs
  at the start of its update, before release and the plan. A result whose
  target changed or went is dropped (`BuildStats::dropped`), its surface
  extremes kept. A goal actor is retired once nothing Pending depends on it.
  `Terrain::validate` checks the marks and the list; freeing a node or set
  clears its mark.
- **c. The mesher split:** `meshTerrainNode` (`src/terrain_node_mesh.*`,
  `src/node_meshes.h`), the pure half, run in the goal actor's turn with
  the draw node's occupancy; `TerrainView::installNodeMeshes`, the install
  half.
- **e. Generations** on node and set slots (`NodeRef`, `SetRef`,
  `Terrain::alive`; a reset octant node's moves on too). Item ids: the GPU
  writes the bare id into the seen samples, so in place of a generation a
  retired id is reused only 8 updates later, past the samples' lag.
- **Checked on the HD 620** (`tools/terrain_baseline.sh`, `--fixed-clock`,
  against `v0.2.20`): after a, c and e every capture identical; one
  deterministic change, `underground` making one more node for a probe (63
  against 62) and drawing 384 3D items against 379, which the reuse delay
  causes (a delay of 0 restores 62 and 379): a late sample no longer
  credits a reused item. After b, d and f, every capture still identical;
  made-by counts shift where results now land a frame after their request
  runs (`standing-ground-3d` sweep 102 against 114, `standing-mountains`
  sample3d 21 against 20 and sweep 98 against 101). A first run of
  `standing-far-field` differed by a turned camera (the mouse over the
  window on the owner's screen); run again, identical.
- Release and Debug ctest 37/37, no warnings.
- **g. Digests on demand** (`--digest-terrain`, logged at the run's end;
  never computed in play): `Terrain::mosaicDigest` (now `treesDigest`; every live node of both
  trees in box order: kind, box, intent, classification, surface, leaf,
  octant, meshed, drawn; no ids) and `TerrainView::meshDigest` (each live
  node's meshes hashed as they're installed, with digesting on: a 3D node's
  fine and coarse sub-cubes, a column node's slabs or surface).
  `tools/terrain_baseline.sh` passes the flag and prints both, and now
  takes an absolute path to the binary. Two runs on the HD 620: every
  digest and capture identical, though `ocean-horizon`'s made-by tags
  differ (sample2d 21 against 23, sample3d 13 against 11: the readback's
  timing on a real GPU), so the made-by counts are no exact check there
  and the digests are.

- **h. A walk moved by frame:** `walk.json`'s held W replaced by camera
  events every 10 frames from frame 120 to 720 along a fixed path (about
  550 units, the old walk's distance on lavapipe), so it covers the same
  ground on every machine. Two HD 620 runs give identical digests and
  captures. Release and Debug ctest 37/37 after g and h, no warnings.
- **Acceptance 4** (HD 620, Release, `tools/frame_baseline.sh`, one run
  each; v0.2.20 is `build-ref` run on the new walk, so the rows compare
  like for like; ms):

  | Case | Version | Frame mean | Frame max | > 16.7 | > 33.3 | > 66.7 | > 100 | Terrain update mean / max | Cube requests: n, mean, max | Column requests: n, mean, max |
  |---|---|---|---|---|---|---|---|---|---|---|
  | walk | v0.2.20 | 21.3 | 172.3 | 322 | 110 | 23 | 10 | 12.0 / 170.3 | 199, 33.5, 158.7 | 6, 19.5, 35.2 |
  | walk | v0.2.21 | 20.8 | 173.9 | 319 | 98 | 24 | 11 | 11.3 / 171.7 | 188, 32.9, 154.8 | 6, 18.1, 27.5 |
  | standing | v0.2.20 | 16.9 | 215.3 | 492 | 28 | 9 | 3 | 1.8 / 213.8 | 35, 52.4, 205.0 | 0 |
  | standing | v0.2.21 | 16.7 | 138.7 | 491 | 26 | 8 | 1 | 1.7 / 137.3 | 36, 45.4, 126.2 | 0 |
  | jump | v0.2.20 | 18.4 | 180.4 | 531 | 44 | 22 | 9 | 4.1 / 178.8 | 61, 55.1, 171.1 | 39, 17.3, 22.5 |
  | jump | v0.2.21 | 18.3 | 181.2 | 533 | 44 | 22 | 7 | 4.1 / 178.6 | 66, 50.3, 161.4 | 39, 17.7, 23.0 |

  No worse than v0.2.20: on the same walk v0.2.21 is a little lighter
  (98 frames over 33.3 ms against 110, within run-to-run noise), the worst
  frames still single requests on the frame thread. Against the old W-held
  walk (13 cube requests, 11 frames over 33.3 ms on the HD 620) the new
  walk covers its full distance, so it is the heavier case and replaces
  v0.2.20's walk row as the reference. The motion judged by the owner on
  the HD 620: fine, no obvious regression (2026-12-20).
- **Closed**: the terrain baselines' changes
  (`underground`'s 63 nodes and 384 items, the made-by shifts) accepted as
  sequencing changes at rough parity; the stored captures against
  `baseline/captures-1` go to the arc's headless check.

## v0.2.22: replanning and cancelling (closed 2026-12-21)
- **a. Registration from the plan** (complete): `step2D` and `step3D`'s pick-one
  replaced by a registration pass (`Terrain::registerWanted`: `plan2D`,
  `plan3D`), at the start of each build call and again whenever nothing
  allowed is runnable (installs lead to more). Every wanted 2D root and set
  and every wanted 3D leaf with no goal actor gets its chain, attaching to
  links already out (`makerOf`); a chain whose set is already in flight
  without its child waits (replacement is b's). Classes as GoalPriority
  (`Terrain::Rank`: 2D, eager, signals and swaps, sweep); within one, the
  pull's cost is the distance to `rankBox`, the nearest wanted node a link
  leads to, updated when a nearer leaf attaches, so the nearest chain still
  runs mostly to its end first. The 3D's share (`budget3DMs`) is a filter
  on the pull (`GoalSource::pull`'s `eligible`). The sweep unchanged: one
  chain a pass, only when nothing else is wanted and its credit isn't
  owing. `Terrain::beingMade` for tests. New test: two chunks wanted at
  once each get a chain in the same build, the nearer run first.
- **Checked on the HD 620** (`tools/terrain_baseline.sh` against v0.2.21's
  g runs): four captures identical, `ocean-horizon` differing faintly under
  the water (8/255, the scenario whose made-by counts already vary with the
  readback). Every digest differs: a capture waits for the terrain to be
  whole (`kTerrainWaitFrames`), so these digests are of settled terrain, and what
  settles differs with the order of making. Made-by and 3D items drawn at the
  end:

  | Scenario | sample2d | sample3d | sweep | 3D items | Cube requests |
  |---|---|---|---|---|---|
  | ocean-horizon | 21 → 24 | 13 → 12 | 70 → 68 | 124 → 116 | |
  | standing-far-field | 16 → 22 | 18 → 15 | 86 → 89 | 205 → 220 | |
  | standing-ground-3d | 17 → 24 | 19 → 18 | 102 → 107 | 196 → 222 | |
  | standing-mountains | 36 → 45 | 21 → 21 | 98 → 99 | 257 → 315 | |
  | underground | 5 → 3 | 0 → 0 | 7 → 7 | 384 → 384 | 77 → 89 |

  Eager and probe counts unchanged (underground's 63 probes). No node
  installed that its plan no longer wants (underground: 423 installs).
- **Sky through holes while underground fills in** (the owner saw it on
  the HD 620): frames captured without the capture's wait (a local change,
  not kept), sky pixels above the HUD every 2 frames on `--fixed-clock`.
  v0.2.21 shows holes from frame 30 to 58, peaking at 27,162 pixels at
  frame 40; after a, from frame 30 to 68, peaking at 19,440 at frame 48.
  Not a gap between a probe's removal and its node's mesh: `drawFlags`
  retires the probe and turns the node's items on in the same call (an
  earlier reading of a one-update gap was this lag in the check, not on
  screen), and holes hold for several frames. Most likely unmade leaves
  with no probe: the Surveyor flags one only wholly below the ground and
  beside a made node that isn't solid (`markFrontierProbes`). a changes
  which leaves wait, and how long.
- Release and Debug ctest 37/37, no warnings.
- **The Surveyor overhaul** (paused after a, built and settled the same
  day; design in `design/surveyor.md`, "Terrain: the trees, the turn and
  the draw"; record in `attic/surveyor-overhaul.md`): node state as types,
  octants as the children, secondary indexes, make before break (the
  underground holes during fill-in gone); one front door (signals, the
  step, validation and the replan score through the Surveyor); the trees
  private, two trees (`TerrainTree`, `Octree`) over one store with typed
  ids; the draw the Surveyor's own (`SurveyorDraw`, the former
  `RenderItems`), publishing a turn's uploads and a draw pass's changes,
  the signals as messages. Each step identical on the HD 620.
- **b. Withdrawal:** before each registration pass, every Pending goal
  actor leading to nothing wanted is withdrawn (its node gone or reset, or
  for the 3D no wanted leaf at or under it), the cascade's dependents
  unmarked and settled; each goal actor withdrawn once, as
  `model/GoalSource.tla` requires. In-flight marks on the children (what is
  about a child lives on the child): every node carries the mark of the goal
  actor making it, a children request keeps a reference to each node it
  makes, and the parent's children mark and split generation are gone; a
  chain needing a sibling no one is making registers its own request at
  once, so nothing waits to be created and no request is replaced. Counters
  `terrain.goals.{run,withdrawn,abandoned,dropped}`. Tests: the race each
  way (Pending, claimed, completed), a chain withdrawn under a held parent
  (no ground point drawn by nobody), a merged set's result dropped, not
  installed into the reused octants, every goal actor withdrawn mid-build
  (the trees' state unchanged).
- **c.** A result withdrawn after it completed (workers only) is dropped at
  install, its surface extremes kept.
- **d and e moved** (wait until the pipeline can fill): the install
  budget to v0.2.31 (inline, an install is 60 to 125 µs, one or two a
  frame: no burst), its PI controller and the request-splitting
  measurement to v0.2.33. `terrain.install_us`, `install_frame_us` and
  `installs_frame` kept.
- **Acceptance 3 restated** (no full determinism; the terrain
  follows what was seen): `--goal-order ranked|random:SEED`, the run going
  on until the terrain is whole and validating at its end. Every standing
  baseline and the walk, in the ranked order and three random ones, ends
  whole and valid, nothing remade, nothing in flight; each order repeats
  by its seed, the digests differ between orders.
- **Invariant 9 closed** (found by that end-of-run check, older than
  v0.2.22): proven-air octants given Full by a later plan (a certain node
  takes the rung at its centre) were meshed leaves not at their rung's
  size. A certain node is now at its rung's size at any wanted detail, so
  a proven solid leaf at Full can't be left undrawn. Validation reports
  name a node's state.
- **Measured on the HD 620** (`--fixed-clock`, against the tree before b):
  requests and the frame the whole plan is staged by, b as first built
  (replacement) and then revised (marks on the children), in
  `versions.md`; the flat 40 ms a request overstates small requests'
  cost. Captures as before b but for 3 pixels at 1/255 on
  `ocean-horizon`; every baseline digest but `underground`'s changes. One
  `standing-far-field` run of about ten ended with a turned view and
  another digest and didn't repeat; likely the mouse over the window, as
  in v0.2.21 g.
- **Also:** no "mosaic" (the trees' digest is `treesDigest`; the docs say
  the drawn nodes or the trees' state); the item table's barriers cover
  the preview ghosts' vertex shader (`ghost.vert` reads it by address);
  `proposals/adl-n-flicker.md`, what the owner's tests on an Intel ADL-N
  ruled out.
- Release and Debug ctest 37/37, no warnings. The owner judged the motion
  on the HD 620 fine. Criterion 3's stored captures go to the arc's
  headless check.

## v0.2.23: the Dispenser with one worker in lockstep (closed 2026-12-25)
- **a. Checking a world at idle** (`proposals/world-compatibility.md`):
  `--check-world` (one tree in depth from what nodes keep: bounds across
  levels and against the column over a cube node within the strata's
  margin, the declared limits, proven nodes against their descendants,
  meshes within their nodes, boxes made again with other data in the run)
  and `--write-world FILE` with `tools/compare_worlds.py` (each made node's
  data digest kept on it while recording; two runs compared part by part,
  coverage by size, the merged tree's bounds), both after `validate`.
  Found `Terrain::columnOver` answering a large cube node by the column at
  its corner (fixed). `--validate-every N`, and validate only when asked;
  `Terrain::exposed` walked per face (validate 59 to about 10 ms
  in Debug, 3.0 to 1.3 in Release).
- **a2. The halts' TLA+ model** (`model/Halts.tla`, OpenJDK 25, TLC 1.8):
  no error with 1 to 3 workers and up to 6 intentions; four variants
  violated as expected; six probes reached.
- **b. The Dispenser and its source interface:** sources advertise and are
  pulled; each node keeps the halt flag and subtree in-flight count, the
  flag read at every pull; GoalSource a private source ranked by its
  client's cost.
- **c. One worker in lockstep:** a thread and a baton of two binary
  semaphores, one turn a handoff; every terrain turn runs on it.
- **d. The worker marker:** `worker::Turn` (the Dispenser), one named
  exception for the frame thread's synchronous height estimates
  (`TerrainSource::heightAt`, never generation), `worker::TestTurn` for
  tests and tools; `EntryScope` gone.
- **e. Shutdown and pause through System:** intentions handled in System's
  turn, halts with a continuation as the model settled; P pauses or
  resumes the terrain's making; a clean shutdown at exit.
- **f. Types and header gates:** `ParentTurn`, `ActorOwned<T, Key>`; the
  Dispenser's one instance in `dispenser.cpp` behind role headers
  (lifecycle, source, frame, system), checked by
  `tools/check_dispenser_headers.py` (one scheduler a host's
  threads).
- **g. ThreadSanitizer:** `BEACON_TSAN`, `build-tsan`, `tsan_concurrency`
  in ctest: no report, and a deliberately broken baton is caught.
- **Decided while planning:** verification asks exact equality only of
  each node's data, the rest invariants and metrics; lockstep a debugging
  configuration, repeatable in practice, audited at each arc's cleanup
  (`sim/concurrency-model`). No priority policy change.
- **Checked on the HD 620:** every step identical to before it on
  `--fixed-clock` (baselines, walk, jump); the terrain through the worker
  equal to the inline executor's (a test); the handoff's overhead not
  measurable against v0.2.22 (frame and terrain means within noise, two
  interleaved runs each). Release and Debug ctest 39/39, no warnings. The
  owner judged the motion fine.

## v0.2.24: reclamation (global QSBR) (closed 2026-12-25)
- **A light pass** (QSBR comes into full relevance with real
  multithreading and the shared world data it will free). Decided while
  planning: QSBR is for world data shared among threads; goal actors'
  cleanups its first users; tree node slots wait for persistent Bricks;
  render item ids keep their GPU-side reuse delay; the ticker and the frame
  thread's offline across its pacing wait come with free-running workers
  (v0.2.31).
- **The core** (`src/qsbr.{h,cpp}`), as `design/dispenser.md` and
  `model/QSBR.tla` have it: one grace-period counter G and one word a
  participant (0 offline), quiescent, offline and online points with their
  fences, `retire` tagging t = G + 1 after the unlink, attempts (one
  compare-and-swap step, then a scan of the online words), a drain at the
  end. The worker participates (offline waiting for the baton, an attempt
  as it is asked for work, quiescent at each turn's end) and the frame
  thread (quiescent at each frame's end).
- **Goal actors** retire through it (`dispenser_reclaim.h`): freed after a
  grace period, at once without a Dispenser or when a source goes; a build
  waits for its own retired cleanups before its storage goes.
- **Tests:** the ordering in the model's failing variants' shapes (they
  catch t = G at once); a stress test on real threads (60,000 borrows,
  4,001 retired and freed, no borrow of a freed object); both under
  ThreadSanitizer, quiet.
- **Checked on the HD 620:** the walk's 335 goal-actor cleanups retired and
  freed after a grace period; identical on `--fixed-clock` (baselines, walk,
  jump); frame means within noise of v0.2.23's. Release and Debug ctest
  39/39, no warnings. The owner judged the motion unchanged.

## v0.2.25: operations, goal and reclamation inspectors (closed 2026-12-25)
- **A light pass** (it comes into full relevance with overlapping workers,
  v0.2.31). Decided while planning: their own F1 tab, not more of the
  terrain tab (goal work isn't the terrain's); counts, not a list of live
  goal actors (that waits for real threads); telemetry metrics, so logs and
  baselines have them.
- **GoalSource's counts:** goal actors by state (pending, of them runnable,
  running, completed and abandoned until freed), kept as states change;
  totals since the start (registered, run, completed, abandoned before and
  after running, freed). `validate` checks them against the build's lists.
- **Wasted work:** a result run and then dropped as withdrawn counts its
  turn's time (`terrain.goals.dropped_us`, beside `terrain.goals.run_us`);
  the tab shows the share.
- **Reclamation:** QSBR keeps its oldest pending cleanup; G, pending, the
  most pending, the oldest's age in grace periods and in time, retired and
  freed; the Dispenser's batches and empty pulls.
- **F1's goals tab** shows them in sections; `scenarios/views/goals_tab.json`
  opens it in the headless check.
- **`--no-mouse`** (added while verifying): the real mouse ignored in
  scripted runs, which every tool now passes. A verification run had moved
  with jitter while nobody touched the input devices, and every digest
  differed; undisturbed runs of both builds matched.
- **Checked on the HD 620:** identical on `--fixed-clock` (baselines and
  their captures, walk, jump); the walk validated every frame broke nothing
  (1.3 ms mean). Release and Debug ctest 39/39, no warnings; ThreadSanitizer
  quiet. The owner judged the tab: it spikes with movement, then drains.

## v0.2.26: cleanup of arc 3 (closed 2026-12-26)
- **ctest's time:** the terrain tests now test several things on one built
  terrain. 25 cases run in turn on the settled "states test" scene, 6 on
  the filled one; the cave's frontier probes and coverage share a walk.
  Each case takes a node no earlier case took. `terrain_states` went from
  197 s to about 78 s in Release, one entry at a time; `terrain_tree` from
  105 to 99 s. Both are two ctest entries now, so `ctest -j4` takes about
  2 minutes in Release and 4 in Debug on the reference laptop (2 cores, 4
  threads). `TIMED()` and `BEACON_TEST_TIMES` show each test's time.
  Checks sharpened on the way: a gap count over no points fails; seen
  octants checks its stated property over 151 nodes; coarse first and
  withdraw-all judge only their own state. Five deliberate regressions,
  each applied alone, still fail a test, and a sixth that no test caught
  before (the memory table's count of held probes) now does.
- **The lockstep audit:** no determinism promise, and nothing built for
  one; the design's turn counts by a seeded draw, intentions tagged with
  ticks and viewpoints published at the handoff dropped. Under
  `--fixed-clock`, single-threaded, a run is a function of the frame
  number (requests counted, readbacks a fixed number of frames late after
  the fence, resolved by `atomicMax`), so runs repeat in practice.
  Lockstep stays as reduced concurrency for refactor checks; tests run in
  one mode each; how lockstep sits on the pool is v0.2.30's question.
- **The roadmap:** a worldgen increment is arc 5 (v0.2.40–), and the arcs
  after arc 4 moved up one (the final release is v0.2.80).
- **The design's status:** it captures our intentions at the time, open
  to adapting as building teaches us, never silently; rule 8's
  just-in-time detail covers the design docs too. Decision attributions
  removed outside the attic.
- **Typed ids** through the draw (`CubeId` keys, typed children and octant
  nodes from each tree); a dangling read of a temporary's octants caught
  on the way.
- **Open items** dispositioned (`versions.md`, v0.2.26 f); the docs, the
  glossary and the flag list brought up to date.
- **Checked:** identical on the HD 620 on `--fixed-clock` (baselines and
  captures, walk, jump) after the refactors; ctest 41/41 Release and
  Debug; the end-of-arc headless check on lavapipe 51/51 Release (7 min)
  and 52/52 Debug (8 min), the stored captures identical to
  `baseline/captures-1`.
