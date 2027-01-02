# Rendering

Rendering architecture: pipeline shape, G-buffer, transparency, anti-aliasing.
Everything here is presentation-layer (`light/visibility-only`,
`core/authority-derived-split`): nothing gameplay-authoritative reads it, so all
of it may vary by platform/quality setting and is reversible behind the
render graph (`engine/vulkan-abstraction`) — a wrong call costs a renderer
rewrite, never a sim change.

Target hardware: **desktop GPUs only.** Low-spec targets (e.g. Nintendo Switch,
mobile tilers) are explicitly out of scope, so the design spends memory and
bandwidth where it buys material richness and image quality.

## render/deferred-pipeline — Deferred shading for opaque; fixed pass structure

- Decision: **opaque geometry is deferred-shaded.** A geometry pass writes a
  G-buffer (`render/gbuffer-layout`); a lighting pass shades from it into an HDR
  target. Translucency is forward-rendered after lighting (`render/transparency`).
  The frame has a **fixed pass structure** independent of scene content:
  1. **G-buffer pass** — opaque + alpha-tested (cutout) geometry, as two
     draws: opaque with no `discard`, so early depth testing holds for the
     bulk of the world, then cutout with its alpha test (v0.2.5). Within each
     draw the 3D terrain is drawn before the 2D, and writes stencil bit 0; the
     2D draws only where it is clear (`render/terrain`). The pass is done
     twice (`render/gpu-driven`): first the items drawn last frame, then,
     once the Hi-Z pyramid has been built from that, the rest that survive
     the occlusion test. *[current: emission is computed in the lighting
     pass from the material id and albedo, not written here
     (`render/gbuffer-layout`).]* It also computes voxel AO per fragment
     from the quad's AO masks and writes it to GB0's alpha
     (`render/voxel-ao`; v0.2.45: 0.5 to 1.1 ms of the pass on the HD 620).
  2. *(later)* screen-space passes reading the G-buffer — SSAO (a
     complement to voxel AO at the larger scale and on far terrain), SSR.
  3. **Lighting pass** — ambient + directional + many dynamic point lights,
     accumulated into the HDR target; ambient takes GB0's voxel AO in full,
     direct diffuse light by a runtime strength (`render/voxel-ao`). It also takes the seen samples: a few
     drawn pixels per screen tile, each read from GB3's item id and depth and
     offered by an atomic max to one slot of its tile, which the CPU reads
     back a frame or two later to decide what terrain to make
     (`design/world-trees.md`, "What feeds the trees"). Cost: 0.3 to 0.55 ms
     of a lighting pass of about 1.6 to 1.9 ms on the HD 620.
  4. **Translucency** — MBOIT, two passes over translucent geometry only.
  5. **Water surface** — single-layer forward pass (tint/absorption + SSR).
     *[not reached: water is drawn through the translucency passes; near water is
     expensive on the HD 620 (13.4 of 23.8 ms at `coast.json`, the
     translucency passes); see `design/open-questions.md`; not scheduled.]*
  6. **Resolve** — haze (`render/haze`), TAA (`render/anti-aliasing`), then
     tonemap → swapchain. Built in v0.2.15: the haze runs in the present
     pass after translucency and before tonemapping; TAA is not built.
- Rationale:
  - **Many small dynamic lights are the expected case.** `pressure/light` puts
    consumable torches, carried lights, glowing materials and lava everywhere,
    and `light/visibility-only` makes dynamic/moving lights free in gameplay
    terms. Deferred lighting cost scales with lit pixels per light, not
    geometry × lights.
  - **No gameplay light field is required.** Minecraft needs one because its
    spawn rules read light; ours don't, so lighting can be fully
    presentation-side. A *derived* propagated light volume for broad emitters
    is still allowed as a render optimization (`render/shadows`, deferred).
  - **Screen-space effects come cheap off the G-buffer** — SSAO (which voxel /
    density-field terrain benefits from heavily), SSR for Aether's
    water, decals.
  - **It is exactly the multi-pass shape the render graph exists for**
    (`engine/vulkan-abstraction`): passes declare reads/writes, the graph emits
    barriers/layout transitions.
- Consequences:
  - MSAA is effectively ruled out (it multiplies every G-buffer target); AA is
    temporal (`render/anti-aliasing`).
  - Bandwidth is a real cost; keep the G-buffer thin and move per-material
    constants to a material table (`render/gbuffer-layout`).
  - Translucent surfaces are forward-lit, so a **clustered/tiled light list** is
    needed for them; deferred lighting may share it.
- Alternatives considered:
  - **Clustered forward (Forward+)** — also scales to many lights and keeps MSAA,
    but loses the cheap screen-space effects and still wants a depth prepass.
    Rejected as primary.
  - **Visibility buffer** (store triangle/instance ID, shade later) — lower
    bandwidth on dense geometry and fits bindless/descriptor indexing, but more
    complex. Retained as a possible **later upgrade behind the same render graph**, not
    the starting point.
- Open: clustered light-list structure (tile vs 3D cluster, light budget per
  cluster); SSAO technique. Light classes and shadows: `render/shadows`.

## render/gpu-driven — Resident pooled meshes, GPU culling, indirect draws; the CPU's per-frame cost is O(changes)

- Decision: every terrain mesh (chunk meshes near the player, terrain
  nodes' meshes and ray-march proxies further out, `render/terrain`)
  stays resident in a few large pooled device-local buffers. Built in v0.2.16
  (c1 to c4b): each mesh is a **render item** with a 160-byte record in a
  resident item table (`GpuItem`, `renderer.h`), written only when the item
  changes (installed, moved, shown or hidden, flagged). Each frame a compute
  shader (`draw_list.comp`), one thread per item, culls them by frustum and
  appends the item's commands to the arrays the G-buffer draws; the arrays
  are compacted in **16 distance bands**, half an octave each from 16 feet,
  and drawn band by band, nearest first. Occlusion is two-pass: the first
  G-buffer pass draws only the items visible last frame, so nothing is
  missing for a frame; a Hi-Z pyramid is built from its depth;
  `occlusion.comp` tests every item in the frustum against it and writes
  the second pass's commands, unbanded. The 2D within the 3D's reach is
  drawn only in the second pass, so the pyramid holds none of it and can't
  hide 3D just below it. Distance LoD is the plan's, not the shader's. The CPU's per-frame cost
  is **O(changes), not O(chunks):** it uploads new meshes and retires old
  ones (the frame thread picks up finished meshes from the descriptor vector, `sim/concurrency-model`),
  updates moving entities' transforms (read lock-free from published
  state), and records a near-constant number of passes.
- **Meshes are read through buffer device addresses** (v0.2.5): each draw
  pushes the address of its quads and of the appearance table, and the
  vertex shader pulls from them, with one static index buffer for every
  quad; no descriptor exists per mesh, so pool ranges need none either.
  `bufferDeviceAddress` (core in Vulkan 1.2) is therefore required, like
  `timelineSemaphore` (`sim/concurrency-model`).
- **Deferred shading is not in tension with this:** deferred concerns when
  lighting is computed; the GPU sees only
  derived render data, never physics (`core/authority-derived-split`).
- **No dedicated pre-render thread to consolidate draws**:
  GPU-driven drawing leaves it little to do. A game-thread / render-thread
  split (pipelining one frame) is an option only if profiling shows the main
  thread is the limit, since it adds a frame of input latency against the
  jump path. Parallel command recording on workers isn't needed while the
  pass count stays near-constant.
- **Settled and not pursued** (octree overhaul, `attic/octree-overhaul.md`):
  moving GB2's fields to the material table (no gain), 8-bit normals, a
  cheaper sun BRDF, and light clustering until a scene has more than about 8
  lights. The seen samples' cost is under `render/deferred-pipeline`.
- The likely limits at higher frame rates are GPU fill and shading
  (deferred lighting, translucency, shadows) and upload bandwidth during
  fast travel; measure those.

## render/terrain — Terrain is drawn from the one tree: real blocks near, coarse blocks to the handover, a block-shaded surface beyond

- Decision: terrain is drawn from the one tree of terrain nodes that spans
  the view (`world/surveyor`, `world/world-trees`): each node drawn is
  drawn from the mesh pool through render items
  (`render/gpu-driven`), as blocks (real or coarse) or as a surface by its
  distance (the rungs and the handover, below). A column node is one item;
  a cube node is several (per octant, a sub-cube with a fine and a coarse
  mesh, or a probe box, under one item: "The 3D", below). Geometry is
  extracted per level from `world/octave-pyramid`'s partial sums (density
  is additive, meshes are not, since terrain is a threshold of density),
  not decimated from full detail; extracted geometry is preferred over
  impostors, which need a horizon far enough to be convincing. This entry
  collects what is drawn where; the data is `world/octave-pyramid`'s, the
  planning (which nodes exist, which are drawn, when a node is 3D)
  `world/surveyor`'s.
