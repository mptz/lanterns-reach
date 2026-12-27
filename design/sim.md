# Simulation

The simulation model: what is hard (exact, conserved, formally modelled) and
what is soft; how a cell's state and its timing are represented; how
effects propagate between chunks; what is simulated at all; and how it
degrades under load. How it runs on threads is `sim/concurrency-model`
(`design/concurrency.md`) and the Vicinity (`design/vicinity.md`).
Bodies, motion, fluids and logic machines are in `design/physics.md`;
souls (players, creatures) in `design/souls.md`.

Read with: `core/chunk-locality`, `core/opaque-chunk-queries`,
`core/parallel-by-default`, `core/fair-share`, `core/soft-over-hard`,
`core/closed-form-first`, `core/level-triggered`, `core/soft-state`.

## sim/exact-core — Hard simulation: a small, local, formally modelled core; everything else is soft simulation, justified under `core/closed-form-first`, `core/level-triggered` and `core/soft-state`

- Decision: the simulation has an explicit **hard simulation** — the
  mechanisms whose correctness depends on interleavings and must hold
  exactly — and it is kept small on purpose by pulling every approximate,
  good-enough mechanism out of it into the **soft simulation**. Preference
  order is soft, then local hard, then global hard (`core/soft-over-hard`).
  The hard simulation is **formally modelled before it is built**.
- **In the hard simulation** (each specified where linked):
  - **Conserved transfers in a Vicinity:** conserved messages with move
    semantics between chunks and their Vicinity, held in the Vicinity's
    per-chunk queues (chunks have no mailboxes), receivers resolving and
    never rejecting, assemblies committing in the Vicinity's own turn;
    conservation and exactly one location per entity (`sim/vicinity`,
    `data/entity-ledger`).
  - **Vicinity merges and cleaves** at halts, with nothing in flight
    (`sim/vicinity`).
  - **Persistence:** one save path per Vicinity, frozen or optimistic,
    through one short SQLite transaction (`sim/concurrency-model`,
    `data/entity-ledger`).
  - **Chunk lifecycle with custody:** one live instance per chunk; a chunk
    leaves a running Vicinity only by being cleaved off into a frozen
    Vicinity, which saves it; a hard message's receiver always exists.
  - **The mint is the soft→hard boundary:** harvest mints a soft-grown item
    into the ledger, a declared source.
  - **Valuable blocks tracked individually** (`sim/valuable-blocks`): minted
    in place when an ore site is resolved on reveal; sunk on decay and
    renewable (`geology/ore-sites`).
  - **Canonical content digests** (`data/content-digest`): what is digested
    is authoritative and canonical.
- **Outside it — the soft simulation:** closed-form processes, random-tick
  checks, relaxation fields, published state read at checks (markers,
  physics proxies) and content-free nudges, timestamped markers with TTLs.
  These are designed so that order, duplication and loss don't matter;
  their correctness claim is "converges to the right state and never
  violates the core's invariants", which is a short argument or a liveness
  property over a tiny state space. **Rule: a mechanism enters the hard
  simulation only if it cannot be made idempotent, level-triggered and
  soft.** Pulling mechanisms out pays twice: a smaller hard simulation, and
  a soft simulation that is nearly free to verify.
- **Modelling plan:**
  - **Tool:** TLA+ (PlusCal for the algorithm-like parts), checked with TLC;
    Quint (TLA-based, friendlier syntax) if the notation gets in the way.
    Reference for cost/benefit: Amazon's published experience using TLA+ on
    distributed protocols (Newcombe et al.).
  - **Scope:** 3 chunks in a line, then 2×2, in one or two Vicinities; one
    conserved item kind; an entity crossing, an assembly across a corner,
    and two rival assemblies; merge, cleave, save, crash and reload as
    nondeterministic environment actions.
  - **Safety:** totals conserved; each entity in exactly one place,
    including across crash and reload; a held cell changes only by its
    transaction's outcome; nothing addressed to an absent chunk is lost.
  - **Liveness:** every transaction resolves; some rival always progresses.
  - **Abstractions:** hashes and closed-form arithmetic are nondeterministic
    choices; the model checks the protocol, not the math.
