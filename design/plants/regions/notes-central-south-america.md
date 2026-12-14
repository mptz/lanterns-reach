# Notes on the central-south-america plant candidates

**After review** (step 2 and the central pass). Now 122 entries (tiers 1: 28, 2: 58, 3: 36;
shrub 38, graminoid 12, forb 68, fern 4). Superseded below: `peyote` is in this list, not
north-america's (the owner's ruling after step 1), so the peyote statements under the region
lists and the shared desert edge are out of date; `sisal` (with henequen) is split from
`maguey`; `culantro` and `loroco` were added in review. Oceania's `taro` no longer carries the
name tannia, and `coriander` now names `culantro` in `distinct_from`.

118 entries (tiers 1: 27, 2: 56, 3: 35) in `central-south-america.yaml`; groups shrub 38
(32%), graminoid 12 (10%), forb 64 (54%), fern 4, moss 0. The region runs from Mexico
through Central America and the Caribbean to Tierra del Fuego, as in the tree and
fungus catalogues. Its crops are entered by the spec's crop rule: one entry per organism
with its wild ancestor, cultivars in `names` and `stands_for`, and a separate entry only
where a player can see the difference (rocoto from the other chilies, teosinte from maize).

## The tree-catalogue boundary
Checked by name and scientific name against design/trees/regions/*.yaml. These stay in
the tree catalogue: coca, yerba mate, guayusa, cacao, annatto, genipap, brugmansia,
nopal (Opuntia, with the cochineal lore), San Pedro cactus, mandacaru and the other
columnar cacti, Puya raimondii, frailejón, giant yucca, poinsettia, papaya, physic nut
(Jatropha), tamarillo, acerola, guava, feijoa, maqui, boldo, the bamboos (guadua,
colihue) and the palms, yopo and virola (snuffs), cinchona, quassia, manchineel.
Peacock flower (Caesalpinia pulcherrima), jurema (Mimosa tenuiflora) and chaya are
shrubs that sometimes reach small-tree size and are not in the tree catalogue, so they are
here. Toquilla (Carludovica) looks like a palm but is not one and is not in the tree list.

## Lookalike ids expected from other regions
- `taro` (south-southeast-asia, or oceania): pairs with `tannia`. Both are arrow-leaved
  aroids with corms full of oxalate raphides when raw, and tannia is sold as taro or
  "cocoyam" in Africa and the Caribbean.
- Within this list: `maize` and `teosinte`; `chaya` and `mala-mujer`.
- Ids in `distinct_from`, not candidates yet: `indigo` (Indigofera tinctoria, from
  south-southeast-asia), `pot-marigold` (Calendula, from europe-mediterranean),
  `rose-of-jericho` (Anastatica, from middle-east-central-asia). The ids are guesses, so please reconcile them.
- Links to entries already drafted: `fat-hen` (from `quinoa` and `epazote`), `wild-strawberry`,
  `blueberry`, `mint`, `wood-sorrel`, `field-bindweed`, `field-horsetail`, `mosquito-fern`
  (cosmopolitan); `pumpkin`, `maypop`, `spanish-moss`, `pitcher-plant`, `lupine`
  (north-america); `fish-poison-bean` (sub-saharan-africa); `mistletoe` (europe-mediterranean).
- Not entered as a pair: `argemone` seed looks like mustard seed, and adulterated mustard
  oil causes epidemic dropsy in India. Whoever drafts mustard (europe-mediterranean or
  south-southeast-asia) may want the pair.

## Left for the regions (borderline calls)
- **north-america** (already drafted, so these are decided there): `peyote` (I had drafted
  it too, for the Wixárika; the Chihuahuan Desert is shared and north-america took it first,
  so I withdrew mine; see lore below), `pumpkin` (Cucurbita pepo, so my `squash` is the
  other squashes: moschata, maxima, argyrosperma, ficifolia), `spanish-moss`,
  `sunflower`, `creosote-bush`, `jojoba`, `sacred-datura`. Also left there: guayule and
  candelilla (Chihuahuan Desert rubber and wax), St Augustine grass.
- **south-southeast-asia:** sugarcane (New Guinea, as cosmopolitan said), Chromolaena
  (Siam weed) and Mikania (mile-a-minute), whose fame is all in the regions they invade.
  Water lettuce (Pistia): its home is uncertain, so I left it.
- **sub-saharan-africa:** Mimosa pigra (named in their notes for the Zambian
  floodplains, with a Neotropical home like `sensitive-plant`'s; one of us should take it,
  or it can go into `sensitive-plant`'s lore). Bottle gourd, roselle and castor are African.
- **europe-mediterranean:** the garden strawberry (bred in France from the Chilean and
  Virginian strawberries; `chilean-strawberry` holds the Mapuche lore); cardoon (Darwin
  found the pampas of the Banda Oriental overrun with wild cardoon, in the Voyage of the
  Beagle).
- **Claimed here although much of their lore is elsewhere** (the spec's crop rule: the
  origin region, unless the story is clearly elsewhere): `tobacco` (cosmopolitan sent it
  to the tropics; this could be a cosmopolitan entry under the several-regions rule, see
  questions), `cassava`, `peanut`, `chili-pepper`, `sweet-potato`, `vanilla`,
  `pineapple`, `marigold`.
- **Pantropical invasives claimed here** by the rule that an invasive stays home: `lantana`,
  `water-hyacinth`, `salvinia`, `parthenium`, `sensitive-plant`, `duranta`. Each has
  invaded several regions, so no one invaded region outweighs the home. Chromolaena and
  Mikania have little presence at home and are left out.

## Lore for other regions' entries
From Wikipedia or general knowledge:
- `common-club-rush` (cosmopolitan): totora of Lake Titicaca. The Uros live on floating
  islands built of it and make balsa boats of it; Aymara boat builders from Titicaca built
  Heyerdahl's Ra II.
- `purslane` (cosmopolitan): verdolagas are stewed with pork in salsa verde in Mexico.
- `cotton` (cosmopolitan): Gossypium barbadense from coastal Peru, where cotton fishing
  nets and textiles are among the oldest Andean finds; naturally brown cotton (algodón
  nativo) is still grown there.
- `jimsonweed` (cosmopolitan): toloache, the Datura of Mexican love magic.
- `opium-poppy` (cosmopolitan): amapola, grown in Sinaloa and Guerrero.
- `sphagnum` (cosmopolitan): Chile exports dried Sphagnum magellanicum gathered in Chiloé
  and Aysén peat bogs.
- `bladderwort` (cosmopolitan): Utricularia humboldtii lives in the water tanks of
  bromeliads on the tepuis.
- `peyote` (north-america): the Wixárika (Huichol) walk each year to Wirikuta in San Luis
  Potosí to hunt hikuri, the peyote, in a sacred deer-hunt pilgrimage; peyotl is the Nahuatl
  name, and Aztec use is recorded by Sahagún.
- `pumpkin` (north-america): the earliest domesticated Cucurbita pepo seeds come from
  Guilá Naquitz cave in Oaxaca, about 10,000 years old; the Mexican calabacita and squash
  blossoms are C. pepo too.
- `spanish-moss` (north-america): it grows south to Argentina and Chile.
- Lore from other regions for entries here (from their notes; please fold in at records):
  cassava (gari, fufu and konzo in Africa), peanut (Kano groundnut pyramids), maize (pap,
  nshima, ugali; the Three Sisters of the Haudenosaunee), chili (piri-piri; Indian, Sichuan
  and Korean cooking), vanilla (Madagascar), water hyacinth (Lake Victoria; Bangladesh),
  salvinia (Lake Kariba), lantana (India, Australia, Africa), marigold (Indian garlands),
  sweet potato (kūmara), tuberose (rajnigandha), agave (Mescalero Apache, lechuguilla, which is
  in `maguey`'s `stands_for`), tobacco (Plains and Haudenosaunee sacred tobacco, John
  Rolfe's Virginia), anthurium (Hawaii).

## Big families against budget (scaled to ~12%)
- **Ferns and allies:** 4 (scaled ~5): `salvinia`, `resurrection-plant` (a spikemoss),
  `giant-horsetail`, `calaguala`. Tree ferns are in the tree catalogue; maidenhair and
  the clubmosses are cosmopolitan or other regions'.
- **Sedges and rushes:** 2 (`distichia`, `jointed-flatsedge`), plus `golden-grass`, a
  grass-like pipewort.
- **Wild grasses:** 9 including maize and teosinte (scaled ~10): `ichu` (Andean and
  Patagonian tussocks, coirón merged in), `pampas-grass`, `needle-grass`, `bahia-grass`,
  `trachypogon` (the llanos and Cerrado savanna grasses), `floating-meadow-grass`,
  `cana-brava`.
- **Orchids:** 3 (`cattleya`, `dracula-orchid`, `holy-ghost-orchid`) plus `vanilla` for
  its spice, so 4 against a scaled 3. The rest of the Neotropics' orchids are cut by look:
  dancing-lady (Oncidium), Masdevallia, Lycaste (monja blanca, Guatemala's national
  flower, is lore for `cattleya` or a later split), Sobralia.
- **Asteraceae other than crops and herbs:** 3 (`dahlia`, `marigold`, `parthenium`), plus
  the shrubs in `tola`. `stevia` and `jambu` are counted as herbs. Cut: cosmos, zinnia,
  Mexican sunflower (Tithonia), chuquiraga, Bidens.
- **Legume herbs:** 3 (`sensitive-plant`, `tarwi`, `jicama`); crops `common-bean` and
  `peanut`; legume shrubs `anil`, `barbasco`, `jurema`, `peacock-flower`. Lima and
  runner beans merged into `common-bean` (they differ in the seed, not in the plant).
- **Succulents:** 4 (`maguey`, `pitahaya`, `pincushion-cactus`, `christmas-cactus`) once
  peyote went to north-america; `yareta` is a cushion, not a succulent. Cut: Echeveria,
  golden barrel, Rhipsalis.
- **Tropical forest understory:** 6 (`dieffenbachia`, `anthurium`, `heliconia`,
  `chacruna`, `ipecac`, with `monstera` as a climber), against a scaled 2.4. Over on
  purpose: the budget of ~20 belongs to three or four tropical regions, not all ten.
  Cut: prayer plants (Calathea, Goeppertia), philodendron, hot lips (Palicourea elata),
  spiral ginger (Costus), caladium.
- **Pondweeds and small aquatics:** `victoria` and `water-hyacinth`, plus `salvinia`
  under ferns.
- **Other merges by look:** the Phaseolus beans; four chili species (rocoto is split
  out by its hairy leaves, purple flowers and black seeds); the agaves (maguey, blue agave,
  henequen, sisal, lechuguilla), which differ in use but a player can't tell them apart;
  morning glories (ololiuhqui, tlitliltzin, moonflower); the tank bromeliads; the grain
  amaranths.
- **Cut to stay near 120:** echeveria, tiger flower (Tigridia), philodendron, huacatay
  (Tagetes minuta), dancing-lady orchid, prayer plant, arrowroot (Maranta arundinacea,
  St Vincent), lima bean (merged), yacón, arracacha, pepino dulce, Andean blackberry,
  chuquiraga, neneo, caladium.

## Questions for the designer
- **Pantropical invasives.** I applied "stays home unless one invaded region strongly
  outweighs" as follows: an invader famous in several regions (lantana, water hyacinth,
  salvinia, parthenium) stays here; one famous in just one region and minor at home
  (Chromolaena, Mikania) goes to that region. Please confirm. This answers cosmopolitan's
  open question for this region.
- **Shared desert edge.** north-america took `peyote` and `pumpkin`. I withdrew my peyote
  and made `squash` the non-pepo squashes. Damiana and the resurrection plant are
  Chihuahuan Desert plants too, and I kept them here for their Mexican market lore. A rule
  for the Mexican deserts (the tree catalogue gives boojum and cardón to north-america)
  would settle such cases.
- **Tobacco** could be cosmopolitan (sacred across the Americas, a world crop with lore
  in every region), as cannabis and cotton are. I kept it here as the origin region.
- **Teosinte** is entered on its own because it looks different from maize (bushy, tiny
  hard ears) and grows as a weed in and around Mexican maize fields; folding it into
  `maize` would also fit the crop rule's "wild ancestor" clause.
- **Extinct in the wild.** `tuberose` is `extinct-in-wild` (Wikipedia: no longer found in
  the wild, probably since the Aztecs domesticated it).
- **Group for subshrubs and lianas.** Lianas (ayahuasca, curare, guarana, cat's claw,
  sarsaparilla, passion fruit, copihue) are `shrub` as woody climbers; ipecac and tola are
  shrubs; yareta (a hard resinous cushion) and mala mujer (an herbaceous perennial) are
  `forb`. Chaya and mala mujer, a lookalike pair, are therefore in different groups.
- **Agave as one entry.** Pulque maguey, blue agave, henequen and sisal are used
  differently but look alike; if "separately used" should split them, tequila agave and
  sisal are the candidates.

## Discoveries worth flagging
- **Mashua:** Bernabé Cobo wrote that the Incas fed their troops mashua so they would forget
  their wives.
- **Vanilla's** hand pollination was found by a 12-year-old enslaved boy on Réunion.
- **Quintral's** leafless relative lives inside cacti and shows only its red flowers.
- **Murta** was, by Wikipedia's account, a favourite fruit of Queen Victoria.
- **Mesoamerican rubber** balls were cured with moonflower (Ipomoea alba) juice mixed with
  Castilla latex (the tree catalogue's `panama-rubber-tree`).
- **Four o'clock** is the plant Correns used to show plastid (non-Mendelian) inheritance.
