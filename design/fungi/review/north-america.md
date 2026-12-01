# Step 2 review: north-america

53 entries after the central merges (56 drafted; `indigo-milkcap`, `tuckahoe` and `eastern-jack-o-lantern`
removed centrally), 49 now (tiers 1: 7, 2: 23, 3: 19).

## A. Changes made
- **Separate-range rule, four entries removed** (same look and season as an entry in another list; their
  lore goes to the new owners in section B):
  - `eastern-chanterelle` (C. flavus and the eastern splits) and `pacific-golden-chanterelle` (C. formosus,
    C. cascadensis, C. roseocanus) -> europe-mediterranean `chanterelle`. Both were called C. cibarius until
    DNA work separated them. The Pacific golden's pinkish false gills are only "often" present (Wikipedia,
    C. formosus), and it fruits July to December, which overlaps the European season.
  - `american-caesars-mushroom` (Amanita jacksonii) -> central-south-america `yema-amanita`, which already
    lists A. jacksonii in `stands_for`. That made it a real duplicate.
  - `hemlock-varnish-shelf` (Ganoderma tsugae, G. oregonense) -> east-asia `reishi`. It "closely resembles"
    G. lucidum and is used the same way; the conifer host is the only tell (Wikipedia, G. tsugae).
- **Kept as splits:** `california-chanterelle` (giant, fruits in winter), `cinnabar-chanterelle` (red),
  `spring-king-bolete` (fruits at snowmelt), `white-matsutake` (white, not brown-scaled), `coccora` (felt
  veil patch), `woolly-chanterelle` and `blue-chanterelle` (different look).
- **Absorbed europe-mediterranean `agarikon`:** names larch bracket and agaricum; `product` added to inclusion;
  `distinct_from` tinder-fungus; `why` now gives the Alps, Siberia, Morocco's cedars, the 'agaricum' trade and
  its rarity.
- **`red-belted-conk`** now stands for Fomitopsis pinicola too (the Eurasian twin, same look; no other list has it).
- **Mixed culture:** `sourdough-yeast` is now `rank: group` (name "sourdough starter" added), with
  Fructilactobacillus sanfranciscensis in `stands_for`.