- **The look: real blocks near, coarse blocks to the handover, a
  block-shaded surface beyond** (the first version,
  "A′"). Blocks are drawn in rungs that double in size outwards, real
  1-unit blocks, then 2-, 4- and 8-unit coarse blocks, and beyond a
  **handover radius** the 2D (column nodes) is drawn as a surface. The 3D
  (cube nodes) stays blocks out to the 8-unit rung's edge (v0.2.14), past
  the handover. The rung radii come from one
  setting: a band of cell size c reaches `rungRadius` × c (256 by default),
  so real blocks to 256 units, 2-unit blocks to 512, 4-unit blocks to
  1,024, 8-unit blocks to 2,048 (the 3D's reach, `reach3D`), and 16-unit
  blocks to 4,096 for a cube root drawn whole. The handover (1,024) is the
  2D's and set separately (`world/surveyor`). Since v0.2.15 the surface is
  plainly smooth-shaded triangles from the handover on; face-weighted
  shading (below) is not built. A block of width w at distance d covers about 1,600 w / d
  pixels at 2560 px across 90° (1,200 at 1920 px, 2,400 at 3840 px), so
  with these radii blocks are about 6.5 px at each band's outer edge and
  about 13 px just past each step, where block size doubles.
  - **Why coarse blocks inside the handover:** a unit is about a foot
    (`world/voxel-scale`), so 1,000 units is about 305 m, about twice
    vanilla Minecraft's maximum render distance in blocks, and a 4-unit
    block (about 1.2 m) is about a Minecraft block. 8-unit blocks would
    read as giant blocks near the viewer, but from 1,024 to 2,048 they
    are a few pixels across, so v0.2.14 added an 8-unit rung there for the
    3D, and the 2D beyond the handover is triangles. Against
    real blocks out to the handover (the comparison, "A"), the rungs cut
    the cells drawn inside 1,000 units from about 3.1 million columns to
    about 0.5 million (about 196,000 + 147,000 + 147,000), so roughly 6×
    fewer quads and VRAM, and the leading edge a moving viewer exposes
    (about 30 chunk footprints per 64 units travelled, every few seconds
    at a sprint) costs 16× less per area in 2D and 64× less per volume in
    3D beyond 500 units; full detail need keep up only within about 250.
    The rungs also sit near the 2D's level rule (about 8 px between
    samples) instead of being an exception to it across the band.
  - **What a coarse block costs in fidelity:** a 4-unit block stands for
    64 cells, so one-block steps, thin walls, trees and paths vanish or
    bloat in it, and its block is a superclass where the stage ladder
    hasn't resolved one (`world/progressive-lod`). **A coarse block's
    material comes from the point-sampled downsample:** each 2×2×2 block takes
    its minimum corner's kind (air, water or solid), and a solid block the
    material of the topmost solid cell of that corner's column within the
    block (`sub_cubes.h`), so grassy hills stay green at 4 units. Refinement
    from 2- to 1-unit and 4- to 2-unit blocks happens in front of a moving
    viewer all the time (a sprint crosses 250 units in about 12 seconds),
    so the steps need hysteresis (below).
  - **The rung radii are runtime settings, and the real-block radius is
    at least the simulation distance**: a chunk that
    may run is drawn as real blocks, so what it does is visible, and a
    running chunk beyond the radius (a Vicinity member left behind as
    viewers move, `world/surveyor`) is drawn as real blocks too. Raising
    the simulation distance (128, 256 or 512 blocks) raises the real-block
    radius with it, and each coarser rung stays at least as far out as the
    one inside it; changing a setting re-plans the trees, like a viewer
    moving. The placeholders above suit the default of 256 blocks.
  - **Comparison A, dropped:** rung radii of zero would
    give real blocks out to the handover (about 1.6 px per block at 1,000
    units, the farthest the handover makes sense for real blocks). Full
    detail that far is too costly to want, so A is not built; its figures
    are the rationale for the rungs.
  - **Rungs beyond the handover** (2- and 4-unit blocks kept at about
    1–2 px out to about 6,000 units, keeping blocky silhouettes to about a
    mile) are option B, arc 8 (`versions.md`), built only if the surface
    beyond the handover looks wrong.
- **Bands, from the viewer out** (distances for Terra at about 2560 px
  across 90°; each band's limits are set by cell size on screen, not
  fixed):

  | Band | Node | Resident on the CPU | Drawn as |
  |---|---|---|---|
  | The Vicinity | chunk-sized leaf | its Brick, authoritative | real blocks, packed quads (`world/chunk-meshing`) |
  | Real blocks, to 256 units | chunk-sized leaf (cube node), where there is 3D | metadata; its Brick only while it is meshed | real blocks, packed quads |
  | | column node elsewhere, at 1-unit spacing | metadata | real blocks from 1-unit heights (top faces, and side faces where a neighbour column is lower) |
  | Coarse blocks, to 512 and 1,024 units (2,048 for 8-unit blocks) | cube node at 2-, 4- or 8-unit spacing, where there is 3D | metadata; a coarse Brick only while it is meshed | 2-, 4- or 8-unit blocks, packed quads |
  | | column node elsewhere, at 2- or 4-unit spacing | metadata | 2- or 4-unit blocks from its heights |
  | Beyond the handover (the 3D ends at `reach3D`, 2,048; a cube root unsplit is drawn whole at 16-unit cells to 4,096) | column node | metadata (about 1 MB for the whole far field) | a simplified surface (smooth triangles; face-weighted shading, below, is not built), from the topmost-solid height field. *[not reached: a cube node placed by content (a structure, weird terrain) drawn as a simplified surface; cube nodes are always drawn as blocks.]* |

  **Outside the Vicinity every node keeps metadata only**: level, bounds and
  flags on the CPU and its mesh in VRAM.
  Fields, Bricks and coarse Bricks exist during the generation turn that
  meshes them and are then dropped (`world/surveyor`); the roots keep none
  either. Every column node keeps its mesh while it exists, ancestors of
  the drawn nodes included, so coarsening is instant and an ancestor is drawn
  while its children generate. A split cube node's meshes are different:
  its octants stay drawn until each child replaces them, then the view
  keeps them off the GPU so that a retreat reinstalls them at once
  (`design/terrain-states.md`, "Sub-cubes"). The other exceptions are the
  Vicinity's Bricks and edited chunks (their blob is kept, and their Brick
  rebuilt from it to remesh).

- **Far: a simplified surface with face-weighted shading** *[not reached:
  far surfaces are smooth triangles today, below]*. A column node's
  topmost-solid height field is meshed and
  simplified to about a pixel of error (for instance by right-triangle
  simplification of its grid), so flat ocean and plains are a handful of
  triangles; it is built once, rarely remade (far terrain changes over
  hours), uploaded to the mesh pool, and the CPU keeps nothing of it.
  The surface is shaded as the staircase of blocks it stands
  for would look on average, treating that staircase as a microsurface
  whose facets point only along the six axis directions (the idea
  microfacet shading models are built on). A staircase approximating a
  surface of normal n has facet areas in proportion to |nₓ|, |n_y| and
  |n_z|; each facet direction's contribution is weighted by its area,
  times its projected area towards the viewer, times a masking term for
  facets hidden behind neighbouring steps, and it is lit with the same
  terms towards the sun (shadowing, risers shading treads at low sun).
  So the mix is view- and light-dependent, as real distant blocks are:
  mostly risers (side colour) from a low eye-line, mostly treads (top
  colour) from above. The block textures are mapped triplanar by the same
  weights. This gives the average appearance a well-antialiased block
  world shows, including the shift with eye-line and sun, without the
  sub-pixel sparkle that is aliasing in real block renders; a little
  sparkle can be added on top as controlled noise if wanted, an art
  choice. A smooth mesh needs perhaps a tenth of the triangles of
  pixel-sized cubes (which greedy meshing can't merge on slopes, leaving
  about one quad per 1–4 px).
  - **Built in v0.2.15**: column nodes are triangle
    meshes from the handover on by default (`terrain.blockSpacingMax`; the
    3D stays blocks out to the 8-unit rung at 2,048). The triangles were judged
    better looking than the blocks and cheaper, about 0.8 ms less
    of the HD 620's G-buffer pass. The triangle format sits in the mesh pool
    beside packed quads, with its own pipeline into the G-buffer. The
    simplification is right-triangle bisection of the node's grid with an
    exact error bound, and the tolerance, in pixels at the reference
    screen, comes from the node's size alone, so a mesh doesn't depend on
    the viewpoint; the default is 4 pixels (`terrain.farPixels`). The
    simplification is meant to be hidden by the haze, so the tolerance
    grows as the haze thickens. Materials don't split triangles: a vertex
    keeps its sample's material and the colour is interpolated. Shading is
    ordinary, a smooth normal through the lighting pass; face-weighted
    shading is not built, since the smooth shading was found good,
    and stays the intent if the plain look stops
    serving. The CPU keeps no node's data since v0.2.16 (the roots'
    included); the far field's own metadata is about 0.2 MiB.
  - **Slope normals for coarse blocks** (v0.2.15):
    coarse blocks darkened as they coarsened, since their big side faces
    were lit by axis normals, and met the triangles' smooth shading
    starkly. In every mesh coarser than 1 unit, a quad carries a
    low-resolution normal of the terrain's slope, and the G-buffer pass
    blends the lighting normal from the face's axis toward it over a
    distance ramp (runtime settings, 256 to 1,024 units by default);
    textures keep the face's axes. Normals never split a merge. Fine meshes and
    the seam caps carry them too, so that a step from fine to coarse doesn't
    show in the lighting (`design/terrain-states.md`, "Seam lighting"). Since
    v0.2.42 they are computed in worldgen, not from the Brick's occupancy:
    the surface's from the height field's gradient, cave walls' from the
    density's (`design/crust.md`, `worldgen/terrain-normals`); a coarse
    cell's is the mean of its fine cells'. Chosen over
    rebuilding the slope from the depth buffer, since shadows and more
    lights are coming and every lighting term should see one stable
    normal. Full-detail blocks keep their own.
  - **Seams** between far nodes, at the handover and against the coarse 3D
    are not treated up front, but handled as they show.
  - **Considered:** a 16-bit height tile per node drawn on one shared grid
    mesh: fixed size and easy to blend between levels without a pop, but
    no fewer bytes on flat terrain and a second drawing path; the
    alternative if level swaps show.
