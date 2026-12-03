# Souls

What drives a body: the sense→act side of everything that acts in the
world. A **body** is the in-world physical object; a **soul** is what is
behind its sense→act contract. Bodies and their motion are in
`design/physics.md`; spawning and wildlife in `design/mobs.md`.

**Soul is an interface (sense → act) with at least three implementations:**
- *canned-behavior soul* — a distilled creature AI (a `data/grammar`
  binding), whose decisions are `sim/mob-decision`;
- *mechanical soul* — a player-built logic machine bundled as a soul
  (`sim/logic-machines`);
- *player soul* — a human driving a body through a sensorium and intentions
  (`sim/player-embodiment`).

A body binds any of them and does not care which is behind the contract.
The player is not a privileged special case but the third implementation of
the same interface, and the interface is the extension point for future
soul kinds. Every soul senses a derived view, never authoritative state
(`core/authority-derived-split`).

## sim/player-embodiment — The player is a soul bound to a body; "player" is the third soul implementation

- Decision: a player is **a soul bound to a body**, exactly like a creature
  or a mechanical soul. The body is the in-world physical object; the player
  soul is the third implementation of the sense → act interface. There is
  no separate "player entity" code path distinct from the soul/body model —
  the avatar is a body that happens to have a *human* soul behind its
  sense→act contract.
- **The player soul's two halves (its concrete sense→act binding):**
  - *Sensorium (the "sense" side)* — the body's situation is delivered to
    the human through presentation channels: video (render), sound,
    text/readouts, and whatever else the body affords. This is explicitly a
    **presentation** concern (`light/visibility-only`,
    `core/authority-derived-split`): the human perceives a *derived view* of
    the body's authoritative situation, not the authoritative state
    directly.
  - *Intentions (the "act" side)* — the human's control surfaces (keyboard,
    mouse, pad, etc.) are mapped to **control-surface-derived intentions**
    ("move forward," "grasp," "go to nearest X") — the same *intention*
    vocabulary a canned or mechanical soul emits. The body resolves
    intentions into actuation; it does not take raw keystrokes. Intention,
    not input, is the interface.
- **The payoff — body possession and transfer fall out for free.** Because
  the soul is detachable and the body only knows the sense→act contract, a
  player soul can bind a *different* body: possess a creature, pilot a
  construct, drive a mechanical body, swap avatars. Mind-control, remote
  drones, "ridden" mobs and spectating are all **one mechanic** (rebind the
  player soul to another body), not bespoke features. A body whose soul is
  swapped from canned-AI to player (or back) just changes what sits behind
  its sense→act contract.
- **Consequences / fits:**
  - Sensorium = presentation means a possessed body's senses are bounded by
    that body's affordances (a mole-body "sees" differently) — a diegetic,
    not engine-special, limit, and it lives on the derived/render side so
    fidelity can vary without touching authoritative state.
  - Intention-mapping is the clean boundary for input remapping,
    accessibility and non-human bodies: you remap control surface →
    intention, and the body is unchanged.
  - Multiplayer is "many player souls, each bound to a body" — no new
    concept; the body is authoritative world state, the sensorium is each
    client's derived view (`net/client-server-boundary`).
- Open (`open-questions`, `sim/embodiment-boundaries`): what happens to a
  body when its player soul detaches (does a canned soul take over, does it
  go inert, is it ledger-tracked?); which intentions are universal vs.
  body-specific; how sensorium fidelity is negotiated per body; the
  soul↔body alignment constraint (`data/soul-body-alignment`) applied to
  player souls (can any human drive any body?).

## sim/dreaming-designation — Sleep is a need; dreaming is a spectator soul-rebind that captures intent (no night-skip)

- Decision: sleep is a real gameplay need (a metabolic pressure, sibling to
  `pressure/basic-survival`), NOT a time-skip. We explicitly reject
  Minecraft's "sleep fast-forwards to morning" — it breaks the shared world
  in multiplayer. Instead, sleeping detaches the player soul into a
  **dream**: a bounded **spectator** mode over the nearby world — a
  free-moving, non-acting observer perspective you cannot get in normal
  embodied play — during which the player can **designate / capture
  intent** (Dwarf-Fortress-style "mark it now, the waking body does it
  later").
- **This is a soul rebind, not a new subsystem** (`sim/player-embodiment`):
  the dream is the player soul detaching from the sleeping body and binding
  a *spectator observer* instead of another body. Its sensorium is an
  observer view (free-fly, no collision, possibly see-through-terrain); its
  intention set is **restricted to designation** — it emits plans, not
  actuations. The body sleeps in the world as authoritative state the whole
  time; the shared clock never pauses (consistent with
  `persist/presence-not-absence`'s "no unilateral world pause" and the
  consensus-pause stance). It is the concrete answer to one branch of
  `sim/embodiment-boundaries`: a detached player soul can enter a bounded
  spectator state rather than only going inert.
- **Designation is deferred-intent capture** (`core/diegetic-cost`):
  dreaming is the diegetic act that PRODUCES a plan; the designation is the
  engine's permission to queue work. You spend sleep-time (a need you had to
  satisfy anyway) and the captured designations are the payoff — the reward
  for sleeping well, which is what keeps dreaming from being a free power.
