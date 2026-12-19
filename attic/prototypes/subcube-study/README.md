# The sub-cube study (octree overhaul, plan step 1; retired 2026-12-12)

The measurement behind `attic/octree-overhaul-history.md`'s plan step 1, taken
out of the build when step 4 made sub-cubes real (owner: kept here, since
the `octree` branch may never be pushed). Not built; for reference.

- `subcube_study.{h,cpp}`: per 3D node, 8 octant items with coarse meshes
  held, the renderer's visibility bits as the "seen" oracle, a report of
  today's items and quads against the proposal's estimate (and quads below
  the surface, by depth and by octant), and a swap of the estimate into
  the renderer for `--gpu-report`. Its octant split and downsampling moved
  to `src/sub_cubes.{h,cpp}`.
- `hooks.patch`: how it was wired in (`terrain.subcubeStudy` in the
  scenario, `TerrainView::setSubcubeStudy`/`studySwap`, the app's quiet
  wait, report and swap), as committed in 7ce52e5.
- `scenarios/`: the three places at 8 headings each, with and without the
  study.

The results are in the proposal's plan step 1.
