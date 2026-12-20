# Seed keys

How the world seed becomes a hierarchy of keys, so that each client gets
only the keys for what it may generate.

## worldgen/seed-keys — The seed is a key hierarchy: clients get only the keys for what they may generate

- **Seeds are strings**: the user-visible seed is a UTF-8 string.
  A cryptographic hash of it (BLAKE3) gives a 256-bit binary world seed,
  which is **never used
  directly as RNG state.** What is hashed is the string's **canonical
  form**, so that the same text always gives the same world.
  It follows RFC 8265's OpaqueString (the PRECIS profile for passwords),
  with trimming added, at one pinned Unicode version (utf8proc's, Unicode
  18):
  - invalid UTF-8 is rejected, and so are unassigned code points (including
    noncharacters) and private-use ones: a later Unicode version may assign
    an unassigned code point and change how it normalises, which would
    change the world;
  - default-ignorable code points (Default_Ignorable_Code_Point: zero-width
    space, BOM, joiners, variation selectors, soft hyphen, tag characters)
    are removed, as UTS #46 does for domain names, and other control
    characters are rejected;
  - the string is normalised to NFC, not NFKC, so intentional distinctions
    (fullwidth forms, ligatures, superscripts) are kept;
  - space separators (Zs, e.g. NBSP) become U+0020, as in OpaqueString;
  - White_Space is trimmed from both ends; any whitespace left inside other
    than U+0020 (tab, line breaks) is rejected, and so is an empty result.
    Runs of spaces are kept.

  Upgrading Unicode only accepts more strings; seeds that were already
  accepted keep their canonical form, since NFC doesn't change for assigned
  characters. The steps are listed in `cartographer/seed_keys.cpp`.
  A scenario's `world.randomSeed` makes a new seed each run by using a
  ULID's text as the seed string (v0.2.15), so it goes through the same
  canonical form and hash.
- **Sub-seeds by one-way derivation**: the server derives sub-seeds
  (keys) for regions of space with BLAKE3's key derivation (one-way),
  so a client can generate chunks near the player (at a server-confirmed
  position) **without ever learning the world seed.** A client can then write
  a local ore finder or x-ray, but can't search the seed for distant
  structures. Minecraft's seeds are cracked from observed terrain because its
  effective structure seed is 48 bits behind a weak generator; a 256-bit root
  behind one-way derivation isn't open to that.
