# Scenarios

A scenario is one JSON file that fully describes a run (v0.2.0): the world
and its scene, the camera, the window, what is shown, render and tool
settings, a timed input script, how long to run, and checks.

```
build-debug/beacon --scenario scenarios/test-scene.json        # interactive, in that state
build-debug/beacon --scenario scenarios/captures/overview.json --capture overview.png
build-debug/beacon --scenario scenarios/perf-1080p.json --gpu-report
build-debug/beacon --scenario scenarios/test-scene.json --check-absorbance
```

Without `--scenario`, `scenarios/start.json` runs: the terrain from a new
seed each run (a ULID, logged as `terrain seed "…"`; put it in `world.seed`
to go back), teleported to a random spot and standing on it (logged as
`started at x y z`). The remaining flags
are `--scenario`, `--capture`, `--capture-now`, `--gpu-report`,
`--count-fragments`, `--check-absorbance`, `--check-quads`, `--check-seen`,
`--fixed-clock` (the terrain on a frame clock, for repeatable captures),
`--lockstep` (one worker taking turns with the frame thread, for refactor
checks; free-running workers otherwise), `--workers N` (their count) and
`--worker-nice N` (their OS priority below normal, default 5),
`--fullscreen` (`window.fullscreen` overridden),
`--no-mouse` (the real mouse ignored, so a scripted run moves only as
scripted; the tools pass it), `--digest-terrain`, `--count-uncovered`,
`--goal-order ranked|random:SEED`, `--validate-every N`, `--check-world`,
`--write-world FILE` (the world checks: `tools/compare_worlds.py` compares
two written worlds), `--dump-terrain`, `--dump-seed`, `--dump-at`, `--log FILE`,
`--dump-telemetry FILE`, `--inject-fault NAME` (tests), `--blocks` and
`--check-blocks` (`src/main.cpp` describes each); every older flag is
rejected with the name of the field below that replaced it.

Unit-test fixtures (scenes for one mechanism each) are inline in the
tests or in `tests/fixtures/`, not here (v0.2.19).

**Unknown fields are errors**, at every level, with the field's path in the
message (`events[3].key: unknown key "Q1"`), as in block definitions.

## Files
- `start.json`: the default start (`world.randomSeed`, no camera: a random start).
- `test-scene.json`: the capture scene (v0.2.18 a), described below, with
  the overview camera and the `--check-absorbance` cases on the garden's
  glass. Written once by a generator script (baked noise, fixed seeds),
  not kept: edit the file itself from now on.
- `captures/*.json`: the stored captures, one lit view each of the test
  scene, run by `tools/headless_check.sh` into its output directory and
  compared against a baseline (`tools/capture_baseline.sh`,
  `tools/compare_captures.sh`). Every file here is a stored capture.
- `headless/*.json`: runs that `tools/headless_check.sh` makes but doesn't
  store, each an `include` of a capture: the comparison sets (`order_*`,
  `ghost_order_*`, `variant_run`, `quad_*`, `move_overview`), compared
  against each other, and the buffer views and overlays (`view_*`), run
  validation-clean and thrown away.
  None opens a screen or a text feature (`input`, `editSet`), so the
  captures show no text panels (v0.2.7).
- `views/all_views.json`: every screen and feature, with Right Alt held for
  the legend; `headless_check.sh` checks each was drawn, and writes its
  capture to `views/` for looking at, not for comparison.
  `views/terrain_tab.json`: F1's terrain tab over `terrain/seen.json`'s
  view, opened by name the same way (v0.2.18 c).
  `views/goals_tab.json`: F1's goals tab over the same view (v0.2.25 d).
- `one-frame.json`: one block, one frame (the missing-validation-layer
  test and the timeline-wait fault).
- `perf-1080p.json`: the test scene at 1920×1080 for 1,500 frames, for
  `--gpu-report` (v0.2.19; the v0.1.9 baseline measured the v0.1 scene).
- `soak-short.json`: the mesh pool soak, 100 items for 400 frames in 1 MiB
  pool buffers (`tools/headless_check.sh` runs it), on a scene of its own
  sized as the v0.1 scene's mesh was (v0.2.19), which the other soaks
  include; `soak-long.json`: 400
  items for 20,000 frames, by hand; `soak-1080p.json`: 400 items at
  1920×1080 for 1,500 frames, for `--gpu-report` (the placement A/B, with
  `render.poolMemory` `host` against `device`); `soak-1080p-host.json`:
  the same with the pool in host-visible memory.

## The test scene
`test-scene.json` fills the whole 64³ chunk (cells 0 to 63; x east, y
north, z up), sun fixed: stone to z 22, grass at z 23 (G), open above. It
has every block type players see except `probe`, in five districts:

- **The gallery** (north edge, y 54 to 63): a panel 2 wide and 6 high for
  each opaque block along y 62 to 63, a floor strip of each in front, logs
  along each axis and furnaces in six orientations (x 52 to 62, y 58).
- **The glass garden** (north-east, about x 34 to 63, y 20 to 50): glass
  runs of 1, 2 and 3 (the absorbance cases), the red, green and blue
  overlap, glass on stone and over air, inner corners, the grate in front
  of stone and glass, glow inside glass, a tall pane against the sky, and
  a 6 × 6 water pool over gravel with a glass wall.
- **The lamp hall** (south-east, x 34 to 63, y 0 to 18): stone brick
  walls, polished floor and roof, open to the west; lamps, glow, gold,
  grate, a furnace and rough stone inside.
- **The hills** (south-west, x 0 to 32, y 0 to 48): baked value noise,
  from 4 below G to about 11 above, grass over dirt, stone on steep
  steps, a small pond at the west edge; flat at the region's east and
  north edges and on a pad around (21.5, 9.5), where the ghost under glass
  is.
- **The cave**: overlapping blobs along a winding path with noise on their
  surface, from a mouth in the south face (x 44 to 51, z 5 to 10) up under
  the garden's edge toward the hills, sealed everywhere but the mouth;
  lamps, glow, a red glass column and a pool in a side pocket. It never
  reaches the hall's floor.

