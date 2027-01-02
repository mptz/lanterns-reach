# Glossary

Glossary of engine and architecture terms; definitions live in the home entries.

Each entry gives the meaning in a sentence or two and the slug of the entry
that defines it in full.

## Terms

**actor** — An owner of state that runs one turn at a time, so its state
needs no locking; everything that runs on a worker is an actor's turn.
`sim/concurrency-model`

**appearance id** — A process-wide number for one distinct face appearance,
separate from block states, so states that look alike can share faces and
merge in meshing. `render/block-textures`

**batch** — What the Dispenser hands a worker: one or more work items from
one pull source, run in order. `engine/dispenser`

**bin (of octaves)** — The octaves of a field that one level of the terrain
tree adds on top of its parent's. `world/octave-pyramid`

**borrow and owner** — Every shared object has one owner, which alone can
change it, unlink it or hand it on; anyone else gets only a borrow, valid
within the current turn. `sim/concurrency-model`

**Brick** — The engine's one container of cells: a 64³ block of cells at a
power-of-two cell size, holding either one uniform value or indices into a
palette. `world/brick`

**Cartographer** — The world-generation service: given a region and a level
of detail, it produces that region's content from the seed (a terrain
node's: cells at full detail), without reading the world
or keeping state between requests. `worldgen/cartographer`

**cascade** — In GoalSource, the abandonment that spreads from a goal actor
to every dependent not yet started when it is abandoned or withdrawn.
`engine/goal-source`

**chunk** — A 64³ cube of one dimension, the unit of simulation, storage and
replication. `world/chunk`

**chunk actor** (`Chunk`) — A chunk's form while it is a member of a
Vicinity, which can simulate. It owns the chunk's Brick and
last-materialized time; outside every Vicinity a full-detail terrain node
owns them instead. `world/chunk`

**chunk blob** — The immutable, write-once saved form of one chunk's
plentiful content at one version, which becomes current only when a commit
names it in the manifest. `sim/concurrency-model`

**cleanup actor** — The actor a `retire` call hands objects to; it frees them
once no thread can still be reading them. `engine/dispenser`

**cleave** — Dividing one Vicinity, at a halt, into one or more running
Vicinities and at least one frozen one, which saves and shuts down; used
both to shed the chunks behind a receding viewpoint and to separate
players who walk apart. The inverse of a merge. `sim/vicinity`

**composed field** — A terrain-tree node's stored value of a field: its
parent's composed field carried down to the node's grid, plus the node's own
bin of octaves. `world/octave-pyramid`

**conserved transfer** — A move of a conserved thing between owners that can
neither lose nor duplicate it; the receiver always takes custody and
resolves it. `sim/concurrency-model`

**continuation** — The later turn of a parent that runs once the children it
halted are quiet; a parent observes its children only this way.
`engine/dispenser`

**crust** — Terra's near-surface rock, and its strength against the caves:
the profile read at a cell's distance to the nearest surface point over a
thinning factor from the nearby surface's steepness and openness, so it
thins on steep, rugged ground and holds elsewhere. `worldgen/crust-strength`

**dependency** — A goal actor whose completed data another goal actor's turn
reads; that turn runs only once all its dependencies have completed.
`engine/goal-source`

**dependency pointer** — The read-only link a dependent holds to one of its
dependencies, usable only inside the dependent's own turn.
`engine/goal-source`

**dependent** — A goal actor, seen from one of its dependencies.
`engine/goal-source`

**dissolve** — What a chunk actor does when it leaves its Vicinity: its
full-detail data becomes a terrain node again and the actor itself is
retired. A Vicinity dissolving (its last viewpoint gone) dissolves its
chunk actors. `world/chunk`

**Dispenser** — The process's single worker pool and actor scheduler, which
takes all its work from pull sources and holds no world state.
`engine/dispenser`

**draw node** — An unsplit cube node, drawn whole as its octants' sub-cubes
at its rung's cell size; a cube root unsplit is drawn at 16-unit cells.
`design/terrain-states.md`

