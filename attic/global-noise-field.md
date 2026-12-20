# One worldwide noise field: the key regions' shape (proposal)

**Status: decided (owner, 2026-12-11) and built (v0.2.16 d).** Its decisions
now live in `design/seed-keys.md` and `design/worldgen.md`; this file is kept
for the record.

Working notes for v0.2.16 step d (`versions.md`): the deep dive on the key
regions' shape that the owner asked for before anything is measured or
built (owner, 2026-12-09). Section 1 keeps the scheme as the owner's
summary of the original discussion states it (that summary,
`~/global-noise-field.md`, is temporary; everything in it is preserved
here). Section 2 lists where it differs from what `versions.md` has
recorded as decided. Section 3 assesses the two shapes for a key region,
and section 4 makes a recommendation. Once the owner rules, the decisions
go to `versions.md` and `design/seed-keys.md`, and this file goes.

## 1. The scheme (from the owner's summary)

**The problem.** The world is 10⁹ units across. At 10⁹, f32 holds
multiples of 64, so noise evaluated at world coordinates in f32 is
stepped, and domain warps and normals are lost. Giving clients the world
seed exposes the whole world. Blending separate regional fields (today's
scheme) costs 2 to 4 evaluations in the overlaps and drops the terrain's
variance by up to half in the blend zones.

**One global lattice per octave.** Each octave's skewed lattice cell is
found once per chunk (or box) per octave in f64, and its integer base is
added to the lattice indices inside the SIMD loop, so f32 holds only
offsets within a cell anywhere in the world:

- 2D (F₂ = (√3 − 1)/2 ≈ 0.3660254037844386):
  ```cpp
  double fx = worldX * freq, fy = worldY * freq;
  double s = (fx + fy) * F2;
  int32_t baseI = static_cast<int32_t>(static_cast<int64_t>(std::floor(fx + s)));
  int32_t baseJ = static_cast<int32_t>(static_cast<int64_t>(std::floor(fy + s)));
  float startSkewX = static_cast<float>((fx + s) - std::floor(fx + s));
  float startSkewY = static_cast<float>((fy + s) - std::floor(fy + s));
  ```
- 3D (F₃ = 1/3 for Simplex; OpenSimplex2's 3D uses its rotated transform,
  (x + y + z) × 2/3 − x, instead): the same with s = (fx + fy + fz)/3 and
  a third index.
- The start is unskewed back to local f32 (G₂ = (3 − √3)/6, G₃ = 1/6), and
  the step is `float(step × freq)`. Every float entering SIMD starts in
  [0, 1), so all 24 bits of mantissa are kept (about 6 × 10⁻⁸ of a cell)
  everywhere, and cross-field warps applied to these local coordinates
  keep that precision too.
- In the SIMD loop the integer base is added to the lattice indices of
  every corner (i + baseI, i + 1 + baseI, …) just before hashing. No f64
  instruction runs in SIMD.
- int32 holds ±2.1 × 10⁹, enough for the 10⁹ world at frequencies up to 2
  a unit. Past that, two's-complement wrap-around of the int64 base
  stays seamless under a hash of the indices.
- Octaves are driven one by one from the engine's own loop (lacunarity 2),
  not by FastNoise2's fractal nodes (as today: v0.2.15 step h's
  per-octave engine).

**Keyed corner hashing in place of blending.** The lattice is partitioned
into key regions, nested powers of two in lattice space (region index
i >> shift). Each lattice corner's gradient is hashed with a key of the
region it belongs to, so there is one continuous field and no blending.
Corners on a boundary belong to keys shared by the regions meeting there,
so neighbouring regions evaluate those corners identically and a region's
keys never include a neighbour's interior:

- per octave n and region R = (Rᵢ, Rⱼ), a bundle of 9 keys,
  K(n, R, slot) = HMAC(master seed, tier ‖ n ‖ Rᵢ ‖ Rⱼ ‖ slot), 128 bits
  each (144 bytes a bundle):
  - slot 0, the interior: corners with (i & mask) ≠ 0 and (j & mask) ≠ 0;
  - slots 1–4, the edges, shared with the 4 neighbours across a side:
    corners with exactly one of (i & mask), (j & mask) zero;
  - slots 5–8, the corners, shared with the diagonal neighbours: both
    zero;
- the octave index in the derivation keeps the lattice vertices that
  octaves n and n + 1 share (lacunarity 2) independent;
- the hash: FastNoise2's prime hash replaced by a keyed one (AES-NI
  `_mm_aesenc_si128`, or an AVX2 ChaCha or SipHash), about 2 to 4 cycles
  a vector, about the prime hash's throughput, with no 256-entry
  permutation table repeating across the world;
- boundary detection is two ANDs a corner (i & mask, j & mask);
- partitioning 3D noise's keys by (i, j) alone keeps whole vertical
  columns in one bundle, so 3D terrain needs only 2D regions' bundles.

