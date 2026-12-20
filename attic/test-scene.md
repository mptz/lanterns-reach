# A 64³ test scene and at most ten lavapipe captures (proposal)

Status: **decided and built** (owner, 2026-12-19; closed with v0.2.18, 2026-12-20). Step: v0.2.18,
capture curation (`versions.md`). The owner asked first to shrink what a
reference set is, and decided the references are rebuilt from a tagged
commit rather than stored (section 5). Once built, the scene's layout
goes to `scenarios/README.md`, the capture list to
`tools/headless_check.sh` and `versions.md`, and this file to `attic/`.

**As built** (2026-12-20; `scenarios/README.md` has the scene): the
workbench (district D) and the placements capture (image 5) are dropped,
the captures being for rendering (owner, 2026-12-20), so **seven images**
are stored and three slots are spare. District D is noise hills instead,
baked into the scene, and the cave is a winding, noise-roughened tunnel
rather than a box. Sections 3 and 4 below are the plan as decided.

## 1. Where things stand

- `tools/headless_check.sh` writes **57 captures** on lavapipe: 43 single
  shots, one for each `scenarios/headless/*.json` outside the comparison
  sets, and 14 in the comparison sets (`move_walls`, `variant_run` twice,
  four `quad_*`, five `order_*`, two `ghost_order_*`). All but two
  include `scenarios/v0.1-scene.json`, which fills a 32 × 32 corner of
  the 64³ chunk to z 23.
- `--capture` writes PNGs with stored (uncompressed) deflate
  (`src/png_write.h`): every 1280 × 720 capture is **2.77 MB**, so a set
  is about **158 MB**.
