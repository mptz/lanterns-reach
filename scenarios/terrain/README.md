# Terrain scenarios

Terra's terrain (`world.generator: "terra"`; "toy" until v0.2.44), drawn as the two trees do
(`design/world-trees.md`): the quadtree's 2D out to the view radius
(triangles from the handover), and the octree's 3D, drawn as sub-cubes,
out to `reach3D`, with the 3D winning where it draws.

Each place has its own seed (chosen on v0.2.16's
worldwide noise field; viewpoints found with `.`), far from the origin
(x and y up to about 10⁹). Testing the engine, not the game.

- `far-field.json`: on a mountainside about 3,900 up, looking east over
  a wide valley to mountains and the horizon (2¹⁷ units out). Interactive;
  `--capture` gives it a run length. `beacon_tests --time-drawn-far-field`
  and `--time-3d` measure at its camera.
- `coast.json` (v0.2.14 step f): on a shore about 10 units above the sea,
  looking across the water to a far shore and a peak.
- `ocean-horizon.json`: at eye height (5) on open
  water, level, looking to the horizon; the haze's reference for the
  far edge of the world.
- `mountains.json` (v0.2.15 step k): on a ridge among mountains about
  6,150 up, looking across them.
- `seen.json` (v0.2.13, `gaps.json` until the gap picks went): its own place since
  v0.2.16, on a slope about 1,100 up, looking down across it, at 640×360, for
  `--check-seen` (ctest `seen_check`, Release, under Xvfb and lavapipe): the
  foreground gap that the seed leaves is filled by the seen samples and the probes
  (the gap picks went in octree step 6e), and the terrain must then go quiet. The
  haze's blur is off (v0.2.15): on lavapipe it shares the CPU with generation, and the
  check times the terrain. The background sweep is off too (`terrain.sweepRays` 0;
  octree step 6d): it keeps requesting until the 3D within the handover is whole, so
  it never goes quiet by this check's measure.
- `ground-3d.json`: near terraced ground about 530 up, mountains behind,
  the 3D filling the foreground.
- `walk.json` (v0.2.14 step g; moved by frame since v0.2.21 h):
  `ground-3d.json` at 640×360, the camera set every 10 frames from frame
  120 to 720 along a fixed path (about 550 units, lavapipe's old W-held
  walk), through every rung boundary, the same ground on every machine. Headless; run with `--dump-telemetry` for the chunks made by
  each source while walking (`terrain.made_by.*`), and in Debug for validation.
- `jump.json` (v0.2.20 f): `far-field.json`, J at frame 300 (about 7,100
  units across the valley, into unmade terrain), to frame 1,200. With
  `walk.json` and `baseline/standing-far-field.json`, the cases of
  `tools/frame_baseline.sh OUT_DIR [beacon]`: frame time, the frame
  thread's time in the terrain (its update before v0.2.32, `terrain.update_us`;
  its hand-off from then, `terrain.hand_off_us`) and the Cartographer's
  request times, on the wall clock.
- `underground.json`: the camera inside the ground (the frontier probes' and
  certain-solid chunks' case: much of what is wanted is solid or unseen).
  Interactive; the baseline's `underground.json` includes it.
- `baseline/`: the places above, standing still (each includes one), each run to 1,200
  frames (`ocean-horizon`, `standing-far-field`, `standing-ground-3d`,
  `standing-mountains`, `underground`). `tools/terrain_baseline.sh OUT_DIR`
  captures each one's last frame and telemetry, on `--fixed-clock` (the
  terrain's time the frame count, each request a fixed cost) in lockstep, so that on
  one machine and build a change that should move nothing can be checked
  with `tools/compare_captures.sh REF_DIR NEW_DIR`. They need a display and
  the GPU; they are not ctest cases.