- **Release tiers, one key per region.** Octaves are grouped by frequency
  band into a few **release tiers** (near, mid, far), each with its own grid
  of key regions in world units, sized to the distance at which the tier's
  octaves may be released, and one key per region per tier. Each octave's
  seed in a region is derived one-way from that region's
  tier key (below), so a client holds a handful of tier keys
  rather than one per octave, and a box needs only the keys of the
  tiers whose octaves it uses. This matches information LoD
  (`world/progressive-lod`, `world/octave-pyramid`): a coarse level needs
  only coarse tiers' keys, so the server releases coarse keys widely
  (distant terrain is visible anyway) and fine keys only near the player.
  **A tier's release radius is the drawing radius of its coarsest octave:**
  a client needs a tier's keys wherever any of its octaves is drawn, and an
  octave of amplitude A is drawn out to about A / 10⁻³
  (`world/octave-pyramid`), about 125 λ with `surface`-like amplitudes
  (A ≈ λ/8). So a tier's boundary octave is λ ≈ R_release / 125, and its key
  spacing is a fraction of R_release, which bounds how many keys it needs.
  Placeholder tiers, for a view radius of 2¹⁷ ft (about 25 miles):

  | Tier | Octaves (lattice spacing) | Release radius | Key spacing |
  |---|---|---|---|
  | near | finer than about 64 ft, down to per-voxel | about 2¹³ ft (about 2.5 km) | about 2¹⁰ ft |
  | mid | about 64 ft to 256 ft | about 2¹⁵ ft (about 6 miles) | about 2¹³ ft |
  | far | coarser, continents included | the view radius, 2¹⁷ ft | 2¹⁷ ft |

  Octaves coarser than about 2¹⁷ / 125 ≈ 1,000 ft are drawn everywhere in
  view, so the coarsest levels exist only as data the finer levels build
  on. All of these assume `surface`-like amplitudes; each field's real
  amplitudes set its own boundaries.

  Each tier's key grid is offset from the others', so their region
  boundaries never coincide.

  The tiers above are the long-term placeholders. v0.2.15 built two, near
  and far (below), and the next paragraphs record how it got there. They
  were written for blended key regions; v0.2.16 step d replaced the
  blending with one worldwide field per octave (below), keeping the two
  tiers and their spacings (near 2¹³, far 2²⁰), and the blending remarks
  here are history.

  **As built at v0.2.15 step f (owner, 2026-12-05; since superseded, see
  step h below):** near (key spacing
  2¹⁰), mid (2¹³) and far (2¹⁷), plus a **continental tier** above the
  far one: octaves from 524,288 to 131,072, one field from a single
  world-wide key, not blended (blending across the far tier's 2¹⁷ key
  grid would put ridges along it). f32 holds there without regional keys,
  and the continents' layout is fine to leak.

  **Superseded in v0.2.15 step h (owner, 2026-12-05): two tiers, no
  global key.** The continental tier failed f32 away from the origin: its
  one region's coordinates reached about 2,400 top wavelengths at 10⁹,
  where a float steps 128 and 32 units, so its octaves were constant over
  rotated 128 × 32 rectangles, steps of a few units between them (straight
  lines in the terrain). Precision is set by a region's size, not its
  wavelengths: coordinates stay within about 0.5625 × the spacing of the
  centre, so f32 holds them to about spacing × 2⁻²⁴. Since step f every
  node samples all octaves of at least 4 times its spacing, so an
  octave's release radius is the level rule's (32λ beyond the handover,
  at least 1,024; `levelK` 128), not the amplitude rule above. Release only
  matters below the view radius (octaves from about 4,096 up are sampled
  everywhere in view), so:

  | Tier | Octaves, every field | Release radius | Key spacing |
  |---|---|---|---|
  | near | 512 down to 4 | 32 × 512 = 2¹⁴ ft | 2¹³ |
  | far | 262,144 (the top, owner: continents about 25 miles across) down to 1,024 | the view radius | 2²⁰ |

  Near is 2¹³ because a 2¹³ cube node samples the 512 octave (the caves'
  coarsest; 2¹³ is the Cartographer's ceiling, the octree's roots are 2¹⁰), and a box may be no larger than the key spacing of the
  coarsest tier it holds. Far is 2²⁰ for blending (4 top wavelengths a
  region), wider than its release radius: a far key lets a client compute
  the far band, from 1,024 up, over a 200-mile square (owner: accepted;
  the far octaves tell little, and the global key goes). Splitting by
  dimension instead (all 2D in far, the 3D in near) was rejected: it would
  release the full-detail surface across a far key; 2D and 3D stay
  separate by the two key grids. Grid offsets: near 3,011, far 2¹⁹ + 1
  (the origin mid-region, clear of the far blend bands). Precision: about
  0.0005 units near, 0.06 far. Measured blend dip: within 16,000 of a far
  boundary landmass's sd is 0.72 of mid-region's, about a third where both
  axes' bands cross (not seen by eye on an 800-mile map).
- **Two key grids per tier: cells for 3D fields, columns for 2D fields.**
  3D fields are keyed on a 3D grid of key cells, each covering a cube of
  the world, labelled (x, y, z) and released by 3D distance (at most
  3×3×3 per point). 2D fields are keyed on a separate 2D grid of key
  columns, each covering every height in its column, labelled (x, y) and
  released to anyone near that column whatever their height (at most 3×3
  per point). A 2D field doesn't vary with height, so a column key is the
  natural unit; using the z = 0 slice of the 3D grid instead would hand a
  player deep underground keys named for a height they never visit, and
  tie 2D secrecy to 3D release.