- **Conformance (the model can't prove the C++ matches it):** property-based
  tests drive the engine through random interleavings against a
  single-threaded run, with content digests as the oracle; optionally, engine traces replayed
  against the spec (trace validation).
- **Open:** the first formal model, not yet written.

## sim/cpu-parallelism — Parallelism is a pool of workers running actor turns, not thread-per-subsystem

- Decision: concurrency is a **pool of worker threads that pull work**, not
  a fixed split of threads by subsystem (no "worldgen thread", no "physics
  thread"). Every work item is an actor's turn, pulled from a source
  (`engine/dispenser`). `core/chunk-locality` makes chunks independently
  schedulable, so chunks' turns (in a Vicinity) and goal actors' turns
  (generation, refinement and meshing of terrain nodes,
  `engine/goal-source`) are the parallel work by construction. How the
  pool works (no work-stealing, lock-free validated reads, lockstep mode for
  repeatable refactor checks) is specified in `engine/dispenser` and
  `sim/concurrency-model`.
- **This is the execution model; `world/chunk-scheduling` is the policy on
  top** (what runs next when oversubscribed). This says how work runs in
  parallel, that says in what order; they stay separate.
- **Memory layout is the real lever, not the thread count.** Parallel
  simulation is memory-bound, not compute-bound: the win is data-oriented
  design (structure-of-arrays, contiguous cache-friendly data, minimal
  pointer chasing), so workers are not stalled on latency. Consistent with
  `coords/axis-convention` (horizontal axes as inner strides for the hot
  sweep) and `world/brick` (one tight, pointer-free cell container).
- **Servers are assumed GPU-less,** so the CPU path is the one that must be
  excellent; any GPU use is an optional accelerator.
- **Worldgen split (the CPU-versus-GPU question for generation):** the
  **authoritative discrete decisions stay on the CPU** (integer-domain,
  reproducible, `core/worldgen-integer-domain`), because GPU floats are
  vendor- and driver-dependent, not bit-reproducible. The continuous
  candidate math (field sampling) could in principle run on the GPU, but
  that path is **shelved** under the GPU-less-server premise, and even if
  revived it stays reproducibility-leashed: candidate only, re-derived and
  validated in the integer domain, a GPU float never gating a discrete
  generation outcome. Fluids differ: they have no cross-machine
  reproducibility requirement, so a GPU fluid accelerator would be clean
  (`sim/fluids`).

## sim/speed-of-information — Effects propagate at most one chunk per tick; the sim's speed of light

- Decision: a bounded effect reaches **at most 64 cells (one chunk) past its
  home per tick**. This is the simulation's speed of information.
- **Why it's worth committing to:** every effect a step produces lands in
  the home chunk or one of its **26 neighbours**, so cross-chunk interaction
  is always local: a chunk calls only its neighbours' APIs, an arrow's
  sweep touches only adjacent chunks, and nothing needs the Vicinity for
  reads (`sim/concurrency-model`). Every bounded effect fits; only declared
  exceptions go beyond.
- **In world units:** 64 cells × tick rate per second. At 20 Hz: 1,280
  units/s ≈ 390 m/s (at `world/voxel-scale`'s foot). At 10 Hz: 640 units/s
  ≈ 195 m/s. At the 60 Hz base tick of `sim/multi-rate`, 3,840 units/s ≈
  1,170 m/s. Either way it covers terminal velocity (~55 m/s), fluid flow,
  thrown objects and arrows (50–100 m/s) and field/effect propagation. At
  low tick rates **sound is slowed** below its real 343 m/s (to ~57% at
  10 Hz); accepted, because players won't notice a variance in the speed of
  sound.
- **The limit is a ceiling; the effective speed is variable.** How fast
  information actually travels depends on how each subsystem is simulated:
  its rate (`sim/multi-rate`; a subsystem stepping at 20 Hz moves
  information at most 1,280 units/s), skipped steps
  (`sim/subsystem-rate-degradation`), and whether a chunk is simulated at
  all (`sim/residency-levels`).
- **Cellular and field effects are clamped; movers may exceed the limit.**
  Fluid, fields and other propagation travel at most at the limit. A
  **mover** (a body, mob or projectile) is owned by its Vicinity and
  simulated serially by it (`sim/vicinity`), so it may move faster than the
  speed of information, sparingly: its Vicinity steps it however far it
  goes. Correct, just not parallel — so the risk is scale, not correctness,
  and whether Vicinities merge earlier for fast movers is open there.
  - **Hitscan and bullet-speed projectiles are swept rays**
    (`sim/swept-collision`), resolved without propagating cell by cell;
    they aren't the concern.
  - **The concern is gameplay that drives many entities over the limit:**
    physics tricks that propel the player or entities very fast (launchers,
    explosion-propelled contraptions — the TNT-cannon class that other
    voxel games already have to police), and any item whose normal use
    crosses it. Every such feature is a design-time question: does it stay
    rare?
  - **Watched, cheaply:** the number of movers over the limit and the share
    of their Vicinities' budget they take are health metrics
    (`data/cheap-invariants` style counters, F1 overlay), so growth is
    noticed rather than discovered as lag.
  - Genuinely instant effects should preferably be redesigned with a finite
    propagation speed rather than escalated.
- **A limit on reach, not a sub-step count:** an effect moves as far as its
  physics says in one computation inside its chunk's step; it is not stepped
  64 times.
- **Speed limits make locality (a design lever).** In cellular simulations
  information moves at most one cell per step (the CFL condition), so
  radius-1 spill always suffices. Coupling belongs to each effect, not each
  subsystem: an effect has a **home scope** (where it normally runs) and a
  **maximum spill** (how far it can reach), runs at home and escalates only
  when it actually spills. Only effects with no speed limit (instant
  explosions, instant signals, whole contraptions moving at once) need
  more, and giving them a finite propagation speed (a shockwave expanding
  over ticks, signals with delay) is a game-design choice that buys
  locality, in the spirit of `core/diegetic-cost`. Working framing, not a
  tenet.

## sim/residency-levels — Chunks are unloaded, held by the World, or frozen or running in a Vicinity

- Decision: four residency levels. Only the last two have a chunk actor
  (`world/chunk`).

  | Level | Simulated | Readable by neighbours | Initiates effects |
  |---|---|---|---|
  | **Unloaded** | no | no | no |
  | **Held** (a terrain node the World keeps at some level, up to full detail, `world/surveyor`) | no | no; rendered and replicated only | no |
  | **Frozen** (a Vicinity's member that doesn't run: the border around its running chunks, or every member of a frozen Vicinity) | no | yes, nothing writes it | no |
  | **Running** (a Vicinity's member that runs, only in a running Vicinity) | yes | yes | yes |

- **Freeze at the edge** (`sim/vicinity`): nothing leaves a Vicinity; a
  thrown item or a machine driving away freezes at the boundary. Frozen
  chunks may evaluate closed forms on read (meshing, display) but don't
  materialize them.
- **No cascades by construction.** Only viewpoints decide what is simulated
  (`world/chunk-scheduling`, the Surveyor), never simulation effects, so a
  machine at the edge can't drag the loaded frontier outward. A deliberate
  chunk loader is a viewpoint with a diegetic cost.
- **Simulation is a budgeted service, not a fixed radius.** What gets
  simulated is the Surveyor's allocation of a simulation budget across
  demand, not a hard simulation distance; closed forms make the edge soft
  anyway, since anything not stepped is still exact when next looked at.
  Within the simulation distance, effort tails off rather than stopping:
  background checks follow `world/surveyor`'s curve (rate ÷8 per doubling
  of distance, constant work per shell).
  - **Demand** comes from viewpoints, from every sense: a heightened sense
    or a telescope may ask for distant places to be simulated (animals
    moving far away, seen through the glass), not only loaded. It also
    comes from **observer artifacts**, which keep a place running without
    its player (a farm), crafted in limited numbers at a diegetic cost
    (`core/diegetic-cost`); they are the chunk loaders' in-world form.
    **An Observer can move:** mounted in a rail car, it lets a train travel
    long distances, loading and simulating chunks as it goes. A moving
    Observer is a moving viewpoint, so its Vicinity follows it like a
    player's (`sim/vicinity`).
  - **Supply is clamped by the operator:** a total simulation budget per
    server, and optionally per player or per active player. Under ordinary
    circumstances players won't use their whole share, so the clamps bite
    only under load; within them, allocation follows `core/fair-share` and
    degradation follows `sim/subsystem-rate-degradation`.
  - **Exploits are bounded by the budget, not by forbidding perception:**
    super-hearing or a telescope spends its owner's share; it can't buy
    more than the share allows.
  - **A distant simulated place is a pocket of running chunks** with its
    own frozen border (`sim/vicinity`): another Vicinity, or a separate
    pocket in the demanding viewpoint's own, for as long as the demand
    lasts.
  - **Working framing, not a tenet:** simulate enough places to keep the
    illusion that the whole world is ticking. Like any magic trick, the
    illusion needs creative leeway in where the effort goes.
- **No simulation backlog on load or on starting to run.** Catching up
  stepped simulation would cascade and contradicts retiring debt
  (`sim/subsystem-rate-degradation`) and decay-only absence
  (`persist/presence-not-absence`). The only time-jump is closed-form
  evaluation (`core/closed-form-first`), exact and chunk-local, applied
  identically at load, on starting to run, and when a visible frozen chunk
  is meshed.
- **Distinct from load skipping:** skipping under load is `core/fair-share`
  choosing what runs *within* a Vicinity; residency is which chunks are
  eligible at all.
- Open: whether frozen chunks are visible (if view distance exceeds
  simulation distance, as in Minecraft, closed-form evaluation on meshing
  keeps them current).

## sim/subsystem-rate-degradation — Under load, subsystems run less often; the world clock holds

- Decision: this is a game, not a lockstep scientific simulation. **When
  demand exceeds the budget, individual subsystems run less often rather
  than the whole world slowing down.** Fluids flowing at half speed in a
  busy area is acceptable; the whole world lagging is not. Subsystems
  degrade independently, while the world clock and player responsiveness
  hold.
- **Simulation only, never world generation.** Generation stays a pure,
  repeatable function of (seed, address) (`core/worldgen-integer-domain`);
  load may *delay* it (`world/chunk-scheduling`), never alter its result.
- **Retire debt by default; catch up only below perceptibility.** A skipped
  update is normally lost subsystem time, not debt. A subsystem may repay a
  small debt by running modestly faster than real time only while the
  speed-up stays under the threshold of perceptibility; beyond that the
  debt is retired. Catch-up never spikes load when it is already high, and
  cellular subsystems never catch up by taking bigger timesteps (that
  breaks the reach bound and stability), only by extra ordinary updates.
  Processes with a closed form in elapsed time aren't stepped at all, so
  skipping and debt don't apply to them; growth never lags.
- **What degrades how:**
  - **Soft processes** (closed form or relaxation plus checks,
    `sim/random-ticks`) degrade by **lowering their check rate**: more
    latency, no change in dynamics, no backlog. Their propagation is shed
    first where players can't readily see it (scent, disease, slow fields).
  - **Flowing water** is soft too and degrades the same way; it already
    moves irregularly, so it has a diegetic excuse (`sim/fluids`).
  - **Stepped tiers** (`sim/multi-rate`): slower tiers' steps are skipped
    first; the fast tier and the world clock never skip.
  - **Sealed machines** promise deterministic behaviour, so they slow only
    **as a whole machine** (a straining machine, `sim/logic-machines`),
    never with parts of it skipping.
  - **Conserved transfers are never skipped.** They are hard simulation
    (`sim/exact-core`): a conserved message is processed promptly, and an
    assembly commits or doesn't. Load can delay the work that *starts* one
    (a piston strains), never leave one half-done.
- **Who runs less is `core/fair-share`'s decision.** Guaranteed minimum
  shares, burst credit and priority classes decide what runs; nearness to
  players ranks high. Slowdown should be visible, ideally diegetically
  (sluggish water, a straining machine), so players can tell slow from
  broken.
- **Cross-subsystem reads tolerate staleness.** A subsystem reads another's
  published state as it is; coupled effects (a current pushing a boat) are
  computed by the reading side.
- **Health metrics:** per subsystem, the share of demanded work that ran
  and the current check rate per soft-simulation type; per remaining queue
  (`sim/order-independence`), its size and the age of its oldest item (F1
  overlay, telemetry). Sustained growth is a signal to investigate, not
  just load.
- **Open:** the catch-up ceiling, debt lifetime, and how slowdown is shown;
  per-subsystem priority and budget split under `core/fair-share`
  (guaranteed minimum shares, burst credit settling to equilibrium,
  per-entity rather than per-subsystem).

## sim/order-independence — Updates never recurse and results never depend on visit order; write conflicts merge as integers or are hash-arbitrated

- Decision: **no block-state update** (fluids, logic machines, falling
  blocks, neighbour reactions) **runs its follow-on updates inline.** There
  are no recursive or depth-first neighbour updates anywhere in the sim. By
  default a follow-on is a level-triggered check that will observe the
  changed state (`core/level-triggered`, `sim/random-ticks`); where that
  can't work, an explicit, prioritized work queue with bounded work per
  tick is the fallback. Growth is closed form, never stepped or queued
  (`core/closed-form-first`).
- Why (the Minecraft lesson): redstone's location- and direction-dependence
  and quasi-connectivity come from order-dependent in-place updates.
  "Update suppression" (a recursive neighbour-update chain overflows the
  stack, the tick aborts halfway, and the world is left inconsistent) comes
  from recursion. Both are impossible by construction here: results can't
  depend on visit order, and there is no stack to overflow.
- **Write conflicts: integer merges and hash arbitration.** Order can only
  matter where two effects write the same target:
  - **Quantities** (heat, momentum, counts) merge by **integer addition** —
    commutative and associative, so neither thread nor queue order can
    change the result (and integers are what conservation wants anyway).
    Floats are not associative and are not used for merged authoritative
    quantities.
  - **Discrete conflicts** (two falling blocks into one cell, two mobs into
    one space) are won by the highest `hash(world seed, tick, cell,
    candidate)`.
  - Result: **unpredictable to the player** (no direction, position or
    order bias to notice or exploit — the wires don't show), and no
    dependence on turn order or thread count. Where results must be
    reproducible (generation, edits, conserved state), every configuration
    matches exactly; soft simulation converges
    (`sim/concurrency-model`, "Determinism and verification"). Same move as
    `worldgen/metered-information`: variety from a hash, free and
    reproducible.
  - **Exception: logic machines,** whose builders want predictability —
    see the sealing rule in `sim/logic-machines`.
- **Where queues remain, coalescing bounds them:** a cell queued twice for
  the same kind of update is processed once, so a queue is bounded by the
  cells it covers, not by the number of triggers. Markers need no queue:
  their bound comes from state, last-writer-wins (`sim/block-metadata`).
  Queue health is a metric (`sim/subsystem-rate-degradation`).
- **Open:**
  - which update kinds still need queues, versus closed-form state plus
    checks (`sim/random-ticks`);
  - the read rule inside a chunk's turn. This entry first required a
    snapshot discipline (read the last committed state, write the next,
    swap); under `sim/concurrency-model` a chunk's storage is written in
    place by its owner and neighbours are read through published state, so
    what a check reads of its own chunk mid-turn, and how that stays
    order-independent, is to be stated;
  - exact coalescing semantics.

## sim/block-metadata (draft) — A cell's authoritative state is its block state; there is no per-block metadata, only hidden simulation state and world-level records

- Decision: **a cell is exactly its block state.** The Brick holds every
  persisted, digested and replicated fact about a cell, as a 32-bit state
  id into the process-wide state table (`world/block-states`). There is no
  freeform per-cell side table. This keeps chunk content tight and
  pointer-free, and keeps concurrent reading of a chunk to the Brick's one
  validated-read path (`world/chunk-representation`), with no second
  structure to keep consistent with it.
- **Variety and timing come from closed forms, not stored data:** a
  process's official behaviour at a cell is a function of (the simulation
  key, state id, cell coordinates, world time):
  - **events are memoryless hashed streams** (`sim/random-ticks`): a
    state's events (a sapling growing, a crop advancing a stage, a burning
    block burning out) are a hashed Poisson stream on absolute time, keyed
    by (state id, coordinates) and the time block. Because the stream is
    memoryless, a cell needs no record of when it entered its state: it
    advances at the first of its events after it is next materialized, and
    a chunk that was absent catches up from its **last-materialized time**,
    one value per chunk persisted with it, never per cell;
  - **stages are states:** "how far along" is the block state itself (a
    sapling at stage 2, a cut reed stub regrowing, a fire burning), with a
    small closed domain per definition;
  - **an event's outcome is keyed by its official time:** what an event
    produces (the tree a sapling becomes, a drop, a variant) hashes the
    event's time as the closed form gives it, never the time a check
    noticed it, so outcomes don't depend on tick rates or residency. A
    sapling replanted at the same spot grows on a different schedule into
    a different tree, because its events fall at different times; the
    streams themselves never repeat, being fresh randomness in every time
    block. So no per-chunk seed or reseeding is needed;
  - **prediction is prevented by keys, not by reseeding:** the simulation
    key is a server-only branch of the world's root key; clients receive
    derived keys for the time blocks they may simulate, not the key itself
    (`sim/random-ticks`). Reloading a backup repeats outcomes, which is
    accepted: a local world is the player's own choice, and a server's
    players can't reload.
- **Hidden simulation state is allowed, never authoritative:** a chunk may
  keep any per-cell data that makes simulation efficient (a schedule of
  next event times, a timing wheel of burning cells, scent pass times, an
  index of cells with pending events), private to the chunk's own turns
  (`ActorOwned`), never read by another thread, never persisted, digested
  or replicated. It is either derivable again from block states and the
  closed forms, or soft data whose loss on unload is acceptable (scent
  fades, a trace is forgotten). Losing it can only delay or blur an effect,
  never change what the closed forms say.
- **Rare content too rich for a state is a world-level record a state
  refers to:** a written book is a new state of the book block whose
  property is a reference to a centrally allocated record, persisted at the
  world level and named by its ULID; sign text likewise. Reference
  properties are the one exception to small closed domains
  (`world/block-states`' per-definition state cap), allowed only for
  content that is rare per chunk, so palettes stay small. Scarce instances
  keep their own table (`data/entity-ledger`).
- **No inter-block references; cross-chunk growth is marker-based only.**
  No block's state points at another block. Growth inside a chunk is
  driven by checks (`sim/random-ticks`) and iteration during worldgen;
  growth across chunks happens only through face-layer markers, read by
  the receiving chunk's own checks (worked example below).
- **Cross-chunk markers are only a propagation mechanism**: a chunk
  publishes, in a **sparse marker map** keyed by cell, the projections of
  its face cells that neighbours need, to resynchronize chunks that are not
  always loaded or ticking. The map is readable by all 26 neighbours (no
  separate face/edge/corner grids; a corner entry is just another key).
  **Markers derive from the face layer only**: each is a function of the
  publishing chunk's cells touching the shared face, edge or corner (their
  block states, and hidden state where a soft process publishes it, such as
  scent pass times and fire's ignition times), never of deeper cells, so
  reach doesn't depend on the kernel: a reed 500 blocks tall crosses seams
  the same way a 3-block one does. O(surface); empty in the common case.
- **Markers are ephemeral and soft** (`core/soft-state`): they can be wiped
  at any time (unload, memory pressure, a bug) and are rebuilt from block
  states on the next refresh. Persisting them is never required. Because
  nothing published carries information that isn't in authoritative state
  or acceptable to lose, loss can't change an outcome or open an exploit.
- **Markers carry state, not events:** they do the propagation job a queue
  would, but newer state overwrites older (last-writer-wins), so the map
  can't build a backlog (its size is bounded by the boundary band × the
  number of marker kinds, not by how much has happened), and losing it is
  recoverable, because the chunk repopulates it from its own block states.
  This is the precise sense in which it replaces a queue for everything
  outside the hard simulation (`sim/exact-core`).
- **Eager rebuild on load; persistence not needed.** A chunk rebuilds its
  marker map when it loads (cost O(face cells with marker kinds), usually
  zero), so the map exists before any neighbour reads it. With no
  persistence plus eager rebuild, reloads add no perceptible seam.
- **Seams converge to imperceptible; border checks equalize latency.**
  Inside a chunk an effect waits for one check (mean 1/λ); across a seam it
  waits for two in series: the publisher's refresh, then the consumer's
  check (mean 1/λ_pub + 1/λ_con). So the random-tick sampling
  (`sim/random-ticks`) **boosts checks ~2× in the face layer**, bringing
  the seam's mean latency back to 1/λ. Safe because checks are idempotent
  and only materialize state; cost ≈ 6/64 of a chunk's cells, ~9% more;
  deterministic because the weighting is part of the hashed check process.
  **Boost to equalize, not to maximize:** more than ~2× makes the seam
  visible the other way. The residual difference (variance of two
  exponentials in series vs. one) is below perception.
- **Consequences:** scent trails are hidden state; fire's schedule is
  hidden state derived from burning states; continuation records for huge
  trees become boundary states (below, and
  `worldgen/feature-continuations`).

### Worked example: closed-form growth crossing a chunk border (U20)

A reed whose top is in the face layer of the lower chunk L grows one block
taller, into the face layer of the upper chunk U. It tests how closed-form
growth produces a cross-owner effect when a cell is exactly its block state.

- **States.** A reed that grows up to 9 tall has 9 states, one per height:
  every segment holds its height, since a cut can make any segment the top.
  The **tip** is not a state: it is whichever segment has air above it. A
  column's maximum height is a hash of its base cell, which a segment at
  height h finds h − 1 cells below its own coordinates, so reeds vary (3 to
  9 tall, say) from coordinates alone. All 9 states present to players as
  one reed (`world/block-states`).
- **Growing inside a chunk.** The tip's growth is a memoryless hashed stream
  keyed by its state and coordinates (`sim/random-ticks`). Each event grows
  0 or 1 blocks, keyed by the event's official time and the column's
  coordinates; skipping with probability p is the same as growing at rate
  λ(1 − p), so columns grow at varied speeds, and no single event places
  blocks in two chunks. Nothing records when the tip arrived: the chunk
  materializes all its cells together, so its one last-materialized time
  covers them.
- **Why every segment holds its height** rather than only the tip holding a
  stage: a cut makes any segment the top, and that segment then knows how
  far it may still grow without looking down the column, which markers
  couldn't support across a seam. A tip-only stage (fewer states: with 1 or
  2 blocks per stage, 5 stages plus one stem state reach 9 or 10) suits
  plants that can never straddle a seam.
- **Crossing the seam (L → U).** L's tip in its face layer is visible to U
  as a marker (reed, height h). U's check sampler includes its own
  face-layer cells adjacent to neighbour markers of an extending kind, so
  the air cell above gets checks though plain air carries none. **Growth
  across a seam starts when the receiving chunk observes the marker:** U
  grows height h + 1 at the first growing event of the tip's stream after
  the check at which U first sees it, and the new segment is U's tip. A
  state holds no time, so U can't know when L's tip arrived; starting at
  observation is what the stream's memorylessness makes unbiased, and costs
  only the wait for that check (about one check interval, with the
  face-layer boost). No message is sent. If U is absent, the reed doesn't
  grow into it while it is away; it starts when U loads and observes the
  marker. That is the price of storing no time, accepted for soft growth.
- **L learns from U's face layer the same way:** L's face segment is the
  tip only while U's adjacent face cell is air, which it reads from U's
  markers.
- **Cuts.**
  - **Anywhere inside one chunk:** purely local. The segment below the cut
    is the new tip, and its stream starts from the cut, which is an edit in
    that chunk's own turn and so a materialization.
  - **At U's face cell:** the segment below is L's. L sees air above at its
    next check and becomes the tip from that check, by the same observation
    rule. There is no instant regrowth: L counts no events from before it
    observed the air, even if it last materialized long before the cut.
  - **At L's face cell:** U's segment reads L's marker (air) at its next
    check and loses its support, as sugarcane does.
- **Obstruction:** a block placed in U's face cell above L's tip is simply
  its state, seen through U's marker; L's tip is not a tip while the cell is
  occupied, and becomes one again from the check at which it sees the cell
  clear.
- **Loss is harmless:** markers can be wiped at any time and rebuilt from
  face-layer states, and no rule credits growth from before an observation,
  so there is no "cut, walk away, instant regrowth" exploit.
- **Latency:** materialization waits for the next check of the face cell;
  where a visible delay would read as a bug, a check can be scheduled sooner
  (a hint, per `core/level-triggered`).
- **Features too large for their own states use boundary states.** A
  sequoia's trunk crossing a chunk face is a **trunk-crossing state** in the
  face layer carrying a few small classes (species, growth remaining, a
  trunk-radius class, a lean). The receiving chunk builds its whole 64-block
  section of the tree from that state and a hash of the crossing cell's
  coordinates (plus the crossing event's official time, for a tree growing
  after worldgen), so random decisions are made once per chunk crossed, not
  once per block. Players see an ordinary log (`world/block-states`). This
  is how continuations carry huge features without records
  (`worldgen/feature-continuations`).
- **Rejected:** a single anchor at the plant's base with segments in U
  tagged by its version and cross-chunk assertions (inter-block references
  and messages); per-cell anchor times and cut records (state beyond the
  block state), which would have made re-anchoring exact to the cut time
  and let growth progress into an absent chunk.

- **Open:** which processes keep hidden state, and what each loses on
  unload; how world-level records are owned, collected and replicated; the
  marker map's refresh cadence.

## sim/random-ticks — Random ticks are checks, not drivers: a hashed per-cell Poisson process on absolute time that materializes closed-form state

- **Reference (Minecraft, from memory):** a global game-time counter per
  world advances every server tick; chunks store `LastUpdate` and
  `InhabitedTime` (the latter drives local difficulty) but nothing catches
  up. Every tick, each ticking 16³ section picks `randomTickSpeed` (default
  3) random blocks, and blocks with random-tick behaviour react (crops
  advance, leaves decay, ice melts, fire spreads). Lazy and unloaded chunks
  get none, so farms only grow while a player is near. Elegant, but it pays
  every tick for blocks that mostly do nothing.
- **Our times:** a global world time T always advances while the server
  runs (`coords/typed-time`); stepped subsystems keep per-(chunk,
  subsystem) step counters (`sim/subsystem-rate-degradation`); closed-form
  processes keep an anchor t₀ (`core/closed-form-first`), which for cells
  is the chunk's last-materialized time, since no cell records when it
  entered its state (`sim/block-metadata`). A closed-form value is a
  function of T and its anchor, whether or not the chunk ticked in between.
- Decision: **a random tick is an event of a per-cell Poisson process** with
  rate λ (Minecraft's default is ≈ 3/4096 per cell per tick). An effect
  that fires with probability p per tick is the thinned process with rate
  λp.
- **Realized on absolute time, never per evaluation**
  (`core/closed-form-first`'s correctness condition):
  - **Fixed time blocks** (e.g. 1,024 ticks) with a hashed event count per
    (cell, time block) and hashed offsets within it, so "events in
    [t₀, now]" is well defined however the interval is split.
  - **Hierarchical split:** sample a large time block's count, then divide
    it between its halves with a hashed binomial draw, recursively. Any
    interval's count costs O(log Δ), and children always sum to their
    parent, so long absences are cheap. Counting over [t₀, t₁] walks it
    like a segment tree: time blocks wholly inside contribute their count,
    and only the two boundary blocks per level split further, about
    2 log₂(Δ/E) steps (some 30 for a year at E = 1,024 ticks). The first
    event after t₀ is a descent to the first non-empty time block after it,
    also O(log Δ); a multi-stage process repeats it once per stage until it
    saturates.
  - **Every time block has its own key:** its hash key is derived from its
    parent time block's key, and the top one's from the region's simulation
    key, a server-only branch of the world's root key (`worldgen/seed-keys`).
    A key derives nothing above or beside it. Clients receive the keys of
    the current and next time blocks at one level (a few in-game hours, a
    placeholder) for the regions they may simulate, so they compute events
    within that horizon and can't predict beyond it; the server holds the
    top keys, and its catch-up stays O(log Δ), one key derivation per step.
    Catching up chunks loaded on the server is the server's alone: clients
    receive the resulting states.
  - **Portable samplers:** the Poisson and binomial draws are integer or
    fixed-point, so every machine draws the same counts
    (`core/worldgen-integer-domain`).
  - **Catch-up is exact by default:** a chunk loaded late reaches the same
    states as one simulated continuously. A process kind may declare a
    cheaper approximate catch-up (for example drawing its end state directly
    once an absence is long enough that the start no longer matters) after
    review, provided it yields an outcome the process could have produced,
    stays deterministic, and applies only to intervals no client held keys
    for, since a client computing a released window itself would disagree.
    The server is authoritative; how much pop-in a shortcut may cause is a
    gameplay judgement, not a fairness one.
  - **Saturation early-out:** a process at its maximum (a fully grown crop)
    stops counting.
- **The process's own dynamics are closed-form** (`core/closed-form-first`):
  a crop's stage after Δ is `min(max, stage + N)` with N the event count of
  its native growth process over the interval — the same distribution as
  Minecraft's random ticks, at zero per-tick cost, in every residency level.
- **Reactions that depend on neighbours are closed-form per cell too.** A
  cell's ignition, for example, is a hashed exponential hazard that starts
  when a neighbour began burning. Leaf decay, spread of grass or moss, and
  similar reactions take the same form.
  - **Within a chunk,** the chunk knows when its own cells ignited (its fire
    schedule is hidden simulation state, `sim/block-metadata`), so each
    neighbour's ignition time is an exact closed form, and random-tick
    checks observe and materialize it.
  - **Across a seam, the same closed form, through the soft cross-chunk
    mechanisms:** the burning face cell's marker publishes its ignition
    time (hidden state a soft process publishes, as scent publishes pass
    times), a content-free nudge with a location hint prompts the receiving
    chunk to check the cells beside it (`core/level-triggered`,
    `sim/concurrency-model`), and that chunk's own check evaluates the
    hazard from the published time and decides ignition. So fire crosses a
    seam on the same schedule as it would inside one chunk; only the
    materialization waits for the receiving chunk's check.
  - **Lost hidden state** (on unload) falls back to observation: the hazard
    starts when a check first sees the burning neighbour, the rule growth
    uses across a seam. A wiped marker map is rebuilt with the times from
    the publisher's hidden state; only losing that state itself costs
    exactness. Loss can delay a spread, never change what the closed forms
    say.
- **Random ticks are CHECKS, not drivers of change** (`core/level-triggered`).
  A check reads the current closed-form state of a cell (and its
  neighbours' published state) and materializes it in the world: places the
  grown extension, shows the fire, removes the decayed leaf. It is
  level-triggered and idempotent: a missed check is caught by the next one;
  a repeated check changes nothing.
  - **Rates combine like resistances in series.** The native process makes
    a cell eligible at t*; the visible effect lags by the wait for the next
    check, exponential with mean 1/λ. A cascade of N hops takes about
    N × (τ_native + 1/λ). Raising λ asymptotically approaches the native
    rate and can never exceed it; lowering λ throttles a cascading reaction.
  - **λ is a latency and throttle knob, not a gameplay rate.** Native rates
    set how fast things *happen*; λ sets how promptly the world *shows* it.
    Under load `core/fair-share` lowers λ: more latency, no change in any
    process's dynamics, no backlog (a skipped check is simply lost,
    `sim/subsystem-rate-degradation`).
  - **Cost is bounded by volume, independent of pending workload.** A chunk
    pays λ × (its cells of check-bearing types), at most λ_max × its volume
    — Minecraft's constant per-section cost at the same rate, reached only
    if every cell is reactive; a chunk whose palette has no check-bearing
    type pays nothing. A burning forest costs no more than any other full
    chunk. What needs a budget is only follow-on work a materialization
    triggers (a lighting or fluid update), bounded by check count × work per
    check.
  - **Sampling without scanning:** per tick, each check-bearing type draws
    its check count from the hashed process (Poisson with mean
    type-cell-count × λ × dt; the palette knows the counts) and picks that
    many of its cells — uniform pick with rejection when the type is
    common, a small per-type cell index when it is sparse. Face-layer cells
    get the ~2× boost of `sim/block-metadata`.
  - **Scheduled checks** (proposed, open): stateless random checks can't
    guarantee a burning block is looked at soon (Minecraft's fire uses
    scheduled block ticks, a time-ordered queue, not random ticks). Which
    cells need prompt checks is known from state the chunk already holds
    (cells in states with pending events, such as burning blocks); when to
    check each is its type's rate, through the hashed process on absolute
    time. Together they form a per-chunk schedule ordered by next check
    time (a timing wheel), hidden simulation state rebuildable on load
    (`sim/block-metadata`), so it can't drift. Plain stateless random
    checks remain for things with no pending events.
  - **Check rates are per block type, in events per second of world time**
    (independent of `sim/tick-rate`); the per-tick probability is
    λ / tick rate. Starting points to measure, not decisions:
    Minecraft-equivalent baseline ≈ 1/68 s⁻¹ (3/4096 per block per tick at
    20 Hz); since checks only add latency, a type whose visible lag matters
    (spreading reactions, whose hops are a third of a Minecraft block
    across — `world/voxel-scale`) gets a higher λ so its cascades stay near
    their native speed. A global multiplier (Minecraft's `randomTickSpeed`)
    is a debug/creative knob only.
- **Input changes** re-anchor at the moment of change; inputs only change
  through stepping, an edit, or **materialization by a check** (a placed
  extension, a removed leaf, fire shown), all of which trigger the re-anchor
  of affected processes; frozen and unloaded chunks can't change inputs at
  all (`sim/residency-levels`). Checks run in the owning chunk's own turn; a
  frozen chunk evaluates closed forms on read (display) but does not
  materialize them.
- **Catalog: what uses the queue-free model (closed form or relaxation +
  checks).** The obstacle is not conservation in general but **conserved
  transfers between owners**; a process conserved within one owner fits.
  Fit test: a cell's state is computable from (world time, its own anchor,
  its neighbours' published state), and the process is non-conserved or
  conserved within a single owner.
  - **Growth and decay:** crops, vines, kelp, bamboo, cactus (growing tips,
    the U20 worked example in `sim/block-metadata`); grass, moss and
    mycelium spread; leaf decay. **Trees:** worldgen trees are stamped whole
    by every chunk they reach (`worldgen/tree-generation`); huge trees and
    trees growing after worldgen cross chunks as boundary states.
  - **Weathering and phase changes:** rust/patina, ice melt and freeze, snow
    accumulation and melt, mud drying, concrete curing — closed forms of
    season, temperature and sky access inputs. Only phenomena chosen to be "real"
    are materialized by checks; **cosmetic snow cover stays the read-time
    seasonal specialization** of `sim/seasons` and is never materialized.
    Which is which is the per-phenomenon reality-level question
    (`sim/seasonal-reality-level`).
  - **Slow fields (relaxation):** magic fields, disease/germ spread,
    pollution, slow heat diffusion, soil moisture / farmland hydration as a
    function of distance to water.
  - **Scent trails:** a decaying trace over hidden state
    (`sim/process-kernels`); a cell's scent is `Σ e^(−k(T − t_pass))`,
    evaluated when read, nothing written as it fades, each entry expiring
    once its contribution falls below the detection threshold.
  - **Single-owner timed machines:** a furnace's output after Δ is
    `min(inputs, fuel-limited count, Δ/τ)` — conserved, but within one
    container, and closed-form arithmetic on counts conserves by
    construction; correct whenever opened (Minecraft only runs furnaces in
    loaded chunks).
  - **Spoilage and wear over time:** food in a chest spoils as a function of
    time and container type, evaluated when opened.
  - **Mob needs:** hunger, fatigue and other decaying drives are linear or
    exponential functions of time, evaluated when the decision layer reads
    them (`sim/mob-decision`).
  - **Spawning and despawning as checks:** "is the local population below
    its target density?" — level-triggered and convergent, consistent with
    the present-player invariant (`mobs/spawning`).
  - **Unsealed logic machines (relaxation):** signal levels as power = max
    over neighbours − 1, level-triggered by nature, with irregular delays
    from the checks (`sim/logic-machines`).
  - **Doesn't fit (messages or stepping):** piston pushes, items or entities
    crossing a seam, player edits, entity motion and physics, sealed logic.
- **Open:** time-block size, rates per block type and the per-chunk
  random-tick budget.

## sim/process-kernels — Soft-state, nondeterministic mechanisms are generic engine kernels, configured per block in the grammar

- Decision: the soft-simulation mechanisms (`sim/exact-core`) — closed-form
  processes, random-tick checks, relaxation fields, published state read at
  checks, timestamped markers with TTLs — are implemented **once, as generic
  engine kernels**, and each block type **declares** which kernels it uses
  and with what parameters in the content grammar (`data/grammar`: a
  binding agent that names and configures engine capabilities, not a
  programming language). No bespoke code per block: wheat, sugarcane and
  fire are declarations, not classes.
- **Why:** correctness is verified per kernel, not per block, so it scales
  with the number of kernels rather than the amount of content; a content
  author can't break an invariant, because the grammar can only bind
  parameters to kernels that already uphold them; and content stays
  diegetically authorable (`core/diegetic-authoring`).
- **Candidate kernels** (from the `sim/random-ticks` catalog):
  - **counter process:** stages advanced by a hashed event count on
    absolute time (crops, saplings, weathering), with declared inputs and
    thresholds (sky access, moisture, season) and a cap; sky access is
    whether open sky is above, read from blocks, never light
    (`light/visibility-only`);
  - **hazard process:** an event whose rate depends on neighbours' published
    state (fire ignition, spread of grass or moss);
  - **relaxation field:** a value relaxing toward a neighbour-derived target
    (magic fields, disease, moisture, unsealed logic signal levels);
  - **decaying trace:** a sum of exponentially decaying contributions from
    event times held as hidden simulation state (scent trails), soft and
    lost on unload (`sim/block-metadata`);
  - **extension:** a multi-cell growth from its growing tip, crossing seams
    through face-layer markers (the U20 worked example in
    `sim/block-metadata`);
  - **timed container process:** single-owner arithmetic on counts
    (furnaces, spoilage).
- **Derived, not authored, where the invariant needs it:** a marker's TTL is
  computed by the kernel from the declared parameters (e.g. the full
  regrowth time from the cut for an extension), so expiry is exact by
  construction (`core/soft-state`) and no author can set an unsafe TTL. The
  same goes for anything else an invariant depends on.
- **Illustration** (syntax not decided): wheat = counter process (8 stages,
  native rate r, needs sky access and moisture); sugarcane = counter process
  + extension (upward, max height 3); fire = hazard process (ignites from
  burning neighbours at rate k) + decay to air.
- Open: the exact kernel set and their parameters; the grammar syntax for
  declaring them; check rates per type (`sim/random-ticks`).

## sim/execution-use-cases — Use cases any execution design is critically evaluated against

- **U1 Water across a seam:** a lake draining across a chunk face, an edge
  and a corner (soft: flowing water is derived from sources, `sim/fluids`);
  an ocean healing a dug hole flat.
- **U2 Falling sand at terminal velocity** across vertical chunk boundaries;
  two blocks contending for one cell at a chunk corner.
- **U3 Structure collapse** spanning several chunks (a felled tree, a
  collapsing bridge). **Structural strength is not simulated in this
  phase**, so a collapse means chains of independent gravity-block falls
  (Minecraft-style). If structural support is ever added, a local support
  field (Valheim / 7 Days to Die style) would fit the speed of information,
  and a collapse moving as one rigid group would be an assembly (U9) —
  noted only, not planned.
- **U4 Explosion larger than a chunk:** a finite-speed shockwave under the
  speed of information.
- **U5 Entities at seams:** a player crossing the corner where 8 chunks
  meet; a mob crowd jostling across a seam (ownership with hysteresis,
  physics proxies).
- **U6 Item drops and transport chains** (hopper/conveyor-like) crossing
  seams continuously: throughput and latency of conserved transfers.
- **U7 Logic machines spanning chunks:** unsealed (world rules, erratic
  timing) vs. sealed (compiled, overclockable); signals crossing a seam.
- **U8 Entities over the speed of information:** launchers, fast vehicles,
  explosion-propelled contraptions.
- **U9 Physics island** spanning chunks: a stacked contraption or vehicle
  that must be solved as one body.
- **U10 Propagation at seams:** the stabilization field or another
  gameplay field updating after a block is broken on a chunk boundary.
- **U11 Local overload:** one chunk with a giant machine or fluid body;
  fair-share degradation and its visibility.
- **U12 Idle world:** far from players, cost should be near zero.
- **U13 Frontier load/unload** with conserved things in flight toward a
  chunk leaving its Vicinity.
- **U14 Player edits** entering promptly and staying responsive.
- **U15 Multiplayer contention:** two players editing the same seam cell.
- **U16 Cross-subsystem coupling at a seam:** a boat carried by a current
  across a chunk boundary while fluids are degraded.
- **U17 Save during simulation:** a consistent snapshot with conserved
  things in flight (answered by per-Vicinity saves into a ULID-keyed scarce
  table, optimistic against a transformation counter,
  `sim/concurrency-model`).
- **U18 Piston push/pull across a chunk border:** a line (or, with sticky
  connectors, an assembly) of blocks whose cells and destination span two
  or more chunks; some blocks immovable; rival pistons. The push limit
  (Minecraft: 12) keeps every affected cell within the piston chunk's 26
  neighbours, so it must be < 64. Direction: an assembly committing in its
  Vicinity's own turn, with a visible pressure phase that hides its latency
  (`sim/vicinity`).
- **U19 Falling columns taller than a chunk:** a contiguous column of
  gravity blocks (possibly hundreds tall) falling and landing across
  several chunks. Notes kept: landing propagates upward at the fall speed,
  not the column height (≈ 18 cells per step at 10 Hz terminal velocity),
  inside the speed of information; arrivals at an occupied target stack
  upward from the pile top in their original column order (or scatter to an
  angle of repose: a gameplay choice); a column could be carried as one
  entity with a block count, much cheaper for very tall columns.
- **U20 Closed-form growth crossing a chunk border:** worked through in
  `sim/block-metadata` (markers from the face layer, growth starting at
  observation, cuts, obstruction, boundary states for huge trees).
- **Open:** re-walking U1–U19 against Vicinities.
