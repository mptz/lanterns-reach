# Chunk variety: a budget of members per chunk, with no cutoffs at chunk faces

Status: **built for rocks** (v0.2.44; drafted with the owner during arc 5, after
v0.2.43, while planning the specific rocks, `geology/rock-superclasses`;
the rocks' plan below agreed with the owner). Rocks in v0.2.44
(`versions.md`, stage c); trees and brush when they come.

## Why

- **Memory:** a Brick stores its cells as indices into its own palette of
  distinct entries, at power-of-two widths (`world/brick`). Most chunks
  should fit **8-bit cells, 256 distinct entries**. The Brick's palette is
  the chunk's palette, built from what worldgen emitted: no standard
  palettes, no second indirection.
- **Character:** limiting the members a chunk uses (a few specific rocks,
  a few tree species, a few brush species in 64 by 64 units) costs little
  variety at that scale, and gives parts of the world distinct characters
  that reward exploration and replay.
- **What stresses it:** vegetation. A raw stone is one entry, so the rock
  budget is an aesthetic one; trees (logs in their orientations, leaves,
  roots' states) and brush (shrubs span cells and may span chunks) fill
  256 entries. The counts of states per species set the real numbers.

## The levels

- **4× and coarser:** one common worldgen palette of superclasses only
  (the eight stone superclasses and their gravels, generic canopy and
  brush, soils, water). Members blend into their superclass colour under
  haze at that distance (`geology/rock-superclasses`). Trying 4× as generic
  first; it can move.
- **1× and 2×:** specific members, budgeted per chunk as below.

## The problem

A budget enforced by a chunk makes a cutoff wherever it changes content: a
chunk out of stone slots drops a rock its neighbour keeps, and the
contact is the chunk's face. The budget must therefore never decide content
locally to one chunk. Content is decided by functions that agree on both
sides of every face; a chunk's palette lists what came out, and the budget
is a property of those functions, designed in and measured
(`worldgen/field-driven-features`), as the superclass shares are.

## The design

### 1. Each chunk picks its set

- For each category (stone members per superclass, tree species, brush
  species), a chunk picks a small **set** of members, a pure function of
  the chunk's coordinates, level and seed key: for example the top *k* by
  preference fields sampled at the chunk's centre.
- The preferences are slow fields (wavelengths of many chunks), so
  neighbouring chunks mostly pick the same sets, and their sets change one
  member at a time.
- *k* may itself vary by chunk (from a field or a hash): one chunk is all
  one rock, the next has three. That is where the character comes from.
- A chunk's neighbours' sets are as cheap to compute as its own (a few
  slow-field samples at chunk centres, shared across a request), so any
  chunk knows its 26 neighbours' sets without reading their data.

### 2. Smooth content (rock): corners list what all their chunks agree on

- Each point of the lattice at chunk corners (the rock lattice's 64 units
  are already that at 1×, `geology/rock-selection`) lists the
  **intersection** of the sets of the 8 chunks around it.
- A member's **presence** at a cell is its listed-or-not at the chunk's 8
  corners, interpolated trilinearly. A cell chooses among its superclass's
  members by score (`geology/rock-selection`'s highest score), each score
  lowered where the member's presence is low.
- **On a face only its 4 corners count**, and they are the same from both
  sides: both chunks compute the same scores there and choose the same
  member. No cutoff, exactly.
- **The bound is exact:** every corner's list is a subset of each adjacent
  chunk's set, so a chunk emits only members of its own set.

### 3. Features that cross faces (trees, shrubs): the intersection along their reach

- A tree or shrub is stamped by every chunk it reaches
  (`worldgen/tree-generation`). Its root may only choose a species that is
  in the set of **every chunk its reach touches** (its own, and the
  neighbours within its species' maximum reach of the root, above and
  below too). A neighbour then never receives a species it didn't pick.
- Within a chunk, species are chosen by presence from the column's corners
  as rock is, so the mix drifts across a face instead of switching at it.
- Single-cell brush is the same rule with no reach.
- Huge trees on continuations (`worldgen/feature-continuations`) follow
  the same rule over the chunks they reach, if their reach is known at the
  root; otherwise they are an open item.

### 4. A fallback where neighbours share nothing

- Where the sets around a corner share no member of a superclass present
  there, the corner has nothing to offer. Each superclass has a **base
  member** (shale for grey, limestone for cream, sandstone for tan, ...)
  with a small presence floor everywhere, which wins only where nothing
  else has presence. It is emitted only there, so a chunk goes over its
  stone budget by at most one member per superclass, and rarely.
- Vegetation needs no fallback: a root with no allowed species grows
  nothing, which is a thinning, not a cutoff, as long as it is rare.
  Whether a base species (grass, a cosmopolitan shrub) is needed is for
  measurement.
- **Counted by histogram:** the share of chunks using a fallback, and the
  share of chunks whose palette exceeds 256 entries (widened to 16 bits),
  which is acceptable for a small percentage.

### 5. Levels of detail

- A 1× chunk's set is a **subset of its parent 2× chunk's set**, so going
  from 2× to 1× only narrows the members shown, never brings in a new rock
  or species.
- 2× chunks (128 units) pick and intersect the same way on their own
  corners (the even points of the 1× lattice).
- The switch from 2× members to 4× superclasses is at a distance where
  haze blends them (visual continuity, `world/progressive-lod`).

### 6. What stays as it is

- The superclass choice (`geology/rock-selection`) is unchanged: the sets
  choose members within a superclass, never the superclass.
- After worldgen, play and growth (saplings, building, spreading plants)
  can add entries freely; a Brick widens when they do (`world/brick`). The
  budget is a property of generated chunks only.

## Rocks (v0.2.44)

The cell's tier (cover, basement, and from v0.2.44 the volcanic tier on
top, `geology/rock-selection`) and superclass are chosen as before; the
sets choose the specific rock within them.

**Candidates per tier and superclass** (geologically right and small;
`geology/rock-superclasses`):

| Superclass | Cover | Volcanic | Basement |
|---|---|---|---|
| grey | shale | andesite | granite, granodiorite, diorite; slate, phyllite, schist, gneiss |
| white | chalk | pumice | marble, quartzite |
| cream | limestone, dolostone | tuff | — |
| tan | sandstone, arkose, conglomerate, siltstone | — | — |
| red | red sandstone, red mudstone | rhyolite | — |
| charcoal | — | basalt, obsidian | gabbro, amphibolite |
| olive | — | — | serpentinite, peridotite, greenstone, soapstone |
| rose | — | trachyte | pink granite, orange granite, syenite |

Left out for now: kimberlite (narrow pipes), carbonatite (small rift
intrusions) and chert (an inclusion in limestone and chalk), features
rather than broad areas of rock, with the minerals work. The **base
member** of each candidate list is its first (shale, chalk, limestone,
sandstone, red sandstone; andesite, pumice, tuff, rhyolite, basalt,
trachyte; granite, marble, gabbro, serpentinite, pink granite).

**Preferences,** one per rock, linear in the inputs like the superclass
scores:
- belt, setting, composition, height above the cover's base, and the
  volcanic province (arc or rift);
- **metamorphic grade**, rising with the belt and with depth below the
  cover's base: grey's basement runs slate → phyllite → schist → gneiss
  as grade rises, the granitoids where it is low; greenstone and
  amphibolite follow it too;
- **one new slow 3D variety field** on the lattice, for the choices
  geology doesn't make (limestone against dolostone, sandstone against
  arkose, granite against granodiorite, pink against orange granite),
  shared by every superclass with weights of its own, at a wavelength
  shorter than the superclass fields' (1,000 units to start, the owner's
  choice, against 8,192; a rock's patch about half that along the
  surface, several to a superclass's area, changing every 8 to 16 chunks
  or so), so rocks vary within one superclass's area.