**equity** — The ledger's location for consumed instances: consuming moves
an instance to equity rather than deleting it. `data/entity-ledger`

**frame thread** — The thread, outside the actor model, that turns input into
intentions and draws frames from published state, never waiting on
simulation. `engine/frame-thread`

**frozen and running** — A running chunk or Vicinity simulates; a frozen
one is readable but never written, though a frozen Vicinity still runs its
own turns to save and shut down. Both differ from halted, when nothing
is dispatched at all. `sim/vicinity`

**function actor** — An actor that exists for one turn, for work that
neither has dependencies nor is one: its inputs are set when it is made, and
its results are read afterwards. Work with dependencies is a goal actor.
`engine/dispenser`

**ghost** — A translucent preview of the block or edit a tool would make,
shown before the action and, held with the orientation modifier, turned
before placing. Presentation only. `input/preview-mode`

**goal actor** — An actor with one scheduled turn that computes its own data
from its inputs and its dependencies' data; its client owns it and
GoalSource sequences it. `engine/goal-source`

**GoalSource** — The Dispenser source for work with dependencies, one per
World: it decides when each goal actor may run and never owns one.
`engine/goal-source`

**grace period** — The wait between a `retire` call and the cleanup it
registers: the cleanup runs only once every online thread has passed a
quiescent point since the `retire`. `engine/dispenser`

**halt** — A parent's request, in its own turn, that stops the Dispenser from
dispatching work to some of its children, together with the continuation to
run once they are quiet. `engine/dispenser`

**halt token** — What a halt returns to the parent: it alone can resume the
child, and while held it lets the parent act on the halted child's state.
`engine/dispenser`

**hard message** — An exactly-once command between owners, such as a
conserved transfer or an edit; hard messages are queued in a Vicinity, never
in a chunk. `sim/concurrency-model`

**hard simulation** — The small, local, conserved part of the simulation,
modelled formally before it is built; everything else is soft simulation.
`sim/exact-core`

**hidden simulation state** — Per-cell data a chunk keeps only to simulate
efficiently (a schedule of next events, scent); private to its turns,
never persisted, digested or replicated, and never authoritative.
`sim/block-metadata`

**in-flight mark** — The mark a terrain node carries while a goal actor
is making it, naming that goal actor (`TerrainNode::inFlight`): kept on
the node, not on its parent, so each child of a request is judged alone.
`world/surveyor`

**intention** — What a soul wants its body to do (move, use, interact),
rather than a raw input; the body acts on it under its own physics.
`sim/player-embodiment`

**invariant** — A property that must always hold, named by an
`invariant/<entity>/<name>` id and stated with how it is enforced, its
release cost and why it matters. `DESIGN.md` ("How this is organized")

**key region** — The area of the world one seed key covers, in one release
tier. `worldgen/seed-keys`

**ledger** — The conservation accounting for scarce instances: each is
minted and sunk explicitly and is in exactly one location at a time, limbo
holding any that loading can't reconcile. `data/entity-ledger`

**local physics** — The client's own stepping of the player's body (and
perhaps nearby movers) on resident state in multiplayer, merged with the
authority's, which wins: the direction for client latency, leaning on
physics rather than prediction; the model is still open. Single-player has
none. `engine/frame-thread`