- **Why it fits rather than bolts on:** sleep-as-need gives dreaming a cost
  (`pressure/*`); soul-rebind gives it a mechanism; diegetic-cost gives
  designations a clean "plan now, body executes on waking" model; and
  because it is a local rebind-to-observer and not a time advance, it
  sidesteps the Minecraft multiplayer problem by construction.
- **Dreaming is where elaborate build planning lives**: Litematica-style
  modes fit the dream's local free movement and designation-only
  intentions, so the waking game needs no separate build mode. Sketch
  (proposed, open):
  - **Schematic projection:** place a design as a ghost overlay anywhere in
    dream range, rotated and mirrored; designs are player-authored,
    content-addressed objects (`data/authored-content`).
  - **Region selection and copy:** select a region of the anchored world and
    capture it as a design.
  - **Layer-by-layer view and see-through terrain** for planning, within the
    dream leash (`sim/dream-leash`).
  - **Material list:** what the design needs, against what the player holds,
    with palettes (`tools/catalog`) for mixed fills.
  - **Output is designations, not edits:** the ghost persists as soft-state
    designation (`sim/designation-authority`) that the waking player, or
    later workers, build against. Awake, the ghost is a guide visible in
    preview mode.
- **Open — the two knife-edges (`open-questions`):**
  - `sim/designation-authority` — a dream-designation should be a **plan
    only** (a queued intent the waking body must still physically carry
    out, subject to reachability, resources and pathing — the
    intention-vs-actuation boundary), never a direct world effect. Leaning
    plan-only; confirm, and define how designations queue, expire and are
    executed on waking (and the no-acting-while-asleep multiplayer guarantee
    that follows). Candidate: designations are coordination state, so soft
    state with a process-derived TTL (`core/soft-state`), refreshed by the
    planner and executed by level checks (`core/level-triggered`) rather
    than a queue.
  - `sim/dream-leash` — "very nearby" and the spectator's powers need a
    diegetic bound or dreaming becomes a free scry/X-ray tool that
    trivializes exploration. Leaning: dream range and clarity are bounded by
    the **stabilization field** (`persist/diegetic-persistence`) with a soft
    falloff (`core/soft-thresholds`) — you can dream-explore the reality you
    have anchored, not scry unexplored or unstabilized world — so the unique
    perspective is tied to the base you built, not handed out as
    omniscience.

## sim/mob-perception — Mobs act on timestamped, uncertain percepts, never ground truth; sensors are per-body soft-threshold filters; stimuli are published level state, culled where nothing listens

- Decision: a mob's decision layer reads **percepts** — timestamped,
  positioned, *uncertain* observations — and the beliefs it accumulates from
  them, **never the authoritative world state directly**. This single
  indirection (decide on belief, not truth) is what buys believability,
  stealth, fairness and readability; wiring decisions to ground truth is
  exactly the omniscient-AI failure mode that makes the uncanny pursuer (the
  perceptual twin of `sim/mob-navigation`'s heuristic-not-optimal
  rationale).
  - **Percepts are the universal currency.** A vision percept and a sound
    percept are the same *kind* of thing (what, roughly where, how sure,
    when observed), so the decision and planning layer consumes one percept
    stream regardless of channel.
- **Perception is rendering, uniform across souls**
  (`core/authority-derived-split`, which states it in full). A mob sensor
  gets no privileged introspection path into authoritative state that the
  player lacks: the player receives a high-fidelity, human-consumable render
  (pixels, audio), the mob a low-fidelity, machine-consumable one
  (percepts). A mob's percepts are literally its sensorium. A "cheat" sense
  is a declared body capability (wall-sight is a sensor with the occlusion
  term dropped), never undeclared omniscience. Rejected: mobs reading
  authoritative state while players read presentation, a second, privileged
  read path into truth.
