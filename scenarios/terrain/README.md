# Terrain scenarios (v0.2.12)

Terra's toy terrain (`world.generator: "toy"`), planned once around the
camera, 2D everywhere, drawn as blocks at each tile's spacing.

- `far-field.json`: on land about 585 units up, looking east across the
  far field to the horizon (2¹⁷ units out). Interactive; `--capture` gives
  it a run length (the terrain is uploaded by about frame 15).
- `gaps.json` (v0.2.13): `far-field.json`'s view at 640×360, for
  `--check-gaps` (ctest `gaps_check`, Release, under Xvfb and lavapipe):
  the foreground gap that the seed leaves is filled by the signals, which
  must then go quiet.
