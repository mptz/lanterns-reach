# Terrain scenarios (v0.2.12)

Terra's toy terrain (`world.generator: "toy"`), planned once around the
camera, 2D everywhere, drawn as blocks at each tile's spacing.

- `far-field.json`: on land about 585 units up, looking east across the
  far field to the horizon (2¹⁷ units out). Interactive; `--capture` gives
  it a run length (the terrain is uploaded by about frame 15).
- `coast.json` (v0.2.14 step f): on a coast 23 units above the sea, 30
  up, looking south-west over sea at least 3,000 units wide: water in the
  foreground (static water, translucent, out to `kOitFar`), the middle
  ground and the distance (opaque water: coarse 3D and the 2D), with
  islands. Interactive; `--capture` gives it a run length.
- `gaps.json` (v0.2.13): `far-field.json`'s view at 640×360, for
  `--check-gaps` (ctest `gaps_check`, Release, under Xvfb and lavapipe):
  the foreground gap that the seed leaves is filled by the signals, which
  must then go quiet. The haze's blur is off (v0.2.15): on lavapipe it
  shares the CPU with generation, and the check times the signals.
- `walk.json` (v0.2.14 step g): `ground-3d.json` at 640×360, W held from
  frame 120 to 720 (about 550 units on lavapipe), through every rung
  boundary. Headless; run with `--dump-telemetry` for the gaps while
  walking (`render.gap_candidates_frame`), and in Debug for validation.
