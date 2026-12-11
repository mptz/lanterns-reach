# flora/plants (draft) — A catalogue of real shrubs, grasses, herbs and ferns, the ground the trees stand in

The world has a great many kinds of plant below the trees, drawn from
real shrubs, grasses and sedges, forbs (flowering herbs) and ferns, with
a few mosses as honorary members. As
with `flora/trees` and `flora/fungi`, the aim is **abundance as set
dressing**: with this many herbs, berries and fibres, no player feels
obliged to gather them all. Plants add two things of their own. They
make up most of what a landscape *is* (a prairie, a heath, a reed bed, an
alpine meadow), so their **ecological weight** decides how a region
looks. And, as with fungi, **foraging has real stakes**: wild carrot has
hemlock, wild garlic has lily of the valley, and many herbs are a
medicine at one dose and a poison at another. Which plants are present,
and what each is like, is recorded here. Candidate lists live in
`design/plants/regions/`, one file per region. Full records live in
`design/plants/catalog/`, one file per slice of a region.

## Selection criteria
A plant is included if it meets at least one of these:
- **well known**, within its own region, not only worldwide;
- **in folklore or myth** (mandrake, mistletoe, the shamrock, St John's
  wort on Midsummer Eve, fern seed that makes one invisible);
- **culturally significant**, in any culture: national, state and
  provincial flowers, sacred and ceremonial plants (lotus, tulsi,
  sweetgrass, sage), and plants central to a people's crafts, foods or
  livelihood, not only those known worldwide;
- **striking or unusual:** colour, form, size, smell, movement or
  behaviour (titan arum, sensitive plant, Venus flytrap, welwitschia,
  resurrection plants, the giant lobelias and silverswords);
- **conspicuous flowers;**
- **edible:** crops, foraged greens, roots, berries, seeds and herbs,
  including those that are edible only after preparation (cassava,
  bracken fiddleheads, famine foods such as nardoo);
- **poisonous:** deadly, dangerous or notorious, with what the toxin
  does, and plants harmful by touch (poison ivy, giant hogweed,
  stinging nettle, gympie-gympie);
