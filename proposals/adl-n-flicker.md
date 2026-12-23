# Terrain flicker on Intel ADL-N: what is ruled out, and the hunt

Status: **for the owner, being investigated** (opened 2026-12-21, during
the Surveyor overhaul after stage 4f). Not a roadmap step: a bug hunt, to
be placed by the owner. The tests so far were run by the owner on the
ADL-N host; this host (HD 620) doesn't show the bug.

## The symptom

On an Intel ADL-N host, terrain flickers in and out while the camera stands
still: 3D meshes and the 2D surface, each on its own (with No2D on, the 3D
still flickers; it is not depth fighting between 2D and 3D). Whole items
appear and disappear from frame to frame.

## The hosts

| Host | GPU | Driver | Flicker |
|---|---|---|---|
| ADL-N | Intel ADL-N (Gen12) | ANV, Mesa 25.0.7-2+deb13u1 (Debian 13) | yes |
| ADL-N | lavapipe, the same machine | Mesa 25.0.7-2+deb13u1 (LLVM 19.1.7) | no |
| this host | Intel HD 620 (Kaby Lake, Gen9) | ANV, Mesa 25.0.7-2+deb13u1 | no |

The ADL-N's Vulkan loader is 1.4.309; `VK_EXT_validation_features` is
revision 2.

The same Mesa release on Gen9 and the same machine on lavapipe are both
clean: the bug needs ANV on Gen12. That is either a fault of ours that only
Gen12 exposes (lavapipe executes in order with no GPU caches, so it hides
synchronisation faults; Gen9 caches differently), or a driver or shader
compiler bug.

## Ruled out (each tested on the ADL-N host)

| Theory | Test | Result |
|---|---|---|
| Validation errors | Debug run (`BEACON_VALIDATION`, synchronisation validation on) | none reported |
| The Surveyor or RenderItems switching items | the size of `RenderItems::drawFlags`'s `changed`, printed each frame | empty frame after frame while it flickers |
| The draw list changing | F1's `render.records_drawn` | steady |
| Hi-Z occlusion and the frustum test | the scenario's `"render": {"cull": false}` (`render.occluded.*` and `render_records_culled` 0) | still flickers |
| A race between the two frames in flight | `kFramesInFlight = 1` (`src/renderer.h`; ImGui's image count held at 2 in `renderer_setup.cpp`) | still flickers |
| The driver's colour compression, fast clears, depth hierarchy | `INTEL_DEBUG=noccs`, `nofc`, `nohiz`, one at a time | still flickers |
| Missing buffer barriers (below) | every buffer barrier of the frame's draw lists and the mesh pool's copy barrier widened to all commands and all memory accesses | still flickers |

Self-occlusion was ruled out earlier on reading: `meshBounds`
(`src/staging.cpp`) is exact and `Renderer::cullBox` pads it by a cell, so
a mesh can't reach outside the box it is tested by (and culling off didn't
change anything anyway).

## Found on the way: a barrier short of the spec (fixed)

Not this bug (widening every buffer barrier changed nothing). Two gaps
were reported on a first reading; a check against the shaders
(2026-12-21) kept one:

- **The item table's copy** (the "draws" pass, around
  `recordTableChanges`): the mesh pipelines read the table as per-instance
  vertex attributes, which the barriers covered, but the preview ghosts'
  vertex shader (`ghost.vert`) reads it through its buffer address, a
  vertex-shader storage read neither barrier named. Fixed: the barrier
  before the copy waits for `eVertexShader` too, and the one after makes
  the copy visible to it. Synchronisation validation can't see this kind
  of gap: buffer-address reads aren't tracked by the layer.
- **The mesh pool's copies: no gap.** Only vertex shaders read the pool
  (`gbuffer.vert`, `surface.vert`, `translucent.vert`, the line shaders);
  the fragment shaders include `quad.glsl` for its types and read nothing
  through it. The barrier's `eVertexShader` scope is right.
- The renderer's other copies are the capture and probe read-backs and a
  one-time texture upload, not checked in depth.
- **Checked:** baselines, the walk and `jump.json` identical on the HD 620;
  Release and Debug ctest 37/37.

## The hunt

In order of what they cost and how much they narrow:

1. **Bisect the release tags on the ADL-N host** (under way: v0.2.1, the
   old scene with no terrain, is fine; the owner remembers terrain working
   there). Terrain arrives in v0.2.12; the boundaries most likely to
   matter:
   - v0.2.12: the two trees, reverse-Z depth;
   - v0.2.15: triangle surfaces (the 2D surface's own meshes);
   - **v0.2.16: GPU-driven draws** (the item table and draw commands read
     through buffer references, `drawIndexedIndirectCount`, the instance
     index naming the item) and Hi-Z occlusion. Since both 2D and 3D
     flicker and culling isn't the cause, the GPU-driven draw path is the
     first suspect: v0.2.15 against v0.2.16 is the most informative pair.
   Each tag is run with its own scenarios and build; the comparison is
   flicker or none, standing still.
2. **The buffer view (F2)** standing still: if items flicker in the
   G-buffer's attachments (albedo, normals, depth), the G-buffer pass loses
   them (the vertex stage: the indirect draws, `gl_BaseInstance` and
   `gl_InstanceIndex`, the buffer-reference fetches in `gbuffer.vert` and
   `surface.vert`); if the G-buffer is steady, lighting or present.
3. **A RenderDoc capture of a bad frame**: whether the missing items' draws
   ran, with what instance and vertex counts, and what their vertex shader
   wrote. That separates our data from the driver's handling of it.
4. **A newer Mesa** on the ADL-N host: ANV's Gen12 fixes land regularly.
   Gone on a newer Mesa: a driver bug, noted (and the minimum Mesa
   recorded); still there: ours.

A mismatch in step 1 narrows further by bisecting commits between the two
tags (`git bisect`), building each.

## Before other work on the ADL-N host

Revert the experiments in its working copy: the `drawFlags` print,
`kFramesInFlight = 1` and the ImGui image count, the widened barriers.