**Tiers in the summary:** a coarse tier of 2²⁰-unit regions holding the
macro octaves (λ ≥ 2¹²), released widely for distant mountains and
horizons (about 954 × 954 regions across the world); a fine tier of
2¹²-unit regions holding the detail octaves (λ < 2¹²), streamed around
the player, hiding caves, ores and exact collision until visited.

## 2. Where the summary differs from what is recorded

`versions.md` step d records these as decided (owner, 2026-12-09). Each
difference is for the owner to confirm; the assessment below follows
`versions.md`.

- **Border width.** The summary's shared border is the single boundary
  line of corners (i & mask = 0), which is exactly Simplex's reach: a
  Simplex 2D or 3D point reads corners from its base cell to base + 1 on
  each axis. `versions.md`: border bands as wide as each kernel's reach,
  since SuperSimplex 2D reads −1 to +2 cells from its base. A band of
  lattice lines b + lo to b − 1 + hi, around boundary line b, serves a
  kernel reading lo to hi from its base: one line (b) for Simplex, three
  (b − 1 to b + 1) for SuperSimplex 2D.
- **Tiers.** Today's tiers (`seed_keys.h`, owner 2026-12-05): near, 2¹³
  regions, octaves 512 and finer; far, 2²⁰ regions, octaves 1,024 to
  262,144. The summary's fine tier is 2¹² with octaves below 2¹².
  `versions.md` says "regional keys in every tier, no worldwide key" and
  doesn't change the tiers.
- **3D keys.** Today's 3D field (the caves) is keyed by cells
  (`KeyGrid::Cell`), released by 3D distance. The summary keys 3D noise by
  column. Section 3 shows the two shapes differ most here.
- **Keys per octave.** The summary derives a bundle per octave by HMAC.
  Today a region's key yields each field's seed one-way, and an octave's
  seed is that plus its index (FastNoise2's convention), so a cracked
  octave seed reveals the field's other octaves in that region.
  Per-octave one-way derivation from the region's (or band's) key gives
  the summary's isolation without sending a bundle per octave.
- **Rotations.** `versions.md`: none (one true field has one lattice). The
  summary doesn't use them either.

## 3. The shape of a key region

A key region decides, for every lattice corner of every octave, which key
hashes it. The decision must be the same for every box that reads that
corner, or the field has a seam, so it may depend only on the corner's
global lattice indices and fixed constants, never on the box. Two shapes:

