# The verdict matrix (octree overhaul, after plan step 5b; 2026-12-12)

`main` against `octree` on the HD 620, Release, one run per view, the two
builds alternating. Results in `attic/octree-overhaul-history.md`, "Verdict
matrix".

- `spots.py`: the views (owner, 2026-12-12: near the ground, as in play):
  per place, 4 spots within 2,000 feet of its scenario's camera, on land,
  each a quadrant's point nearest the land's median height and at least
  500 feet out, at eye height (5) and level, headings 0/45/90/135 and
  their opposites. Heights from `beacon_tests --standing-height`.
- `scenarios/`: those 24 views (1,200 frames, 1280×720) and a walk per
  place (from its first spot at 0°, `w` held frames 120–900, `=` landing
  every 8 frames). Absolute paths to this checkout's `scenarios/terrain/`.
- `run.sh`: both builds (`main` from a worktree at /tmp/mainwt), the
  views, then the walks twice; `sum.py stand|walk`: the tables.
- `relief.py`: each place's camera ground against the land within 2,000
  feet (min, median, max, and the camera's rank), from the same heights.
- `turn/`: per place, a view from its scenario's camera turning 1.5° a
  frame for frames 600–840 and the same view standing (octree step 6a's
  turn measurements); `turn/run.sh` runs each twice.
