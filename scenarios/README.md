# Scenarios

A scenario is one JSON file that fully describes a run (v0.2.0): the world
and its scene, the camera, the window, what is shown, render and tool
settings, a timed input script, how long to run, and checks.

```
build-debug/beacon --scenario scenarios/v0.1-scene.json        # interactive, in that state
build-debug/beacon --scenario scenarios/headless/lit.json --capture lit.png
build-debug/beacon --scenario scenarios/perf-1080p.json --gpu-report
build-debug/beacon --scenario scenarios/v0.1-scene.json --check-absorbance
```

Without `--scenario`, `scenarios/start.json` runs: the terrain from a new
seed each run (a ULID, logged as `terrain seed "…"`; put it in `world.seed`
to go back), teleported to a random spot and standing on it (logged as
`started at x y z`). The remaining flags
are `--scenario`, `--capture`, `--gpu-report`, `--check-absorbance`,
`--check-quads`, `--check-seen`, `--fixed-clock` (the terrain on a frame clock, for repeatable captures), `--log FILE`, `--dump-telemetry FILE`, `--inject-fault NAME` (tests), `--blocks`
and `--check-blocks` (`src/main.cpp` describes each); every older flag is rejected with the name
of the field below that replaced it.

**Unknown fields are errors**, at every level, with the field's path in the
message (`events[3].key: unknown key "Q1"`), as in block definitions.

## Files
- `start.json`: the default start (`world.randomSeed`, no camera: a random start).
- `v0.1-scene.json`: the v0.1 test world (was `src/scene.cpp`), the start
  view, and the `--check-absorbance` cases.
- `headless/*.json`: one per `tools/headless_check.sh` shot; each includes
  the v0.1 scene and adds a camera, a view and events, except
  `glass_corners` (glass shapes with inner corners) and `cutout` (the grate
  in front of stone and glass), which build small scenes of their own
  (v0.2.5). The comparison sets
  (`order_*`, `ghost_order_*`, `variant_run`, `quad_*`) are run in pairs by
  the script.
  They open no screens and no text features (`input`, `editSet`), so the
  compared captures show no text panels (v0.2.7).
- `views/all_views.json`: every screen and feature, with Right Alt held for
  the legend; `headless_check.sh` checks each was drawn, and writes its
  capture to `views/` for looking at, not for comparison.
- `one-frame.json`: runs one frame (the missing-validation-layer test).
- `perf-1080p.json`: the v0.1 scene at 1920×1080 for 1,500 frames, for
  `--gpu-report` (the v0.1.9 baseline's setup).
- `soak-short.json`: the mesh pool soak, 100 items for 400 frames in 1 MiB
  pool buffers (`tools/headless_check.sh` runs it); `soak-long.json`: 400
  items for 20,000 frames, by hand; `soak-1080p.json`: 400 items at
  1920×1080 for 1,500 frames, for `--gpu-report` (the placement A/B, with
  `render.poolMemory` `host` against `device`); `soak-1080p-host.json`:
  the same with the pool in host-visible memory.

## Fields
All optional. Coordinates are world cells or positions (z up).

| Field | Meaning | Default |
|---|---|---|
| `include` | a scenario (path relative to this file) whose fields are the defaults; see below | — |
| `world.randomSeed` | the toy terrain: a new seed each run in place of `world.seed`, a ULID (its text is the seed), logged as `terrain seed "…"` | false |
| `world.generator` | how the world's chunk is filled: `empty` (air; `scene` is applied on top). The world is one 64³ chunk, cells 0–63. `world.grid` (v0.1's dense grid) is rejected | `empty` |
| `terrain.rungRadius`, `terrain.handover`, `terrain.reach3D` | the rungs (`surveyor.h`; octree stage 4b, replacing `terrain.rungs`): the band of cell size c (1 to 16 units) reaches `rungRadius` × c; the handover is the 2D's (its level rule, its cap, the sweep's reach); cube roots are wanted within `reach3D`. Also on F3's Terrain tab | 256, 1024, 2048 |
| `render.slopeNormals` | `[start, end]`: coarse blocks' lighting normal blended from each face's axis toward the terrain's slope, none at `start` units, fully at `end` (v0.2.15 step d2). Also on F3's lighting tab | [256, 1024] |
| `terrain.farPixels` | far surfaces' tolerance in pixels at the reference screen (v0.2.15, `far_tolerance.h`): where the 2D beyond the 8-unit rung stops splitting, and how far its triangles may stray from its grid; read as nodes are made | 4 |
| `terrain.fineReach` | where 3D sub-cubes stop switching to fine when seen (octree step 5b, `surveyor.h`): within each rung's band, from half its radius r to r, coarse beyond `fineReach` × r/2; from 1 (always coarse) to 2 (fine to the band's edge) | 1.414 (√2) |
| `terrain.levelKFar` | the 2D's level rule from the handover on (octree step 6b, `surveyor.h`): its spacing at distance d is d / `levelKFar` there, d / 128 within it (the cap kept at 8); 128 is the rule throughout, as before; the default puts the 2D's 8-to-16 step at 1,448, with the 3D's | 90.5 (64√2) |
| `terrain.blockSpacingMax` | column nodes with a grid spacing above this are far surfaces, the rest blocks (v0.2.15, `far_tolerance.h`): 4, triangles from the handover (1,024; owner, 2026-12-05); 8, blocks to the 8-unit rung (2,048); read as nodes are made | 4 |
| `scene` | a list of operations, applied in order as one edit set: `{"fill": type, "from": [x,y,z], "to": [x,y,z]}` (inclusive box) or `{"place": type, "at": [x,y,z], "rotation": r}` (`r` the rotation index 0–23, canonicalized; default 0). Type `"air"` clears. A missing block type is skipped with one warning | empty |
| `camera.pos`, `camera.look` | eye position and look-at point. No default view: the chunk world requires `pos` (a file without it fails to load; `v0.1-scene.json` gives the v0.1 start view, (10, 10, 19) looking at (16, 16, 15)); on the toy terrain without `pos` the start is random, as `?` teleports (x and y within ±10⁹, standing on the surface at eye height). Without `look`, east and level. On terrain the start position is logged as `started at x y z` | — |
| `window.size` | `[width, height]` at start | [1280, 720] |
| `window.resize` | `{"frame": n, "size": [w, h]}`: resize at frame n | — |
| `view.buffer` | the F2 view: `lit`, `albedo`, `normal`, `depth`, `roughmetal`, `material`, `variant` | `lit` |
| `view.screens` | developer screens open at start (`src/dev_views.h`): `stats` (F1), `tuning` (F3), `inspector` (F4), `launcher` (F5) | none |
| `view.features` | developer features on at start (Right Alt + the letter): `wireframe` (W), `orientation` (O), `lightGizmos` (L), `heatmap` (H), `targeting` (T), `input` (I), `editSet` (E), `bounds` (B). Only `input` and `editSet` are text panels | none |
| `view.tabs` | a tab to show per open screen, selected once at the start: `{"stats": "GPU performance"}`. Each screen's tabs are `src/dev_views.cpp`'s list: `stats`: `frame`, `GPU performance`, `meshes & pool`, `world`, `input`; `tuning`: `lighting`, `haze`, `translucency`, `terrain`. The run fails if the tab was never drawn | none |
| `view.preview` | preview mode (Q) | false |
| `render.anisotropy` | cap on the block sampler's anisotropy (1 = off) | the device's, ≤ 16 |
| `render.variants` | random/matched tiles (false: tile 0, for timing) | true |
| `render.cull` | view-frustum culling (false: every resident item drawn, for A/B) | true |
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

Any event may add `"shift": true`.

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