- **The planner's staleness is a concurrency cost, not a perception feature,
  and stays below the perceptibility floor.** The planner reads published
  state that may be slightly old (`sim/mob-navigation`,
  `sim/concurrency-model`) so that planning needs no lock on the
  authoritative world; it is not there to manufacture believable error. Its
  magnitude is budgeted to be **sub-perceptible given the imperfections
  already present** (heuristic pathing, soft spawn and position windows), so
  it never compounds with belief uncertainty. The believable imperfection
  comes from the heuristic planner and from percept uncertainty.
- **Vision = aggro range + field-of-view cone + a basic visibility
  (line-of-sight) check. No foveal/peripheral graded vision** — range, cone
  and LoS are close enough, and the `core/soft-thresholds` edge on the
  range/cone boundary already removes the binary-aggro pop (no snap from
  oblivious to omniscient at an exact radius).
  - **Sensor parameters are virtualized as body/soul capabilities.** FOV
    angle, range, and whether the visibility check runs at all are
    **per-body properties** (`data/soul-body-alignment`): perception is part
    of what a body affords its soul, the sense-side analog of the player
    sensorium. So "poor-sighted mob," "blind hearing-only cave mob" and
    "flashbanged/blinded mob" (temporarily zero the vision range) are the
    **same sensor with different parameters**, never special-case code.
- **Sound is timestamped level state, culled when there are no listeners
  (draft; no detailed sound design is accepted yet).** A sound is a decaying
  trace (`sim/process-kernels`) at a position with an intensity, published
  as soft state of its own (a TTL, expiring lazily, `core/soft-state`) in
  the chunk where it occurs, not in the marker map, which holds face-layer
  markers only (`sim/block-metadata`). Listeners' checks read it
  (`core/level-triggered`), so it propagates within the speed of
  information and needs no separate perception bus. Open: its record
  layout and how listeners read neighbouring chunks' sounds. A listener
  hears it when intensity − distance-falloff clears that body's hearing
  threshold (`core/soft-thresholds` soft edge), and hearing yields a
  *position estimate*, not an identity.
  - **The listener-cull is a free consequence of the present-player
    invariant, not a special optimization.** Sound matters only to *mob*
    listeners (the player hears through their own presentation channel,
    `light/visibility-only`, not this system), and mobs exist only in
    simulated space held by a player or an Observer (`mobs/spawning`,
    `core/chunk-locality`).
    So where there are no mob listeners, a sound-making action can skip
    publishing entirely: no listener sensor is within max plausible range.
