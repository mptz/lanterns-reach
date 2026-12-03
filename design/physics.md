# Physics

Bodies, motion and collision; fluids; logic machines. All of it runs in
chunks' and Vicinities' turns on the simulation model of `design/sim.md`
(hard and soft simulation, the speed of information, degradation under
load), and on the threading of `sim/concurrency-model`.

## sim/multi-rate — Processes step at different rates: divisors of a base tick aligned with the frame rate

- **Tiers of physics stepping**: a very limited **fast** tier (about 60 Hz)
  mainly for input latency, a **medium** tier (about 20 Hz) for entity
  physics that should look physical, a **slow** tier (about 5 Hz) for slow
  physical processes, and a **background** tier (a fraction of a Hz)
  bridging real-time physics and random block checks (`sim/random-ticks`,
  including its scheduled checks). Perhaps not strictly tiered: what
  matters is variable-speed stepping, so player input can run through a
  fast path to the world without computing all physics at excessive
  precision and cost.
- **A base tick aligned with the target frame rate, rates as its divisors**:
  e.g. base 60 Hz; 20 Hz steps every 3rd base tick, 5 Hz every 12th, slower
  ones at larger divisors. Phases line up: the schedule is which processes
  step on which base tick. The speed of information is per step
  (`sim/speed-of-information`), so a faster process's effects reach further
  per second.
- **Player bodies** (open; Michael wants to dig further before accepting a
  20 Hz authoritative body): in Minecraft, movement input applies once per
  20 Hz tick, so presses round to 50 ms; players feel it (tick-timed
  parkour, PvP hits and knockback on tick boundaries). Client physics at
  frame rate and a 20 Hz authority must give the same trajectory or every
  correction snaps, which movement physics rarely guarantees; players are
  few, so stepping player bodies at the base tick in the authority costs
  O(players). Current lean: player bodies at the base tick
  (`sim/motion-segments`), other entities at 20 Hz.
- **Physical is not the same as authoritative:** decorative particles and
  effects (sparks drifting up, leaves falling from leaf blocks, drips) may
  collide with blocks, but if they don't affect gameplay they are **never
  reconciled across machines**: the emitter is shared state, its effects
  are each machine's own. They are closed forms evaluated mostly on the GPU
  (tumbling, in `sim/motion-segments`); a particle either ignores blocks by
  its nature, or its intersections are computed by the client's chunks or
  Vicinity like any other physics, never on the frame thread
  (`engine/frame-thread`). Minecraft's particles are client-only and
  collide with block boxes (from memory). Client-only lighting effects are
  likewise allowed, since light has no gameplay role
  (`light/visibility-only`). A particle that does affect gameplay (an ember
  that can ignite) is an authoritative entity, though the effect can often
  be modelled without it (fire spread as a hazard on neighbouring cells,
  sparks as the visual).
- **Aligned logical time, spread wall-clock time**: every process of a tier
  steps at the same logical tick (a 20 Hz step at every 3rd base tick), so
  interactions within a tier have both sides present, but the compute for
  that step may take the whole period: its deadline is the tier's next
  step, not the next frame. Rendering interpolates between the last two
  completed steps.
