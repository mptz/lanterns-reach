# flora/fungi (draft) — A catalogue of real fungi and lichens, for foraging with real stakes

The world has several hundred kinds of fungus, drawn from real
mushrooms, brackets, truffles, moulds, yeasts and lichens, with the
slime moulds as honorary members. As with `flora/trees`, the aim is
**abundance as set dressing**, but fungi add something trees do not:
**foraging with real stakes**. A choice edible may have a deadly
lookalike, and many are worth something only in season and in the right
woods. Which fungi are present, and what each one is like, is recorded
here. Candidate lists live in `design/fungi/regions/`, one file per
region. Full records live in `design/fungi/catalog/`, one file per slice
of a region.

## Selection criteria
A fungus is included if it meets at least one of these:
- **well known**, within its own region, not only worldwide;
- **in folklore or myth** (fairy rings, toadstools, the fly agaric's
  reindeer and shamans);
- **culturally significant**, in any culture: regional foraging
  traditions (Slavic and Baltic mushroom hunting, Japanese matsutake),
  national or emblematic fungi, and ceremonial use;
- **striking or unusual:** colour, shape, size, smell, bruising, ink,
  bioluminescence, or behaviour (stinkhorns, earthstars, cordyceps, the
  giant honey-fungus individuals);
- **edible:** choice, foraged, cultivated or market fungi, including
  those that are edible only after preparation;
- **poisonous:** deadly, dangerous or notorious, with what the toxin
  does;
- **psychoactive;**
- **medicinal**, traditional or modern (reishi, penicillin, ergot's
  alkaloids);
- **product:** anything other than ordinary food: tinder and amadou,
  dyes, fermentation (yeasts, koji, the moulds of blue cheese), perfume
  (oakmoss), litmus, paper, felt and leather. Every fungus that has one
  records it, whatever else it was included for, since products feed
  `crafting/material-classes`;
- **ecological weight:** pathogens and partners that shape what the
  world looks like (chestnut blight, Dutch elm disease, honey fungus,
  the mycorrhizal partners of the major forest trees, reindeer lichen
  as winter grazing);
- **lookalike:** a fungus that is notable mainly because it is mistaken
  for one included for another reason (false morel, false chanterelle,
  the deadly webcaps). Each pair names the other in `lookalikes`.
  Harmless doubles count too, at `danger: none`, when the confusion
  matters in trade (Chinese truffle sold as Périgord);
- **prehistoric:** documented fossil fungi and lichens, and organisms
  that filled a fungal niche. Only a few entries. *Prototaxites* has an
  entry in the tree catalogue and is cross-referenced here, not
  duplicated.

**Grouping (what counts as one entry).** The unit is a fungus a player
can tell apart in the world: by form, colour, habitat, smell or what it
does when cut. Edibility does not count for this, since a forager can't
see it. Near relatives that look alike *and* are used alike share one
entry, which notes the relatives it stands for (most chanterelles of a
region, most puffballs). Relatives that look alike but differ in
edibility or toxicity are kept as **separate entries** linked as
lookalikes, because that is the game: the death cap and the
paddy-straw mushroom, the morel and the false morel. Molecular
splits that no forager can see (the dozen "porcini", the honey
fungus complex) are collapsed into one entry. A separate range alone
does not make a separate entry: relatives that look alike and fruit in
the same season share one entry even when their ranges do not overlap
(the eastern jack-o'-lantern is part of `jack-o-lantern`, its poisoning
lore with it). A different host tree alone does not either: the entry's
`hosts` lists every host, so worldgen still places each one (the
*Cyttaria* of the southern beeches are one entry, `darwins-fungus`).

**Mixed cultures and groups.** A community of several organisms that is
used, sold or seen as one thing is one entry, `rank: group`: starter
cultures (qu, ragi, kefir grains, kombucha), market products of several
species (djon djon), crusts of several lichens. `scientific` holds the
main organism, or a descriptive label when there is none, and
`stands_for` lists the members.