- The v0.1 scene has 12 of the 23 block types players can see. Missing:
  `brick`, `gold`, `grate` (only in `cutout.json`'s own scene),
  `polished_stone`, `rough_stone`, `static_water` and `opaque_water_1`
  to `_5`. So no capture shows a metallic block lit by the sun or a
  lamp, except `grate` in `cutout`.

## 2. What the captures are for

**Unexpected regressions in what the player sees** (owner, 2026-12-19).
So each image is a lit view of the scene as played, and each is one
capture of one run: no stitching or tiling to fit more into the budget.
Left out, and why (owner, 2026-12-19):

- **Intermediate buffers** (albedo, normal, depth, material, roughmetal,
  variant, the OIT views) feed the lit image. A regression in one shows
  up there, or doesn't matter to the player.
- **Developer overlays** (wireframe, orientation, light gizmos, heatmap,
  bounds) are about function, not appearance. If they break they get
  fixed, but their look isn't preserved.
- **`probe`** is the terrain's implementation, not intended appearance.

What else runs:

- **Property comparisons** compare runs against each other, not against
  a reference: order invariance, the variant runs, merged against
  per-cell quads, and the moved mesh. Each runs at one of the stored
  views (the variant and merged-quad pairs in the variant buffer, as
  today), and its extra runs are compared and thrown away. They don't
  count toward the ten.
- **The buffer views and overlays still run, unstored:** each is opened
  in one run (validation clean, exit 0), as `all_views` does for the
  screens and features, but its image isn't kept or compared.
- **Checks that aren't images are unchanged:** absorbance, quad
  unpacking, every view by name (`all_views`, for looking at), the soak,
  the fault reports and the validation-layer check.

**Each image serves several purposes** (owner, 2026-12-19): the views are
arranged so that one capture covers several features, as the table in
section 4 shows.

## 3. The scene

`scenarios/test-scene.json`: the whole 64³ chunk (cells 0 to 63, x east,
y north, z up), sun fixed. Stone from z 0 to 22, grass at z 23, open
above to z 63 for structures and sky. Five districts, so that each
capture looks at one or two and the overview sees them all. The
coordinates are approximate and get fixed when it is built, judged on
the first captures.

- **A. The gallery** (north edge, y 52 to 63, the whole width). A wall
  along y 62 to 63 of panels, 2 wide and 6 high, one for every opaque
  block: `stone`, `dirt`, `grass`, `gravel`, `brick`, `stone_brick`,
  `polished_stone`, `rough_stone`, `gold`, `lamp`, and `opaque_water_1`
  to `_5`. In front, floor strips 4 deep of the same blocks, so the
  random sets, `gravel`'s matched edges and the rough and polished pair
  are seen at grazing angles. Log columns along each axis, and the
  furnaces in the six orientations the v0.1 scene has (rotations 0, 1,
  2, 3, 12 and 8).
- **B. The glass garden** (north-east, about x 34 to 63, y 20 to 50).
  Glass runs of 1, 2 and 3 along an axis (the absorbance cases, moved
  here from the v0.1 scene), the overlapping red, green and blue block,
  glass on stone and glass over air, the inner-corner shapes from
  `glass_corners`, `grate` in front of stone and glass (`cutout`), glow
  inside glass, a tall pane against the sky, and a `static_water` pool
  6 × 6 and 3 deep over gravel, with a glass wall along one side.
- **C. The lamp hall** (south-east, about x 34 to 63, y 0 to 18). A
  roofed hall: `stone_brick` walls, a `polished_stone` roof and floor,
  open to the west. Inside are lamps, glow, `gold` blocks, `grate` and a
  furnace, so metals, emissive faces and specular highlights are lit by
  point lights more than by the sun.
- **D. The workbench** (south-west, about x 0 to 30, y 0 to 30). Flat
  ground with targets for the scripted interactions in image 5: a dirt
  mound for breaking and the shovel, a wall for placing on, and a row of
  stations for the container modes. Beside it, a glass block over a
  stone floor and a glass block in front of a wall, for the two ghosts
  (images 6 and 7).
- **E. The cave** under the hall, about x 40 to 56 and z 4 to 12. It
  opens through the chunk's south face (y 0) and is lit by one lamp and
  a glow block, with a pane of glass and a little water inside.

All 23 block types players see appear: the opaque ones in the gallery,
and the glass, `grate`, `glow` and `static_water` in the garden.

## 4. Eight images, two slots spare

| # | Image | What it covers | Replaces (today's captures) | Property runs at this view |
|---|---|---|---|---|
| 1 | **Overview, lit.** From above the south-west corner, outside the chunk, all five districts, the sky, the crosshair on a block (its targeting outline), the hotbars. | the lit image as a whole, far floor and texture filtering at distance, sky, the HUD | `lit`, `start_targeting`, `floor_far` | merged vs per-cell quads (lit and variant); the mesh moved every frame |
| 2 | **The gallery, grazing.** A low eye at its west end, looking east along the wall and floor strips. | every opaque texture, random and matched sets, rough against polished, grazing angles, logs, furnaces in every orientation | `walls`, `walls_grazing`, `floor_grazing`, `stone_brick_wall`, `log_columns`, `gravel_floor` | variant runs a and b identical (variant) |
| 3 | **The glass garden, lit.** Looking across the pool and through the glass runs toward the sky. | translucency, glass over glass, inner corners, cutout in front of glass, glass against sky, water and glass together | `translucency`, `glass_wall`, `glass_sky`, `glass_corners`, `cutout` | order: forward, reverse, three shuffles |
| 4 | **The lamp hall, lit, after a resize** (1280 × 720 to 900 × 500 at frame 60). | point lights, emission, metals and specular, a polished floor's reflections of the lamps, swapchain resize and the image at a new aspect | `resize` (new: gold and grate under a lamp) | — |
| 5 | **Placements.** One scripted run at the workbench: break, furnace on the floor and on a wall, log on a wall, the X ghost and shift-place, shovel, wrench, each container mode placing at its station, patch and consume, the hotbar actions. It ends looking over all the results. | interaction results, every orientation placed, container modes, hotbar state | `break`, `floor_furnace`, `wall_furnace`, `wall_log`, `xghost`, `xghost_shift_place`, `shovel`, `wrench`, `hotbar`, `container_inorder`, `_match`, `_patch`, `_random`, `_sequence`, `_weighted` | — |
| 6 | **A ghost under glass.** A container pattern's preview seen through a glass block, the hotbar at its edge slot. | the preview through translucency, a container preview, the hotbar's edge | `ghost_under_glass`, `hotbars_edges` | ghost order: forward, reverse |
| 7 | **A ghost in front of glass.** The X ghost (a rotated single-block preview) against a glass block, with the pool and the lit glass runs behind, the targeting outline on the glass. | the preview over translucency, a rotated preview, the outline on glass, glass and water behind it | `ghost_on_glass` | — |
| 8 | **Below and the chunk's edge.** From outside the south face, low, into the cave mouth and up at the overhang. | bottom and side faces at the chunk boundary, a scene lit only by point lights, glass and water lit by them | `below` | — |

Run but not stored (section 2): `albedo`, `normal`, `depth`, `material`,
`roughmetal`, `walls_variant`, `oit_absorbance`, `oit_moments`,
`overlays`, `lighting`.

The two spare slots are kept for what later releases add.

### What it takes
- **A camera event** (`{"frame": N, "camera": {"pos", "look"}}`). Image 5
  needs it: today one run can only target what is under the crosshair
  of one camera. It's a small addition to `scenario.cpp` and the app's
  event loop.

### What is lost
- **Intermediate buffers and overlays** are no longer compared (section
  2): a change that doesn't reach a lit image goes unseen.
- **Container modes:** each mode's preview is no longer captured, only
  what it placed. A bug in one mode's preview alone, where placement is
  right, would go unseen. Image 6 keeps one mode's preview.
- **Hotbar actions:** the steps in `hotbar.json` (middle-click pick,
  `f`, wheel, shift-`h`) are checked only by their end state in image
  5, not one at a time.

## 5. The references: rebuilt from a tag, not stored

**Decided** (owner, 2026-12-19): reference images aren't stored in the
repository or anywhere else shared, to stay within GitHub's free-tier
bandwidth as the set grows again. A tag names the commit whose captures
are the reference, and they are built from it into `build-capture/` when
needed, which should be rare. The convention:

- **The tag** (owner, 2026-12-19): annotated, `baseline/captures-N`, N
  counting up from 1, beside the `vX.Y.Z` and `archive/<branch>` tags.
  The newest such tag is the reference. Its message carries the
  provenance: why the baseline moved, the images that changed and how,
  the project version, and the compiler and Mesa versions the captures
  were reviewed under.
- **Building it:** a tool (`tools/capture_baseline.sh`) checks the tag
  out as a git worktree under `build-capture/`, builds it, and runs the
  tag's own capture set with the tag's own scenarios, into
  `build-capture/<tag>/`. The capture set and scenarios come from the
  tag, so a reference is always what that commit drew.
- **Always Release** (owner, 2026-12-19), for speed on lavapipe. The
  captures compared with it come from a Release build too, so the build
  type never explains a difference. The Debug headless check keeps its
  validation, property comparisons and unstored runs.
- **Caching:** it rebuilds only if `build-capture/<tag>/` is missing, or
  was built with a different compiler or Mesa version (recorded in a
  file beside the captures). Lavapipe output has repeated exactly on one
  machine and driver, but nothing promises it across Mesa versions, so a driver update means rebuilding the
  reference before trusting a comparison.
- **Comparing:** `tools/compare_captures.sh build-capture/<tag>
  <new captures>`, as now.
- **Rebaselining** is the one reviewed step the roadmap's claim asks
  for: the changed images are looked at, then a new
  `baseline/captures-N` is tagged on the commit that changed them.
- **Compression** is no longer needed for this: nothing is uploaded, and
  eight captures are 22 MB locally.

## 6. Later (owner, 2026-12-19)

Once the new scene and its captures are settled, the unit tests and the
performance baseline move to it from `v0.1-scene.json` too
(`perf-1080p.json`, `soak-short.json`, `one-frame.json`,
`all_views.json` and five unit-test files), so they cover the full block
inventory in a current scene.