- **Time budgeting** (proposed, open):
  - per base tick the workers offer W × 16.7 ms of compute; each tier's step
    cost is spread over its period, so the load per base tick is about
    C₆₀ + C₂₀/3 + C₅/12 + background, which must fit in that capacity with
    headroom;
  - **the Dispenser deals in coarse turns**: individual physics calculations
    would be swamped by dispatch overhead, so a turn is one owner's whole
    step for one tier, as loops inside the turn. Physics runs at both
    levels: a **chunk's step** covers what is homed in it (cell processes,
    scheduled updates, objects that stay inside it), and a **Vicinity's
    step** covers its movers, which cross chunks (`sim/vicinity`). Cheap or
    idle chunk-steps are batched (`engine/dispenser`). The fast tier's O(players) work may be one
    turn, or not go through the Dispenser at all;
  - step turns carry deadlines (a 60 Hz turn within one base tick,
    20 Hz within 3, 5 Hz within 12), and the Dispenser favours the earliest
    deadline within each class's share (`core/fair-share`); this spreads the
    work without staggering logical time;
  - **a step's result is available only at the end of its window,** so a
    20 Hz entity is drawn interpolated between steps k−2 and k−1 while step
    k computes, up to about 100 ms behind (Minecraft is about one tick
    behind); the player's own body runs in the client's local physics, so it isn't
    delayed;
  - **across tiers, interactions are asymmetric:** a faster process at time
    t sees a slower one's state at its last check, extrapolated by
    closed-form motion (exact in free flight; the only error is an event the
    slower one hasn't checked yet), and its effects on the slower one arrive
    as deltas in that one's next step; within a tier they are simultaneous;
  - under overload, slower tiers' steps are skipped first; the fast tier and
    the world clock never skip (`sim/subsystem-rate-degradation`).
- **Closed-form motion: rates change how often, not how fast**. Physics
  constants are per second, never per tick (Minecraft's per-tick gravity and
  drag tie its motion to 20 Hz). Each step **integrates exactly from the
  last step to now** in closed form (gravity plus linear drag, walking
  toward a target velocity, an impulse profile), **sweeps only that
  interval's path** against terrain (`sim/swept-collision`), resolves any
  contact at its exact time t* and continues from there. This is what
  `sim/motion-segments`' shared `stepBody` does: bodies are stepped, and
  each step is exact over its interval. Only the current state is stored;
  **no trajectory is precomputed**. So a body moves at the same speed at
  60, 20 or 6 Hz, with exact contact times; a contact found late is
  back-dated to t*, which the interpolation delay hides.
  - **Jumps are impulse profiles**: even the shortest press is a
    multi-frame acceleration over [t₀, t₀ + Δ_min]; a longer hold extends or
    reshapes it when the release arrives (piecewise in press duration).
  - **Where closed form stops:** resting contact and stacking, many-body
    contact (crowds, a cart pushing several entities), forces varying in
    space (currents, wind). Those step at their tier's rate. There is no
    inter-entity gravity, so no chaotic many-body sensitivity to rate.
  - **Rate is a property of the entity, not the chunk** (a body crossing chunks is its
    Vicinity's mover, not a chunk's), set from proximity to players and interactions;
    crossing a rate border causes no speed discontinuity.
- **What stays rate-dependent, and the rules for it**:
  - detection and reaction latency (a trigger, a mob noticing a ledge), the
    sampling of inputs varying in space or time (crossing a current),
    stepped solvers (stacks, pens, fluids), and interaction with the player
    (a pushed entity, hit detection against what the player saw);
  - **escalation**: an entity interacting with a faster one runs at the
    faster rate while it lasts; a player pushing an entity runs it at the
    player's rate;
  - **a floor under everything predictable: 20 Hz** (20 rather than 10,
    since it divides the 60 Hz base tick and exceeds any 10 Hz machine
    rate). Distance may lower check rates down to the floor, never below it
    for predictable things;
  - **the default distance curve** for background checks is
    `world/surveyor`'s: the rate divides by 8 each time distance doubles
    beyond a core (rate ∝ 1/r³), so every shell one doubling thick costs
    about the same as the core and total work grows with the logarithm of
    the simulation distance; at rest, a body costs nothing until woken;
  - **slower than the floor only where the closed form is inherently
    random**: a randomly drawn activation time, as in fire spread, growth
    and decay, where checking less often changes nothing a player could
    rely on;
  - **fluids** may get bounded sub-second timing jitter for a naturalistic
    feel (`sim/fluids`);
  - candidates (proposed, open): wake an entity at its predicted next event
    (time to reach a plate, a ledge, a current's edge) if earlier than its
    period, a small look-ahead rather than a trajectory; lag compensation
    for hits;
  - beyond a Vicinity's running chunks, things freeze rather than slow (the
    residency edge, `sim/residency-levels`), which composes with the floor;
  - general rule: **distance may change how often things are checked, never
    what they do.**
- Open: the tiers' exact rates; player bodies at the base tick; the render
  delay for 20 Hz entities (interpolation versus extrapolation); cross-tier
  interaction rules per effect; wake-on-predicted-event.

## sim/motion-segments (draft) — Bodies keep committed motion and limited control, so local physics stays close to the authority's; rubberbanding is the measure

Local and authoritative physics converge because the physics makes the near future
mostly decided already, not because it is charted out ahead. A client that
has the authority's last state can stay close to what the authority will
compute, because most of a body's motion over the next latency was
committed before then.

- **Every input goes through the physics:** an intention becomes a force or
  impulse the body's physics applies; nothing sets a body's velocity or
  position directly. The engine's job is then only to keep the physics in
  sync across machines.
- **Committed motion:** impulses act over time, not instantaneously. A
  jump's push imparts acceleration that continues for a while; a flung
  block keeps its velocity and spin. Whatever was committed before an input
  arrives plays out the same on every machine.
- **Limited control authority:** what an intention can change per unit of
  time is bounded, most of all away from the ground. In the air a player
  can steer, more than in real life as games traditionally allow, but far
  less than on the ground. An unforeseen intention moves a body by at most
  about `½·a_control·L²` over a latency `L`, where `a_control` is the
  acceleration intentions can apply in the body's situation (ground, air,
  water, climbing); that bound is the divergence the client can't avoid.