**nearest surface point** — For a cell below the surface, the point of the
height field nearest it under an anisotropic metric (its own top, a
neighbour's top or an exposed side), with the nearby points' normals
blended: what a cell's block and crust are decided from.
`worldgen/nearest-surface`

**safe band** — The depth below each column's surface, along the normal,
above which the caves can't cut whatever they are, so the caves field isn't
sampled there. `worldgen/crust-strength`

**surface fields** — The derived 2D grids every node carries:
`surface`'s gradient and openness, computed from its sampled fields.
`worldgen/surface-fields`

**urgent worker** — The Dispenser's worker for the urgent lane: it pulls
only sources registered there (the Surveyor's mail actor), on an eventcount
of its own, so their short turns never wait behind the pool's long ones.
`engine/dispenser`

**lockstep mode** — A configuration in which the terrain's work takes
turns with the frame thread, never overlapping it: the Surveyor's turn
handed to the urgent worker and waited for, and within it each request
handed to the pool's one worker through a baton (v0.2.32). Reduced
concurrency, for refactor checks that should move nothing and for reading
a bug in a defined order (`--lockstep`; free-running workers are the
default from v0.2.31). Repeatable in practice under `--fixed-clock`,
not promised. `engine/dispenser`, `sim/concurrency-model`

**merge** — Uniting two Vicinities that would touch into one, at a halt
of both: one absorbs the other (`absorb`), and only the absorbed members'
actors move. The inverse of a cleave. `sim/vicinity`

**mover** — An object in motion, owned and simulated by its Vicinity until it
comes to rest in a chunk and becomes settled, part of the chunk's own state.
`sim/concurrency-model`

**nudge** — A content-free wake-up telling an owner to look again, perhaps
with a hint of where; losing or repeating one is harmless.
`core/level-triggered`

**Observer** — An in-world object that keeps part of the world simulated
without a player present, with a diegetic cost; it is a viewpoint that draws
no frames. `sim/residency-levels`

**octant node** — One of the 8 octants of a cube node, itself a node; a split
node's children are its octant nodes, and the node's sub-cubes belong to them.
A chunk's octants are drawn, never sampled. `design/world-trees.md`

**octave pyramid** — Terrain as a stack of levels, each adding a band of
noise octaves to the one above, so the same structure serves generation,
storage, rendering and replication at every level of detail.
`world/octave-pyramid`

**optional property**, **mandatory property** — The two kinds of a block's
variant property: an optional one may be absent (a flag is one, absent
meaning false), a mandatory one always has a value. No value is a
designated default. `world/block-states`

**palette** — A Brick's table of the distinct values its cells use, which the
cells index. `world/brick`

**passkey** — A token type that only the Dispenser can create, given to a
turn, so that only code running in a turn can reach turn-only state and
APIs. `engine/dispenser`

**perception index** — A published index from regions of the world to the
viewpoints that perceive them, used to route events such as sounds.
`world/surveyor`

**physics proxy** — A soft, read-only projection of a mover's bounds and
collision-relevant state into the chunks it overlaps, published by its
owner with a TTL, so chunks can react to movers they don't own (a pressure
plate, a pickup). Opt-in per object kind. `sim/vicinity`

**pixel-checked** — Of a capture, compared with its reference by visible
difference (`tools/compare_captures.sh`, `imgdiff.py --tolerant 1 --cluster
4`): it passes when every differing pixel's colour is within 1/255 of a
pixel of the other image at most one pixel away, or the pixels that aren't
form no 8-connected cluster of 4 or more; nothing is masked, since compared
captures show no text panels. Exact identity is still reported, and small differences
are listed rather than investigated (`versions.md`, shared rules).

**plentiful** — Everything the simulation holds that isn't scarce: terrain
shape, ordinary blocks, soft simulation state. It is saved in each chunk's
chunk blob, not tracked by the ledger, and a crash or bug may duplicate or
lose some of it, which is accepted. `sim/concurrency-model`

**probe** — An opaque box drawn where a node's mesh isn't on the GPU yet, so a
seen sample can land on it and ask for the node it stands for; black, or magenta
with the seen-samples view on. `design/world-trees.md`

**pull source** — An object the Dispenser pulls work from (implementing
`DispenserSource`): a Vicinity for its own and its chunks' turns, a World's
GoalSource, the World for work outside every Vicinity. Every actor's turns
come through exactly one pull source at a time. Not a fluid source block or
a light source. `engine/dispenser`

**quiescent point** — A moment when a thread holds no borrowed pointers, such
as the end of a turn or frame; grace periods are counted in them.
`engine/dispenser`

**quiet** — A halted subtree with no work in flight, which is when its
parent's continuation may run. `engine/dispenser`

**refinement** — Replacing a terrain-tree node with its children at the next
level of detail: four column nodes, replaced together once all are installed;
for a cube node, only its seen octants' children, each swapped in per octant
(see octant node); see also split. `world/world-trees`, `world/surveyor`

**Registrar** — The World's persistence actor and its single committer to
the save. `engine/world`

**release tier** — A band of noise octaves (near, mid, far) whose seed keys
are released together, at a distance suited to that band.
`worldgen/seed-keys`

**residency** — What of the world is held where and at what level of detail:
unloaded, a terrain node the World holds, or a frozen or running chunk
actor.
`sim/residency-levels`

**retire** — To end an object's use now and its life later: the caller has
unlinked it so nothing new can reach it, readers that reached it before
stay safe until they finish, and then it is freed. How long that takes,
and by what mechanism, is not the caller's concern. Render items are
retired the same way, with the GPU as the reader. `engine/dispenser`

**root block** — The block a tree grows from, flush with the ground; its
few states carry worldgen's choices for that tree, and its coordinates the
rest of the tree's variety. `worldgen/tree-generation`

**rung** — A band of the 3D by cell size c (1, 2, 4, 8, 16 units), drawn within
`rungRadius` × c of the viewpoint (256, 512, 1,024, 2,048, 4,096). The fine
mesh is used within the band's fine reach, the coarse beyond.
`design/world-trees.md`

**scarce** — Conserved and tracked by the ledger: items, mobs, pets,
vehicles and valuable blocks once minted. Each scarce instance has a ULID
and its own row in the scarce table, so it can be rolled back but never
duplicated or lost; everything else is plentiful. `sim/concurrency-model`

**scarce table** — The saved table holding one versioned row per scarce
instance, keyed by its ULID. `data/entity-ledger`

**seed key** — A key derived one way from the world's seed that unlocks
generation of one key region in one release tier. `worldgen/seed-keys`

**seen sample** — A drawn pixel the lighting pass picks, a few per screen tile
a frame, and reads back as the item it shows and its distance; what it asks
for depends on the item (a probe's node, a sub-cube's fine mesh, the 3D at a
flagged 2D point). `design/world-trees.md`, `design/terrain-states.md`

**sibling set** (`SiblingSet`) — The children of a terrain node (eight cube
nodes or four column nodes, made by a split), made and released together as
one goal actor; later stages are per node. A request can make all of them
(`childMask` a subset), but the 3D's upgrade makes only the seen ones.
`world/surveyor`, `world/world-trees`

**soft simulation** — Everything outside the hard simulation: simulation
that publishes state and reacts at its own checks, sending no messages. It
converges if a signal is lost or repeated, but it is not exact, and we
don't try to make it so: it needn't be deterministic, and duplication or
inconsistency there is accepted when it is cheap and self-repairing, since
nothing it holds is scarce. `sim/exact-core`

**soul** — The decision-maker bound to a body (a player, a creature's AI, a
logic machine), which senses through the body and sends it intentions.
`sim/player-embodiment`


**state hash** — A block state's durable identity: a 128-bit content hash
(BLAKE3) of its canonical text, its definition's ULID and its named
property values (absent optional properties left out), written like a
ULID.
This, not the state id, is what is saved. It is not a ULID: it carries no
timestamp and is derived, never minted. `world/block-states`, `data/stable-identity`

**state id** (`StateId`) — A block state's compact 32-bit number within one
process, used in palettes and resolved ahead of time, never saved.
`world/block-states`

**state table** — The process-wide table of block states and what systems
need to know about each, indexed by state id. `world/block-states`

**stratum** — Where a cube node's box lies against the 2D's surface
(`Terrain::stratumOf`), from the finest classified column node over it,
its sampled bounds widened by three sample spacings: **underground**
(wholly below, can't intersect it), **surface** (may intersect it) or
**sky** (wholly above). The terrain's invariants are stated by stratum.
`design/terrain-states.md`

**sub-cube** — One octant of a drawn cube node as drawn: a fine mesh at the
node's cell size and a coarse one at twice it, shown coarse first and fine once
seen, or a probe box while neither is installed. `design/world-trees.md`,
`design/terrain-states.md`

**superclass** — A placeholder block that coarse terrain holds where the
stage ladder hasn't yet chosen a specific block (generic stone, a soil, a
canopy): a block definition like any other, which refinement replaces by a
member before the terrain is playable, and which is never obtainable.
`world/progressive-lod`

**Surveyor** — The World's planning component: it decides what of the world
should be resident where, at what detail, and issues the work to get
there. `world/surveyor`

**sweep** — The background source of requests for what no pixel has shown: a few
rays a frame from the viewpoint, weighted toward the horizon and the motion,
stopping at what is made and has no line of sight through it. Built only
while nothing else is wanted, filling spare workers. `design/world-trees.md`

**System** — The root actor of the Dispenser's hierarchy, one per process;
from outside, worlds are loaded, paused and shut down through it.
`engine/dispenser`

**split** — The terrain trees' refinement operation: a node's half-size
children (four columns from a column, eight cubes from a cube). There is no
convert: a column node never becomes cube nodes, since the quadtree and the
octree are separate trees. `world/world-trees`, `world/surveyor`

**Terrain** — The World's two sparse trees of everything outside every
Vicinity: a quadtree of column nodes from 2¹⁷-unit roots, and a separate
octree of cube nodes from 1,024-unit roots (wanted within the 3D's reach),
both down to chunk-sized leaves. `world/world-trees`, `world/surveyor`

**terrain node** (`TerrainNode`) — One node of the terrain: a region held
at its level of detail, with no actor of its own; at full detail it owns
one chunk's Brick and last-materialized time at rest. `world/surveyor`

**column node** and **cube node** — The two kinds of terrain node. A column
node covers its footprint at every height, holds 2D data only (its 2D
fields and the height of the topmost solid block in each column) and has
four children; it is the default, and every root of the quadtree is one. A
cube node, in the octree, holds 3D fields too and has eight children, down to
chunk-sized leaves; cube roots lie over loaded column roots near viewers
(where players have built and, deferred, where `overhang` is high). A
node's data is not kept: roots keep no fields. Names provisional.
`world/world-trees`, `world/surveyor`

**time block** — A span of world time in `sim/random-ticks`'s hierarchy,
with its own key derived from its parent's; clients hold only current and
next blocks' keys, so they can't predict events beyond them.
`sim/random-ticks`

**turn** — One uninterrupted, single-threaded run of one actor.
`engine/dispenser`

**ULID** — A 128-bit identifier minted once, for an authored definition or a
scarce instance: a 48-bit millisecond timestamp then 80 random bits, written
as 26 characters of Crockford base32 (the first is 0–7). Every durable id in
the game, ULID or state hash, uses that 128-bit form and text.
`data/stable-identity`

**unit** — The edge length of one full-detail cell, and the engine's unit of
length: world coordinates, sizes and speeds are in units, and a cell at a
coarse level spans 2ᵏ units. How large a unit is in the game world is
`world/voxel-scale`'s choice (about a foot); engine docs speak in units.
`world/voxel-scale`

**Vicinity** — A set of chunks simulated together as one single-threaded
actor; Vicinities don't overlap, and they merge and cleave as viewpoints move.
`sim/vicinity`

**viewpoint** — A body's senses projected for scheduling: where it is, where
it faces and how far each sense reaches. Viewpoints alone decide what is
resident. `world/surveyor`

**withdraw** — A client's statement to GoalSource that a goal actor is no
longer wanted, after which nothing that depends on it will start; it must
come before the goal actor is freed. `engine/goal-source`

**worker marker** — A thread-local mark set only while a generation turn
runs: a pool worker's (`worker::Turn`; tests' `worker::TestTurn`), not the
urgent worker's (the Surveyor's turn doesn't generate). Checked by code that
may run only in such a turn, such as the Cartographer's `generate`. A height
estimate, from any thread, is its one named exception
(`worker::HeightEstimate`). `engine/dispenser`

**World** — The actor for one loaded world, holding its records and planning
through its Surveyor. `engine/world`

**work item** — One unit of work a pull source hands out, run as one actor's
turn. `engine/dispenser`

**voxel AO** — Ambient occlusion computed per fragment from which of the
cells around a face's front cell occlude (a mask byte per quad cell, made
with the mesh), not baked into vertices, so greedy meshing keeps merging.
`render/voxel-ao`