- **Height-field ray-marching, an option** (it replaces a middle-distance
  DDA experiment over cube nodes' coarse cells): a column node's 1-unit height texture
  (about 8 KB a 64² footprint at 16 bits) is ray-marched cell by cell in
  the fragment shader from its bounding box, writing depth and the
  G-buffer like any surface (`render/deferred-pipeline`), so real blocks
  could be drawn further out with no geometry, and coarse blocks too; an
  experiment for when the rungs' quads cost too much or the handover wants
  to move out.
- **Transitions:**
  - **Between levels,** the quadtree refines by replacing a parent with
    all its children in one frame, coarsens the reverse, and keeps
    neighbours within one level (2:1 balance, `world/surveyor`). The octree
    swaps per octant and isn't balanced ("The 3D", below). **Skirts** (flaps
    hanging from each smooth node's edges) hide the cracks between smooth
    nodes: each node simplifies its own border, so neighbours' borders
    disagree, and a flap hangs by the larger of twice the node's tolerance
    and twice its edge's steepest step between samples (what a coarser
    neighbour's polyline can't know; built for far surfaces, 2026-12-12).
    The steps between levels being sub-pixel by the level rule did not
    suffice: the cracks showed the sky. Skirts are for the far surfaces only. The 3D's cube
    nodes meet each other without any: outside a node reads as air, so a
    node's boundary faces are always meshed, and the cracks between
    sub-cubes of different detail are closed by caps ("The 3D", below).
    Transvoxel is not needed. *[not reached: the 2D's own block meshes
    emit no side faces against a coarser neighbour's heights; a crack
    there is handled as it shows.]*
  - **Between rungs,** where block size doubles (about 6.5 px to 13 px
    at the placeholder radii), with hysteresis; the pop as a viewer
    approaches is the risk Distant Horizons shows. v0.2 has no TAA
    (`render/anti-aliasing` is designed, not scheduled), so hysteresis
    alone first, and a dithered crossfade across a
    step if it shows.
  - **Between blocks and the surface,** at the handover radius, with
    hysteresis.
  - **One lighting model:** every way of drawing feeds the same lighting,
    including sky exposure (`render/shadows`), so the transitions between
    them don't show.