**Kinds.** `kind` records the visible form a player recognises, never a
taxonomic rank: `agaric` (cap and gills), `bolete` (cap and pores),
`bracket` (shelf, crust or conk on wood), `tooth`, `coral`, `club`
(upright clubs and fingers: earth tongues, dead man's fingers), `chanterelle`
(false gills or ridges), `puffball` (with earthstars, earthballs and
bird's nests), `stinkhorn`, `jelly`, `cup` (cup fungi and morels),
`truffle` (underground fruiting), `crust`, `mould` (with mildews, rusts
and smuts visible on hosts), `yeast` (known by its products),
`parasite` (fungi visible mainly in what they infect: cordyceps,
ergot, huitlacoche), `lichen` (with the growth form in `form.habit`:
crustose, foliose, fruticose), `slime-mould`, `microfossil` (fossil
fungi known only under the microscope: hyphae, spores). Where fungi are
seen through a host, `mould` is for the fungus itself showing (spots,
pustules, coatings, mildew) and `parasite` for the host's damage
showing (brooms, galls, wilts, cankers, mummified insects). `kind` is
`null` when the visible form cannot be confirmed.

**What counts as a fungus** is cast broadly: true fungi, lichens (a
fungus with its partners) and slime moulds, which are not fungi but
have always been grouped with them by foragers and in folklore, and
water moulds (oomycetes) such as potato blight and sudden oak death,
which act like fungi in the world.
Microscopic fungi are included only for a product or an effect visible
in the world (bread and beer yeast, penicillium, the blight that bares
a hillside).

**Cultivars and strains.** One organism is one entry: strains,
cultivated forms and market names are collapsed into it (its names list
them). A cultivated form gets its own entry only when it is visibly
different (enoki grown pale and long in the dark is a note on the wild
velvet shank, not an entry). Notable individuals (the Oregon honey
fungus covering about 9 km²) are lore on their species' entry.

**Strata (for worldgen).** Fungi use the strata of `flora/trees`
(`emergent`, `canopy`, `understory`, `shrub`, `herbaceous`, `floor`,
`open`), defined the same way by position relative to the local
vegetation, plus one of their own, `underground`, for caves, mines,
cellars and other subterranean spaces (the bat hibernacula of
white-nose syndrome, the cellar mould of wine cellars). Most fungi are
on the `floor`. Fungi that grow on trees record the stratum where they
appear (a canopy epiphyte lichen, a bracket at head height on a trunk).
`habitat.substrate` records what they grow on, and `habitat.hosts` the
plants they depend on. Hosts are tree catalogue ids where one exists,
so worldgen can place a fungus from the trees already chosen.

**Season.** Fungi fruit in seasons. `season.fruiting` records the
months, given for the Northern Hemisphere or flagged as Southern
Hemisphere, or the wet or dry season in the tropics, and `persistent`
those visible all year (brackets, lichens). This feeds
`world/seasons` (`design/world.md`).

**Tiers, for culling.** As for trees: 1, core (iconic, or strong on
several criteria); 2, good (clearly meets one criterion and is
distinct); 3, marginal. The target is 400–600 entries in all. An
entry still at `kind: null` once its full record is written (no
description of its visible form could be found) is a candidate for
cutting unless it is notable for other reasons.

## Regions
These are the nine tree regions plus one more, **cosmopolitan**, for
fungi found across most of the temperate zones of the world (fly
agaric, oyster mushroom, turkey tail, common puffball, shaggy ink cap)
or spread worldwide by people (button mushroom, baker's yeast). They
have no single regional home. Cosmopolitan is drafted first, so every
regional list can see it and add regional lore to its entries instead
of duplicating them. Fungi found across the tropics of several
continents (pantropical) go to the tropical region where they matter most
culturally, and the other tropical regions add lore to that entry, as
the tree catalogue did with kapok. A pathogen or crop fungus now found
worldwide goes to the region it came from, where its lore is (apple scab
to Central Asia). When its origin and its story are in different
regions, the story wins: it goes where its lore is concentrated (potato
blight to Europe for the Irish famine, chestnut blight to North
America), and to cosmopolitan when the lore spans several regions
(coffee rust, Panama disease).
Prehistoric fungi have their own
`prehistoric.yaml`, as trees do.

## Record schema
One YAML record per entry, in `design/fungi/catalog/`. Units are SI,
except cap, height and spore sizes, which are given in cm and µm as
field guides do. Unknown values are `null` and never guessed.

```yaml
- id: chanterelle                 # kebab-case, stable; must not collide with tree ids
  names: [chanterelle, golden chanterelle, girolle, pfifferling]
  scientific: Cantharellus cibarius
  rank: group                     # species | genus | group
  stands_for: [Cantharellus pallens, Cantharellus amethysteus]
  distinct_from: []               # separate entries a player could confuse it with that aren't lookalikes, and why
  lookalikes:                     # confusions that matter; the same danger on both sides of a pair
    - id: false-chanterelle
      danger: mild                # none | mild | serious | deadly: the harm of the confusion, i.e. of eating the worse of the two
      tell: true gills, forked; orange to the stem base; no apricot smell
    - id: jack-o-lantern
      danger: serious
      tell: grows in clusters on wood; true gills; glows faintly
  tier: 1
  status: extant                  # extant | extinct-in-wild | extinct (fossils too), as in flora/trees
  inclusion: [well-known, edible, cultural]
  kind: chanterelle               # see Kinds
  habitat:
    range: Europe, northern Asia and North America (the American goldens, split by DNA, included)
    ecosystem: temperate and boreal forest
    climate:                      # bands as in flora/trees
      temperature: [cold, cool-temperate, warm-temperate]
      moisture: [subhumid, humid]
      note: null
    elevation_m: [0, 2000]
    trophic: mycorrhizal          # mycorrhizal | saprotrophic | parasitic | lichenized | endophyte | mixed
    substrate: soil, often among moss; acid to neutral
    hosts: [scots-pine, norway-spruce, european-beech, birch, english-oak]   # tree ids; a genus ("oaks") as the catalogue's ids for it within the range, the source's wording in substrate; non-trees as short strings
    niche: mossy conifer and beech woods
    strata: [floor]               # emergent | canopy | understory | shrub | herbaceous | floor | open | underground (caves, mines, cellars)
    period: null                  # extinct prehistoric entries: {name: Devonian, age_ma: [359, 419]}; optional on a living genus tagged prehistoric (its fossil record)
  season:
    fruiting: [6, 7, 8, 9, 10]    # months; hemisphere in note; [] when unknown or not applicable, the reason in note
    persistent: false
    note: northern hemisphere; flushes after summer rain
  form:
    habit: solitary to scattered, sometimes in troops
    cap_cm: [3, 10]               # the main body: cap, ball, bracket or truffle; [low, high], or one number meaning 'up to'
    height_cm: [3, 8]
    colour: egg-yolk to apricot yellow
    underside: blunt, forking false gills running down the stem
    flesh: firm, pale yellow, fibrous like string cheese
    bruising: null
    smell: apricot
    spore_print: pale cream to pinkish
    bioluminescent: false
    lifespan: fruiting body lasts weeks; slow to rot and rarely maggoty
    notable: null                 # fairy rings, ink, latex, record sizes
  edibility:
    rating: choice                # choice | edible | edible-with-care | inedible | poisonous | deadly | psychoactive | unknown;
                                  # edible-with-care: safe only with the right preparation or dose, or known to upset some people
    preparation: cook; dries poorly, keeps in fat
    toxins: []
    effects: null                 # symptoms, onset, outcome, for poisonous or psychoactive; also harm by contact or inhalation
                                  # (valley fever, histoplasma, sooty bark disease), while the rating is for eating
    cultivated: false             # or the method: logs, straw, compost, in symbiosis with seedlings
    market: major wild-harvest market species in Europe
  products:
    food: [eaten fresh, pickled, in butter]
    medicinal: []
    psychoactive: []
    dyes: []
    fermentation: []
    material: []                  # tinder, amadou, felt, paper, leather, packaging
    other: []
  lore:
    folklore: []
    cultures: [Central and Eastern European mushroom picking]
    symbolism: []
    notable_individuals: []
  game_fit:                       # proposals only; never research claims
    fields: {}
    dimensions: []
    hooks: []
  sources:
    - "https://…"
```

## Game-fit notes (proposals)
Speculative, and kept clearly apart from the research, as in
`flora/trees`: how a fungus might sit on the worldgen fields
(`alignment`, `liminality`, `weirdness`, `savagery`,
`design/regions.md`), which dimensions it suits, and hooks for crafting,
potions and progression (`crafting/material-classes`). Each note gives
its reason, taken from the fungus's real properties or lore. For
example: fly agaric is a fairy-ring toadstool and a shamanic
intoxicant, so it suits high `liminality`; ghost fungus glows, so it
suits `weirdness` and caverns.

## Open
- How identification works in play: whether lookalikes are told apart
  by visible tells, knowledge, or both, and what eating the wrong one
  does.
- How fungi map to blocks, to floor decoration and to the mycelium
  spread in `sim.md`, and whether giant mushroom features
  (`design/world.md`) take their looks from catalogue entries.
- How tree hosts and pathogens interact with tree generation and decay
  (a stand killed by blight, a bracket that marks a hollow tree).
- How many fungi a single place shows: abundance overall, but a
  believable handful per wood and season.