**worldgen material** — One of a generator's own small, stable set of
materials (grass, dirt, stone, water…), which the Cartographer's Bricks
hold in place of block states. `worldgen/cartographer`

**worldgen palette** — A generator's mapping from its worldgen materials to
block definitions, through which a translation step outside the
Cartographer turns its Bricks' entries into interned state ids.
`worldgen/cartographer`

## Collisions

- **split:** a terrain-tree split (a node into its half-size children),
  versus the former name of a Vicinity cleave. "Split" is the tree's only;
  Vicinities cleave.
- **palette:** a Brick's palette (its table of distinct entries), versus a
  generator's worldgen palette (materials to blocks). Say "worldgen palette"
  for the second.

- **cascade:** GoalSource's abandonment cascade. Say "abandonment cascade".
- **client:** a GoalSource client (the actor that owns and registers goal
  actors), versus a game client (a player's process or a remote connection).
  Prefer "GoalSource client" and "game client" or "remote client".
- **epoch:** the Dispenser's wake-up counter, versus a random-tick epoch (a
  fixed span of ticks), versus the superseded snapshot epoch of saves, versus
  the reclamation epoch that grace periods replaced. Prefer "wake counter",
  "random-tick epoch" and "grace period".
- **join:** a player joining a world, versus a chunk joining a Vicinity as a
  member. Prefer "player join" and "chunk joins".