- **Open:**
  - The rung radius and the handover, tuned by eye; whether
    option B is wanted; whether `rungRadius` should be shared with the 2D's
    level rule.
  - Quads out to the handover: block meshes don't merge on slopes (about
    a quad per column). Measured in v0.2 arc 2 at `far-field.json`'s
    camera: the 2D's blocks within 2,048 units are 199,870 quads (1.52
    MiB), and the 3D's 2- and 4-unit rungs are about 0.5 and 0.9 MiB. That
    is affordable, so height-field ray-marching stays only an option.
  - Each coarse block's material: the stage ladder's coarse materials and
    superclasses at 2- and 4-unit spacing (`world/progressive-lod`).
  - *(Answered: the joint between the 2D and the 3D is the stencil, with
    the accepted artifacts listed in `design/terrain-states.md`, "The draw
    rule".)*

### The 3D, and the 2D beside it (v0.2.16)

How the octree's terrain is drawn and why is in `design/world-trees.md`; the
state model, mechanics and invariants are in `design/terrain-states.md`. In
short, for the renderer:

- **Sub-cubes.** A drawn cube node is its eight octants, each a sub-cube with
  a fine mesh at the node's cell size and a coarse mesh at twice it. A
  sub-cube is drawn coarse first, fine once a seen sample lands on it, and
  coarse again when unseen past a timeout or beyond the node's fine reach
  (`fineReach` × r / 2: 181, 362, 724, 1,448, 2,896 units for the rungs). The
  coarse mesh is the node's Brick downsampled by point sampling (above).
- **Seams** between a coarse and a fine sub-cube are closed by caps on the
  meshes (`sub_cubes.h`), isotropic across the octant planes. **Slope
  normals** come from the fine Brick on both meshes and the caps, so the
  lighting doesn't show the step in detail.
- **Probes** are opaque boxes drawn where a node's mesh isn't on the GPU
  yet, so that a seen sample can land on them. They are black, and magenta
  with the seen-samples view on. *[not reached: invisible with that view
  off; today a probe hides what is behind it.]*
- **2D versus 3D is a stencil.** The 3D is drawn first and writes stencil bit
  0; the 2D draws only where it is clear. No sinking, coverage bookkeeping
  or tiles. The finest column nodes in the 3D's reach are drawn flagged
  (GB3 bit 15, "standing as a probe") and their pixels ask for the 3D at
  their point.
- **The 2D's density** is its level rule: a column node's spacing is at
  most d / 128 within the handover and d / (64√2) beyond, never finer than
  the cap (`world/surveyor`).

## render/haze — Distance haze: tint toward the sky and blur, from the depth buffer

- Decision (built in v0.2.15): **haze is a screen-space
  effect in the present pass**, after translucency and before tonemapping,
  from the depth buffer. It exists so that the far field needs to be only an
  accurate impression of the world, not precise detail (nothing is drawn
  that the haze hides, and the far surfaces' tolerance follows it), and so
  that terrain fades out where drawing stops (`render/terrain`).
  - **One haze amount** by distance alone, no thinning with altitude:
    h = (1 − e^(−r/L)) / (1 − e^(−F/L)), r the distance along the view ray,
    h = 1 from F on. The image mixes toward a blurred copy by h times the
    blur strength, then toward the sky colour by h times the tint strength.
    Sky pixels are left alone, being the haze colour already. Water and glass
    are hazed by the opaque depth behind them; translucency only draws up
    close, where h is near 0, so the blur is of the opaque lit image.
  - **The blur is dual-Kawase**: down to half and quarter resolution (the
    HAZE1 and HAZE2 targets, R11G11B10F, like the HDR target) and back
    up to half, never a per-pixel depth-of-field blur, and no passes run when
    its strength is 0.
  - **F and L**: F a bit beyond the view radius (1.25 times, 163,840) and L
    100,000 (by eye on the ocean horizon: h is half at
    51,600 and 0.91 at the radius; it began at 63,030, half at 39,200);
    both, and the strengths, are runtime settings (F3), and scenarios set
    them. The far terrain's density doesn't follow them: it follows the
    view radius alone (`far_tolerance.h`: contrast (1 − d / R)², floored at
    5%, within 0.02 of the first haze's 1 − h to a quarter of the radius).
  - **The haze colour is the sky's:** today the one flat daytime blue,
    also under the moving sun.
  - **Cost** on the HD 620 is under 1 ms (about 0.7 ms) for the blur. The
    GPU time of the blur and of all the passes are separate counters, so the
    haze's price stays visible.
- Open: water under the blue sky looks near-black, since a constant ambient
  and no sky reflection light it (deferred); whether the
  haze pays for itself depends on how much simpler the far geometry gets.

## render/gbuffer-layout — Thin per-pixel G-buffer + per-material table
- **Open:** exact formats, to tune.

- Principle: **store per pixel only what varies within a material; look up
  per-material constants by material ID** in a bindless material table
  (descriptor indexing, `engine/vulkan-abstraction`). This is how user-authored
  blocks (`data/authored-content`) get a rich property set without growing the
  G-buffer: new properties extend the table, not the render targets.
- Material model: **glTF 2.0 metallic-roughness PBR** for the per-pixel set, so
  user-authored blocks come straight out of standard tools (Blender, Substance)
  with no custom pipeline.
- Layout:

  | Target | Format | Contents |
  |---|---|---|
  | Depth | D32S8 (`D32_SFLOAT_S8_UINT`) | depth, reverse-Z with an infinite far plane; world position reconstructed from it (never stored). Stencil bit 0: the 3D drew here (the 2D draws only where it is clear) |
  | GB0 | RGBA8 sRGB | base color RGB + AO in alpha (linear; the voxel AO of `render/voxel-ao` since v0.2.45, 1 where none: coarse meshes, the 2D, far faces; a material's own AO may later multiply in) |
  | GB1 | RG16 unorm | normal, octahedral-encoded (16 bits/axis keeps normal-map detail) |
  | GB2 | RGBA8 | roughness, metallic, reflectance/specular, shading-model ID bits |
  | GB3 | R32 uint | material ID → material table, low 15 bits; bit 15: a 2D node standing as a probe; item ID + 1 (0 = none), high 16 bits: what the seen samples read |
  | Velocity | RG16F | motion vectors — written ONLY by moving entities (`render/anti-aliasing`) |
  | HDR light | B10G11R11 (R11G11B10F) | not G-buffer proper: written by the lighting pass, emission included (below); no alpha |
  | Hi-Z | R32F pyramid | not G-buffer proper: the depth pyramid for the occlusion test, built between the two G-buffer passes; each texel the farthest depth below it |

  ≈ 21 bytes/pixel of G-buffer (4 + 4 + 4 + 4 + 5 for depth and stencil; a GPU
  may pad the depth-stencil format to 8): ≈ 77 MB at 1440p, ≈ 174 MB at 4K —
  comfortable on desktop GPUs. The HDR target is half the size of RGBA16F
  (0.2 to 0.5 ms saved on the HD 620).

- **Depth is reverse-Z with an infinite far plane** (what v0.2.12 uses,
  likely durable): depth = near / view-space depth, cleared to 0 and tested
  GREATER, so float depth keeps its relative precision far from the camera,
  where terrain out to 2¹⁷ units needs it, and nothing is clipped at a far
  plane.
- **Emission is computed, not stored** (v0.1.9 `attic/REVIEW-v0.1.md` D2):
  the lighting pass adds the material's emissive factor
  × the pixel's albedo, looked up by material ID, and writes HDR in one go.
  Emission still varies per texel (it follows the texture), but within one
  material which texels glow is tied to their colour: a texel can't glow
  independently of how bright it is. The G-buffer pass has four colour
  targets (Vulkan's guaranteed minimum) and about 16 bytes/pixel less
  traffic. Engines with arbitrary emissive content (Unreal, HDRP, Frostbite)
  store emission per pixel instead; voxel shader packs (LabPBR) store a
  per-texel strength.
  - **Why it's enough here:** lights in a block game are mostly
    special-purpose blocks (lamps, glow blocks) or blocks with a dedicated
    light feature (glowing orange veins), authored with the rendering rule
    in mind, so the texture can be painted to suit it.
  - **When it reopens** (a block needs glow chosen separately from colour,
    e.g. neon on a dark wall, runes in stone), in order of cost:
    1. **A per-material brightness threshold:** emission × smoothstep over
       the albedo's luminance, one number in the material table, no
       per-pixel data. Texels brighter than the threshold glow. Limits: a
       dark texel can't glow, a bright texel that shouldn't will, and at a
       distance mip-filtered albedo can fall below the threshold, so fine
       glowing detail fades. Texture authoring keeps glowing and
       non-glowing texels on opposite sides of it.
    2. **A one-byte per-texel emission mask** (GB0's alpha or a spare GB2
       channel): glow independent of colour, in one hue per material.
    3. **Per-pixel emissive RGB:** a target again, or a shading-model bit
       for the materials that need it.
- **Shading-model ID** bits select a lighting path for special cases (two-sided
  foliage transmission, subsurface-ish ice, clear-coat), with their extra
  parameters in the material table. Exotic materials add a path + table fields,
  never a render target.

## render/transparency — Commutative (order-independent) transparency; MBOIT target

- Decision: **no per-triangle sorting and no depth peeling.** Translucency is
  handled by a taxonomy, with **Moment-Based OIT (MBOIT)** as the general
  mechanism. The taxonomy matches the cell visibility classes of
  `world/chunk-meshing` (opaque / transparent / cutout / translucent-with-group);
  keep the two aligned:
  1. **Cutout first.** Leaves, grates, fences, grass are alpha-tested, written
     into the G-buffer, and are opaque for all purposes — most voxel-game
     "transparency" lives here. Near-opaque layers are also treated as cutout.
     **Open, until foliage:** v0.2.5's cutout is
     single-sided (back faces culled, so a lone grate seen at an angle
     doesn't show its far bars through its holes) and untinted. Leaves will
     probably want two-sided cutout (no culling, the normal flipped for back
     faces) combined with a translucent interior and surface textures. A
     tinted surface layer with per-texel coverage over a tinted volume is a
     small step from the glass frames; tinted bars with clear holes are not
     (absorbance comes from closed volumes, so bars would need a coloured
     thin-surface term).
  2. **General translucency → MBOIT** (Münstermann et al., 2018): two passes over
     translucent geometry only, both commutative.
  3. **Water surface** — usually a single big layer: its own forward pass after
     lighting (tint/absorption + SSR); no sort needed because there is one layer.
  4. **Coarse sorted fallback** — per-chunk/per-object (never per-triangle) for a
     rare case MBOIT renders unacceptably; exact A-buffer only if a
     correctness-critical case ever appears.
- **Refraction is NOT supported** (accepted limitation). Translucent
  media — including water — tint/absorb (and water reflects), but never bend the
  view. Revisit only on a concrete need; it would be a separate screen-space
  effect, not part of OIT.
- Rationale — why commutativity is achievable, and what it takes:
  - **Pure absorption commutes exactly:** `T = Π Tᵢ = exp(−Σ σᵢ·dᵢ)`; in log
    space absorbance is additive. **Pure emission commutes exactly** (addition).
    The non-commutative part is their combination — emission attenuated by
    layers in front — i.e. the "over" operator.
  - **Lifting the color state gives associativity, not commutativity.** One layer
    acts as the affine map `x' = Tᵢ·x + Eᵢ`; lifting to homogeneous form
    `[[Tᵢ, Eᵢ],[0,1]]` makes compositing a matrix product (that is premultiplied
    "over") — associative, so sub-stacks can merge in any grouping, but not
    commutative, exactly as translation and scale don't commute. The order
    dependence is real physics; no finite lift of color removes it.
  - **Commutativity comes from carrying depth, the variable order stands in for:**
    `C = Σᵢ Eᵢ · T(zᵢ)`, with `T(z) = exp(−A(z))`, `A(z) = Σⱼ σⱼ·[zⱼ < z]`.
    Represent `A(z)` compactly by **power moments** `Σ σᵢ·zᵢᵏ` (k = 0..3, or ..7)
    — sums, hence order-free. Pass 1 accumulates the moments additively; pass 2
    reconstructs `T(zᵢ)` per fragment and adds `Eᵢ·T(zᵢ)`. Exact in the limit of
    infinite moments; with 4–8 moments a smooth approximation that fails
    gracefully.
  - **Weighted Blended OIT (McGuire & Bavoil 2013) is the degenerate, heuristic
    member of the same family:** its revealage target is the zeroth moment alone
    (total transmittance `Π(1−αᵢ)`), and it replaces the reconstructed `T(zᵢ)`
    with a hand-tuned depth weight `w(z, α)` — which is what lets it be one pass,
    and why it smears close high-alpha layers. MBOIT keeps WBOIT's commutative
    accumulate/composite structure and replaces the heuristic with an estimate
    derived from the moments.
- **Volumetric absorbance from boundaries (adopted for v0.1.6).** σ is
  absorption per unit path length of a
  *volume*, but the rasterizer only sees face fragments. Per-face constants
  get three ordinary cases wrong: a merged same-group run (1 or 50 blocks of
  glass, or deep vs shallow water, would absorb the same), glass against an
  opaque cell (its hidden face is missing), and oblique views (longer path,
  same face count). Instead, with σ piecewise constant per cell:
  - **Each translucent cell emits its own faces, wound outward,** wherever its
    neighbor isn't the same group (air, opaque, another group). A fragment at
    eye-relative depth z adds **−σ·z front-facing** (entering) and **+σ·z
    back-facing** (leaving). The sum over a pixel is exactly ∫σ dl along its
    ray — Beer–Lambert at any angle and thickness — and is a sum, so it
    commutes.
  - **Same-group culling becomes exact**, not a fudge: a face between
    same-group cells would contribute (σ − σ)·z = 0. Where a ray passes from
    group a into group b, the two coplanar faces sum to (σ_a − σ_b)·z: a's
    face is back-facing (+σ_a·z, leaving a), b's is front-facing (−σ_b·z,
    entering b).
  - **Occlusion by clamping, not depth testing:** z = min(z_frag, z_opaque),
    so an exit behind a wall ends the path at the wall and volumes entirely
    behind it cancel. A camera inside a medium needs no special case (the
    exit term alone is the path from the eye).
  - **Moments by antiderivative:** moment k accumulates ±σ·Fₖ(z), Fₖ the
    closed-form antiderivative of w(z)ᵏ, so the totals are moments of the
    continuous, non-negative density — what reconstruction assumes.
    **Verified in the v0.1.6 build** against the paper and the authors'
    shader code: the paper's absorbance is the CDF of a finite non-negative
    measure, and nothing in the moment problem requires Diracs, so the
    boundary moments of σ·dl are valid input.
  - **Requires** closed boundaries (translucent faces against opaque cells are
    emitted, for absorbance only), `cullMode = NONE` in the absorbance pass,
    and watertight rasterization (Vulkan's tie rule guarantees each crossing
    counts once). fp32 cancellation for thin, distant layers is limited by
    measuring depth from the translucent near bound.
  - **Depth is eye distance along the ray, not view-space depth** (v0.1.6
    build). Only ray distance makes Σ ±σ·r equal σ × path length; view depth
    undercounts by cos θ toward the screen edges. The log warp is applied to
    ray distance; any monotone coordinate works if accumulation and queries
    agree. The opaque clamp uses the same ray: r_opaque = r ·
    z_lin(opaque) / z_lin(fragment).
  - **Colored absorption (not in the paper):** total absorbance is stored
    per channel (exact Beer–Lambert); **one** moment set from the mean σ
    gives the depth shape of transmittance, scaled per channel. Exact for a
    single tint; approximate where differently colored media mix along a
    ray.
  - **Moment bias is raised to ~5e-4** (from the paper's single-precision
    value). Boundary moments are sums of large cancelling ±σ·Fₖ terms, so
    they carry more rounding than direct sums, and with the small bias the
    reconstruction flipped with summation order (4/255 between face
    orders). 5e-4 gives identical captures; the image cost is ≤ 5/255 in
    under 1% of pixels. Tunable.
  - **Glass needs a surface, not only a volume.** Volume + point-light
    specular alone reads as "vague solidified smoke". Glass
    is recognized by its surface: frames, edges, Fresnel reflection. v0.1.6
    adds **connected-glass frames**: absorbing faces carry a neutral,
    untinted procedural band along a same-type region's outline and creases
    only (mesher-computed edge bits), contributing a per-surface absorbance
    −ln(1 − coverage) at the face's depth (the paper's original term, so
    still commutative) plus its lit neutral color. The tint stays in the
    volume. Still missing: an environment to reflect (IBL/SSR), which is
    the rest of what makes glass read as glass.
  - **Clear-glass fast path (deferred with the other optimizations).** Clear glass is far more common than tinted, and glass
    (not water) is where many layers stack. With σ = 0 a face contributes
    nothing to absorbance, so clear glass **skips the absorbance pass
    entirely** (the expensive one): it is drawn only in the shading pass,
    adding its specular/reflection, attenuated by the moments of any tinted
    media in front (still correct). Its frames become cutout (opaque,
    alpha-tested, G-buffer) rather than absorbing surfaces. Ignored: the few
    percent of Fresnel dimming a clear pane applies to what's behind it
    (could be added to the zeroth moment alone if ever visible).
  - **Liquids:** water fits the general path well — one group
    per fluid, depth and camera-underwater handled by the boundary integral,
    partial-height cells fine (only a closed surface is needed); it still
    needs surface reflection and animation. Other absorbing liquids (murky
    water, mud, oil, honey, potions) are just σ values. Lava is effectively
    opaque within a block, so it is opaque + emission (`render/shadows`), not
    MBOIT. **Volumetric emission in an absorbing medium** (magma under a thin
    crust, glowing slime) is NOT free: emitted light is dimmed by the medium
    in front of each point, so it needs ∫ e·T, not boundary terms alone;
    open.
  - **Open:** whether this lets water ride the general path rather than its
    own single-layer pass (item 3 above); volumetric emission (see Liquids); lighting the far-side frame
    of a pane (back faces aren't shaded, so it reads as a darker line).
- **Tint strength**: one or two layers of tinted glass
  must read as clearly coloured. Physical reference (from memory,
  approximate): real coloured glass is strongly absorbing. Stained ("pot
  metal") glass a few millimetres thick passes roughly 70–90 % of its own
  colour and only a few to ~20 % of the others, so a block of truly
  coloured glass (about a foot, `world/voxel-scale`) would be nearly black. Following `core/realistic-in-kind`, a
  block is tinted **like a sheet of stained glass**, not like a foot of solid
  coloured glass: σ is set from a target transmittance per block (about 0.85
  passed, 0.10–0.15 absorbed), giving σ ≈ 0.15 and ≈ 2. Two layers are then
  deeply coloured and a few are nearly opaque in the absorbed colours. (v0.1.8)
- Known drawbacks (accepted as manageable):
  - **Translucent geometry is drawn twice** (absorbance pass + shading pass).
    The absorbance pass can't depth-reject: a fragment behind a wall still
    contributes its clamped term, which cancels only with its pair. On the
    HD 530 (v0.1.6 test scene) absorbance ≈ 1 ms, shading ≈ 0.7 ms.
    **Overdraw stress:** camera against four touching
    tints, screen-filling, at 60 fps (vsync-capped): absorbance ≈ 5 ms,
    shading ≈ 4 ms — ~9 ms of a 16.7 ms frame. That's ~8 absorbance and ~4
    shaded fragments per pixel; cost scales roughly with overdraw. Too much
    budget on the reference GPU once shadows and real lighting arrive.
    Candidate mitigations, in order of payoff: **half-resolution
    translucency** with depth-aware upsampling (~4× fewer fragments; standard
    for OIT, cheap given smooth tints); the **clustered light list** (shading
    loops over a pixel's few lights, not all 16); hardware early-depth for
    the shading pass (helps only glass behind walls); fp16 moments with the
    paper's quantization (halves bandwidth, but risky given boundary-term
    cancellation). **Deferred:** no optimization until
    the frame actually runs out of budget on something closer to the real
    system; then pick and measure.
  - **Precision:** power moments are ill-conditioned — 32-bit float storage, or
    the paper's quantization scheme for 16-bit. ~16–20 B/pixel extra at 4
    moments (~2× at 8), transient during the translucency pass only.
  - **Per-fragment reconstruction** solves a small linear system — ALU-heavy but
    trivial on desktop GPUs.
  - **Light leaking / over-darkening** where transmittance steps sharply (a
    near-opaque pane close in front of an emitter); tuned via the paper's bias
    parameter, and mitigated by routing near-opaque layers to cutout.
  - **Depth warp needed** (log-style) so moment precision concentrates near the
    camera; requires a sensible near/far range for translucent geometry.
  - **Forward-lit:** pass 2 needs the clustered light list
    (`render/deferred-pipeline`).
  - **TAA interaction:** translucent pixels have no single correct motion vector
    and smear under TAA → write a **reactive mask** that down-weights history on
    translucent pixels (`render/anti-aliasing`).

## render/shadows — Light classes; cascaded sun shadows; sky/sun exposure from worldgen (working direction)

- Decision — **four light classes**, chosen per block definition (a
  `light_type` field, as Bedrock separates `static_light` / `point_light`):

  | Class | For | Mechanism |
  |---|---|---|
  | Emissive | every glowing block | self-glow + bloom; lights nothing |
  | Adjacent glow | broad emitters (lava, glowing fungi) | baked per vertex at meshing, reach of one block; leak-free |
  | Shadowed point light | small key emitters (torch, lantern, `pressure/hearth`'s lantern) | real light with shadows, long range |
  | Propagated volume | broad emitters lighting a whole cave | derived per-chunk light volume; **deferred** |

  - **Short unshadowed lights are leak-free by construction:** from a block
    center, the nearest surface behind a 1-block wall is 1.5 cells away, so a
    radius < 1.5 never crosses a wall (generally: radius < 0.5 + thinnest
    wall). A reach that short only touches a cell's neighbours, which is
    what the mesher already sees, so it is **baked into vertices** like
    per-vertex AO: no lights in the light list, chunk-local (no halos in
    the first pass, `world/chunk-meshing`, so it may seam at borders),
    cheap for a lava lake. Trade-off: per-vertex, soft, no specular.
  - **Key emitters reach well beyond 7** (the v0.1.4 harness radius, 7 units at
    our scale); plan for long-range shadowed lights.
  - **Propagated volume, if built:** flood-fill light through air a bounded
    distance, per cell, computed in the same turn that rebuilds the chunk mesh
    so it appears in the edit's frame (no visible propagation within a chunk;
    at borders, only once meshing reads neighbours, if it ever does). Presentation-only
    (`light/visibility-only`).
- Decision — **sun and moon: cascaded orthographic shadow maps**, soft or
  **blocky** (shadow lookup snapped to texture-pixel resolution, as Vibrant
  Visuals offers). Rendered by the GPU as depth-only passes of the existing
  chunk meshes through the render graph; cutout blocks need a discard
  shader.
  - **One directional caster at a time:** the dominant of sun/moon.
    *[Built in v0.2.17: the sun's direction only. It is a closed form of
    world time: a circle on the sky at a latitude, tipped so its lowest
    point stays above the northern horizon. The cycle, latitude and lowest
    point are settings; it is fixed for tests and captures. No shadows,
    moon or colour change yet; the 10-minute cycle is a placeholder.]*
  - **Contain far-cascade cost** (our voxels are ~27× denser than
    Minecraft's): far cascades draw LOD meshes, are cached and refreshed in
    rotation (near cascade every frame), and cull chunks per cascade. Edits
    invalidate only the cached shadow regions their chunk touches.
  - Translucent blocks don't tint sun shadows at first (a colored
    transmittance map is a later option).
- Decision (direction) — **sun and sky exposure come from worldgen, not from
  loaded chunks.** Cascades only see geometry inside their boxes; a huge cave
  whose ceiling is out of render distance must still be dark. Layered,
  coarsest first:
  1. **Dimension profile:** does it have a sun/moon, a lit sky, neither, or
     something else (`worldgen/dimension-profiles`)? No sky → skip the rest.
  2. **Baseline exposure from the generator:** worldgen is a deterministic
     function of seed and position, so it answers "is this buried?" for
     unloaded or ungenerated terrain without reading any chunk (respects
     `core/opaque-chunk-queries`). **Octave-bounded evaluation:** summing only
     the low octaves gives an *interval* (skipped octaves' total amplitude
     bounds the error), classifying a sample as definitely solid, definitely
     air, or uncertain — refine only the uncertain ones. Deep rock resolves
     from one or two octaves; the answer is conservative by construction.
     (Revised: no intervals from the generator's
     formulas; the declared surface range and exact full-detail surface
     extremes where known, `world/octave-pyramid`'s decision.)
  3. **Corrections where chunks differ from baseline:** edited (persisted)
     chunks publish a small exposure summary that overrides the generator;
     unedited chunks need none.
  4. **Cascades** for near shadows once 1–3 say the sun is reachable.
  - Sky visibility (soft light from the whole dome) is a separate term over
    the same layers; voxel AO per fragment (`render/voxel-ao`) covers it to
    start. Also
    useful for "outdoors" ambience and audio (presentation-only).
- Decision (direction) — **a fixed shadow budget, not
  dirty tracking.** Shadow maps get a finite, fixed amount of GPU work per
  frame, spent by a scheduler; nothing tracks which shadows an edit or a
  moving light invalidated.
  - **The unit is a face:** each face of a point light's cube map is
    scheduled independently. A **handheld light** gets a seventh face, a
    perspective map aligned with the holder's field of view and refreshed
    at high frequency (a light near the eye casts
    shadows mostly hidden from it, and the occluders that matter lie
    roughly inside the view frustum; held slightly offset, its shadows
    show a little). Its other six faces join the scheduled pool.
  - **Everything slower shares the budget:** static point lights, the
    sun's and moon's far cascades (the near cascade stays every frame),
    and other players' and mobs' held lights.
  - **A cheap priority function, not strict round robin**: biased
    by proximity, activity and motion, with staleness growing until a face
    is refreshed, so nothing starves. Lights that can't contribute (out of
    range, or sealed off according to the chunks' face connectivity) don't
    compete.
  - **Edit nudges are deferred**: build the scheduler first and
    see whether edits near a light (placing a wall in front of a torch)
    need a priority boost; if so, it is a hint only (`core/level-triggered`).
  - Accepted cost: staleness grows with the number of lights; usually
    invisible, most visible right after an edit near a light.
  - Still open within it: the budget (faces per frame) on the HD 530, and
    the priority function's exact terms.
- Proposed, not decided: **bake static lights'
  diffuse contribution** into per-chunk light data (per vertex or per face)
  through the same budget, using the cached shadow maps for occlusion, so
  hundreds of static lights cost almost nothing per frame and only moving
  lights, the nearest lights' specular, and lighting on moving entities stay
  real-time (the mixed-lighting model of commercial engines); and cache
  static lights' cluster assignment per chunk, clustering only dynamic
  lights per frame.
- Open:
  - **Point-light shadow technique:** cube shadow maps, refreshed by the
    budget above, vs ray marching through a per-chunk occupancy bitmask (no
    per-light passes; cost grows with range). Long range weakens ray
    marching's main advantage; measure both.
  - **Budgets** (rules of thumb, unmeasured): ~100–500 unshadowed lights,
    ~8–16 overlapping per pixel; ~4–8 shadowed lights updated per frame.
    Verify with a lighting stress scene on the HD 530.
  - **Exposure details:** what granularity the generator walk runs at (per
    chunk or coarse region, cached, updated as the sun moves); the shape and
    coarseness of edit summaries; bounding every density contributor (cave
    fields included) and nonlinear combinations (interval arithmetic widens);
    measured per-octave bounds with margin; whether low octaves are a good
    occlusion proxy in non-heightmap dimensions such as Enigma.
  - Tinted light through glass (ray-marched shadows could sum absorbance).
- Rationale: Bedrock's Vibrant Visuals (Mojang's creator docs) uses the same
  shape — one shadowed directional light, a short list of shadowed point
  lights for small emitters, baked light for everything else — and keeps the
  classic flood-filled renderer for low-end devices. Our difference: no
  light value feeds gameplay, so every class is free to vary by platform.

## render/voxel-ao (built, v0.2.45) — Corner AO per fragment from a mask byte per quad cell, not baked into vertices, so greedy meshing keeps merging

- Decision: **ambient occlusion is computed in the G-buffer pass, per
  fragment**, from the world cell and face the fragment already knows:
  the classic voxel corner AO (for each of the face's four corners, the
  solid cells among the two sides and the diagonal in the layer in front
  of it; both sides solid is fully occluded), blended bilinearly across
  the face by the fragment's place in its cell. It equals per-vertex baked
  AO on every cell, but a greedy-merged quad of many cells gets each
  cell's own corners, so the mesher merges by appearance alone, as now
  (`world/chunk-meshing`; baked AO would split quads wherever it differs).
  One cell deep: contact shading, not the darkening of a cave mouth.
- **Masks, not occupancy, on the GPU** (as built): for each cell of each
  opaque quad, one byte, which of the 8 cells around the one its face
  looks into occlude, made with the mesh; the draw item carries their
  address, the vertex shader reads its quad's first byte's place (or none:
  a quad with no occluded cell has no bytes and costs no load), and the
  fragment reads one word. The quads are untouched, so merging is too.
  First built as one occupancy bit per cell read per fragment (3 to 8
  loads): about 2 ms on the HD 620, twice the budget; the masks cost about
  0.5 to 1 ms.
- **Cells across a node's faces** come from the Cartographer
  (`shellSolidity`): the solidity of a shell one cell thick around a cube
  node, by the same rule as the neighbour's own cells, so AO agrees across
  node borders with no neighbour's data and no GPU table (the plan's
  first choice; a test compares the shell with the neighbours' cells).
  Meshes stay independent of their neighbours. Edited chunks (the
  Vicinity's, later) will need their neighbours' cells instead. Terrain
  at 1× and 2× (fine sub-cube meshes); coarse meshes have none.
- **Shading:** the result goes to GB0's alpha (`render/gbuffer-layout`).
  The lighting pass multiplies ambient by it in full and direct diffuse
  light (the sun and point lights) by a runtime strength (0 to 1; 0.9,
  the owner's after a look, while the lighting is alpha-quality; meant to
  fall toward 0 as sky light and shadows improve: AO on direct light isn't
  physical, darkening corners the sun reaches and doubling where shadows
  already fall); never specular (`pbr.glsl` `shadePbrScaled`). AO fades
  out from 320 to 448 units (placeholders), before the 4× band, so coarser
  nodes and the 2D surface meet no step in brightness. Runtime:
  `render.ao` and `--no-ao` (off, for A/B), and the tuning screen's
  checkbox and strength.
- **Shared with C++** (`shaders/voxel_ao.glsl`, as `variants.glsl` is), so
  tests compare the fragment's AO with each cell's corner AO from the
  world's cells on a greedy mesh, and the Cartographer's shell with the
  neighbours' own cells.
- **Considered:** per-fragment occupancy bits with a GPU table for the
  neighbours' (the plan; too slow as above, and the table unneeded once the
  Cartographer gives the shell); an occupancy clipmap around the camera (a world-space
  volume per level, filled from the nodes' bits as they install; no node
  borders, but about 16 MB of bits a level, toroidal updates, a second
  copy). Kept as a later option, fed by the same per-node bits, if
  ray-marched lighting needs dense, border-free access (point-light
  shadows by ray marching, `render/shadows`' open question; AO reaching
  more than a cell, sky visibility; volumetric fog). Effects needing more
  than occupancy (tinted light through glass, a propagated light volume)
  need volumes of their own anyway. Screen-space AO (`render/deferred-pipeline`)
  stays a later complement for the larger scale and far terrain.

## render/block-textures — 12×12 pixel-art faces, sharp sampling, random variants by position (edge matching only where features cross edges), larger patterns by orientation

- **Block face textures are real 12×12 sources** (16×16 until v0.2.40; a
  style rule the block validator checks), not larger textures that only look
  pixelated: upscaled copies sampled with nearest filtering look identical
  at many times the memory. At our 1-ft blocks (`world/voxel-scale`) a texel
  is 1", about two and a half times finer per unit of world than Minecraft,
  and 12 divides by 2, 3, 4 and 6 (not 8). PBR maps (roughness, metallic,
  normal) stay at 12×12 too, so lighting adds no detail the colors don't
  have; blocky shadows (`render/shadows`) then snap to 12 texels per block.
  The mip chain is 12, 6, 3, 1, its odd 3 → 1 step an average of all nine
  texels.
- **Sampling:** **anti-aliased nearest** up close (each texel a flat color,
  edges between texels blended over about one screen pixel using `fwidth`,
  so pixels stay crisp without crawling), plus **mipmaps** and anisotropic
  filtering at a distance (TAA, `render/anti-aliasing`, helps further). The 1×1
  mip is the block's average color, which is what a coarse-LOD chunk should
  show (`world/progressive-lod`).
- **Face variation by position: three principles** (edge-matched sets
  alone gave a pattern repeating every block in v0.1.8's first build):
  1. **Variant selection breaks up repetition; edge matching keeps coherent
     features continuous.** Picking one of several variants per face, by a
     hash of its cell and face, is what keeps large areas of one block from
     repeating. The cell is found per fragment from its world position
     (`floor(position − normal/2)`), not from the quad, so merged and
     unmerged meshes choose the same tiles; they can still differ by a
     texel's rounding at a seam, which is accepted (v0.2.5). Edge matching is a
     separate tool with a narrower job: letting coherent small-scale features
     that cross a block edge (usually oriented ones such as grain or bedding)
     continue across it without a seam. A block needs it only if it has such
     features.
  2. **Match only the edges the features cross.** A log's bark grain runs
     along its axis, so only the end-to-end edges (log on log, up a trunk)
     are matched; the side-by-side edges between two logs are real breaks.
     Matching only applies between faces that should continue (same type,
     same orientation), which world-space labels give automatically.
  3. **Rendering-layer variation stays subtle; distinctive features are block
     content.** Variation chosen by position is presentation-only
     (`core/authority-derived-split`): the player can't choose, keep or carry
     it, and a moved block looks slightly different. That is fine only while
     no one would care which variant appears. Anything distinctive enough to
     have an opinion about belongs in block content (type, orientation, later
     a variant in block state), placed by worldgen or the player
     (`world/block-orientation`; the "orientation first" rule below).
- **How variant sets work:**
  - **Presentation-only and a pure function of position**: never in block
    state or chunk palettes.
  - **Chosen in the fragment shader from world position**, not per vertex,
    so it works across greedy-merged quads (`world/chunk-meshing`).
    Everything stays in **one 12×12 texture array**; variants are more
    layers (under 1 KB each), so memory is negligible. **Layer budget:
    2048** (v0.2.41), the `maxImageArrayLayers` of the HD 620, lavapipe and
    typical desktop and integrated GPUs (Vulkan's floor of 256 survives
    mainly on mobile, not a target); the loader checks the device's limit
    at startup. A material family like grass's eight kinds takes about 12
    layers a kind. Past 2048, several arrays indexed by `layer / 2048`
    (descriptor indexing), not an atlas: an atlas's mips bleed between
    tiles, worst at the 3×3 and 1×1 levels the far faces and surfaces read,
    and its tiles need remapping for per-cell repeat and derivatives.
  - **Selection rules, per set:** `random` (any number of variants, one per
    face by a hash of cell and face; no edge constraints), `matched` (tiles
    indexed by the labels of the matched edges only, each label a hash of the
    shared edge, so both neighbours agree without communicating; with 2
    labels, N/S-only or E/W-only matching is 4 tiles and all four edges 16; the four-edge
    case is Wang tiling, the hashed labels follow Wei 2004), and
    `connected` (glass frames, below). Examples:

| Block | Content | Rule | Matched edges |
|---|---|---|---|
| dirt, grass | per-texel noise | `random` | none |
| stone brick, ashlar | per-block wear and tint; the joint already shows the block | `random` | none |
| log (sides) | bark grain along the axis | `matched` | end-to-end only (4 tiles) |
| gravel | pebbles of 3–5 texels crossing edges | `matched` | all four (16 tiles) |
| bedded and foliated rock (sides) | laminae and bands along the beds | `matched` | east–west only (4 tiles) |

  - **The real cost is authoring**, so sets are **generated procedurally**
    from each block's recipe (the scripted texture generator), not drawn.
    Only `matched` sets carry an edge-matching obligation, and only on their
    labelled edges; it is met by construction in the generator, and the
    engine checks structure only (no visual seam check).
- **Appearance ids:** a process-wide **appearance table** interns each
  distinct **face payload** (texture layer, turn, set kind, random tile
  count, material ID: everything a face needs except its position and
  frame bits) into a dense **appearance id**, 23 bits wide because it is a
  field of the packed quad (v0.2.5; running out is a fatal check). Shaders
  read the payload from the table by id, per quad. It is a separate id space from
  block states, mapping many to many: states that differ only in data the
  face doesn't show share an id, and one state's six faces may have six.
  - **Precomputed per state:** the state table (`world/block-states`) holds six
    appearance ids per state, one per world face (orientation folded in),
    computed when the state is interned, so the hashing happens only
    there.
  - **What meshing uses:** the merge key (`world/chunk-meshing`) is the
    appearance id; a mesh copies each palette entry's six ids into a small
    table indexed by palette index, with no hashing per mesh, and merging
    compares ids. Anything chosen by world position or neighbours (`random`
    and `matched` tiles, translucent connected frames) is not in the
    payload, which is what makes a per-state id valid. Per-vertex
    attributes added later (baked light) join the payload; ambient
    occlusion is computed per fragment instead (`render/voxel-ao`).
  - **Lifetime:** derived from definitions and the active resource pack,
    never persisted; a pack reload rebuilds the table, recomputes the state
    table's column and remeshes everything, without changing any state id.
- **Larger patterns use orientation first, not macro tiling**: a
  pattern bigger than one block is built from oriented block variants and
  declarative placement and orientation heuristics, because that puts it
  under the player's control, and it is probably more fun.
  - **Veins** (veined marble, banded gneiss): a vein block's orientation sets
    the vein direction, and consistently oriented neighbors continue the vein
    across blocks. A player can lay a run of marble with its veins aligned,
    or break them up deliberately; a mismatch reads as a small fault.
    - **Parked, low priority**: recorded for later; not
      needed for world building.
    - **Several ports, veins defined in 3D** (more than one
      port). Each vein variant is a **sheet through the cube** (on
      Earth, veins are mineral-filled planar fractures, often in sets with a
      shared orientation), and all six faces are generated from it
      procedurally, so faces agree at the cube's own edges by construction.
      Sheets are chosen so every crossing of a cube edge lands on a **port**
      (e.g. texels 0, 4, 8, 12, 16 along each edge). Two neighbors continue a
      vein when their traces on the shared face match, which is a Wang-style
      edge-label condition; a declarative placement heuristic picks the
      variant and orientation that continue the neighbors' veins.
    - **Veins give the corner and diagonal symmetry types natural blocks**
      A sheet's symmetry
      *is* the stabilizer of its geometry, so the type follows from the
      sheet and the validator can check it:

| Vein sheet | Symmetry type | Orientations |
|---|---|---|
| plane parallel to a face, through the center | `column` | 3 |
| plane through two opposite edges (a face diagonal on two faces) | `twisted-column` | 6 |
| plane offset toward an edge, clipping it | `edge` | 12 |
| plane perpendicular to a body diagonal, through the center (hexagonal section) | `diagonal` | 4 |
| plane offset toward a vertex, clipping a corner | `corner` | 8 |
| the six face diagonals of one inscribed tetrahedron (a crossing net) | `tetrahedral` | 2 |

  - **Ashlar** (proposed, open): for a **2×1×1 stone without
    composite blocks**, each block is a **half-stone** of symmetry type
    `pointed` (`world/block-orientation`), pointing toward its partner; the
    joint is on the opposite face, and the other half is the same block
    rotated 180° about the vertical axis. Parity is plain orientation with no
    new state; the 6 orientations cover stones running along x or y with
    either parity, and vertical stones. Placement could pair halves
    automatically (placing against an unpaired half that points at the new
    cell makes the new block point back at it; otherwise it starts a new
    stone), so a row alternates halves, the player picks each course's offset
    by where it starts, and the wrench fixes any stone. Longer stones (3×1)
    need a small variant index in block state.
  - **Oriented natural rock:** bedding in sedimentary rock, cleavage and
    foliation in metamorphic rock, columnar jointing in basalt (and logs).
    Massive rocks stay `uniform`. Worldgen sets it from a slow dip field, so
    folds and tilted strata show in cliffs and tunnels. Cost stays small: a
    `column`-type rock has 3 orientations, and low-frequency folds keep most
    chunks to one orientation, so palettes stay small and greedy merging is
    rarely split. The Wang variant is picked by position, then the
    orientation's face turn applies; Wang edges won't match across an
    orientation boundary, which is a geological contact where a seam reads
    naturally (`geology/rock-blocks`).
- **World-anchored macro tiles: reserve only.** A texture spanning several
  blocks (texture coordinates from world position modulo a period, possibly
  Wang tiles at macro scale) fixes where joints and features fall, outside the
  player's control. It makes most sense where the effect should be barely
  perceptible, and cheaper methods exist for that, so it is not planned.
  (Cost on record: layers multiply by the period squared, e.g. 256 layers per
  rock for a 16-tile Wang set at 4×4.)
- **Future, off the critical path:** a **world-space low-frequency tint and
  roughness modulation** (noise varying over tens of blocks) to break up the
  "same block everywhere" look, considered **holistically with haze, fog and
  atmosphere** for world naturalism and reducing graphics artifacts
 . Not needed for world building.
- **Edge labels are metadata:** the
  renderer needs each `matched` tile's labels to pick one that matches its
  neighbours. The generator makes same-label edges continuous by
  construction; the engine doesn't check seams (it checks only that the set
  is complete for its declared edges). A **complete set indexed by its labelled edges' bits** makes the
  index itself the label set, with no separate table. Variants don't assert
  rotational invariance (`world/block-orientation`). Labels are chosen in
  world space, then the orientation's face turn applies, so oriented
  neighbours still match.
- **Connected-glass frames are an edge-bit texture set:** a translucent
  block's face texture holds 16 frame variants indexed by which edges are
  framed, the same edge-bit indexing as Wang sets, with alpha as coverage
  (the absorbance pass adds −ln(1 − α) at the face's depth). Edge-bit
  variant sets are one mechanism with three selection rules: `random`,
  `matched` (edge labels matched to neighbours) and `connected` (framed
  edges, from the mesher).
  - **Chosen per fragment from the quad** (v0.2.5): a merged translucent
    quad carries which of its four sides are framed and which of its four
    corners are inner corners; a fragment's tile is the edge tile for the
    framed sides its cell touches, plus, where a corner bit is set, that
    corner's square from the fully framed tile. Frames are not part of the
    appearance payload (they depend on neighbours), which is what keeps
    appearance ids per state.
  - **Inner corners**: at a concave corner of a region
    the corner cell's two edges both continue, so neither has a band, but
    its diagonal neighbour doesn't continue, and the two bands meeting
    there would stop a band's width short. The corner bit closes it, so the
    16 edge tiles suffice where connected-texture schemes use 47 (blob
    sets).
- Open: decoupling materials from block types. A face's material id is
  its block type's, so two block types never share an appearance id and
  never merge in the mesher (`world/chunk-meshing`), even with identical
  textures; distinct blocks sharing a material would merge once materials
  are their own definitions. Not yet scheduled (dispositioned in v0.2.4).
- Open: which natural blocks beyond logs need matching (e.g. stone with
  faint bedding); the Wang edge-color count; the exact port positions and which vein
  sheets ship; whether
  the ashlar pairing rule extends `world/block-orientation`'s placement inputs
  (n, f, hit point) with a neighbor input.

## render/anti-aliasing — TAA with depth-based camera reprojection; SMAA fallback

- Decision: **temporal anti-aliasing (TAA)** — jitter the projection by a
  per-frame sub-pixel offset and blend with reprojected, neighborhood-clamped
  history — with **motion derived from depth for static geometry**:
  - **Static pixels** (terrain, structures, placed blocks — almost everything):
    reconstruct world position from depth and project with the *previous*
    frame's view-projection. No per-object velocity, and terrain/meshing never
    writes the velocity target.
  - **Moving things** (mobs, players, dropped items, moving logic-machine parts)
    write velocity; everything else reads "use camera reprojection" as default.
  - **Reactive mask** for translucent pixels (`render/transparency`).
  - **SMAA 1x** as a no-history fallback quality setting (no ghosting, fixes
    edges but not thin-feature/specular shimmer).
- Rationale:
  - Deferred makes MSAA expensive (every G-buffer target × N samples, plus
    per-sample edge shading); TAA fits deferred at near-constant cost.
  - TAA fixes edge, texture and specular aliasing alike — and voxel worlds are
    full of the thin high-contrast geometry that shimmers.
  - **A high framerate does not remove the need for reprojection** (mouse-look
    rotates the whole screen: a 180°/s turn at 144 fps, 1440p, 90° FOV is ~35 px
    per frame), but it does improve TAA quality (less disocclusion, fresher
    history). The real simplification comes from the world being mostly static.
  - TAA machinery is also what TAA-family upscalers use — **FSR 2/3** (open,
    Vulkan/Linux, any vendor) is a cheap later option.
- **Rebase interaction (`core/f32-origin-relative`):** the camera is the f32
  render origin and moves every frame, so the previous-frame reprojection matrix
  must include the camera displacement computed as `(f32)(prevCamPos_f64 −
  curCamPos_f64)` — subtract in f64, then downcast. Mixing two frames' f32
  origins is the bug to avoid.
- Known costs: ghosting (managed by history clamping), slight softness,
  disocclusion artifacts.

## render/dev-ui — Dear ImGui is the permanent developer UI, separate from the player UI

- Decision: **Dear ImGui** (immediate-mode C++ GUI, MIT) is the engine's
  developer UI — debug overlays (`input/debug-keys`), stats HUD, live parameter
  tuning, internal-state inspectors (edit sets, input context stack), authoring
  diagnostics. It **stays the dev UI permanently**, alongside whatever
  conventional toolkit the player UI later uses; it is not a stopgap to be
  replaced.
- Separation:
  - **Player-facing UI never uses ImGui** (HUD, inventory, menus, signs, chat).
    That path is a separate, later text/UI system (MSDF glyphs + HarfBuzz shaping
    + FreeType; dynamic glyph atlas), because ImGui looks like a dev tool and has
    limited complex-script / RTL support.
  - The two systems share nothing but the render graph; dev UI can be compiled
    out or gated without touching player UI.
- Render placement: one pass at the end of the graph, **after TAA and tonemap**,
  in display space at native resolution — so it is never jittered, ghosted or
  upscaled. (The same rule will apply to the player HUD.)
- Rationale: this split is standard practice in shipped engines — immediate mode
  makes exposing an engine value one line per value, with no widget/state sync,
  which is exactly what tooling needs and exactly what polished player UI does not.
- Integration: official `imgui_impl_glfw` + `imgui_impl_vulkan` backends
  (`deps/dev-ui`); first used in v0.1.2 for the F1 stats overlay.
- **Ships in release builds**, available in creative mode (`input/debug-keys`).