- **A. Regions in lattice space** (the summary's): region index
  (i >> k, j >> k[, l >> k]) of the corner's skewed indices, k the shift
  from that octave's cell to the region. With lacunarity 2 and power-of-two
  wavelengths (every field's are: 262,144 down to 4), every octave's
  boundary is the same line in the world. In the world, a region is the
  unit square under the unskew transform: a parallelogram in 2D, a
  parallelepiped in 3D, slanted in z.
- **B. Axis-aligned regions in the world** (today's regions): a corner
  belongs to the region holding its unskewed world position, and to a
  band when that position lies within the kernel's radius of a boundary.

### Exactness and cost per corner

The noise itself costs about 30 to 50 operations a corner (the hash, the
gradient, the falloff). Inside a plateau (the box, widened by the kernel's
reach, within one region's interior) neither shape does any work per
corner: the box's key is fixed. The costs below are only for boxes that
meet a band.

| | ownership test | exact? | cost a corner, a box in a band |
|---|---|---|---|
| A, 2D and 3D | (i − b) within [lo, hi − 1], per axis | yes, integers | a subtraction and two compares an axis |
| B, 3D Simplex | 6x/λ = 5i − j − k (G₃ = 1/6 is rational), against two thresholds | yes, integers | about 3 integer operations and two compares an axis |
| B, 2D | x/λ = i − G₂(i + j), G₂ irrational | f64 from the global indices (consistent everywhere, since it depends only on them; `-ffp-contract=off` keeps it so), or exactly as a sign test of A + B√3 against C in int64 | about 4 f64 operations and two compares an axis; or two integer compares, with thresholds found once per lattice row of the box |

So the difference in cost is a few operations a corner, in bands only.
Neither shape is measurably costlier than the other.

### Security: what a key reveals beyond its region

Both shapes keep the property that matters: a region's keys (interior,
plus its bands) never include a neighbour's interior, so an unvisited
neighbour stays secret except near the boundary. Near it, the band's
corners, known to both neighbours, contribute to points on the far side,
which also need the far region's interior corners: partial information,
not the field. How far the band reaches past the boundary:

- **A:** hi − 1 lattice lines past the boundary. Simplex: none. The
  boundary line itself is the only shared one, so a key reveals nothing
  past its region. SuperSimplex 2D: one line, about 0.71 λ (the spacing
  of 2D lattice lines is 1/√2 of a cell).
- **B:** the kernel's radius past the boundary in every case: 0.71 λ for
  Simplex 2D (r² = 0.5), 0.77 λ for Simplex 3D (r² = 0.6), 0.82 λ for
  SuperSimplex 2D (r² = 2/3). A world-space band must hold every corner
  within that radius of the boundary, on both sides.

λ is the tier's coarsest octave: 512 in the near tier (B: about 420
units; today's blend reaches 512 past a near boundary), 262,144 in the far
tier (B: about 214,000; A: about 185,000; today's blend: 65,536). For the
far tier, either shape puts a band about two fifths of a region wide
around every boundary (its regions are four top wavelengths across): more
of the far tier's area near a boundary than today's blend. It reveals
only far octaves, which are released across the whole view anyway; it
matters for how many far keys a box needs, and so for release, not for
secrecy.

At equal area, A's regions are longer than B's squares and cubes: the 2D
parallelogram's long diagonal is about 32% longer than a square's, the 3D
parallelepiped's about 21% longer than a cube's. Released by distance, a
key of A therefore covers ground somewhat farther from the player.

### Future-proofing

- **The box-to-keys lookup** (`requiredKeys`) and the Surveyor's bound (a
  box touches at most 3 regions per axis per tier): B keeps both, the box
  widened by the kernel's radius instead of half the transition band. In
  A, an axis-aligned box's extent in skewed space is 1.73 times its side
  in 2D and 2 times in 3D, so it touches more regions, and the bound and
  the tier spacings need reworking.
- **Key release** by distance: B keeps today's geometry (columns by
  horizontal distance, cells by 3D distance). A needs distances to
  parallelograms and parallelepipeds.
- **Column keys for 3D noise:** in A, a 3D column region (i, j) isn't
  vertical in the world. Since i = x + (x + y + z)/3, its boundary is the
  plane 4x + y + z = constant, so a fixed (x, y) crosses into the next
  region every 3 region sizes of height: in the near tier, every 24,576
  units of depth or height. Every column is still in one bundle per
  region, but the regions a column needs depend on its height range. In
  B, column regions are vertical prisms whatever the height, as today's
  `KeyGrid::Column`.
- **2D and 3D regions together:** in B, the 2D regions and the 3D ones'
  footprints coincide, as today. In A they don't: the 2D and 3D skews
  differ.
- **Other noise kinds:** cellular noise (feature points on a square
  grid), value and Perlin noise (square lattices) and 3D SuperSimplex (two
  interleaved cubic lattices) each have their own lattice. In A, each
  kind's regions are that lattice's own unit shape, so a key region would
  mean a different shape per kind and the box-to-keys lookup would differ
  per kind. In B there is one partition for every kind; a kind brings only
  its kernel's radius (for cellular noise, how far its feature points
  reach).
- **Warped boundaries** (deferred, `design/seed-keys.md`): B evaluates
  the warp at a corner's world position, which is natural. A can warp in
  lattice space; it works, but the warp then differs per noise kind.
- **Rotations:** neither shape can rotate per region (one lattice). B
  leaves room for one rotation per field (a corner's world position found
  through it); A's regions would then turn with the field.

## 4. Recommendation

**B, axis-aligned regions, corners assigned by their world position.**
It keeps every geometric rule the engine already has (`regionAt`,
`requiredKeys`, release by distance, the Surveyor's 3-per-axis bound, the
tier offsets) and one partition for every noise kind. It also makes
column keys for 3D noise vertical, which the summary asks for. Its costs:
more reach past a boundary than A's (about 0.7 of the coarsest octave's
cell more for Simplex, where A has none, and 0.1 more for SuperSimplex
2D); and in 2D, an ownership test on f64
from the global indices (or an exact √3 sign test, or per-row integer
thresholds) instead of an integer shift. Both cost a few operations a
corner, in bands only.

A is the better choice if the tightest secrecy at boundaries matters more
than the geometry: with Simplex alone, a key reveals nothing past its
region.

Decided (owner, 2026-12-11; recorded in `versions.md`): B, one grid per
tier with no bands (bands generous enough for any kernel are just smaller
regions); today's tiers; 3D by cell; one key per tier and region, octave seeds
derived on the client; the hash a measured experiment (the prime hash
per sample as the baseline, a gradient table hashed once per lattice point
against it), as `versions.md` records. The list as it was put:
1. the shape (A or B);
2. the border width: the kernel's reach (as recorded), or one line;
3. the tiers: today's (near 2¹³ for 512 and finer, far 2²⁰ for 1,024 and
   coarser), or the summary's (2¹² and 2²⁰ split at 2¹²);
4. 3D keys: by cell (as today), or by column (the summary's);
5. keys per octave: derived one-way per octave from the region's or
   band's key, or sent as a bundle per octave;
6. the hash: a keyed hash (AES-NI, ChaCha, SipHash), or FastNoise2's
   prime hash seeded per corner with its key's 32-bit seed.

Then the measurements `versions.md` lists, before anything is built.