- **key:** a seed key (worldgen), versus a chunk key (a chunk's name in the
  manifest), versus a passkey (a turn's capability). Always qualify.
- **manifest:** the chunk manifest (the save's table of current chunk blobs),
  versus a content-bundle manifest (a hashed list of a bundle's contents).
  Prefer "chunk manifest" and "bundle manifest".
- **node:** an terrain node (a terrain node), versus a node of the Dispenser's
  halt hierarchy (System, World, Vicinity, Registrar), versus a waiter node in
  a condition's list. Prefer "TerrainNode", "hierarchy node" and "waiter".

## Former names

- job, task: now turn, or work item for a unit a pull source hands out.
- the exact core: now hard simulation.
- `elevation` (worldgen field): now `surface`.
- the periphery: now soft simulation.
- pickaxe (the one-block breaking tool): now pick. blade: now knife.
- client prediction (of bodies and movers): now local physics; edits are still
  shown provisionally and confirmed or rolled back.
- chunk mailbox, inbox: now the Vicinity's hard-message queue for that chunk.
- per-pair outboxes (two-phase step/reconcile): now Vicinity-owned movers and
  hard messages.
- reclamation epoch: now grace period.
- `afterGracePeriod`: now `retire`.
- terrain box: now terrain node.
- `OctreeNode`: now `TerrainNode`.
- a chunk actor retiring (leaving its Vicinity): now dissolving.
- built-in ready queue: now pull sources.
- blob (unqualified): now chunk blob; blob store: now chunk-blob store.
- partition, split (of a Vicinity): now cleave; `partition(spec, token)`:
  now `cleave(spec, token)`.
- the cut, the mosaic (terrain nodes drawn): now the drawn nodes, or the
  trees' state for what a digest covers (`treesDigest`); consistent (save)
  cut: now consistent snapshot.
- seam, for an interface or an architectural division (the render-graph
  seam, the `WorldQuery` seam, `net/client-server-seam`): now interface, API,
  boundary or layer (`net/client-server-boundary`). A seam is only a visible joint
  between two like things: chunk seams, texel seams, seams between levels.
- `sim/gpu-speculative-compute`: now `sim/fluids` (the GPU solver it was
  named for was cut). `sim/queued-updates`: now `sim/order-independence`
  (queues are the fallback, not the rule).
- ghost (a mover's projection into chunks): now physics proxy. "Ghost" is
  the tool preview only.