- **Kinds retagged** under the mould/parasite rule:
  - to `parasite` (the visible sign is wilt, cankers or galls): sudden-oak-death, oak-wilt,
    beech-bark-disease (as cosmopolitan's chestnut-blight), laurel-wilt, butternut-canker,
    thousand-cankers-disease, port-orford-cedar-root-disease, black-knot.
  - to `mould`: lobster-mushroom (its red crust is the Hypomyces itself).
  - to `null`: histoplasma and valley-fever, which show no visible form, only the disease.
  - unchanged: the rusts, blights, white-nose, blue stain and dogwood anthracnose stay `mould`;
    cicada-fungus and aborted-entoloma stay `parasite`.
- **References fixed:** the lookalike in `woolly-chanterelle` changed from pacific-golden-chanterelle to
  `chanterelle`. In `distinct_from`, `california-chanterelle` and `cinnabar-chanterelle` now point to
  `chanterelle`. No dangling ids or self-references are left.
- **Back-links:** no entry in any list names one of my ids without my entry naming it back. One-way links from
  my side for other owners to return are listed in B.
- Header recomputed by script; the file parses.

## B. Notes for other lists
- **europe-mediterranean chanterelle:** take in the two removed American goldens.
  - `stands_for`: Cantharellus formosus, C. cascadensis, C. roseocanus (Pacific Northwest); C. flavus,
    C. phasmatis, C. appalachiensis, C. tenuithrix, C. enelensis (east).
  - Names: Pacific golden chanterelle, western chanterelle, eastern golden chanterelle; Mexican duraznillo
    and hongo amarillo (notes-central-south-america).
  - Hosts: Douglas-fir and western hemlock; eastern oaks and mixed hardwoods.
  - Lore: the main commercial chanterelle of the Pacific Northwest, most common in 40- to 60-year-old
    second growth, and Oregon's state mushroom (1999). Corner described C. formosus in 1966, but the name
    C. cibarius stayed in use until Redhead et al. (1997); the eastern species were split by DNA from 2010
    (C. flavus 2013). In the east, the jack-o'-lantern fruits in the same woods in the same months.
  - Add `woolly-chanterelle` to lookalikes (the back-link).
  - Designer's call: C. lateritius, the smooth chanterelle, has a nearly smooth underside, a visible
    difference. I folded it in with the eastern goldens; split it out if look decides.
  - With the American goldens in, `chanterelle` is Holarctic; cosmopolitan may be its better home. The schema
    example in design/fungi.md ("the American chanterelles are their own entries") is now out of date.
- **europe-mediterranean jack-o-lantern:** take in `eastern-jack-o-lantern`.
  - `stands_for`: Omphalotus illudens and O. olivascens (western jack-o'-lantern, California). In merges.md
    that line was split in two at a comma.
  - Names: eastern and western jack-o'-lantern.
  - Lore: big pumpkin-orange clusters at the base of hardwood stumps and over buried roots, whose sharp true
    gills glow faint green. The illudins cause hours of violent vomiting, mostly in people who took it for
    chanterelles: this is the North American chanterelle poisoning.
  - Add `california-chanterelle` to lookalikes (back-link). Tier 1.
- **cosmopolitan oyster-mushroom:** its `why` says the jack-o-lantern lookalike is in "europe-mediterranean,
  north-america". It is now in europe-mediterranean only.
- **central-south-america yema-amanita:** A. jacksonii is in its `stands_for`, and NA's entry has been removed.
  - Add the names American Caesar's mushroom and Jackson's slender amanita.
  - Range: from Quebec through eastern oak and pine woods to Hidalgo, and to Belize (Wikipedia).
  - A. jacksonii has a scarlet cap with a striate rim and yellow gills and stem. In the egg it is a white
    amanita button, so add `destroying-angel` to lookalikes (death-cap too: Wikipedia names A. phalloides
    and A. muscaria as its confusions).
  - Designer's call: under the same rule, `yema-amanita` itself may belong in `caesars-mushroom`. Look and
    season match, and its own `distinct_from` says the species are told apart only by host.
- **east-asia reishi:** take in `hemlock-varnish-shelf`.
  - `stands_for`: Ganoderma tsugae and G. oregonense.
  - Names: hemlock varnish shelf, hemlock reishi.
  - Lore: lacquered red-brown fans with a white rim on dead hemlock and other conifers, picked and sold in
    North America for the same teas and extracts; the soft young margin can be sautéed (Wikipedia).
  - The North American hardwood reishis (G. sessile, G. curtisii) and the European G. lucidum also belong
    here under the rule.
  - Designer's call: if the conifer host counts as a visible tell, restore the entry.
- **east-asia fu-ling:** take in `tuckahoe`. The name is wrong as it stands:
  - The American tuckahoe is Wolfiporia cocos (basionym Pachyma cocos Schwein.; GBIF accepts it), a
    separate species from the Chinese W. hoelen. A 2025 genome paper dates their divergence to about
    48.5 Ma (Plant Physiol Biochem 2025, doi:10.1016/j.plaphy.2025.110173).
  - `stands_for` should list "Wolfiporia cocos (tuckahoe, south-eastern US)" as a member, not only as a
    misapplied name. W. extensa (Peck) Ginns is a separate American name that GBIF also accepts.
  - Replace the name "fu-ling (American relative)" with tuckahoe and Indian bread.
  - Lore: buried on the roots of southern pines, white and starchy inside, dug and eaten as 'Indian bread'
    by some Native American peoples of the South.
- **central-south-america indigo-milkcap:** NA lore: in eastern oak and pine woods, commonest along the Gulf
  Coast; names blue milk mushroom and indigo milky.
- **central-south-america huitlacoche:** also eaten by the Hopi (notes-north-america).
- **europe-mediterranean porcini:** add the American kings to `stands_for` (Boletus edulis var. grandedulis,
  B. chippewaensis, B. variipes, B. barrowsii, the white king), as NA notes asked. Mexican pancitas are lore
  (notes-central-south-america). B. rex-veris stays apart as `spring-king-bolete` (it fruits at snowmelt).
- **Lookalike back-links owed to my entries:**
  - cosmopolitan: `death-cap` and `fly-agaric` -> `coccora`; `livid-pinkgill` -> `aborted-entoloma`;
    `galerina` -> `flying-saucer-mushroom`.
  - europe-mediterranean: `chanterelle` -> `woolly-chanterelle`; `jack-o-lantern` -> `california-chanterelle`.
- **cosmopolitan fly-agaric:** the North American forms could join `stands_for`: A. muscaria var. flavivolvata
  (the red, yellow-warted western form) and A. persicina (peach-orange, south-east US, raised to species
  in 2015).
- **Lore for cosmopolitan entries:**
  - `wheat-stem-rust`: the US barberry eradication campaign from 1918, and Borlaug's rust-resistant wheats
    bred in Mexico.
  - `ergot`: Caporael's 1976 claim that ergotism lay behind the Salem witch trials of 1692; disputed.
  - `lions-mane`: bear's head tooth (Hericium americanum) and comb tooth (H. coralloides) as near-twins.
  - The other NA additions are in notes-north-america.md and still stand.
- **Missing everywhere and probably worth an entry** (Holarctic or Asian-American, so cosmopolitan's to judge;
  not researched further):
  - Calostoma cinnabarinum (stalked puffball-in-aspic: a red spore sac in clear jelly; eastern NA,
    Central America, Asia).
  - Strobilomyces strobilaceus/confusus (old man of the woods).
  - Lactifluus volemus (weeping milk cap: copious white latex, fishy smell, a common edible).
  - Stropharia rugosoannulata (wine cap, the garden-bed cultivated mushroom).
- **Pathogen-origin rule:** the NA-held pathogens with an origin elsewhere (white pine blister rust from Asia,
  sudden oak death native to Asian laurel forests, laurel wilt, white-nose syndrome from Eurasia) are not
  worldwide, and all their lore is American, so they stay here. Southern corn leaf blight (Bipolaris maydis)
  is worldwide with no known homeland. Its lore is the 1970 US epidemic, so I kept it; cosmopolitan may
  claim it.

## C. Lore for step 3
- agarikon: on ancient larch in the Alps and Siberia and on Atlas cedar in Morocco. Dioscorides prescribed it
  for consumption, and European apothecaries sold it as 'agaricum' for centuries. Now rare. (from merges.md,
  europe-mediterranean:agarikon)
- agarikon: Pacific Northwest peoples carved it for shamans' graves. (from merges.md, europe-mediterranean:agarikon)
- agarikon: claimed by europe-mediterranean for the Alps, Siberia and Moroccan cedar; north-america adds the
  Pacific Northwest lore. (from notes-europe-mediterranean.md)
- agarikon: Dioscorides' agarikon and Avicenna's ghariqun. (from notes-middle-east-central-asia.md)
- agarikon: Eurasian too, and endangered in Europe. (from notes-north-america.md)
- white-matsutake: the Mexican matsutake, Tricholoma mesoamericanum, is exported to Japan and looks and is
  used like matsutake, so it is lore on east-asia's matsutake or on this entry. (from notes-central-south-america.md)
- white-matsutake: the American matsutake (T. murrillianum) is separate from `matsutake`. (from notes-east-asia.md)
- lobster-mushroom: also a big Mexican market species. (from notes-central-south-america.md)
- woolly-chanterelle: the scaly vase chanterelle (Turbinellus floccosus) is eaten in Mexico. (from
  notes-central-south-america.md)
- spring-king-bolete: Mexican pancitas are king boletes (better as `porcini` lore; see B). (from
  notes-central-south-america.md)
- white-pine-blister-rust: came from Asia (from notes-east-asia.md); it is Eurasian and devastating in
  America (from notes-europe-mediterranean.md).
- sudden-oak-death: P. ramorum has killed Japanese larch in Britain since 2009. (from
  notes-europe-mediterranean.md; already in `why`)
- red-belted-conk: F. mounceae; a European F. pinicola would be a separate species (now folded in, see A).
  (from notes-north-america.md)
- devils-cigar: Texas State Mushroom in 2021; the 1997 bill failed, though many sources give 1997. (from
  notes-north-america.md)
- cicada-fungus: infected males court other males. (from notes-north-america.md)
- california-chanterelle: caps to 50 cm and 2 kg, growing for weeks; state mushroom since 2024. (from
  notes-north-america.md)
- aborted-entoloma: the white lumps are honey fungus deformed by the entoloma, the reverse of the old story;
  totlcoxcatl in Mexican markets. (from notes-north-america.md)
- douglas-fir-truffle: Douglas-fir truffles feed the flying squirrels that the spotted owl eats. (from
  notes-north-america.md)
- tumbleweed-shield-lichen: rolls free across Wyoming; killed hundreds of elk in 2004. (from notes-north-america.md)
- Renamings to keep in the records: Laricifomes (agarikon; GBIF's backbone still says Fomitopsis officinalis),
  Exsudoporus frostii, Harringtonia lauricola, Bretziella fagacearum (GBIF's backbone still says Ceratocystis),
  Coniferiporia, Tricholoma murrillianum (split 2017). (from notes-north-america.md)