- **psychoactive;**
- **medicinal**, traditional or modern (foxglove's digitalis, opium
  poppy, sweet wormwood's artemisinin);
- **product:** anything other than ordinary food: fibre and cordage,
  thatch, basketry and matting, paper (papyrus), dyes (woad, madder,
  indigo), oils, fragrance, soap, incense, spices and stimulants,
  fodder. Spices and stimulants count although they are eaten. Every
  plant that has one records it, whatever else it was included for,
  since products feed `crafting/material-classes`;
- **ecological weight:** plants that make a landscape or remake one: the
  dominant grasses of prairie, steppe and savanna, heather moorland, reed
  and papyrus swamps, bog sedges and cotton-grasses, spinifex, invasive weeds
  (kudzu, Japanese knotweed, lantana, water hyacinth), and plants that
  feed the herds (the grazing grasses);
- **lookalike:** a plant that is notable mainly because it is mistaken
  for one included for another reason (hemlock water-dropwort for wild
  parsnip, foxglove for comfrey, death camas for wild onion). Each pair
  names the other in `lookalikes`. Harmless doubles count too, at
  `danger: none`, when the confusion matters in trade or lore;
- **prehistoric:** documented fossil plants of non-tree form, and
  organisms that filled a herb-layer niche (*Cooksonia*, *Rhynia*,
  *Aglaophyton*, the seed ferns of the Carboniferous floor). Only a few
  entries. Tree-sized fossils (*Lepidodendron*, *Calamites*,
  *Archaeopteris*) are in the tree catalogue and cross-referenced here,
  not duplicated.

**Grouping (what counts as one entry).** The unit is a plant a player
can tell apart in the world: by form, leaf, flower, fruit, smell or
habitat. Edibility does not count for this, since a forager can't see
it. Near relatives that look alike *and* are used alike share one
entry, which notes the relatives it stands for (most brambles of a
region, most cotton-grasses). Relatives that look alike
but differ in edibility or toxicity are kept as **separate entries**
linked as lookalikes, because that is the game: wild carrot and
poison hemlock, wild garlic and lily of the valley. Splits that no
forager can see (the hundreds of microspecies of bramble, dandelion and
hawkweed) are collapsed into one entry. A separate range alone does not
make a separate entry, and neither does a different host (a mistletoe's
`hosts` lists every host tree).

**Big families by look.** Where species far outnumber what a player can
tell apart (sedges, wild grasses, orchids, the yellow daisies, legume
herbs, Cape heaths, Australian sclerophyll shrubs, the tropical forest
understory, succulents, rhododendrons, ferns), entries are by visible
type: one for a tufted woodland sedge, one for an epiphytic orchid, one
for a shuttlecock fern, each `rank: group` with its main members in
`stands_for`. A species gets its own entry only for lore, use or danger
of its own (vanilla, ragwort, peyote, bracken). Foraging families with
deadly lookalikes (the umbellifers, the onions and their poisonous
doubles) are not cut this way, since their pairs are the game. What
matters is that a single place shows a believable handful, not how many
the catalogue holds.

**What counts as a plant here** is every land or freshwater vascular
plant that is not in the tree catalogue: shrubs and subshrubs, woody
and herbaceous climbers, grasses, sedges and rushes, forbs (all other
herbaceous flowering plants, including bulbs, succulents, epiphytes,
aquatics, parasites and carnivorous plants), and ferns with their allies
(clubmosses, horsetails, quillworts). Mosses and liverworts, which are
not vascular, are honorary members, as slime moulds are in
`flora/fungi`: only a few entries, for what they make or mean (sphagnum
and peat, the carpet and cushion mosses of a wet wood). Seagrasses and
seaweeds stay out. **The tree catalogue wins** at the
boundary: anything it already holds (hazel, elder, blackthorn, common
juniper, the bamboos, banana, coffee, tea, wisteria, saguaro, the tree
ferns) stays there and is cross-referenced here, not duplicated, as
fungi did with *Prototaxites*. A shrub that sometimes grows into a small
tree and is not in the tree catalogue comes here, and so do the small
bamboos that stay below head height (sasa ground cover, rivercane), which
fail the tree test of being much taller than a person. Ids must not collide
with tree or fungus ids.

**Groups.** `group` records which of the five families of form a plant
belongs to, as a player sees it, never a taxonomic rank:
- **shrub:** woody, usually several stems from the base, below tree
  size; includes subshrubs (heathers, thyme, lavender) and woody
  climbers (grape, ivy, clematis, rattan);
- **graminoid:** grass-like: grasses, sedges, rushes, cattails and
  restios, including the cereals;
- **forb:** any other herbaceous flowering plant, including herbaceous
  climbers, bulbs and corms, succulents and small cacti, epiphytes
  (orchids, bromeliads), aquatics, parasites and carnivorous plants;
- **fern:** ferns and fern allies (clubmosses, spikemosses, horsetails,
  quillworts), which spread by spores;
- **moss:** the honorary mosses and liverworts, low and rootless, also
  spread by spores.

`form.habit` carries the finer form (cushion, rosette, climber,
epiphyte, floating, tussock, bulb, succulent).

**Crops, cultivars and regional names.** One organism is one entry:
cultivars, landraces and regional names are collapsed into it (its
names list them). A crop is one entry with its wild ancestor when the
two look alike and share a use; a cultivated form gets its own entry
only when it is visibly different and separately used (cabbage, kale and
kohlrabi are all *Brassica oleracea*, but each looks different and gets
its own entry). Garden ornamentals are included on the same criteria as wild
plants, in their region of origin. Notable individual plants (the
King's lomatia clone of Tasmania, tens of thousands of years old) are lore on their
species' entry.

**Extinct plants.** Plants extinct in historic times, or extinct in the
wild, are included as modern plants in their region with the extinction
noted (`status`); silphium is the obvious one. The prehistoric subcategory is
for the fossil record.

**Strata (for worldgen).** Plants use the strata of `flora/trees`
(`emergent`, `canopy`, `understory`, `shrub`, `herbaceous`, `floor`,
`open`), defined the same way by position relative to the local
vegetation, plus one of their own, `aquatic`, for plants rooted in or
floating on water (water lilies, papyrus, reeds standing in water,
duckweed, water hyacinth); the finer kind (emergent, floating-leaved,
free-floating, submerged) is in `form.habit`. Most plants are in
`shrub` or `herbaceous`. Epiphytes and climbers record the strata where
they appear (an orchid in the canopy, a liana reaching it), and
`habitat.hosts` the plants they grow on or parasitise, as tree ids where
one exists, so worldgen can place them from the trees already chosen.
`shade_tolerance` is as for trees.

**Life cycle and season.** `life_cycle` records annual, biennial or
perennial. `season` records the months of flowering and of fruiting (or
spore release), given for the Northern Hemisphere or flagged as Southern
Hemisphere, or the wet or dry season in the tropics, and `foliage` what
shows the rest of the year (evergreen, deciduous, dies back to the
ground, gone as seed). This feeds `sim/seasons` (`design/world.md`) and
says when a meadow is in flower and a forager can find a root.

**Tiers, for culling.** As for trees: 1, core (iconic, or strong on
several criteria); 2, good (clearly meets one criterion and is
distinct); 3, marginal, which here must meet two criteria or be one
half of a lookalike pair, so the long tail of conspicuous but anonymous
wildflowers falls away. The target is about 1,000 entries in all:
roughly 300 shrubs, 120 graminoids, 520 forbs, 40 ferns and allies, and
8 mosses.

Rough budgets for the big families, within those totals: ferns and
allies ~40; sedges and rushes ~20; wild grasses ~80 (cereals, the
dominant landscape grasses, fodder and fragrant grasses); orchids ~25;
Asteraceae other than crops and herbs ~25; legume herbs ~25; Cape heaths
and fynbos ~15; Australian sclerophyll shrubs ~20; tropical forest
understory ~20; succulents ~25; rhododendrons and heathers ~8; pondweeds
and small aquatics ~15. A family over its budget is merged by look
before entries are cut.

## Regions
These are the nine tree regions plus **cosmopolitan**, as for fungi, for
plants found across most of the temperate zones of the world (bracken,
common reed, broadleaf plantain, stinging nettle) or spread worldwide by
people as weeds and crops with no single regional home. Cosmopolitan is
drafted first, so every regional list can see it and add regional lore
instead of duplicating. Pantropical plants go to the tropical region
where they matter most culturally. A crop or weed now found worldwide
goes to the region it came from, where its lore is (wheat and barley to
Middle East–Central Asia, maize and potato to Central–South America);
when its origin and its story are in different regions, the story wins,
and cosmopolitan takes it when the lore spans several regions.
The catalogue is not a model of real ranges, so culture and lore are the
primary signal whenever cosmopolitan and a region compete: a plant native
on several continents whose lore is mostly one region's goes to that
region (St John's wort, ragwort, poison hemlock and wild carrot to
Europe–Mediterranean), while one with lore everywhere stays cosmopolitan
(dandelion, plantain, nettle; cannabis, opium poppy and cotton among the
crops). An **invasive** plant stays in its home region, since "invasive"
is true only somewhere; it goes to the region it invades only when its
cultural prominence there strongly outweighs its prominence at home.
Either way the other region adds its lore to the entry.
Prehistoric plants have their own `prehistoric.yaml`.

## Record schema
One YAML record per entry, in `design/plants/catalog/`. Units are SI
(height and spread in m, flowers in cm as field guides give them).
Unknown values are `null` and never guessed.

```yaml
- id: wild-garlic                 # kebab-case, stable; must not collide with tree or fungus ids
  names: [wild garlic, ramsons, bear's garlic, Bärlauch]
  scientific: Allium ursinum
  rank: species                   # species | genus | group
  stands_for: []                  # near relatives this entry absorbs
  distinct_from: []               # separate entries a player could confuse it with that aren't lookalikes, and why
  lookalikes:                     # confusions that matter; the same danger on both sides of a pair
    - id: lily-of-the-valley
      danger: deadly              # none | mild | serious | deadly: the harm of eating the worse of the two
      tell: no garlic smell when a leaf is crushed; leaves come in pairs from one sheath
    - id: autumn-crocus
      danger: deadly
      tell: no smell; leaves rise in a tuft from a corm, without stalks
  tier: 1                         # 1 core | 2 good | 3 marginal
  status: extant                  # extant | extinct-in-wild | extinct, with the year in lore
  inclusion: [well-known, edible, lookalike]   # see Selection criteria
  group: forb                     # shrub | graminoid | forb | fern | moss
  life_cycle: perennial           # annual | biennial | perennial
  habitat:
    range: Europe and western Asia
    ecosystem: temperate deciduous woodland
    climate:                      # bands as in flora/trees
      temperature: [cool-temperate, warm-temperate]
      moisture: [subhumid, humid]
      note: null
    elevation_m: [0, 1900]
    substrate: moist, rich, slightly acid to neutral soil
    hosts: []                     # parasites, hemiparasites and epiphytes: tree ids where one exists, else short strings
    niche: shady woods and stream banks, often carpeting the floor before the canopy closes
    strata: [herbaceous]          # emergent | canopy | understory | shrub | herbaceous | floor | open | aquatic
    shade_tolerance: tolerant     # tolerant | intermediate | intolerant
    period: null                  # extinct prehistoric entries: {name: Devonian, age_ma: [359, 419]}
  season:
    flowering: [4, 5, 6]          # months; hemisphere in note; [] when not applicable (ferns) or unknown, reason in note
    fruiting: [6, 7]              # seed, fruit or spore release
    foliage: dies back            # evergreen | deciduous | dies back | annual (gone as seed) | free text
    note: northern hemisphere; leaves picked March to May, before flowering
  form:
    habit: carpeting colonies from bulbs
    height_m: [0.1, 0.5]
    spread_m: null
    leaves: broad, elliptic, bright green, on stalks, from the base
    flowers: white starry umbels
    flower_size_cm: 2
    fruit: three-lobed capsule
    underground: narrow bulb          # roots, rhizome, bulb, corm, tuber, taproot: what spreads it and what a forager digs
    armature: null                    # thorns, prickles, stinging or irritant hairs, sharp edges
    smell: strong garlic, the whole wood smells of it in spring
    notable: null
  edibility:
    rating: choice                # choice | edible | edible-with-care | inedible | poisonous | deadly | psychoactive | unknown;
                                  # edible-with-care: safe only with the right part, preparation or dose, or known to upset some people
    edible_parts: [leaves, flowers, bulbs]
    preparation: raw or cooked; pesto, soup, wild-garlic cheese
    toxins: []
    effects: null                 # symptoms, onset, outcome, for poisonous or psychoactive; also harm by touch or sap (phototoxic burns)
    cultivated: false             # or how: field crop, garden, paddy
    market: foraged and sold in spring markets in central Europe
  products:
    food: [leaves raw and cooked, pesto, flavouring for cheese]
    medicinal: [traditional spring tonic]
    psychoactive: []
    fibre: []                     # cordage, textile, thatch, basketry, matting, paper
    dyes: []
    other: []                     # oils, fragrance, soap, incense, fodder, fuel
  lore:
    folklore: []
    cultures: [the bear's garlic eaten by bears waking from hibernation, in German and Slavic lore]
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
`flora/trees`: how a plant might sit on the worldgen fields
(`alignment`, `liminality`, `weirdness`, `savagery`,
`design/regions.md`), which dimensions it suits, and hooks for crafting,
potions and progression (`crafting/material-classes`). Each note gives
its reason, taken from the plant's real properties or lore. For example:
mandrake screams when pulled and grows under gallows, so it suits high
`liminality`; giant hogweed burns skin in sunlight, so it suits
`savagery`.

## Open
- How identification works in play, shared with `flora/fungi`: tells,
  knowledge, or both, and what eating the wrong one does.
- How plants map to blocks, to ground cover and to decoration, and how
  a field of grass differs from one grass plant.
- How plants spread and regrow in `sim.md`: rhizomes, runners, seed
  banks, invasive weeds outcompeting natives, fire-adapted grasslands.
- How crops relate to farming: whether a crop's wild ancestor and its
  cultivated form are one block with states or two.
- How many plants a single place shows: abundance overall, but a
  believable handful per meadow, heath and season.