- **Bodies are still stepped:** the authority and the client's local
  physics (in multiplayer) run the same pure `stepBody` at the base tick,
  each step exact over its interval (`sim/multi-rate`), so they agree
  whenever they have the same inputs. Nothing requires charting a jump's
  arc or its landing in advance; that would push too far towards closed
  form for bodies with intentions.
- **Segments describe motion for everyone else:** the renderer and the wire
  get short timestamped segments `(t₀, p₀, v₀, q₀, ω)` (tumbling, below),
  evaluated between steps and slightly ahead.
- **Passive movers may go further, as an option:** a body with no
  intentions (a flung block, debris, an arrow) is a closed-form segment
  until it hits something, so if profiling calls for it, it can skip
  stepping and be woken at a predicted time of impact, with segments
  recording the versions of the chunks they cross and recomputing when one
  moves. That would make a Vicinity's passive-mover work O(events); not
  needed to start.

### Tumbling: translation and rotation as one closed form
A flung entity or particle is two independent motions composed at its
centre of mass: `p(t) = p₀ + v₀t + ½gt²` (drag, if any, is an exponential
decay of velocity, still closed form) and `q(t) = exp(½ωt) ⊗ q₀` for a
world-frame angular velocity `ω`; a body point sits at
`p(t) + R(q(t))·x_body`. This is the physically correct decomposition for a
free body, so blasts can fling things tumbling for the cost of one segment
each:
- **explosions** give each flung body `v₀` from the impulse and `ω` from the
  impulse's torque about its centre of mass divided by its inertia;
- **particles** store `(t₀, p₀, v₀, q₀, ω)` and are evaluated in a shader at
  render time, with no per-frame CPU or simulation work
  (`render/gpu-driven`), so tumbling debris costs no more than dust;
- **spirals for free:** a particle whose visible part is offset from its
  (invisible) centre of mass traces a circle around the centre's path, a
  helix when `ω` is along the motion (sparks spiralling up, leaves
  fluttering down, swirling motes). It's the same formula with a non-zero
  `x_body`, and several visible parts at different offsets give a spinning
  ring or cluster from one particle;
- **screw interpolation is not used:** dual-quaternion screw motion (ScLERP)
  would make a thrown object's centre of mass spiral around the screw axis
  instead of following its parabola; offsets give the spiral where it is
  wanted;
- **later, if wanted:** asymmetric bodies flip about their intermediate axis
  (the Dzhanibekov effect, a thrown racket); torque-free motion has a closed
  form in Jacobi elliptic functions. Constant `ω` is enough for blocks and
  particles.

### Server wins, so rubberbanding is the measure
- **Reconciliation is as simple as it gets:** the authority wins. So the
  quality metric is **the total rubberbanding a client sees**: the
  integrated visible correction (displacement and rotation) per unit of
  time, measured on the client, logged and testable under simulated latency
  and jitter. A design test for any mechanic: does it raise the expected
  correction?
- **Avoidable versus unavoidable:** a correction is avoidable if client and
  authority disagreed with the same information (the same pure `stepBody`
  on both sides should drive this to zero); it is unavoidable if it carries
  information the client couldn't have had yet (another player's input,
  another player's edit) at the current latency.

