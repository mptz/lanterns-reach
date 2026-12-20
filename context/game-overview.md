# Lantern's Reach — game overview

> Derived summary, written from commit `7712626` (2026-12-20). Not
> authoritative: the source docs win on any conflict. Slugs (`group/slug`)
> resolve to headings in `TENETS.md` or `design/*.md`; grep for one to read
> the full entry. Entries are final unless tagged `(draft)`, `(proposal)`,
> `(trial)`, `(deferred)` or brainstorm; "Open" marks details still to
> settle. Engine vocabulary is in `GLOSSARY.md`; the engine itself is in
> `context/engine-overview.md`.

## 1. What the game is

A 3D voxel survival sandbox in the line of Minecraft and Dwarf Fortress,
Minecraft-flavoured in scope: single-player and small multiplayer, one
embodied player, no colony command (parked) and no meta-progression across
worlds; only skill and knowledge carry over. Voxels are about a foot
(`world/voxel-scale`), so the world has roughly 27× Minecraft's voxel
density; chunks are 64³ cubes with no height limit; positions are bounded at
±10⁹ units on every axis, in every dimension. The view reaches about 2¹⁷ ft
(~25 miles), coarse in the distance and refining on approach. The engine is
**Beacon**; the game and project are **Lantern's Reach**.

The game is **low fantasy** (`core/low-fantasy`): ordinary people, mundane
interactions, deadly and arbitrary threats (a bull or bear can kill an
armoured human), no chosen one, no world-ending stakes, mystery left
unexplained where explaining it would centre the player. Test: "does this
make the world revolve around the player?"

Its premise: **reality resists the player.** Everything the player changes
and leaves drifts back toward the world the seed would generate; holding a
place means stabilizing reality there, and stabilizing reality provokes it.
The lantern is the first permanent foothold.

## 2. Tenets that govern game design (`TENETS.md`)

Tenets are beliefs that act as tiebreakers; each has a design test.

