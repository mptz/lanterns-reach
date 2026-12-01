# Notes on the europe-mediterranean fungus candidates

58 entries (tiers 1: 9, 2: 21, 3: 28) in `europe-mediterranean.yaml`. All the ids
cosmopolitan expects from this region are supplied: `caesars-mushroom`, `chanterelle`,
`jack-o-lantern`, `st-georges-mushroom`, plus porcini, both deadly webcaps, the Tuber
truffles, orchil, devil's bolete, man on horseback, ash dieback and basket stinkhorn.

## Additions to cosmopolitan entries
- `fly-agaric`: Siberian shamanic use (Koryak, Chukchi, Khanty), including drinking the urine of those who had eaten it; reindeer seek it out.
- `death-cap`: Emperor Charles VI's death in 1740 after a dish of mushrooms is the usual example (Voltaire: the dish "changed the destiny of Europe"). Claudius's death (AD 54) is traditionally a poisoned dish of `caesars-mushroom`.
- `yellowfoot`: lookalike of `deadly-webcap` (the classic Scandinavian confusion); add it to its lookalikes.
- `false-chanterelle`, `oyster-mushroom`, `chicken-of-the-woods`: add `jack-o-lantern` to lookalikes (the last two point back to it from here).
- `saffron-milkcap`: rovelló/níscalo, the centre of Catalan and Spanish autumn foraging; the Mediterranean bloody milkcap (Lactarius sanguifluus) belongs in its stands_for; ryzhik in Russia, salted raw.
- `birch-bolete` (podberezovik), `slippery-jack` (maslyata), `woolly-milkcap` (volnushka, salted after soaking), `honey-fungus` (opyonki): the Russian picking names. Honey fungus also has the Swiss National Park (Ofenpass) individual, about 35 ha.
- `tinder-fungus`: amadou hats and bags are still made in Corund (Korond), Romania; Ötzi carried it.
- `morel`: Turkey is a leading exporter of wild morels. `false-morel`: sold in Finland with mandatory preparation warnings.
- `ergot`: St Anthony's fire in medieval Europe; LSD first made from it in Basel (1938); the 1951 Pont-Saint-Esprit poisoning is often blamed on it, but that is disputed.
- `noble-rot`: Tokaji aszú and Sauternes. `blue-cheese-mould`: Roquefort ripened in the Combalou caves. `brettanomyces`: Belgian lambic and gueuze. `bakers-yeast`: sherry's flor is a film of S. cerevisiae strains on wine (a strain, so a note here, not an entry).
- `brown-roll-rim`: the mycologist Julius Schäffer died after eating it in 1944.
- `oakmoss`, `crottle`: Balkan oakmoss harvested for Grasse; crottle dyed Harris tweed.
- `chaga`: Russian folk tea; Solzhenitsyn's *Cancer Ward*.

## Borderline calls and other regions
- **Webcaps split in two:** fool's webcap (oak and beech, south and centre) and deadly webcap (wet conifer woods, north). Habitat is a visible tell, and each has its own famous case.
- **Desert truffles (Terfezia)** claimed for Iberia and North Africa. **middle-east-central-asia** should add the Arabian kama'a lore, or make Tirmania (the pale desert truffle) its own entry. Its drafter may also claim Terfezia, so check for a duplicate.
- **Manna lichen** (Circinaria/Lecanora esculenta), left to **middle-east-central-asia** (Sinai manna, the Central Asian steppes), though it also grows in North Africa and Anatolia.
- **Kefir grains** (North Caucasus) claimed here. Kombucha ("tea fungus", popular in Russia) is probably **east-asia** or cosmopolitan.
- **Agarikon** claimed here (Alps, Siberia, Moroccan cedar). **north-america** should add the Pacific Northwest lore rather than duplicate it.
- **Grape downy mildew** and **plane canker stain** are American organisms whose story is European, so they are claimed here. White pine blister rust (Eurasian, devastating in America) goes to **north-america**.
- European matsutake (Scandinavia) is lore for **east-asia**'s matsutake. True Ganoderma lucidum is European, and reishi is G. lingzhi; east-asia's `reishi` should note this.
- Phytophthora cinnamomi also drives "la seca", the decline of Iberian holm and cork oak: lore for **oceania**'s entry. P. ramorum killing Japanese larch in Britain since 2009: lore for **north-america**'s sudden oak death.

## Cross-region references (ids this file points to)
- `chinese-truffle` (Tuber indicum, **east-asia**): lookalike of `black-truffle` (market fraud; harmless).
- `devils-fingers` (Clathrus archeri, **oceania**): in `basket-stinkhorn`'s distinct_from.
- Omphalotus illudens: north-america decides; `jack-o-lantern` here is O. olearius only.
- Paralepistopsis acromelalga (Japan) is east-asia's, if wanted; it is the sister of `poison-funnel`.

## Spec ambiguities
- **Consortia:** kefir grains are yeasts and bacteria together, so there is no single scientific name. I used a descriptive label with the members in stands_for. The spec could say how to record consortia (kombucha has the same problem).
- **Market fraud as a lookalike:** the Chinese truffle and the bianchetto are harmless doubles that matter for money, not safety. The `danger` scale (none to deadly) handles them, but the spec's lookalike wording is about poison.
- **Kinds for pathogens:** `parasite` vs `mould` is a judgement call. I used `parasite` where the host's damage is what a player sees (ash dieback, plane canker, cypress canker) and `mould` where the fungus itself shows (rust horns, downy mildew, sooty bark spores). Hair ice fungus is `crust`, though what a player sees is the ice.
- Region edge: the North Caucasus (kefir) sits between this region and middle-east-central-asia.

## Discoveries worth flagging
- **Hair ice:** a crust fungus in rotting branches extrudes silky ice "hair" on humid frosty nights. Wegener (of continental drift) guessed a fungus in 1918, and it was proved in 2015.
- **Plane canker** reached Marseille with Allied troops in 1945 (Operation Dragoon) and is now felling the 42,000 planes of the Canal du Midi.
- **Violet crown cup** hoards arsenic: 7 g/kg dry weight, the highest of any mushroom.
- **The stone fungus:** Italians watered buried "mushroom stones" (sclerotia) in cellars to raise mushroom crops, an early form of cultivation.
- **The Rucellai** of Florence took their name from orchil (oricello), and urine-steeped lichen is the source of litmus.
- **Man on horseback** was a market edible until 1992–2000 deaths from muscle breakdown, after several meals in a row. That is a cumulative poison, which suits game design.
- **Poison funnel:** weeks to years of burning hands and feet, a non-lethal "curse".
- **Chernobyl's black mould** grows on the ruined reactor walls, and a layer of it was flown on the ISS as shielding.
- **Jack-o'-lantern** glows on olive roots, an obvious night marker in Mediterranean groves.