### Prediction is part of the physics of impulses and events
We decide the world's physics, so instead of layering game-networking
prediction on top of it, the physics is designed so that the information
behind corrections arrives early or matters little. Working framing, not a
tenet; the mechanisms are proposals.
- **Inputs act through inertia:** a body responds to a new intention by
  accelerating, not by jumping to a new velocity, as real bodies do
  (`core/realistic-in-kind`); this is limited control authority, above,
  seen as a design lever. Your own body runs in the client's local physics, so it costs
  nothing in feel; for anyone watching a remote player the correction stays
  small. The control acceleration is the knob between responsiveness and
  correction.
- **Impulses are telegraphed:** an action that applies a large impulse (a
  jump's crouch, a swing's wind-up, a piston's charge) is announced before
  it acts, and the announcement travels at once. When the lead time is at
  least the latency, every client sees the impulse at the same world time
  and nothing needs correcting. `tools/breaking-as-action` is the first
  instance.
- **Known events are published ahead** where they are known (a passive
  mover's landing, under the option above), so clients agree about
  predictable events before they happen.
- **Own inputs at their own time:** the authority applies a player's
  intention at the base tick the client tagged it with, within a bounded
  window (say 100–200 ms), by replaying that body's steps from its state at
  that tick (the authority keeps a short history per player body, as the
  client's local physics does). The client's local physics for its own body
  then matches the authority except where other players or the world
  intervene. The window bounds abuse (an intention older than the window
  applies late), and the result must still be valid in the authority's
  world.
- **Corrections are smoothed by size:** small ones blend out over a few
  frames; large ones (a real disagreement) snap. The metric counts what is
  visible.

### Worked example: landing is a deceleration, not a stop
- **The ground is rigid; the body is compliant.** On contact the centre of
  mass decelerates over a stopping distance `d` (the medium's give plus the
  body's: legs bending), at `a = v²/(2d)` for a time `T = 2d/v`. A normal
  jump landing (`v ≈ 15` cells/s, `d ≈ 1` cell) takes about 130 ms, several
  base ticks.
- **Fall damage follows peak deceleration** (`world/climbing-and-descent`:
  damage from speed lost over distance, above the body's absorption).
  Posture and surface set `d`, so a crouch, a roll or a hay bale soften a
  landing with no special rule.
- **The camera dips with the centre of mass** and rises as the legs extend,
  so the landing's feel comes from the physics.
- **Contact is less sensitive to step timing:** an instantaneous stop falls
  on one tick, so client and authority differ by however far the body moved
  inside it; a stop spread over several steps shrinks that. (The networking
  gain is modest here, since landing time is predictable from the arc on
  both sides.)
- **Not a stiff spring:** a stiff spring integrated at 60 Hz goes unstable
  or jitters. On contact the handler works out `d` from posture and surface
  and applies a prescribed deceleration (constant, or smoothly shaped) until
  the body stops or the legs bottom out; whatever speed remains then is a
  hard stop, the injury case. That is closed form inside the contact,
  stable at any step rate, and the same function on both sides.
- **It generalizes to any collision where something gives:** a body into a
  wall, a mob knocked into another, a block landing on a mob. Each gets a
  stopping distance from what is compliant, and a peak deceleration that
  drives damage.

### Worked example: stopping a sprint
- **The visible correction is the area under the velocity-difference
  curve.** An observer who hasn't yet heard that a player released W keeps
  predicting the sprint speed `v`; when the news arrives after a latency
  `L`, the gap to correct is ∫(v_predicted − v_actual) dt over `L`.
  - **Instant stop:** the gap is `v·L`; all of the latency becomes
    overshoot.
  - **Deceleration over `T`, with `T ≥ L`:** the gap is `½·(v/T)·L²`, a
    fraction `L/(2T)` of the instant case, falling with the square of
    latency (`T = 2L` gives a quarter).
  - **Deceleration with `T < L`:** the gap is `v·(L − T/2)`, still `v·T/2`
    less than instant, but linear in latency again.
  So `T ≥ L` is where the error turns quadratic, not a threshold; more
  deceleration time keeps paying off. The same holds for starting a sprint,
  for turning mid-run (velocity turns through acceleration even though look
  is instant) and for landing.
- **`L` is one-way legs, not pings:** watching another player, it is their
  one-way trip to the authority, plus up to a step there, plus the
  authority's one-way trip to the watcher, roughly half the sum of the two
  round-trip times plus a step (two 60 ms pings at 20 Hz: about 110 ms).
- **Your own body feels none of it:** it runs in the client's local
  physics, so the deceleration is felt as physics, not lag.
- **Rendering remote bodies slightly in the past is a second, smaller
  lever:** a delay `D ≥ L` would remove corrections altogether, but makes
  every remote player look late, which costs aiming; so `D` is a small,
  tunable supplement (well under the 100 ms some engines use), and
  deceleration is the main lever.
- **Tuning ranges (open):** games typically stop a sprint in about
  50–150 ms and people in about 300–500 ms; something around 150–250 ms
  covers typical latencies while staying responsive and closer to real.

- **Open:** the control accelerations per situation (ground, air, water,
  climbing) and how they feel; how long a jump's push lasts; the input
  window's length; how a telegraph's lead time adapts to latency without
  changing gameplay timing for everyone; for the passive-mover option, time
  of impact along a parabola through the voxel grid and the broad phase for
  mover-on-mover contact.

## sim/swept-collision — Entity-vs-terrain collision is swept; no speed passes through a solid cell

- Decision: a moving entity's box is advanced **through the voxel grid along
  its motion** (an Amanatides–Woo-style traversal generalized to the box's
  leading faces), not tested only at its end position. No speed can tunnel
  through a solid cell. Projectiles are the ray case of the same traversal.
- **Cost: nothing extra at normal speeds.** If per-tick displacement on
  every axis is under 1 cell (the smallest feature), testing the cells the
  box overlaps at the end is already exact, so the sweep only runs when a
  displacement reaches 1 cell. Its cost is then proportional to cells
  crossed × the box's cross-section in cells (a player-sized box touches
  roughly 2×2×6 cells): inherent to the distance moved, and the grid needs
  no broadphase.
- Entity-vs-entity contact stays discrete and soft (mobs jostling) unless a
  fast entity class needs more; projectiles sweep against hitboxes.
- Why: tunnelling through thin walls at high speed is a classic, recurring
  voxel-game bug class; this removes it rather than tuning speed caps.
- **A sweep that crosses a chunk seam:** the sweeping chunk calls the
  neighbour's thread-safe sweep API, which computes the hit against its own
  geometry, so no chunk reads another's interior
  (`core/opaque-chunk-queries`; the arrow worked example in
  `sim/concurrency-model`). The speed of information bounds a sweep to the
  26 neighbours.

## sim/fluids (draft) — Fluids: the direction so far is soft, on the CPU, with source blocks and derived flowing water

Detailed fluid design hasn't started. This entry records where the
discussion stands: the leanings, what was rejected and why, and what is
open, without fixing a design. It replaces `sim/gpu-speculative-compute`,
named for a GPU solver that was cut.

- **Leaning: sources are ordinary shape.** Worldgen places them (oceans,
  lakes, aquifers) and players move them only by edits. Filling a bucket is
  an extraction mint and emptying one is a sink, like any other block
  (`data/entity-ledger`).
- **Leaning: flowing water is derived.** Each cell's level is a function of
  nearby sources and terrain, so a check reads its neighbours and sets its
  own level: level-triggered soft simulation (`core/level-triggered`).
  Across a seam, the receiving chunk's face cells read the neighbour's
  face-layer state, the neighbour nudges when its face changes, and no
  message is involved (`sim/concurrency-model`).
- **Leaning: flowing water is stored,** like other slow-moving,
  slow-spreading soft state such as fire: persisted with the chunk as
  ordinary state, convergent and self-restoring, never needing a re-flood on
  load.
- **Leaning: one solver, on the CPU, run per chunk,** as checks in each
  chunk's own turn; its cadence degrades under load by lowering the check
  rate (`sim/subsystem-rate-degradation`). Consumers (pathfinding around
  water, pressure on mechanisms, buoyancy) read the last published state and
  tolerate slight staleness. Flow may get bounded sub-second timing jitter
  for a naturalistic feel (a few tenths of a second, so average flow stays
  dependable; `sim/multi-rate`).
- **Consequence: no fluid conservation.** With sources as shape and flowing
  water derived, there is no fluid quantity to conserve, so fluids are
  outside the hard simulation (`sim/exact-core`) and not a formal-reasoning
  target. Nor do they need cross-machine reproducibility (runtime physics is
  outside `core/worldgen-integer-domain`, and the soft layer is not
  deterministic).
- **An infinite-source rule will exist,** though not necessarily
  Minecraft's (two adjacent sources make a third). **The priority is that
  large bodies of water keep clean, non-pockmarked surfaces**, not tracking
  how much water an ocean holds. Candidates: a flowing cell becomes a source
  when enough horizontal neighbours are sources and it is supported below;
  or a per-body level (sea level for oceans, a worldgen parameter) under
  which any flowing cell connected to the body's sources becomes a source,
  so holes dug in an ocean heal flat.
- **Gases** (`progression.md`, "gas as a fluid") follow the same model
  unless decided otherwise.
- **Rejected:** a GPU speculative solver beside a CPU authoritative one,
  joined by a `merge(authoritative, speculative)` layer (two solvers and a
  cross-device merge invariant); a world-wide double-buffered field swapped
  as the commit.
- **Parked: an optional GPU accelerator** (out of v1 scope). If profiling
  ever justifies it, a GPU could run the fluid checks behind the single
  solver's interface, non-authoritative, never a second authoritative solver
  or a cross-device merge. Because fluids need no cross-machine
  reproducibility, this would be clean, unlike GPU worldgen
  (`sim/cpu-parallelism`); it is still gated by the GPU-less-server premise
  there. An operator wanting GPU-accelerated heavy simulation is the
  deferred `net/distributed-sim` topology.
- **Open:** the level representation and flow rules; the infinite-source
  rule; the check rate under the actor model (`sim/subsystem-rate-degradation`); how gases
  differ; how hydraulics (`progression.md`) and mechanisms read fluid
  state.

## sim/logic-machines — In-world logic machines; sealing decides compilation and clock speed

- Decision: the game has an **electronics/logic system** — powered circuits
  (e.g. copper-block wires, logic gates) plus **canned I/O modules**
  (sensors in, actuators out). A player assembles a logic machine from
  these; the machine maps **sensory inputs → logic → action/mobility
  outputs**. This is the *executable* layer of diegetic authoring
  (`core/diegetic-authoring`) — player-authored *behavior*, not just static
  content.
- **A machine bundled as a soul is a mechanical soul** (`design/souls.md`).
  The machine lives in a space of its own — the soul's "brain" is a place
  you can enter and rewire. Bundling produces a **soul item that owns that
  space** (an ownership edge, `data/dimension-gc` — a weak reference would
  let the brain be collected);
  the soul is a `data/entity-ledger` entity (minted from the resources spent
  building and bundling; animating consumes or binds it — no faucet).
- **Turing-completeness is intended and fine.** A circuit with gates,
  feedback and memory can be Turing-complete (like Minecraft redstone). We
  do NOT restrict it to stay non-Turing. Safety comes from
  **capability-confinement**, not computational restriction: an in-world
  machine is sealed inside the game universe — no network, filesystem, host
  or syscall access; its ONLY aperture is the canned sensor/actuator
  modules, which touch only the game world (an air-gapped VM). The
  confinement boundary must be real — the module set is the only I/O and
  must not leak host access.
- **Fairness via a declining CPU budget (not a fixed per-tick cap).** By
  analogy with interactive-vs-batch OS scheduling: a bursty machine that
  thinks then rests runs at full speed; one that continuously pegs the CPU
  has its effective budget **decay**, so it degrades into a *sluggish
  creature* rather than hanging anyone or being killed. Smooth throttle on
  sustained load, consistent with `core/soft-thresholds` and
  `core/fair-share`. A greedy mechanical soul is diegetically legible as a
  slow brain. (This is also the engine answer to the "CPU-hogging authored
  item" resource-abuse case in `data/content-moderation`.)
- **Evaluation model: interpret a topology-normalized form isomorphic to the
  built machine.** Don't simulate every wire voxel; collapse runs of
  copper-wire blocks into abstract edges and reduce the spatial circuit to
  its logical topology (graph of gates/modules and connections), then
  evaluate that. Keeps the diegetic "it really is the machine you built"
  property (isomorphic, not a lossy recompile) while skipping per-voxel
  redstone cost.
- **Compile vs. interpret is resolved by a diegetic action: "sealing"
  (`core/diegetic-cost`).** Sealing a machine (its brain, `sim/soul-brain-containers`) is an
  in-world act (not permanent) that declares the machine final-for-now and
  so PERMITS the engine to compile the topology into a cheaper cached form —
  because sealing is exactly the stability guarantee compilation needs.
  - **Unsealed** = live, editable, interpreted at full fidelity (you can
    enter the brain and rewire it; the engine pays for that flexibility).
  - **Sealed** = compiled, cached, frozen (efficient but not editable).
  - **Unsealing** reverts to editable and interpreted, and invalidates the
    cache.
  So it is not compile-OR-interpret; it is both, switched by player intent,
  and the in-world act hands the engine its optimization and invalidation
  permissions.
- **Sealing also decides clock speed — diegetic timing closure.**
  - An **unsealed** machine runs in the ordinary physics, at or above the
    20 Hz floor for predictable things (`sim/multi-rate`), so per-hop delay
    is a physics check, with jitter from the soft layer's non-determinism
    (`sim/concurrency-model`); its signal levels are a relaxation field
    (`sim/random-ticks` catalog). Its signal propagation is therefore
    erratic: it runs reliably only at a slow clock, one whose period exceeds
    the worst-case path delay plus jitter — the same rule real hardware
    obeys.
  - A **sealed** machine is compiled: its timing is analysed once, its
    behaviour is deterministic, and it can be **overclocked**, up to its
    `core/fair-share` budget (bursting, then settling). Under load it slows
    only as a whole (`sim/subsystem-rate-degradation`).
  - So players who want predictable, fast circuits get them by sealing, and
    the unpredictable world rules never have to be special-cased for logic.
    Machines spanning chunks are U7 in `sim/execution-use-cases`.
- **Soft logic, projected into the world** (a look-ahead): much softer than
  Minecraft's redstone. No instant lines (a dropper line moving items in
  zero time), no depth-first recursion (`sim/order-independence`), no
  zero-delay propagation. **Unsealed contraptions run fully within the
  ordinary physics,** with no dedicated logic-tick system; sensors such as
  pressure plates are physics components that sample level-triggered at
  their check rate. The design work is to project these constraints into
  the world diegetically: **which components make this mode of operation
  tolerable**, components whose purpose is sampling, latching and
  debouncing. Contraptions are then engineered for timing tolerance, as real
  ones are; one that only works with exact timing is an in-world race
  condition. Candidate components (proposed, with real-world precedents):
  - **latch** (bistable, set/reset): holds a state so a brief pulse isn't
    lost (a relay with a holding contact, a mechanical toggle);
  - **debounce / filter:** ignores changes shorter than a time constant, so
    racing signals don't glitch (a dashpot, an RC delay);
  - **sampler / strobe:** reads an input only when a clock says so, giving
    synchronous behaviour from asynchronous parts;
  - **delay line:** a deliberate, roughly fixed delay for sequencing;
  - **clock / oscillator:** periodic, with some drift (a pendulum, an
    escapement, a water clock);
  - **handshake / ready signals:** "don't release the next item until the
    last arrived", asynchronous design that tolerates any delay;
  - **mechanical interlocks, ratchets and escapements:** enforce order
    physically, so it doesn't depend on timing.
  Sealed machines remain the way to get precise, fast logic, at their
  diegetic cost.
- Open (see `open-questions`): the declining-budget scheduler's specifics;
  the canned I/O module (capability) catalog; whether evaluation is live
  per tick or further compiled; how to characterize unsealed jitter per hop,
  and how a sealed machine's achievable clock is surfaced to the player;
  what a mechanical soul's brain is (`sim/soul-brain-containers`): a pocket
  of the Aether like a container interior is attractive, but a dimension of
  its own can itself be sealed, making the dimension's seal the diegetic
  sign of compilation.
