# Lantern's Reach — game brief

> Derived summary, written from commit `7712626` (2026-12-20). Not
> authoritative: the source docs win on any conflict. Slugs (`group/slug`)
> resolve to headings in `TENETS.md` or `design/*.md`.

## What it is

A 3D voxel survival sandbox in the line of Minecraft and Dwarf Fortress:
full 3D voxels of about a foot (`world/voxel-scale`), cubic 64³ chunks with
no height limit, a vast naturalistic world, and a self-directed loop with no
quest line. It is **low fantasy** (`core/low-fantasy`): ordinary people,
deadly and arbitrary threats, no destined hero; the test is "does this make
the world revolve around the player?" The engine is called **Beacon**; the
game and project are **Lantern's Reach**.

## The central idea: reality resists you

- **Unstabilized world decays** back toward what generation would produce
  (`persist/diegetic-persistence`). Briefly visited places are never saved;
  changes the player leaves behind fade over months of world time, in a
  speckled, stable order, until the place is pristine again and its save is
  deleted. Save size tracks investment, not distance travelled.
- **Stabilizing reality** holds a place against decay. It is a spatial field
  emitted by sources (campfires briefly, then the **lantern**, indefinitely
  once a safe range is cleared), maintained and progression-gated, and it
  percolates outward slowly.
- **Hostile mobs spawn in "unreality"**, where the field is weak
  (`mobs/spawning`), not where it is dark: light is presentation only and has
  no gameplay role (`light/visibility-only`). The field's potency sets the
  tier of mob at a stabilizer's frontier, an **immune response**: a potent
  late-game base provokes late-game mobs, so difficulty scales with the
  player's own investment. Decay and mobs are one antagonist, the world
  pushing back against stabilization.
- **Mobs threaten the present player only:** nothing spawns or attacks where
  no player or Observer keeps the world simulated.
- The game is named for this: the lantern is the first permanent foothold,
  and its reach is what the player holds.

## The world

- **Dimensions** (`dimensions/pilot-set`): **Terra** (matter: an Earth-like
  surface to rove and vast vertical caves to descend; terra incognita maps
  instead of coordinates), the **Aether** (medium: a sky over a bottomless
  ocean with floating islands, the hub for travel between dimensions, and
  where container interiors physically live as pockets), and **Enigma**
  (mystery: an endless cliff over an endgame delve, an archive whose core
  mystery stays unsolved). Distances between dimensions warp locally
  (`worldgen/dimension-warp`), so routes alternate dimensions.
- **No official biomes:** features respond to combinations of noise fields
  (`worldgen/field-driven-features`). Slow **regional fields** set a place's
  character and dangers: `weirdness`, `alignment` (monsters), `savagery`
  (wildlife), `yield`, `liminality`, `habitation`, `antiquity`
  (`worldgen/regional-fields`). **Provinces** about 100 miles apart carry one
  of ~23 authored types with a temperament (Idyllic to Dreadful) and a
  settlement mood (`worldgen/provinces`). **Poles** set latitude and
  temperature; compasses read field gradients (`worldgen/poles`,
  `tools/compasses`).
- **Real geology** (`design/geology.md`): no generic "stone"; every rock is a
  specific rock (~25), ~30 minerals, ~10 readable soils; ore is minted on
  reveal and renews over 6+ months; early minerals like quartz are
  ubiquitous, so there's no spawn guarantee rule.
- **Real flora** as reference catalogues for game design: ~1,250 trees, ~425
  fungi and lichens, 951 plants (`design/trees/`, `fungi/`, `plants/`), chosen
  for culture, folklore, products and distinctness; foraging has stakes,
  with deadly species linked to their edible lookalikes and the visible tell.
- **Peoples** (draft, `design/peoples.md`): sapient animal peoples in tribes
  and camps (no villages or cities), with their own values and lanterns; a
  third threat shaped by reputation, which travels by news over distance and
  time; barter, nothing gated. Whether they built Terra's ruins is
  deliberately never answered (`ambiguity/ruin-builders`).

## Playing