- **Pathing geometry access is a deliberate perception boundary: the pather
  reads local geometry directly (not from vision, not from memory), and
  goes heuristic at distance — a conscious performance-for-purity trade.**
  A mob memory rich enough to *path from remembered geometry* is too much
  state and cost per mob, and is not built. So the pathing algorithm's
  access to geometry is **distinct from what the mob sees or has seen**, and
  that mismatch is tolerated:
  - **Up close — direct local read.** The pather queries the actual
    occupancy of the cells around the body. Cheap (local and current, a
    handful of cells), no memory required: the mob navigates its immediate
    surroundings competently because the data is right there. This is the
    one scoped exception in `core/authority-derived-split`.
  - **At a distance — heuristic only.** The pather gets *no* accurate remote
    geometry: it is "head roughly toward the goal," which is exactly where
    the believable imperfection lives.
  - **The governing axis is local → remote, a `core/soft-thresholds`
    falloff** (direct local read fading to heuristic remote over distance,
    not a hard radius). This is the one tuning knob for the boundary.
  - **Fairness is "local-direct, remote-heuristic."** A local direct read is
    imperceptible: you cannot tell from outside whether a mob *sensed* or
    *read* the floor it stands on. The uncanny case (pathing perfectly
    around distant unseen obstacles) is the *remote* case, which stays
    heuristic — so a mob still cannot route around a corner it has no local
    access to and must go look.
  - **Vision and hearing still drive targeting and decisions** ("there is a
    player, go toward them"); the pather independently handles *how to move
    through local space*. Perception feeds the decision layer,
    local-geometry access feeds the pather, and they are not reconciled into
    one render.
- **No persistent world-belief — the model is short-horizon.** Because mobs
  threaten only the *present* player and are not simulated without a player
  or an Observer (`mobs/spawning` invariant), a mob needs no cross-absence or cross-session
  memory: percepts, a decaying last-known estimate and a confidence scalar,
  scoped to the current encounter. The belief *indirection* is required for
  believability, but long-term memory is not. This is why the model is
  smaller than full Alien-Isolation sense modeling.
- Open (see `open-questions`, `sim/mob-perception-model`): the concrete
  percept/belief **decay curve** (how last-known-position confidence ages)
  and the alert/investigate/search/idle state ladder it drives; the exact
  concurrency-staleness budget (how many ticks is "sub-perceptible").
  Default for the decay curve: a closed form in T − t_seen (exponential, the
  decaying-trace shape of scent; `core/closed-form-first`,
  `sim/process-kernels`).

## sim/mob-navigation — Mob movement splits approximate off-thread planning from authoritative in-lockstep actuation; pathing is deliberately heuristic, not optimal

- Decision: mob movement is governed by two explicit halves, the same
  propose-against-snapshot / reconcile-against-authority spine the engine
  uses elsewhere (client prediction, `net/client-server-boundary`; mobs
  crossing seams are U5 in `sim/execution-use-cases`):
  - **Path planning (intention)** — "get to roughly *there*." Computed **off
    the hot path, against slightly stale published state** of the world.
    Its navigable-space input is the pather's local direct read of geometry
    up close, heuristic at distance (`sim/mob-perception`) — NOT a global
    navigation graph and NOT the mob's perceptual memory — which is why the
    plan is local and heuristic by construction. Latency-tolerant and
    approximate: a plan may be several ticks old and that is acceptable.
    This is the mob form of the **intention** a player soul emits
    (`sim/player-embodiment`): a canned or mechanical soul emits a
    *navigation intention*, not actuations.
  - **Path implementation (actuation)** — the body executes the plan in
    **small discrete steps that MUST be in lockstep with authoritative world
    physics**. Each tick the body takes the next step toward the planned
    waypoint *only if current occupancy and collision permit it*. If the
    world changed under the stale plan (a block placed, a bridge decayed,
    another body now blocking), the body stalls, stumbles or re-requests a
    plan rather than clipping through. **The plan proposes; physics
    disposes.**
- **Pathing is deliberately heuristic, not globally optimal — a
  believability constraint, not a performance one.** Global A*-style optimal
  pathing is *rejected* for ordinary mobs because it is uncanny: a mob that
  always takes the perfect route reads as having a map of a world it should
  not know. Most mobs (robots and constructs aside) are **not
  puzzle-solvers** — they navigate like animals: greedily toward the goal,
  around what they can locally see, sometimes into a dead-end they must back
  out of. This is also a **fairness and readability** win: an
  occasionally-dumb route is legible and beatable; a perfect pursuer is
  neither.
  - **Path quality degrades with range, and the degradation is both forced
    and wanted.** Long range = coarse, greedy, "head toward the player's
    last-known (stale) position"; close range = sharper, reactive, actually
    avoids obstacles. This is *forced* by `core/chunk-locality` and
    `world/progressive-lod` (you cannot run a fine global solve over distant
    coarse or unloaded chunks anyway) and simultaneously *wanted* for
    believability, so "mobs aren't long-range puzzle-solvers" is a
    structural property, not a tuning choice.
  - **Capability is a per-soul property, not a global setting.** "How good a
    navigator is this thing" is a trait of the soul behind the body
    (`data/soul-body-alignment`): a dumb animal, a clever predator and a
    robotic pathfinder are different souls, so the *robots-aside* exception
    is expressed as a high-capability soul, not a special code path.
- **Staleness is acceptable on the planning half.** A plan computed against
  slightly old state commits the mob to a mildly-wrong intention that it
  discovers *locally* during actuation (`core/soft-thresholds`: a small
  world-vs-plan mismatch is an imperceptible behavioral error, not a
  glitch); its size is budgeted in `sim/mob-perception`.
- **Local avoidance lives on the actuation half.** Avoidance (two mobs not
  clumping or jittering) is reactive, current-tick and against live
  occupancy — **never in planning**. If avoidance read each mob's *latched*
  position it could oscillate; keeping it on the authoritative actuation
  half means mobs avoid each other against *present* state while their
  coarse intentions stay cheap and stale.
- **Fits the present-player invariant.** Because mobs exist only in simulated
  space held by a player or an Observer (`mobs/spawning`,
  `core/chunk-locality`), planning
  is always *local* to resident space — there is no global cross-world path
  to solve, which is why the heuristic planner is sufficient and the
  expensive optimal solver is unnecessary as well as unwanted.
- Open (see `open-questions`): the heuristic family itself (greedy plus
  limited lookahead? flow-field for crowds? local steering?) and how it
  reads a coarse distant representation (`sim/3d-pathing`); the
  capability-tier vocabulary per soul; the concrete 3D search shape over the
  voxel volume (the O(n³) volumetric problem `sim/3d-pathing` raises); and
  the plan-handoff contract (how a stale plan is invalidated and
  re-requested when actuation finds the world changed).

## sim/mob-decision — The canned-soul decision layer is utility/need-based: soft-weighted drives score candidate intentions; interrupts emerge from the numbers, not hard-coded rules

- Decision: a mob soul's **"act" side** is a **utility / need-based
  evaluator**, not a behavior tree or FSM. The soul carries a set of
  **drives** (hunger, thirst, fatigue, fear/injury-avoidance, curiosity, …)
  that integrate over time; each drive maps through a **response curve** to
  a motivation; candidate intentions are scored from the current drives and
  percepts/beliefs (`sim/mob-perception`); the highest-scoring intention is
  emitted and handed to the planner/pather (`sim/mob-navigation`). Chosen
  because behavior should **emerge from internal state over time**, not be
  scripted — the right fit for ambient creatures (the technique behind *The
  Sims*' needs system). It consumes exactly what the belief model already
  produces and needs no new sensing.
- **Soft-weighted drives, NOT a strict Maslow ladder.** The
  hierarchy-of-needs intuition is right about the *felt* ordering (survival
  usually trumps comfort trumps curiosity) but wrong if taken as a strict
  priority ladder: a hard ladder gives robotic behavior (a hungry animal
  that won't flee a predator until fed) and threshold-flipping dither.
  Instead the ordering **emerges from the shape of the response curves**
  (`core/soft-thresholds`): survival drives have steep, high-urgency curves,
  curiosity a shallow low one, so the typical Maslow ordering falls out
  *without* being enforced, and a low-but-spiking drive can still win.
- **Hysteresis is a per-evaluation commitment bias, not a
  commit-for-N-seconds timer.** The current goal is scored as *its utility +
  a commitment bonus*, so small fluctuations do not cause mid-action
  abandonment (reads as "determination"). A competing drive takes over iff
  its raw urgency **exceeds that sum**. No global "locked in for N ticks"
  timer, which would itself need a hard-coded override.
- **Interrupts emerge from the numbers — the central feature, not a special
  case.** Being attacked does not trigger a hard-coded "drop everything"
  branch. Instead **injury-avoidance is a drive with an extreme,
  steep-shouldered curve: flat near zero across its whole normal range,
  near-vertical when a damage or threat percept arrives** — "usually
  inactive, overwhelming when active." When it fires it scores well above
  *any* current goal plus commitment bias, so it clears hysteresis and wins
  instantly. Hysteresis (resist mild competitors) and interrupt (yield to a
  spiking strong one) are therefore **the same comparison at two urgency
  levels**, no mode switch:
  - The interrupt trigger is a **percept** (damage taken, attacker in view
    or earshot — `sim/mob-perception`), so the break-out is driven by the
    perception model, never by privileged "am I being attacked" access.
    Attacked *is* a percept → drive spikes → clears bias → flee intention →
    pather.
- **Temperament is emergent from two numbers, per soul — the same
  virtualization as sensors and drives.** "How interruptible or committed is
  this creature" is a point in **(commitment-bias × drive-curve-steepness)**
  space, not a behavioral mode: a skittish prey animal = low bias +
  hair-trigger fear curve (bolts at anything); a focused predator or berserk
  mob = high bias + possibly *suppressed* injury-avoidance (fights through
  pain). Stubborn, jumpy, fearless and single-minded are tunings, not
  scripts.
  - **Drive set scales with mob tier** (`mobs/spawning`'s immune response):
    low-tier mobs have one or two crude drives with shallow curves;
    high-tier mobs have richer drive sets and sharper curves (more
    "intelligent"-looking). A mechanical soul may carry an **authored goal**
    in place of biological drives — just a different drive set, consistent
    with "robots aside" in `sim/mob-navigation`.
- **Short-horizon, consistent with the no-persistent-memory stance
  (`sim/mob-perception`).** Drives are current-state scalars that integrate
  over the present encounter, not a remembered history; percepts and beliefs
  supply the external triggers. "Integrate over time" means closed form, not
  stepping: each drive is a closed-form anchor (`core/closed-form-first`)
  evaluated when the decision layer reads it, and re-anchored on a percept
  or when the need is satisfied (`sim/random-ticks` catalog).
- Open (see `open-questions`, `sim/mob-decision-tuning`): the **drive
  vocabulary** (the actual list, which drives are universal vs.
  body-specific) — tuning-heavy, likely perpetual; and the
  **commitment-bias magnitude** relative to drive-curve steepness (the knob
  that sets where "determination" ends and "stuck/robotic" begins).