**Sets, corners and cells:**
- a chunk's set: at its centre, the top *k* = 2 rocks by preference for
  every tier and superclass (about 20 small linear evaluations, whether
  or not the chunk holds the superclass);
- a corner lists what all 8 chunks around it have; presence is
  trilinear from the corners; a cell takes the highest preference less
  the presence penalty among its superclass's candidates, the base member
  keeping a small presence floor;
- 2× chunks pick at their own centres; a 1× chunk picks its top 2 from
  its parent's set; 4× and coarser keep the superclasses.

**Cost:** preference and presence are both trilinear within a lattice
cell (at 1× a chunk is one lattice cell; at 2×, eight), so the effective
scores' differences are too, and the exactness shortcut of
`geology/rock-selection` still holds: a lattice cell whose corners all
choose one rock is that rock throughout, decided once, with (superclass,
rock) decided together so the per-cell work doesn't double. Only cells a
contact crosses, now also contacts between rocks of one superclass, are
decided point by point. The new fields are sampled at lattice points (a
few per chunk), not per cell. v0.2.43's superclasses cost about 10%
underground (8 chunks 365–383 → 410–417 ms); the budget for member choice
is a few percent more, measured.

## What this asks of geology and vegetation

- **Member choice becomes slow preference fields** read at chunk centres
  (`geology/rock-superclasses` gap 5): for the grey series, metamorphic
  grade by depth and setting, which the 64-unit vertical spacing can
  follow; for vegetation, climate, soil and exposure, as roots already
  read (`worldgen/tree-generation`).
- **Sets are local suites in practice:** the few members a chunk lists
  are the "rocks found together" of `geology/rock-suites`, without suites
  becoming in-game objects.
- **The budget tunes together with the fields:** wavelengths against the
  chunk size, *k* per category, and how often superclasses meet inside one
  chunk.

## Risks

- **Staircases:** a member shows only where all chunks around a corner
  have it, so its region ends within a chunk of where the sets change, and
  set changes follow the 64-unit grid. Noise in the scores that is strong
  against the presence penalty should let contacts wander off the grid.
  Judged by eye, on the GPU.
- **Thin variety at edges:** where sets differ, the members near the face
  narrow to the shared ones (or the fallback). Slow fields keep that rare;
  measured.
- **Vegetation counts:** until the states per species are known, the
  vegetation budget is a guess.

## Considered

- **A standard set of fixed palettes** (or a standard layout with slot
  tables per chunk): combinations explode (3 stones of 40, 4 trees, 6
  shrubs), and slot tables add an indirection. Not needed: the Brick's
  own palette is the chunk's.
- **Corner lists without chunk sets** (members chosen at lattice points,
  presence interpolated from them): exact at faces too, but a chunk's
  palette is the union of its 8 corners' lists, so the budget holds only
  statistically.
- **An exact cap by districts** (lists on a coarser lattice, a shared
  corner allowing only members common to every district it touches):
  members fade along a regular grid at the district spacing, which would
  likely show.
- **A budget enforced per chunk after generation** (drop or substitute
  members past the budget): cutoffs at faces.

## Open

- *k* per category, and whether it varies by chunk; the preference fields
  and their wavelengths.
- The presence penalty's shape and strength against the score noise.
- The base member per superclass; whether vegetation needs a base species.
- States per tree and shrub species, and so the vegetation budget.
- Whether 4× stays generic.
- Huge trees' reach, if not known at the root.