- **First session** (`design/first-session.md`): a timeline, not a sitting,
  capped at ~15 crafted items: cordage, knapped knife, digging tool, antler
  pick, fire starter, campfire, torch, snare, first pouch, hearthstone,
  resonant quartz, then the **lantern**, the natural stopping point. No
  weapon is needed (a pacifist path exists); food isn't a gate.
- **Pressures** (`design/pressures.md`): heat, cold, food, drink and shelter,
  realistic in kind but forgiving in magnitude (`core/realistic-in-kind`);
  night is a pressure spike, not a light gate; early light is consumable.
- **Tools** are few and versatile (pick, sledge, shovel, knife, axe, wrench),
  differing by trade-off on a material class (`tools/few-and-versatile`).
  Breaking takes swings and time. **Preview mode** shows a tool's next edit
  exactly, from the same function that commits it.
- **Controls:** each mouse button is a hand with its own hotbar; E interacts;
  C and V climb and descend (`design/input.md`).
- **Inventory:** magical pouches whose contents weigh nothing; body slots
  encumber on a soft curve; stacks up to 360 (`design/inventory.md`).
- **Crafting** takes material classes, not specific items; some recipes are
  randomized per world and must be found, typically in Enigma
  (`crafting/per-world-recipes`).
- **Sleep and dreaming:** sleep is a need (no night skip); dreaming is a
  spectator mode where the player plans builds, Dwarf Fortress style
  (`sim/dreaming-designation`).
- **Logic machines** are built in the world; sealing one compiles it and sets
  its clock (`sim/logic-machines`).
- The loop itself is **deliberately deferred** (`loop/deferred`); the engine
  is meant to generate loops. Opt-in, game-enforced challenges such as a
  pacifist run (`loop/opt-in-challenges`), and speedrunning support.

## Principles that shape every decision (`TENETS.md`)

- **Engagement ethics:** the pull to keep playing must stay proportional to
  satisfaction (`ethics/wanting-coupled-to-liking`); no slot-machine rewards,
  no appointment or time-gate mechanics, no FOMO, no friction sold away, a
  clean stop. **Decay rewards presence and never punishes absence**: a
  single-player world is pausable, multiplayer has a consensus pause
  (`persist/presence-not-absence`).
- **No meta** (`core/no-meta`): a clearly optimal choice is a defect.
- **Earned vastness** (`core/earned-vastness`): size must buy perceptible
  complexity; "same rules, bigger number" is padding.
- **Soft thresholds** (`core/soft-thresholds`): sigmoids, not hard cutoffs.
- **Diegetic authoring and cost** (`core/diegetic-authoring`,
  `core/diegetic-cost`): content is authored in the world, and expensive
  engine operations appear as actions in the world (an Observer keeping a
  place simulated has a cost; portals power up while the far side
  generates).

## Engine essentials for game designers

- **Authority vs derived** (`core/authority-derived-split`): the
  authoritative world is conserved; meshes, light and caches are rebuildable
  views. Lighting can be fancy because it decides nothing.
- **Soft vs hard simulation** (`core/soft-over-hard`): most of the world is
  soft (published state, self-repairing, cheap); only scarce things (items,
  mobs, valuable blocks, the ledger) are exact and can never be duplicated
  or lost. A block is exactly its state, with no per-block metadata.
- **Closed forms first** (`core/closed-form-first`): growth, decay, torches
  and random events are functions of world time, evaluated when someone
  looks, so nothing needs a background sweep and an unwatched place costs
  nothing. Effects spread at most one chunk per tick.
- **Level of detail:** distant terrain is coarse and refines on approach;
  the view reaches about 2¹⁷ ft (~25 miles).
- **Client-server always**, even in single-player; live play is tens to
  hundreds of players, not planet scale (`net/scale-premise`).

## Status (2026-12-20)

The engine is at v0.2.19 (arc 2, terrain level of detail and motion, closed); there is no
gameplay simulation yet beyond a v0.1 harness with hands, hotbars, tools and
preview. Worldgen proper is v0.3, hard simulation (ledger, real inventory)
v0.4. Most game-design entries are decided direction; those tagged
`(draft)`, `(proposal)` or `(deferred)` may change.