The stored captures (`captures/`): `overview` (from above the south-west
corner, the scene's own camera), `gallery` (grazing, along the wall),
`garden`, `hall` (resized to 900 × 500 at frame 60), `ghost_under_glass`
(a container preview through glass), `ghost_on_glass` (the X ghost against
glass) and `cave` (from outside the south face, into the mouth).

## Fields
All optional. Coordinates are world cells or positions (z up).

| Field | Meaning | Default |
|---|---|---|
| `include` | a scenario (path relative to this file) whose fields are the defaults; see below | — |
| `world.randomSeed` | Terra's terrain: a new seed each run in place of `world.seed`, a ULID (its text is the seed), logged as `terrain seed "…"` | false |
| `world.generator` | how the world's chunk is filled: `empty` (air; `scene` is applied on top). The world is one 64³ chunk, cells 0–63. `world.grid` (v0.1's dense grid) is rejected | `empty` |
| `terrain.rungRadius`, `terrain.handover`, `terrain.reach3D` | the rungs (`surveyor.h`; octree stage 4b, replacing `terrain.rungs`): the band of cell size c (1 to 16 units) reaches `rungRadius` × c; the handover is the 2D's (its level rule, its cap, the sweep's reach); cube roots are wanted within `reach3D`. Also on F3's Terrain tab | 256, 1024, 2048 |
| `render.slopeNormals` | `[start, end]`: coarse blocks' lighting normal blended from each face's axis toward the terrain's slope, none at `start` units, fully at `end` (v0.2.15 step d2). Also on F3's lighting tab | [256, 1024] |
| `terrain.farPixels` | far surfaces' tolerance in pixels at the reference screen (v0.2.15, `far_tolerance.h`): where the 2D beyond the 8-unit rung stops splitting, and how far its triangles may stray from its grid; read as nodes are made | 4 |
| `terrain.fineReach` | where 3D sub-cubes stop switching to fine when seen (octree step 5b, `surveyor.h`): within each rung's band, from half its radius r to r, coarse beyond `fineReach` × r/2; from 1 (always coarse) to 2 (fine to the band's edge) | 1.414 (√2) |
| `terrain.levelKFar` | the 2D's level rule from the handover on (octree step 6b, `surveyor.h`): its spacing at distance d is d / `levelKFar` there, d / 128 within it (the cap kept at 8); 128 is the rule throughout, as before; the default puts the 2D's 8-to-16 step at 1,448, with the 3D's | 90.5 (64√2) |
| `terrain.blockSpacingMax` | column nodes with a grid spacing above this are far surfaces, the rest blocks (v0.2.15, `far_tolerance.h`): 4, triangles from the handover (1,024); 8, blocks to the 8-unit rung (2,048); read as nodes are made | 4 |
| `terrain.splitLead` | the lead of a cube node's split (octree, unified nodes, `surveyor.h`): it splits within its children's fine reach plus this share of it, never past the band's radius, so the children are made before they are wanted; 0 to 0.5. A placeholder; the intent is the distance the viewer moves in a fixed time at the movement mode's top speed | 0.125 |
| `terrain.sweepRays` | rays a frame the background sweep casts from the viewpoint for each chain it may have out (the pool's workers less one; one in lockstep), out to the handover, for what no pixel has shown (octree step 6d); an integer from 0 (no sweep) to 256 | 4 |
| `terrain.gains` | Terra's terrain's `landmass` gain per tier, `{"near": g, "far": g}`, each in (0, 1] (v0.2.15, to judge by eye; set once, before anything is generated) | near 0.65, far 0.5 |
| `terrain.caveAbundance` | how much of the deep volume the caves carve: they cut where the caves field is under −this (v0.2.42 g3; `caveFloor` before); from −1 to 1 | 0.15 |
| `terrain.layers` | the soil's layers, `{"soil": [thickness, start, end], "subsoil": [...], "gravel": [...]}`, each optional: its thickness on flat ground, perpendicular to the surface (units, 0 to 16), and the slopes it thins over to none (degrees, 0 ≤ start < end ≤ 90); a layer under half a unit is absent; past every layer's band the ground is bare stone (v0.2.42 g1) | soil `[1.5, 25, 35]`, subsoil `[2.5, 30, 40]`, gravel `[4.5, 37, 47]` |
| `terrain.taper` | g, the weight of horizontal distance against depth in the distance from a cell to its nearest surface point (v0.2.42 g2): the higher, the faster the layers pinch out toward a cliff's face; above 1, to 16 | 3 |
| `terrain.scree` | the gravel laid on gentle ground at the foot of steep ground rising beside it (units, thinning to nothing over 4 columns); 0 to 16 | 2 |
| `terrain.stoneLine` | `[height, noise, blend]` units: above the stone line (its height wobbling by ± noise, blended over `blend`) the ground is bare stone; one height everywhere until climate | `[3000, 300, 400]` |
| `terrain.erosion` | Terra's terrain's weathering of `landmass` (v0.2.15 step h): `decay` [0, 0.999], `at` [−8, 8] (E/σ at the factor's middle), `spread` (0, 8], and `contrast`, an object keyed by landmass wavelength (`"262144"` down to `"4"`, powers of two) to a contrast in [0, 1); each optional | decay 0.6, at 0, spread 2.5; contrast 0 for 262,144 and 131,072, 0.5 for 65,536, 0.86 for 32,768 to 4,096, 0.75, 0.7 for 2,048 and 1,024, 0.9 from 512 down |
| `terrain.mountains` | Terra's terrain's ridged ranges (v0.2.15 steps h and j): `height` [0, 20000] (0: none), `talus` [0, 5000], `strength` [0, 1], `triggerHeight` [0, 20000], `triggerLevel` [−1, 1], `continentGain` [0, 20], `continentLevel` [−20000, 20000], `lift` an integer 0 to 9; each optional | 5500, 300, 0.25, 6000, 0.9, 4, 2000, 2 |
| `terrain.terraces` | Terra's terrain's per-octave terracing (being tuned): `k` [0, 4] (0: none), `riser` (0, 1], `atF` [−8, 8], `spreadF` (0, 8], `atR` [−1, 2], `spreadR` (0, 2], `decay` [0, 0.999], `top` [4, 262144], `windingF` three integers in [0, 3], `windingR` two, `blend` (0, 1]; each optional | 0.5, 0.1, 0.7, 0.5, 0.75, 0.2, 0.6, 65536, [0, 2, 3], [0, 1], 0.1 |
| `scene` | a list of operations, applied in order as one edit set: `{"fill": type, "from": [x,y,z], "to": [x,y,z]}` (inclusive box) or `{"place": type, "at": [x,y,z], "rotation": r}` (`r` the rotation index 0–23, canonicalized; default 0). Type `"air"` clears. A missing block type is skipped with one warning | empty |
| `camera.pos`, `camera.look` | eye position and look-at point. No default view: the chunk world requires `pos` (a file without it fails to load; `test-scene.json` gives its overview); on Terra's terrain without `pos` the start is random, as `?` teleports (x and y within ±10⁹, standing on the surface at eye height). Without `look`, east and level. On terrain the start position is logged as `started at x y z` | — |
| `window.size` | `[width, height]` at start | [1280, 720] |
| `window.fullscreen` | `true`: fullscreen on the primary monitor at its current mode; `[width, height]`: at the video mode nearest that size (a mode change); `--fullscreen` overrides it, F11 toggles it | false |
| `window.resize` | `{"frame": n, "size": [w, h]}`: resize at frame n | — |
| `view.buffer` | the F2 view: `lit`, `albedo`, `normal`, `depth`, `roughmetal`, `material`, `variant` | `lit` |
| `view.screens` | developer screens open at start (`src/dev_views.h`): `stats` (F1), `tuning` (F3), `inspector` (F4), `launcher` (F5) | none |
| `view.features` | developer features on at start (Right Alt + the letter): `wireframe` (W), `orientation` (O), `lightGizmos` (L), `heatmap` (H), `targeting` (T), `input` (I), `editSet` (E), `bounds` (B). Only `input` and `editSet` are text panels | none |
| `view.tabs` | a tab to show per open screen, selected once at the start: `{"stats": "render"}`. Each screen's tabs are `src/dev_views.cpp`'s list: `stats`: `frame`, `render`, `meshes & pool`, `world`, `terrain`, `input`; `tuning`: `lighting`, `haze`, `translucency`, `terrain`. The run fails if the tab was never drawn | none |
| `view.preview` | preview mode (Q) | false |
| `render.anisotropy` | cap on the block sampler's anisotropy (1 = off) | the device's, ≤ 16 |
| `render.variants` | random/matched tiles (false: tile 0, for timing) | true |
| `render.cull` | view-frustum culling (false: every resident item drawn, for A/B) | true |
| `render.ao` | voxel ambient occlusion (`render/voxel-ao`; false: off, for A/B; also `--no-ao`) | true |
| `render.glassFrames` | connected-glass frames | true |
| `render.momentBias` | MBOIT moment bias | 5e-4 |
| `render.faceOrder` | translucent face order: `forward`, `reverse`, `shuffle:<seed>` | as built |
| `render.oitView` | F9: 0 off, 1 absorbance, 2 moments b1 b2, 3 moments b3 b4 | 0 |
| `render.soak` | the mesh pool soak (v0.2.6): `{"copies": n, "churn": c, "seed": s, "compact": b, "floor": f, "poolBufferKiB": k}`: n render items besides the world's (copies of its mesh on a grid of chunks around it, sizes spread by a seeded fraction of its quads repeated up to 64 times), c of them replaced or retired a frame on average; `compact` moves ranges while the worst buffer's contiguity is below `floor`; `poolBufferKiB` sizes the pool buffers (0: 64 MiB). A report at exit | none |
| `render.poolMemory` | `device` or `host`: where pool buffers live (`host`: host-visible system memory, the placement A/B) | `device` |
| `render.moveEvery` | move the world's mesh to a newly allocated pool range every n frames, by a GPU copy (v0.2.6; tests the move: the image must not change) | 0 (never) |
| `render.mesher` | how chunks are meshed: `greedy` (bitmask mesher, coplanar faces of equal appearance merged), `unmerged` (the same path, one quad per face), `per-cell` (the reference rule). `render.mergedQuad` (v0.1.8's harness) is rejected | `greedy` |
| `tools.patch`, `tools.consume` | the held container's patch size N (1–9) and the survival consumption rule | 1, false |
| `events` | the timed input script (below) | none |
| `frames` | run this many frames, then exit | see below |
| `checks.absorbance` | `--check-absorbance` cases: `{"name", "eye", "look", "cubes": [{"at", "type"}]}`, the translucent cells the centre pixel's ray crosses | none |

**Events** go through the intention layer like real input. Each has a
`frame` and one of:
- `"key": k`: press at `frame`, release at `frame + 1`; `k` is a–z, 0–9,
  F1–F12 or `right_alt`;
- `"hold": k, "until": m`: press at `frame`, release at `m`;
- `"click": b`: `left`, `right` or `middle`, pressed for one frame;
- `"wheel": d`: `up` or `down`, one step;
- `"turn": deg, "until": m`: the camera's yaw turned by `deg` a frame (+ to
  the left), from `frame` until `m` (by frame, not time; it doesn't go
  through the intention layer).
- `"camera": {"pos": p, "look": l}`: the camera moved to `p`, looking at
  `l`, at `frame` (v0.2.18 a: one run acting at several places; not
  through the intention layer, and takes no `shift`).

Any event but `camera` may add `"shift": true`.

**Run length:** `frames` if given. Otherwise, with `--capture`, 20 frames past
the last press (60 past a resize, so the new size settles), at least 60;
without `--capture`, the run is interactive and ends when the window closes.

**`include`:** the included scenario is read first; this file's fields then
override it. `scene` appends (a shot can add blocks to the scene it
includes); `camera`, `window`, `view`, `render` and `tools` override field by
field; `events`, `frames`, `checks` and `world` replace. Includes nest (up to
8 deep).

**`--check-absorbance` pairs:** the first four cases are two pairs checked
together: 3 blocks against 1 (transmittance ratio exp(−2σ), σ of case 0's
glass), and glass on stone against glass over air (equal).