- **`ethics/wanting-coupled-to-liking`** — the pull to play stays
  proportional to the satisfaction delivered (Berridge's wanting vs liking).
  The metric is endorsed time ("do players endorse having played?"), not
  retention. A self-directed sandbox is the least exploitative genre because
  the player owns the reward schedule; the rule is "don't take it back".
  The loop's knobs (`loop/deferred`) must be designed under it.
- **The rejected toolkit:** `ethics/no-variable-ratio-core` (no slot-machine
  payoffs on actions needed to advance), `ethics/no-appointment-mechanics`
  (nothing demands a return at a wall-clock time; the decay curve is the
  main risk), `ethics/no-fomo` (no limited-time content or artificial
  scarcity), `ethics/no-manufactured-friction` (no tedium inserted to be
  sold away), `ethics/clean-stop` (no engineered unfinished business).
- **`persist/presence-not-absence`** — decay rewards presence and never
  punishes absence. Forbidden framing: "log in or lose it". Decay reads
  world time (real time minus pauses), never wall time; single-player pause
  freezes it; multiplayer has a consensus pause (quorum open). Unstabilized
  loss costs shape, never invested entities (ledgered contents sink to an
  equity account). In multiplayer, basic stabilization is a day-1
  affordance, never behind a grind. Recorded exception: torches and early
  hearth tiers burn down on world time even while a multiplayer player is
  offline, valid only while the lantern is a reasonable first-session
  stopping point.
- **`core/no-meta`** — a clearly optimal choice among offered alternatives
  is a defect (optimizing within something the player builds is fine).
  Remedies: situational trade-offs, diminishing returns, costs that scale
  with power, cutting dominated options. Test: would a well-informed player
  always pick it?
- **`core/earned-vastness`** — every unit of size or count must add
  perceptible complexity; "same rules, bigger number" is padding. It applies
  to proliferation (biomes, tiers, dimensions); it rejected elemental and
  mirror dimensions.
- **`core/realistic-in-kind`** — real causes and remedies, forgiving
  magnitudes: heat raises thirst up to 2–3× (no heatstroke), sleep 3 game
  hours per 2 nights, water once per 2 days, days without food survivable,
  gamified carry weights. Test: can a player reason about cause and remedy
  from the real world, and does following it feel like a chore?
- **`core/soft-thresholds`** — sigmoids, not cutoffs, wherever inputs are
  approximate: cutoffs are gameable ("past exactly 24 blocks") and expose
  the wiring between asynchronous systems. Worldgen's exact decisions may
  use hard thresholds.
- **`core/diegetic-authoring`** — content is authored in the world by
  binding engine capabilities through a declarative grammar (`data/grammar`,
  not Turing-complete), never by writing code (MUD lineage): bottling a
  creature's AI as a soul, sculpting a surface into a new block. Machines
  (`sim/logic-machines`) may be Turing-complete, made safe by capability
  confinement and fair by a declining CPU budget. Stance: MIT open source;
  communities protect themselves through ratings, revocation and adoption.
- **`core/diegetic-cost`** — expensive engine operations appear as in-world
  acts: the player's act supplies the engine's precondition (finalizing is
  permission to optimize; changing is cache invalidation). Instances:
  stabilization, sealing a machine (compile), distilling a soul, publishing
  a bundle, reality bombs, Observers. `design/progression.md` calls it the
  most load-bearing tenet: it is both the performance model and a
  progression axis.
- **`worldgen/metered-information`** — if a variation changes what the
  player can do (collision, yield, behaviour, navigability), it is metered
  authoritative content; if it changes only looks, it is free variety hashed
  from coordinates, and two blocks that look different that way are the
  same gameplay object. No white-noise chunks.
- **`core/soft-over-hard`** (shared with the engine) — crops and tree growth
  are soft (a little extra wheat is fine); valuable ores, items and the
  ledger are hard (exact, dupe-proof). Randomness lives where value is low,
  which is `ethics/no-variable-ratio-core` made structural. Hide the seams:
  players see no coordinates.
- **`core/closed-form-first`** (shared) — growth, decay, burn-down, needs
  and random events are functions of world time evaluated when someone
  looks, so an unwatched place costs nothing and absence is direct
  evaluation, not catch-up.

## 3. Reality, decay and the antagonist

### Persistence tiered by investment (`persist/diegetic-persistence`)
- **Transient:** flyover and barely modified places are never written;
  they regenerate from the seed. (The "meaningfully modified" threshold is
  open.)
- **Persisted, unstabilized:** modified places decay over world time back
  toward their stored as-generated state, and once fully reverted are
  deleted, to regenerate from the current generator next time.
- **Reality-stabilized:** held against decay while stabilization is
  maintained.
- **Stabilization is a maintained, consumable, progression-gated spatial
  field,** not a flag. Sources emit strength with falloff; early sources
  burn consumables and lapse (closed form, refuelling re-anchors); later
  progression buys larger radius, longer duration and eventually indefinite
  persistence. The field is gameplay-authoritative (it gates decay and feeds
  spawning), so it is deterministic and never on the GPU, even if equipment
  lets the player see it. It **percolates outward slowly by design**.
- **How decay looks:** each element of a chunk has a fixed pseudorandom
  threshold; an element has reverted once the decay curve passes it. The
  result is speckled reclamation in a stable order; it never un-reverts,
  and load-cycling can't advance or stall it. Touching a place evaluates the
  blend and re-anchors it. Whether thresholds are white speckle or
  correlated erosion-like fronts is an open look decision
  (`persist/decay-threshold-field`).
- **Timescale:** decay doesn't begin for real days and runs over real months
  of world time; the curve itself is the pacing heartbeat and is open
  (`persist/decay-curve`).
- **Conservation:** shape reverts freely; extracted resources are
  unaffected; regrowth is shape, not a mint. Ore still in place when its
  chunk reverts is sunk, and its site re-resolves later, so **ore renews on
  a 6+ month timescale** (deliberately, against hoarding). A placed pouch or
  chest goes in two steps: its block decays, then its now-unstabilized
  Aether pocket decays and sinks its contents.
- **Generator updates reach the world:** a deliberate major version bump
  re-derives baselines, so unstabilized land converges to new generation
  through decay; stabilized land stays as it is until stabilization lapses.
  Payoffs: no flyover bloat, and worldgen updates reach existing worlds
  (the inverse of Minecraft).
- **Reality bombs** (open): Enigma anti-lantern artifacts causing prompt
  decay; found, never crafted, unreplicable, dangerous, on no critical path.
  Proposed: they return ore sites to unresolved (a rare, risky re-roll).

### Mobs spawn from unreality (`mobs/spawning`)
- **Spawning is not gated by light.** Mobs spawn where the stabilization
  field is weak; the field is the single source of truth for decay and
  spawning.
- **Suppression has several levers,** so spawning never re-couples to one
  system: the stabilization field (lowers pressure), fortification, and
  repellents. Consumable fires (campfire, hearthstone, bonfire) repel; a
  bonfire additive temporarily banishes mobs that can't flee; **lanterns do
  not repel**.
- **Distance window:** spawn probability is a soft bump around the player:
  suppressed point-blank, peaked mid-range, falling off far away.
- **The immune response:** the field's potency sets the tier of mob at a
  stabilizer's frontier. A potent late-game base provokes late-game mobs:
  auto-scaling difficulty driven by the variable the player invests in, with
  no levelling system. Decay (reality reverting) and mobs (reality
  attacking) are one antagonist, the world resisting stabilization, which
  makes stabilizing reality transgressive. The intrusion is presence inside
  stabilized reality, so a potent base provokes when you are home.
- **Mobs threaten the present player only:** they are never simulated
  without a player or an Observer. Absence consequences collapse to decay
  alone, so "should mobs damage unattended bases?" is answered no, and the
  appointment failure is unrepresentable. An Observer counts as presence: a
  place it holds can be besieged while you are away, which is its price.
- `alignment` scales spawn pressure and shifts the tier mix; spawning and
  despawning are level-triggered population checks. Open: rates, which mobs,
  the field-to-pressure mapping (`mobs/spawning-model`,
  `mobs/suppression-systems`).

### Light is for seeing (`light/visibility-only`)
Lighting exists only so the player can see; it gates nothing. Minecraft's
three roles of light are split: visibility stays with light, spawn
suppression goes to `mobs/spawning`, territory goes to the stabilization
field. Light may differ by platform and quality setting, and dynamic lights
are free. Governing principle: never give one spatial field both a
presentation role and a gameplay role.

## 4. Cosmology and dimensions (`design/dimensions.md`)

- **"Matter, medium, mystery"** (`worldgen/dimension-cosmology`): Terra is
  survival, the Aether diegetic travel, Enigma the ongoing endgame.
  - **Low magic draws on the Aether:** resonance is attunement to it
    (celestine stronger at altitude, selenite following the moon); pouches
    open onto Aether pockets; `liminality` measures how thin the boundary
    is, shared across dimensions so liminal places echo each other.
  - **Folk magic** (Terra) is low, local, costly, sympathetic and everyday:
    pouch patterns, resonant crystals, the fed protection circle.
  - **Enigma magic** is inexplicable, not player-centric, often marginal or
    negative in utility, ancient and possibly broken. It is unpredictable but
    not random: each artifact has a fixed hidden rule, so experiment learns
    *what*, never *why*. It stays outside core progression, and conservation
    holds (it may move, transform or destroy ledgered things through
    declared sinks, and create only through bounded sources). Power tiers
    telescope out of view (Vinge's Zones). Inspirations: *Roadside Picnic*,
    S.T.A.L.K.E.R., Area X, *Control*.
  - How the magics relate is open (`magic/unification`).
- **Committed set** (`dimensions/pilot-set`): Terra, Aether, Enigma, each
  full-scale. No hell (10⁹ units below z = 0 lets Terra hold its own
  underworld) and no sky dimension (redundant with Terra's heights and the
  Aether). Future dimensions get short Latin or Greek names.
- **Terra** (`dimensions/terra`): Earth-like, about exploring nature: roving
  the surface and descending vast caves by rope, mechanism and mount, with
  more climbing and descent than Minecraft (`world/climbing-and-descent`:
  ropes are block columns with gravity; falls hurt by deceleration,
  survivable beyond real life). Identity from geology, soils, seasons and
  depth. **Terra incognita:** players get drawn maps and compasses, never
  coordinates.
- **Aether** (`dimensions/aether`): a space-like sky over a rainbow,
  oil-slick ocean with no bottom; land is only islands (floating,
  submerged, or iceberg-like spanning both). Purpose: travel between
  dimensions with space dilation; secondarily genuinely alien (its own
  fields, ecology, "the rules are different here"), with an exaggerated night
  sky; thirdly entropic regions where impermanent matter decays fast (a
  regional decay-curve setting, not dimension-wide).
- **Aether pockets** (`dimensions/aether-pockets`): a container's interior is
  a real place in the Aether, an array of boxes at a random location, one
  item per box (a 360-stack is 360 boxes, hidden by the UI). The container
  stabilizes its pocket; orphaned pockets decay box by box, contents through
  the ledger's decay sink; lost pockets last real months and Enigma finding
  aids may locate them (recovery, theft, archaeology). Proposed: pocket size
  equals capacity (a 9-slot × 360 pouch is 3,240 boxes, about a 15-ft cube).
  No nesting of extradimensional containers, a design choice against the
  bag of bags. Open idea: pockets don't work inside the Aether, making
  Aether trips body-slot expeditions.
- **Enigma** (`dimensions/enigma`): an endless cliff averaging ~70° (solid
  on one side of a horizontal axis; gravity stays true −z, so waterfalls fall
  and vines hang; noise gives ledges, sheer faces and overhangs, a traversal
  puzzle and the endgame skill gate, vines the floor). Balconies and broken
  sky-bridges on the face; a surface boss per cliff region harasses
  traversal, and killing it frees that region permanently. Inside, endless
  dungeons "which hold the plunder of a million worlds": strata and replica
  rooms of past worlds, so delving is decipherment as well as loot; depth
  (orthogonal to the face, with a slight descent) drives danger and loot.
  Generation is noise first, corrected by local rules (a door is a hash of
  the shared face), never authored multi-chunk structure; reliable
  traversability is open. Enigma is the archive and cabinet of curiosities
  (specimens in stasis, some escaped, occasionally seen in Terra), and its
  central mystery stays unsolved. **Finding aids** are its diegetic search
  engine: catalogues, registers, devices given a sample; ancient, partly
  wrong, approximate (direction, region, depth band, never coordinates),
  costly per query, slow (shown as the device working), and answering only
  from deterministic sources, so they can't act as x-ray.
- **Dimension warp** (`worldgen/dimension-warp`): every dimension is the same
  size, but space between them warps locally through the Aether as hub, in
  smooth, fold-free, exactly invertible currents. Distance ratios are bimodal
  around 12:1 and 1:12, about 50:1 at the extremes (vs the Nether's 8:1),
  1:1 rare and brief, vertical included. The best route alternates
  dimensions following the current's sign; charting currents is a learnable
  skill, fixed by seed. Where all layers' pins cross, dimensions coincide
  exactly: portal sites "where the worlds touch", with raised liminality.
  The Aether reaches Terra's extreme depths.
- **Deferred dimensions:** Discordia (mayhem: PvP and minigames on sky
  islands, very rapid decay, no valuables, an exception to the fantasy and
  single-player model), Machina (an endless mechanical world; simulation
  cost), Somnium (dreams composed from content bundles; downstream of
  authoring), base extrapolation (extends a player's build; needs style
  capture).

## 5. Regions, provinces and climate (`design/regions.md`)

- **No official biomes** (`worldgen/field-driven-features`): features respond
  to combinations of noise fields through soft conditions; rarity is
  measured by histogram.
- **Regional fields** (`worldgen/regional-fields`), slow and coarse:
  `weirdness` (distance from Earth-normal), `alignment` (good↔evil; tints
  terrain, drives monsters), `yield` (extractable value; a proposed contrast
  curve would make it bimodal), `liminality` (how well low magic works;
  shared across dimensions; liminal places borrow traits from their
  counterparts), `savagery` (wildlife density, size and aggression, after
  Dwarf Fortress), and proposed `habitation` (people now: camps, farms,
  paths) and `antiquity` (marks of the past: ruins, overgrown roads,
  waystones, barrows).
- **Provinces** (`worldgen/provinces`, draft): sites about 2¹⁹ ft (~100 mi)
  apart, beyond the view radius, so they are found by travel, not seen.
  Each hashes to one of ~23 authored types: a vector of biases and spreads on
  the regional fields only (climate comes from poles; terrain is untouched).
  Types carry a **temperament** (alignment × savagery: Idyllic, Fair,
  Jubilant / Tranquil, Familiar, Untamed / Eerie, Forsaken, Dreadful) and a
  **settlement** (habitation × antiquity: Trackless, Abandoned, Forgotten /
  Frontier, Settled, Storied / Burgeoning, Thriving, Enduring), and are named
  to players by these tags ("Eerie, Forgotten"). Draft types include Arcadia,
  Lost Eden, Hallowed lands, Fey reaches, Verdance, Dawnlands (prehistoric
  life), Old kingdoms, Barrens, the Moot (truce ground, fast news), Heartland,
  Strange lands, Borderlands, Primeval (megafauna), Haunted, Mistlands,
  Blight, Tainted (rich but cursed), the Maw, Nightmare and Besieged. Types
  set difficulty and feel, never exclusive access. Borders blend over a few
  miles. **Travel is a restart:** a neighbouring province's heart is ~2¹⁸ ft
  away, 3–4 in-game days on foot or horse (2½–3 real hours). **World
  presets** are spawn searches for the nearest province of a type (default
  the nearest Heartland), so the same seed stays the same world.
- **Poles** (`worldgen/poles`, draft): pole sites 2¹⁷–2¹⁸ ft (25–50 mi)
  apart; latitude φ = d₁/(d₁+d₂), the equator a network of warm belts where
  two poles are equidistant, hottest at triple junctions; temperature a
  curve over φ plus regional noise and altitude. Pole positions are released
  only near the player, so no Chunkbase-style world maps; a compass reads ∇φ,
  and beyond the release radius the server sends only a direction while a
  working compass is held.
- **Sites** are Poisson-thinned points, so no grid shows (`worldgen/site-sets`).

## 6. Geology (`design/geology.md`)

- **No generic stone** (`geology/no-generic-stone`): every playable rock cell
  is a specific rock; "stone" exists only as a coarse distant placeholder that
  refines away and is never obtainable.
- **Rocks** (`geology/rock-blocks`): ~25 draft rocks (granite, diorite,
  gabbro, peridotite; basalt, andesite, rhyolite, tuff, pumice, obsidian;
  shale, siltstone, sandstone, conglomerate, limestone, dolostone, chalk,
  chert; slate, phyllite, schist, gneiss, marble, quartzite, serpentinite).
  Variants raw, cracked, polished, brick/ashlar; no slabs or stairs at
  1-ft scale; ~80 rock blocks. Cracked is a sledge outcome scaled by rock
  strength (worse for building). Rare decorative stones (~6–10) tie to one
  setting each. Oriented rocks (bedded, foliated, columnar) follow a slow dip
  field. Surface rock is mostly sedimentary, deep continental rock granite
  and gneiss, sea floor basalt.
- **Suites** (`geology/rock-suites`) are a design tool, not a game object: ten
  draft Earth assemblages (sedimentary basin, karst, evaporite, shield,
  orogen, volcanic arc, basalt province, ophiolite, alkaline rift, surface
  deposits) author which rocks and minerals co-occur, so **host rock predicts
  ore**, a skill players learn implicitly.
- **Minerals:** ~30: ubiquitous (quartz, flint, clay, common iron, coal,
  salt), common metals (Cu, Sn, Pb, Zn, Fe), precious and deep (Ag, Au, Pt,
  chromite, Ni), industrial (S, gypsum, mica, feldspar, graphite), gems
  (garnet, beryl, tourmaline, corundum, diamond, jade, agate). Forms: veins,
  seams, nodules, inclusions, pipes; placers deferred to rivers.
- **Ore sites** (`geology/ore-sites`): generation places candidate sites; a
  site resolves when revealed, and a valuable ore is minted in place then,
  so moving it conserves it and an unrevealed site carries nothing (x-ray
  proof by construction). Renewal via decay over 6+ months. What "revealed"
  means is open.
- **Essential minerals** (`geology/essential-minerals`): no spawn guarantee
  rule; early materials (quartz, clay, flint or chert, bog iron or ochre) are
  ubiquitous enough that missing them is rare. Copper, tin and gold stay
  setting-dependent, as reasons to travel. Release valve: a new world.
- **Soils** (`geology/soils-and-sediments`): ~10 readable soils from the five
  soil-forming factors (loam, chernozem, podzol, laterite, terra rossa, peat,
  gley, loess, volcanic ash soil, caliche), whose profiles reveal the bedrock;
  sands coloured by source (quartz, carbonate, red, black volcanic, rare
  magnetite); gravels; clays. Bog iron and magnetite sand are early iron.
- **Resonant crystals** (`geology/resonant-crystals`): quartz, calcite,
  selenite, agate, fluorite or celestine can make the first lantern, each made
  resonant by heating in the magical hearth, each with a small trade-off
  (decided: selenite weakly repels monsters at night, more near full moon, but
  dissolves in rain; proposed: calcite a wider, softer field; agate keeps
  resonance when moved; fluorite stronger near heat; celestine stronger at
  altitude). Trade-offs read authoritative state (moon, weather, heat,
  altitude), never light. Geodes are a discovery moment.

## 7. Flora and generated features

- **Three reference catalogues** for game design, all real species, chosen
  for culture, folklore, products, striking looks and distinctness; one entry
  per thing a player can tell apart (molecular splits, separate ranges and
  different hosts alone don't split); abundance on purpose, so nobody feels
  obliged to collect them all. Mostly Wikipedia-sourced.
  - **Trees** (`flora/trees`, `design/trees/`): ~1,250 records, woody and
    much taller than a person (monocots, cacti, bamboos included); strata by
    relative position (emergent, canopy, understory, shrub, herbaceous,
    floor, open); shade tolerance; timber data with gaps estimated from
    similar trees; prehistoric trees included.
  - **Fungi** (`flora/fungi`, `design/fungi/`): ~425 fungi, lichens, moulds,
    yeasts and slime moulds, by visible `kind` (agaric, bolete, bracket…).
    **Foraging has stakes:** deadly species are linked to their edible
    lookalikes, each with a danger rating and the visible tell. Hosts are tree
    ids, so worldgen can place fungi from chosen trees; an `underground`
    stratum covers caves, mines and cellars.
  - **Plants** (`flora/plants`, `design/plants/`): 951 shrubs, graminoids,
    forbs, ferns and a few honorary mosses (the tree catalogue wins at the
    boundary; no seaweeds); big families by visible type with budgets;
    deadly lookalike families (umbellifers, onions) kept apart; touch-harm
    included (poison ivy, hogweed, gympie-gympie); crops with their wild
    ancestor unless visibly different.
  - **Record schema** (YAML, SI units, unknown = null, never guessed): id,
    names, scientific, rank, `stands_for`, tier (1 core to 3 marginal),
    status; habitat (range, climate bands, elevation, substrate, strata,
    shade tolerance, hosts); form; timber (trees); edibility (rating, toxins,
    effects); lookalikes; products; lore; `game_fit` (proposals only, e.g.
    yew → high liminality, hogweed → savagery); sources. Checked by
    `tools/fungi_check.py` and `tools/plants_check.py`.
  - Open across catalogues: identification in play (tells, knowledge or
    both), mapping species to blocks and ground cover, spread and regrowth,
    how many species a believable place holds.
- **Trees in the world** (`worldgen/tree-generation`, draft): a tree grows
  from a root block whose few states carry worldgen's choices (size, vigour,
  form) and is a pure function of species, root state and coordinates, so
  variety needs no stored data; the distant placeholder is the same
  function's coarse output. Trees grown after worldgen also hash their growth
  time, so a replant grows differently.
- **Living features crossing chunks** (`worldgen/feature-continuations`):
  growth continues from published records into neighbouring chunks; visible
  growth into existing chunks is accepted.
- **Huge rare structures** (`worldgen/structure-plans`): integer-domain plans
  from the seed, each chunk building its own pieces, usually a sparse overlay
  on natural terrain (corridors, loot).
- **Seasons** (`sim/seasons`): worldgen is season-invariant; blocks have
  seasonal specializations. Which seasonal phenomena are cosmetic, overwritable
  or harvestable is open.

## 8. Living things

### Wildlife (`mobs/wildlife`, draft)
Animals are ordinary ecology, untouched by stabilization, placed by feature
fields and `savagery`, and dangerous at normal savagery. Species sets the
nature (a hippo is always dangerous up close); savagery scales aggression
range, persistence, size, toughness and density.

### Souls and creature AI (`design/souls.md`)
- **A soul is a sense→act interface** bound to a body: canned behaviour (a
  distilled AI), mechanical (a logic machine), or the player
  (`sim/player-embodiment`). The player has no separate code path; controls
  map to intentions ("move forward", "grasp"), the same vocabulary every soul
  emits. Possession, piloting constructs, drones, ridden mobs and spectating
  are one mechanic (rebinding), and a possessed body's senses bound perception
  (a mole sees differently). "Cheats" such as x-ray are declared senses of a
  body, not code privileges.
- **Perception** (`sim/mob-perception`): mobs act on timestamped, uncertain
  percepts, never ground truth: vision (range, cone, line of sight, soft
  edges), sound (decaying traces, a position estimate, not an identity), and
  local geometry read directly for pathing. No persistent world belief.
- **Navigation** (`sim/mob-navigation`): heuristic, not optimal, because
  optimal pathing is uncanny; animals path greedily and hit dead ends; it
  degrades with range. "The plan proposes; physics disposes."
- **Decisions** (`sim/mob-decision`): utility-based (The Sims lineage, not
  behaviour trees): drives pass through response curves to score intentions;
  a commitment bonus gives hysteresis; interrupts emerge from the numbers
  (injury-avoidance spikes on a threat percept). Temperament is a point in
  commitment × curve steepness (skittish prey to berserker). Higher mob tiers
  get richer, sharper drive sets.

### Peoples (`design/peoples.md`, all draft)
- **Sapient animal peoples** replace villagers and traders: foxfolk,
  wolf-folk and so on; there are no NPC humans. Tribes and camps, never
  cities; hunter-gatherer builders (camps, shelters, paths), often settling in
  ruins because old walls defend well. No moral alignment (`alignment` is
  the monsters' axis); their own values (honourable tigerfolk may find eating
  humans acceptable). Stylized alien behaviour reads as character in a fox
  where it would read as broken in a human.
- **The third threat:** hostility follows the player's standing, the one
  threat conduct shapes. **Reputation** (`peoples/reputation`) is computed on
  arrival from remembered deeds, weighted by a news-reach kernel over
  distance and time (zero until news could arrive, then fading), so it is
  lossy and local; individual, group and humans-as-a-whole levels sum, so
  other humans' deeds colour first impressions. A signed **affinity
  matrix** spreads standing across peoples (helping foxfolk costs you with
  rabbitfolk) (`peoples/factions`).
- **Trade** (`peoples/trade`): barter with per-people preferences; nothing
  gated; standing sets the terms.
- **Sojourners** (`peoples/sojourners`): wildlife is of the world; monsters
  are reality's response; peoples, like players, arrive from elsewhere, fade
  back, and hold reality open with their own lanterns (not usable by players,
  weaker than a player's best; what they need is what peoples want in trade).
  Player changes in a camp last while its lanterns hold. The immune response
  reacts to camp lanterns too, so a player may arrive to a fight.
- **Territory** (`peoples/territory`): a discrete subsystem of seeded
  centres; settlement tags set camp density, territory sets whose camps.

### Deliberate ambiguities (`design/ambiguities.md`)
Questions the game decides never to answer, with evidence both ways:
whether the animal peoples built Terra's ruins (`ambiguity/ruin-builders`),
and who made Enigma and why (`ambiguity/enigma-makers`; players learn a great
deal, but nothing direct about the makers).

## 9. The player in the world

### Controls (`design/input.md`)
- **Each mouse button is a hand** (`input/per-hand-use`): LMB left, RMB
  right, with no verb bound to a button; each item defines a primary action
  and an optional Shift+click secondary. Handedness picks the main hand. Bare
  hand punches. No two-handed items.
- **E interacts** with the targeted object (`input/interact-key`), removing
  Minecraft's right-click overload.
- **C ascends, V descends** (`input/vertical-movement`): a general locomotion
  intention each medium interprets (rope, fluid, flight; camera-relative in
  free flight); Space and Shift keep jump and crouch; Space while swimming is
  a kick.
- **Hotbars** (`input/hotbars`): one per hand in its lower corner, at most 9
  slots, no empty slots; bare is a selection state (H, Shift+H); wheel and
  1–9 select the main hand, Shift+wheel and Shift+1–9 the off hand; F swaps
  the two hotbars. Alt is never a game modifier.
- **Default map** (`input/bindings`): WASD, C/V, Space, Shift, Caps Lock or
  Right Ctrl sprint, E interact, F swap, H bare, Q preview, X orientation
  (the wheel turns the ghost), M cycles a container's placement mode, G sets
  an item or pouch down, Tab inventory, T chat, MMB pick block (creative). No
  reload key.
- **Preview mode** (`input/preview-mode`): Q toggles a view, not a build
  mode. Every tool exposes one pure function from (tool state, target, world)
  to an edit set, used by both preview and commit, so the preview can't lie;
  it includes consumption and wear, so it can mark what you can't afford.
  The server recomputes and wins. Exception: rough tools (sledge, axe) never
  preview their area.
- Developer views (F1–F10, Right Alt + a letter) ship in creative mode
  (`input/debug-keys`).

### Tools (`design/tools.md`)
- **Few, versatile tools** (`tools/few-and-versatile`) defined by their action
  on a material class and a trade-off, never a block allowlist or strict
  tier ladder: pick (one clean block, slow, full yield), sledge (fast bulk
  rock, a 3×3 to 7×7 cross-section, cracked drops), shovel (digs and places,
  levels ground; no hoe), knife (all organic; absorbs shears), axe (woody,
  slow but strong swings, heavy), wrench (turns blocks 90° about the clicked
  face, at most 3 clicks to any orientation), and a bucket once fluids exist.
  Weapons are separate. Heavy tools act on a camera-directed plane, and rough
  tools are deliberately unpredictable.
- **Breaking is an action** (`tools/breaking-as-action`): break time is
  resistance ÷ effectiveness, paid in swings; cracks are visible soft state;
  the final swing is the point of no return, and a 100–200 ms crumble hides
  the change.
- **Compasses** (`tools/compasses`, draft) are key gameplay, standing in for
  coordinates: a needle points up a field's gradient (pole compass reading
  latitude, dowsing for yield or water, wayfinder for habitation,
  antiquarian's needle, liminal needle, moral needle) or at a place (a bound
  lodestone, the last death site, the nearest province of a type). Direction
  only, never distance; precision by quality; long-range readings come from
  the server, so they gate by progression; liminality and weirdness
  interfere. Dials can carry several needles.

### Inventory (`design/inventory.md`)
- **Body slots encumber; extradimensional storage doesn't**
  (`inventory/slots-and-pack`): two hotbars, 5 wearables, 3 jewelry, 3 generic
  slots (for pouches). Body slots hold exactly one item each and never stack,
  blocks included (`inventory/hand-pointers`). A pouch weighs a little and
  its contents nothing. Chests are heavier, hold more, are carried like
  shulker boxes and have no placement modes. Items are used only from a hand.
- **A pouch in hand is the placing tool,** with one of four placement modes
  (in order, random slot, random weighted by count, match target), so a mixed
  pouch is a palette. Placement modes are minor early secrets.
- **Pickups** route only to the generic slots' containers, topping up partial
  stacks first; broken blocks go straight to inventory if there's room.
- **Stacks up to 360** (`inventory/stack-size`, trial), capacity set per
  container from divisors of 360 (a bulk pouch 3×3×360 = 3,240; a specimen
  bag 9×9×12).
- **Pouch progression** (`inventory/pouch-progression`): folk craft, not
  arcane: rawhide or woven fibre with ochre patterns, then tanned leather,
  then mineral pigments (malachite, azurite, lapis, cinnabar), later 5×5 to
  9×9 bags, then portal items opening traversable pockets. A sled trades
  mobility for hauling.
- **Encumbrance** (`inventory/encumbrance`): a sigmoid speed falloff on body
  load with a nonzero floor; weights are abstract so blocks stay light and
  heavy armour is what slows you.
- **The box** (`inventory/box`): a mundane wooden box holds any one item,
  mounts on any face without support (pigeonholes, item frames, labels), and
  can hold pouches and chests. Pocket interiors are arrays of boxes.
- **Death** drops all body-slot items; drops despawn after real days to weeks
  of world time (never while paused); a despawned pouch's pocket then decays
  over months. Inventory belongs to the body, not the soul.
- **Ground storage** (draft, under reconsideration): small non-block items set
  down on surfaces as ledger entities; transient piles despawn on world time.

### Crafting (`design/crafting.md`)
- **Recipes take material classes** (`crafting/material-classes`), not items:
  fibre, sheet, knappable stone, handle, fuel, aromatic smoke, pigment,
  insulation, pane (horn, mica, scraped hide), container body, resonant
  crystal. Members differ by small trade-offs (obsidian sharp but brittle,
  dung smoky). This closes start-setting gaps and gives no-kill paths.
- **Per-world recipes** (`crafting/per-world-recipes`): some recipes (potions)
  are randomized per world from common ingredients, wiki-proof, found mainly
  in Enigma, never for essentials.

### Sleep and dreaming (`sim/dreaming-designation`)
Sleep is a need and never skips the night (which would break multiplayer).
Sleeping detaches the soul into a bounded spectator whose intentions are
designations, plans the body carries out later: schematic ghosts, region copy,
layer view, material lists. Elaborate build planning lives in the dream, so
the waking game needs no build mode. The leaning is that the dream's range is
bounded by the stabilization field, so it can't scry unexplored land.

### Logic machines (`sim/logic-machines`)
Powered circuits (wires, gates) plus canned sensor and actuator modules,
Turing-complete by intent, safe by capability confinement, fair by a declining
CPU budget (a hog degrades into a sluggish creature). A machine bundles as a
mechanical soul. **Sealing** (an in-world, reversible act) compiles it and
sets its clock: unsealed machines run in ordinary physics with jitter, reliable
only at slow clocks; sealed machines are deterministic and can be overclocked
within their share. Soft logic: no instant lines, no zero-delay recursion;
latches, debounce, samplers, delays, clocks, handshakes and interlocks are the
building blocks.

### Physical feel (`design/physics.md`)
- Every input acts through physics (force or impulse); control in the air is
  limited, which keeps client and server close (`sim/motion-segments`). The
  quality measure is total visible rubberbanding.
- Landing decelerates over a prescribed distance; fall damage follows peak
  deceleration, so posture and surface matter (crouch, roll, hay bale); the
  camera dips. A proposed sprint stop takes 150–250 ms.
- Swept collision means nothing tunnels at any speed (`sim/swept-collision`).
- **Fluids** (`sim/fluids`, draft): soft, not conserved; sources are shape
  (a bucket fill is a mint, emptying a sink); flowing water derived; an
  infinite-source rule keeps large water surfaces clean. Gases follow the same
  model; whether air is a full simulation or an enclosure check is open.
- Distance may change how often things are checked, never what they do
  (`sim/multi-rate`).

## 10. Survival and the first session

### Pressures (`design/pressures.md`)
A pressure is good if it reliably generates intermediate goals.
- **Basic survival** (`pressure/basic-survival`): cold, heat and sun, food,
  drink. Shelter cuts both ways. No heatstroke: heat speeds thirst up to
  2–3×, shade reduces it. Food is an invisible caloric balance with fat
  stores (after a fast you must eat extra), shown minimally, perhaps as
  cravings ("you crave fat"); days without food are survivable. Water about
  once per 2 days, drinkable at a fresh source without a container. Needs are
  closed-form drains, re-anchored by eating, drinking or warming.
- **Night** (`pressure/mobs-night`) is a time-modulated spike in mob
  aggression and numbers, not a light gate; spawn location still follows
  unreality.
- **The hearth chain** (`pressure/hearth`): campfire (no precursor, small,
  limited time) → hearthstone (heated stone, fuelled, a bit stronger) →
  **lantern** (resonant crystal; stabilizes a small area indefinitely;
  non-consumable; at about the progression depth of smelted iron in
  Minecraft). **Clear, then anchor:** fires repel and stabilize briefly;
  a lantern only stabilizes, and activates only once no hostile has been
  within its safe range for an activation window. Mid-game, a bonfire clears
  a larger area for a grand lantern. After activation, safety is the
  player's job: stabilization lowers spawn pressure, but mobs can walk in.
- **Defensible space** (`pressure/defensible-space`): physically wall off
  hostiles; "is it sealed" is a connectivity query, not a scan.
- **Light** (`pressure/light`): early light is consumable (torches burn on
  world time, offline included); the lantern is the first permanent light,
  and its light does not keep monsters away.

### The first session (`design/first-session.md`)
- **A timeline, not a sitting** (`first-session/scope`); priorities: survival
  tooling, protection from mobs, light, a magical pouch, a lantern. Food is
  not a gate. **The stopping point is a lantern and a walled space**, with
  nothing urgent burning.
- **About 12 items** (`first-session/inventory`, draft), all from the surface
  or shallow ground: cordage; knapped knife (first); digging tool (stick or
  scapula); antler or knapped pick; fire starter (bow drill or flint and
  pyrite; an item, not a tool); campfire; torch; snare (skipped on the no-kill
  path); first pouch; hearthstone; resonant crystal; lantern (crystal plus a
  housing of wood, bone, clay or soapstone with panes of horn, mica or hide;
  no glass yet). **The pouch comes before walls**, since body slots hold one
  block each; until then the campfire circle is night-one protection. No
  weapon is needed (an optional flint spear sits outside the budget).
- **Campfire protection** (`first-session/campfire-protection`): folk
  consumables fed to the campfire (juniper, sage, mugwort, salt, rowan, iron
  scraps, ochre) make a protection circle that dwindles unless fed.
- **Day and sleep** (`first-session/sleep-and-day`): a 48-real-minute day
  (1 real minute = 30 game minutes), a midsummer start at 2:1 day to night;
  3 game hours of sleep per 2 nights (about 3 real minutes a night), or soft
  ill effects; the first night needs no sleep. Sleep and water needs arrive
  about every 96 real minutes, a break-sized cadence.
- **Onboarding** (`first-session/onboarding`): no help text or scripted
  tutorial; per-world advancements ("Make a knife", "Keep the circle fed
  through a night", "Light a lantern") with no in-game effects, optional,
  significant ones broadcast.
- **Start settings** (`first-session/biome-stress-test`, draft) differ in
  difficulty on purpose: temperate forest easiest; grassland, boreal,
  rainforest, coast medium; swamp, hot desert, alpine hard; tundra and arctic
  hardest. An inhospitable start can be abandoned for a new world.
- **Spawn lantern** (`first-session/spawn-lantern`, proposal): an opt-in
  setting placing one shared, non-decaying, breakable lantern at spawn, a
  Narnia lamp-post hint of arrival.
- **Budget** (`first-session/budget`, draft): at most ~15 crafted items and
  no station beyond campfire and hearthstone; a new player should reach the
  lantern within a few hours, over one or more sittings, without a guide.

## 11. Progression, the loop and travel

- **Progression** (`design/progression.md`) is a catalogue of ~40 capability
  axes for design-checking, not a tech tree. Findings:
  - **Stabilization is the hub axis** (campfire → hearthstone → lantern →
    bonfire → grand lantern), and the recipe graph should hang on it.
  - Couplings: stabilization ⟷ suppression (bigger stabilizers provoke
    bigger mobs), stabilization ⟷ continuous simulation, stabilization ⟷
    perception (the dream leash), transport ⟷ dimensional access (a
    compressed corridor is a transport tier).
  - **Continuous simulation** is bought with Observers: crafted in limited
    numbers at a diegetic cost, counting as presence (mobs included). Crop
    and tree growth is closed-form everywhere and ungated, so ticking buys
    only *stepped* production: actuators, item transfers, mob farms, sealed
    machines.
  - **Creation is the differentiator:** authoring vocabulary, logic, souls,
    pets (a mount is a pet bound more tightly), dimension authoring, and
    reality manipulation as a meta-axis (stabilize, seal, reality-bomb, buy
    continuous simulation).
  - **Genuine holes:** a health and body-state model, combat (though
    provocation assumes you can fight back), and recipe knowledge: gating by
    knowing versus having (`progression/knowledge-model`). Character growth
    is the thinnest axis. Structural integrity was cut.
- **The loop is deliberately deferred** (`loop/deferred`): the bet is that the
  engine is loop-generative (decay → stabilize is the skeleton; diegetic
  costs are legible; machines, souls and bundles form a creative loop), though
  not loop-neutral: the genre, investment-and-decay survival with authorship,
  is set. The loop emerges from a dependency graph plus pressures
  (`loop/dependency-graph`, deferred). Loop knobs hide in engine questions:
  the decay curve, the spawning model, the authoring vocabulary.
- **Opt-in challenges** (`loop/opt-in-challenges`): player-chosen,
  game-enforced settings per world (pacifist, vegetarian, no extradimensional
  storage, hardcore); recipes need no-kill paths.
- **Speedrunning** (`loop/speedrunning`, draft): challenges double as
  categories; a built-in timer with world time and real time and splits on
  authoritative objectives; the fastest movement is running forward, looking
  ahead, without jumping; skill from routing and knowledge, not luck; pinned
  SIMD level and generator version for set-seed races; verification by
  video; no daily or weekly seeds. Head-to-head can be two identical worlds
  on one server.
- **Mobility** (`design/mobility.md`, a brainstorm, nothing decided): travel
  is always diegetic, never a menu warp. Ideas: gliders and balloons, death
  as travel, line-of-sight teleports, railways, cable cars, zip lines,
  mycelium networks, ley lines, Enigma's public transit, Aether and glyph
  portals, chalk and bell recall, return-to-base items. Personal transport is
  expected to run walk → mount or vehicle → flight → portals and fixed links.

## 12. Open questions and gaps (`design/open-questions.md`)

The tuning that will make or break the game is mostly open:
- **Pacing:** `persist/decay-curve` (rate, granularity, "meaningfully
  modified"), `persist/pause-semantics` (consensus quorum), what decays
  (entities, items, terrain, fluids).
- **Threat:** `mobs/spawning-model`, `mobs/suppression-systems`, night's
  aggression curve, which mobs exist.
- **Survival:** `pressure/survival-tuning`, `pressure/hearth-mechanics` (fuels,
  radii, burn times; must stay a day-1 affordance), `pressure/light-economy`,
  enclosure rules.
- **Progression:** `progression/health-model`, `progression/knowledge-model`,
  the Observer's cost curve, the recipe graph.
- **World:** `magic/unification`, whether the playable world is bounded more
  tightly than ±10⁹, portal models and whether portals can be seen through,
  Enigma traversability, per-face door rules.
- **Creatures:** drive vocabularies, alert ladders, 3D heuristic pathing,
  what happens to a body when its soul leaves.
- **Content:** the grammar's scope (`data/authoring-vocabulary`), moderation
  and bundle composition, loot chests' pockets.
- **Inventory:** whether ground storage stays; 360 stacks in play.

## 13. Engine essentials for game design

What the engine guarantees or forbids, and why it shapes the game:
- **Authority vs derived** (`core/authority-derived-split`): the
  authoritative world (blocks, entities, the ledger) is conserved; meshes,
  light and caches are rebuildable views. Perception is rendering: players
  get a rich render, mobs low-fidelity percepts; no soul reads ground truth.
- **Soft vs hard simulation** (`core/soft-over-hard`, `sim/exact-core`):
  almost everything (growth, fluids, decay, light, markers) is soft:
  published state, self-repairing, cheap, not exact. Only **scarce** things
  are hard: items, mobs, pets, vehicles and valuable blocks once minted, each
  with an id and a ledger row, so a crash can roll them back but never
  duplicate or lose them. Plentiful content (terrain, ordinary blocks) may be
  lost or duplicated by a bug, which is accepted. Every soft-to-hard
  crossing is a declared **mint** (harvest; ore at reveal) or **sink**
  (consumption, decay).
- **A block is exactly its state** (`sim/block-metadata`): no per-block
  metadata; timing and variety are closed forms of the state, coordinates and
  world time. Rare rich content (a book's text) is a world-level record.
- **Closed forms first:** growth, decay, burn-down, needs, despawns and random
  ticks are evaluated from world time when someone looks; there is no
  catch-up on load and no background sweep.
- **Locality:** chunks simulate independently; effects reach at most one chunk
  per tick (`sim/speed-of-information`). Only players and Observers decide
  what runs (`sim/residency-levels`); unwatched places are frozen or unloaded,
  so effects can't cascade loads.
- **Determinism:** worldgen is reproducible from the seed (exactly on the same
  machine, binary and SIMD level); soft simulation is not deterministic. Seed
  keys are released only near the player, so clients can't map the world.
- **Client-server always** (`net/client-server-boundary`): one authoritative
  simulation; even single-player runs as client and server. Live play is tens
  to hundreds of players; global scale is content distribution
  (content-addressed bundles), not simulation (`net/scale-premise`).
- **Saves** store only what differs from generation, per chunk; scarce
  instances live in a versioned table; a crash rolls back to the last save,
  never duplicates (`data/entity-ledger`).
- **Rendering** is presentation only: deferred lighting with many small
  dynamic lights, real 16×16 block textures, fog-like haze to the 25-mile view
  limit; nothing in gameplay reads it.

## 14. Status and where to look

- **Built (as of 2026-12-20):** a v0.1 harness with hands, hotbars, tools
  (pick, sledge, shovel, wrench), preview, orientation ghosts, containers and
  an inventory stub; and the v0.2 terrain engine (level of detail to the
  horizon, haze, a toy generator on a worldwide noise field). No mobs,
  survival, decay, peoples, dimensions or real worldgen yet. The engine is at
  v0.2.19 (arc 2 closed: smooth motion through terrain, a moving sun).
- **Next arcs:** the work scheduler and concurrency (v0.2.2x–3x), chunks as
  simulation objects with edits and the first soft simulation (a regrowing
  reed, cross-chunk growth; v0.2.4x–5x), real worldgen with fields and
  features (v0.3), hard simulation with the ledger and real inventory (v0.4).
- **Where to read more:** `DESIGN.md` (index of every entry),
  `TENETS.md`, `GLOSSARY.md`; the game docs are `design/persist.md`,
  `mobs.md`, `light.md`, `dimensions.md`, `regions.md`, `geology.md`,
  `worldgen-features.md`, `trees.md`, `fungi.md`, `plants.md`, `peoples.md`,
  `ambiguities.md`, `souls.md`, `input.md`, `tools.md`, `inventory.md`,
  `crafting.md`, `pressures.md`, `first-session.md`, `progression.md`,
  `gameplay-loop.md`, `mobility.md`, `physics.md`, `open-questions.md`. Flora
  rulings live in `design/*/review-notes.md`.