- **Which fields a tier holds.** (v0.2.15 built these fields: `landmass`,
  `terraces` and `mountains` have octaves in both tiers; `erosion`,
  `trigger`, `landStyle` and `ridgeStyle` are far only; `caves` is near
  only and the one 3D field. An octave's tier is chosen by its wavelength
  alone, and 2D and 3D stay apart by the column and cell grids. Field ids
  are fixed, and an id set aside, like 6 (`ranges`, removed), stays
  unused.) In Terra the far tier holds the octaves of
  `landmass` and `uplift` and the low octaves of `surface` and `erosion`,
  keyed by column, and the coarse octaves of the regional fields
  (`temperature`, `moisture`, `weirdness` and the rest), which are 3D,
  varying slowly in height (temperature with a vertical gradient), keyed by
  cell. So Terra's far-tier terrain shape is 2D, but the tier needs both
  grids. Terra's 3D density octaves end around the mid tier (huge caverns
  are a kilometre or so, far below a far key spacing). Bias-free dimensions (cave
  worlds, an underdark, `worldgen/dimension-profiles`) are dominated by 3D
  noise at large scale, so their far-tier terrain shape is 3D too.
- **One worldwide field per octave** (owner, 2026-12-11, built in v0.2.16
  step d; replacing blended key regions on stock FastNoise2). Each octave of
  each field is one lattice over the whole world, sampled by the
  Cartographer's own kernels (`deps/noise`), with its corners hashed by the
  seed of the key region each lies in. There is no blending, no border band,
  no per-region rotation (owner, 2026-12-09) and no boundary warp (dropped;
  owner, 2026-12-11), so a field is continuous everywhere with the
  statistics of one noise, and a region's seed decides nothing outside the
  corners it owns.
  - **Ownership:** key regions are axis-aligned, today's grids (3D fields by
    cell, 2D fields by column), and a lattice corner belongs to the region
    its world position lies in. It is decided exactly, by integer tests on
    the corner's indices, for every corner of every box, so every box agrees
    and there is no seam. Overlapped grids would be a grid at half the
    spacing, and bands wide enough for any kernel are regions in themselves,
    so none are used.
  - **Seeds:** one key per tier and region. Each field's and octave's seed is
    derived on the client from the region's key, one-way, with a label of
    the field, the grid and the octave (below), so adding a field changes no
    other seed. The server sends only what a client can't derive (the keys,
    from the world seed), batched, and does no per-octave work.
  - **Octaves stay separate:** one noise call per octave over the whole
    grid, as `world/octave-pyramid` needs, and a tier's octaves share no
    frame and no offset: lacunarity is exactly 2, so lattices nest (the
    nesting-offset question is the owner's, `worldgen/noise-fields`).
  - **Kinds:** SuperSimplex 2D for the coarse 2D fields, Simplex 2D for the
    others, Simplex 3D for the caves. Open: cellular noise (a distance to
    the nearest feature point) would need its own kernel with corner
    ownership.
  - **As built (v0.2.16 d):** `src/noise` (kernels ported from FastNoise2's
    Simplex 2D, SuperSimplex 2D and Simplex 3D, one FastSIMD dispatch, the
    same bits at every SIMD level); ownership by exact integer tests (3D
    exactly; 2D against a rational line within 3.3e-4 of a cell of the true
    boundary, inside `noise::regionPad`'s margin); at most 2 regions an axis
    to a call, a larger box being split; the octave seed BLAKE3 keyed by
    the region key over a label of field, grid and octave. The lattice hash
    is FastNoise2's prime hash.
- **Which keys a point needs:** a point's value depends only on the keys of
  the regions owning the corners within the kernel's reach, so a box needs
  the keys of the regions within that reach of it, and no others.
  `requiredKeys` and release widen a box by the reach only
  (`noise::regionPad` at the coarsest octave of the band), with no
  transition band added. Inside a region's interior a box needs one key a
  tier; across a boundary, both regions' keys.
- **Cost** (as measured, v0.2.16 d): about 1.85× stock FastNoise2, weighted
  by the Cartographer's real requests (1.5 to 2.05× at the finest octave),
  against a target of under 2×. A box inside a region and one across a
  boundary cost about the same, since every corner goes through the same
  ownership tests.
- **Security consequence:** the lattice hash (FastNoise2's prime hash) is
  not keyed, so a 32-bit octave seed can be brute-forced from terrain
  observed in a region. That reveals the octave across that key's region,
  which a holder of the key already has, and nothing else (below). It also
  means **the server must never send generated data for places whose keys
  it withholds**, unless the hash is keyed (then what observation reveals
  stays within about a kernel's reach of what was seen). A keyed hash
  (AES-128 measured in the experiment) was dropped as unneeded: fog of war
  and the key hierarchy are enough (owner, 2026-12-12).
- **Terrain shape is never public:** its octaves are keyed like everything
  else, and a client gets only the keys for what it may generate.
- **Cracking an octave seed reveals nothing about any other octave, field or
  region.** An octave's seed is assumed crackable from terrain observed in
  its region (2³² per octave, the lattice hash being unkeyed), and that is
  fine; the requirement is only that what is learnt stops at that octave in
  that region. It holds because:
  - tier keys are KDF outputs from the root with their own labels (tier,
    key region), never offsets from a shared seed, so they are independent
    and the root can't be recovered from them;
  - each octave's seed is derived one-way from its region's key (BLAKE3
    keyed by it) with its own label of field, grid and octave, so a cracked
    octave seed reveals neither the region's key nor the other octaves and
    fields of that region, nor any other region's;
  - a point's noise depends only on the keys owning the corners within the
    kernel's reach, so even a cracked seed predicts nothing past its own
    region, and nothing past the region's edge by more than that reach;
  - with more regions than 2³² seeds, some regions share a seed by chance,
    but finding which would need the root, so a cracked seed predicts no
    particular region.
- **Keys are derived from the root, not from each other:** "hierarchical"
  means the tiers, not a chain of derivation between them: every tier key
  comes from the root, and holding a coarse tier's key yields nothing
  finer.
- **Non-local processes declare a maximum radius of influence:** their keys
  sit in a tier whose regions are at least that wide, or they stay on the
  server. Made local at a coarse scale where possible: rivers computed on a
  coarse grid from coarse elevation with a capped basin size become a
  coarse field, with fine detail (the riverbed) local around the path.
  Continent-wide drainage, as in Dwarf Fortress's worldgen, is too non-local
  for this design.
- **Domain separation and server-only branches:** derive every key with a
  context label through a proper key-derivation function (HKDF or BLAKE3's
  key derivation): a tier key as "worldgen / tier far / key region (x, y)",
  and from it each purpose as HKDF-Expand with its own label, taking as
  many bits as it needs (a label of field, grid and octave for a 32-bit octave seed). Purposes are derived by
  label, never by slicing a key into fixed pieces, so there can be as many
  as needed and adding one later shifts no other. Secrets live on branches no
  client key leads to: ore resolution (`geology/ore-sites`), structure
  plans (`worldgen/structure-plans`), per-world recipes
  (`crafting/per-world-recipes`), Enigma's secrets.
- **Per-point hashing needn't be cryptographic:** keys and octave seeds are
  derived once per region with the slow one-way function; lattice corners
  are hashed by FastNoise2's own fast prime hash with the 32-bit seed of the
  octave and of the region owning the corner. The hash is not keyed, so a
  seed can be brute-forced from observed terrain. That reveals only that
  octave in that region, which a holder of the region's key already has, so
  the security sits in the derivations and in what the server sends (see the
  security consequence above).
- **Keys can't be revoked:** a client keeps any key it was given, which is
  fine, since its player was there.
- **Boxes and keys:** a unit of work (a chunk, or a coarse volume: a
  world-aligned power-of-two box no larger than the key spacing of the
  coarsest tier it holds) touches at most 3 key regions per axis per tier,
  counting the kernel's reach past the box, so the per-request key table
  stays at 3×3×3 per tier for key cells and 3×3 for key columns;
  `requiredKeys` widens the box by that reach only (`worldgen/cartographer`).
- **Release:** a client receives, per tier, the key cells and key columns
  touched by its generation radius for that tier, widened by the kernel's
  reach (columns by horizontal distance alone):
  near-tier regions within about 2¹⁴ ft (v0.2.15 step h: two tiers),
  far-tier across the view radius of 2¹⁷ ft. It can predict at most about a region
  past what it may generate. Secrets stay on server-only branches
  regardless.
- **The fork fallback is the scheme itself** (`deps/noise`, owner,
  2026-12-11): the kernels are our own, each lattice corner hashed with its
  owner region's seed, giving one true field. Stock FastNoise2 can't do
  this, and stays vendored as the reference for tests and `--time-noise`.
- Open: the number of tiers beyond v0.2.15's two, and their spacings; how
  cellular noise is keyed (it needs its own kernel with corner ownership); the derivation
  function; whether client generation is used at all (`net/replication`).
