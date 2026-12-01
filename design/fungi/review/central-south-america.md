# Step-2 review: central-south-america

30 entries before, 31 after (tiers 1: 6, 2: 17, 3: 8). The file parses; the header was recomputed by
script.

## A. Changes made
- **Retag:** `sea-fan-mould` mould -> parasite. What shows is the host's damage (rings of purple
  pigment round bare skeleton), not the fungus. The rest already fitted the rule: the rusts, blights
  and frosty pod rot stay `mould` (spots, pustules, spore frost), and broom, galls, smut galls and the
  ant mummies stay `parasite`.
- **Groups:** `djon-djon` was `rank: group` with an empty `stands_for`. It now lists the main
  Psathyrella and "other small dark agarics of the market product (not identified)". I found no
  source that names the other members. `golden-coral`, `cora-lichen`, `yema-amanita` and
  `zombie-ant-fungus` were already compliant.
- **Range merges inside the list:** none made. The three Cyttaria (`darwins-fungus`, `llao-llao`,
  `diguene`) are a candidate, and the designer needs to decide (see the end of B).
- **Merges absorbed:**
  - `indigo-milkcap` (from north-america): added the names blue milk mushroom and indigo milky. `why`
    now gives the range from eastern North American oak and pine woods, commonest on the Gulf Coast,
    to Central America.
  - `myrtle-rust` (from oceania): added Hawaii and the pōhutukawa, rātā and rainforest myrtles to
    `why`, and `distinct_from` coffee-rust.
  - `black-sigatoka` (from sub-saharan-africa): Zambia in 1973 and the African highland bananas are
    in `why`.
- **Addition:** `cookeina` (genus; C. speciosa, tricholoma, sulcipes, venezuelae), kind `cup`, tier
  2, inclusion striking, edible and cultural. It is `distinct_from` scarlet-elf-cup. Its home is
  argued in B.
- **Back-links:** no entry in any list names one of my ids in `lookalikes`, so nothing was needed.
  There were no self-references or duplicate items.
- **Dangling references:** none. Every `lookalikes` and `distinct_from` id resolves. The guessed
  `basket-stinkhorn` exists in europe-mediterranean.

## B. Notes for other lists
- **cosmopolitan galerina, deadly-conocybe, yellow-stainer, grisette, fly-agaric:** these need
  back-links to my entries that name them. galerina <- `aztec-psilocybe`, `landslide-mushroom`,
  `zapotec-psilocybe`. deadly-conocybe <- `mexican-psilocybe`. yellow-stainer <- `almond-mushroom`.
  grisette <- `latin-american-death-cap`. fly-agaric <- `yema-amanita`.
- **north-america american-caesars-mushroom:** a missed duplicate. *Amanita jacksonii* is already in
  `yema-amanita`'s `stands_for`, since the Mexican yemas include it. The two look alike (orange-red
  Caesar cap, yellow gills, white sac volva), fruit in the same summer-to-autumn season and reach
  Mexico. Under the separate-range rule they are one entry. Either `yema-amanita` absorbs it (the
  market culture is Mexican and Guatemalan), or north-america keeps it and I drop *A. jacksonii* from
  `stands_for`. Its extra lookalike `destroying-angel` (white egg-stage button) would then come with
  it.
- **oceania myrtle-orange:** *Cyttaria gunnii* is tagged `cup`, while my three Cyttaria are
  `parasite`. These need one kind. I kept `parasite` (gall-borne, visible on the host all year), and
  oceania argued for `cup` (discomycete). A designer call.
- **Unclaimed pantropical fungi, re-checked:**
  - Pycnoporus is oceania's `scarlet-bracket` (P. coccineus with P. sanguineus). Its African
    ear-medicine lore is in sub-saharan-africa's review.
  - Pink oyster is `pink-oyster-mushroom` and Panaeolus cyanescens is `blue-meanie`, both in
    south-southeast-asia.
  - Cacao black pod (*P. palmivora*) sits under sub-saharan-africa's `cocoa-black-pod`.
  - Still unclaimed: *Leucocoprinus birnbaumii* (flowerpot parasol, spread worldwide in plant pots),
    which suits cosmopolitan. Also *Marasmius crinis-equi* (horsehair fungus), *Microporus
    xanthopus* and *Dacryopinax spathularia*. Nobody has strong lore for the last three.
- **Cookeina's home:** this region is defensible but not clear-cut. Our uses: Lacandon Maya *chak
  ach*, cups blown into and held to the ear (J Ethnobiol Ethnomed 2016, PMC5011354); children's play
  in Mexico; *C. tricholoma* is a "wild edible mushroom found in Brazilian Amazon forest"
  (Carbohydr Polym 2016, doi:10.1016/j.carbpol.2016.01.001); three species are confirmed edible in
  Brazil (IMA Fungus 2024, PMC11639120). Africa's documented uses are as rich. In DR Congo the cups
  are food, an otitis remedy and a throwing game known to about 40% of informants (PMC5809825). In
  Côte d'Ivoire they treat earache (PMC6339280). Most described species are neotropical, so I kept
  it here; sub-saharan-africa should add lore rather than claim it.
- **cosmopolitan panama-disease:** under the pathogen-origin rule its homeland lore is arguably
  Central American: it is named for Panama, and the Gros Michel collapse happened on the "banana
  republic" plantations. The fungus itself probably came from Southeast Asia. Leave it where it is
  unless the designer reads the rule as origin plus lore.
- **europe-mediterranean orchil:** the 19th-century trade also drew *Roccella* from the Galápagos and
  the Pacific coast of South America (the Galápagos orchilla concessions). From memory; unsourced,
  so check before use.
- **Missing everywhere, my region (candidates):**
  - *Grifola gargal* (gargal, Chile and Argentina). Patagonian edible studies now characterise it
    (Foods 2022, PMC9654758; Foods 2024, PMC11545633), but I still lack its host and look, so it is
    not added.
  - *Mycena citricolor*, ojo de gallo, the American leaf spot of coffee. Tier 3 at most.
  - Neither is added without a designer request.
- **Designer decision, the Cyttaria:** `darwins-fungus`, `llao-llao` and `diguene` are pitted orange
  balls on southern-beech galls that fruit in the austral spring and are all eaten. *C. darwinii* and
  *C. hariotii* even overlap in Tierra del Fuego. Their `distinct_from` tells are range and host
  only, so strictly the Grouping rule would merge them (and oceania's `myrtle-orange` too). I kept
  them separate because the host trees differ, which worldgen can use, because each carries distinct
  lore (Darwin, the lager-yeast parent, Mapuche food), and because I could not confirm from sources
  that they look the same. If merged, `darwins-fungus` (tier 1) should be the surviving id.

## C. Lore for step 3
- black-sigatoka: the leaf streaks start rusty and blacken. It can halve the crop. It was recorded in
  Zambia by 1973, ten years after it was described from Fiji, and spread from there through the banana
  lands of Africa, where East African highland bananas are a staple (from merges.md, sub-saharan-africa
  entry; sub-saharan-africa review B).
- myrtle-rust: it crumples the new leaves of the myrtle family. It reached Hawaii (there as ʻōhiʻa
  rust) before Australia in 2010 and New Zealand in 2017, and threatens pōhutukawa, rātā and dozens
  of Australian rainforest myrtles (from merges.md, oceania entry). Oceania expected
  central-south-america to claim it as native here (from notes-oceania.md).
- indigo-milkcap: edible. In eastern North American oak and pine woods it is commonest along the Gulf
  Coast (from merges.md, north-america entry). It is one of the fungi reaching Mexico that need
  Mexican market lore (from notes-north-america.md).
- huitlacoche: also eaten by the Hopi (from notes-north-america.md).
- llao-llao: the Patagonian llao llao (*C. hariotii*, also *C. darwinii*) belongs to this list;
  oceania's `myrtle-orange` covers only the Australian and New Zealand Cyttaria (from
  notes-oceania.md). The sugar-rich stromata carry wild yeasts, including the new *Hanseniaspora
  gamundiae* and *H. smithiae*. They are linked to a rare Indigenous alcoholic drink brewed from
  Cyttaria stromata (PLoS One 2019, PMC6353571; Front Microbiol 2021, PMC8334367). The stromata are
  a source of pullulan (Nat Prod Res 2021, doi:10.1080/14786419.2020.1831493). *S. eubayanus*, the
  lager-yeast parent, was found near Bariloche on llao-llao (from notes-central-south-america.md).
- diguene: of great nutritional importance to Mapuche communities and highly sought after. It is very
  perishable, so it is dried or frozen (J Fungi 2024, PMC11767151).
- darwins-fungus: by Darwin's account almost the only plant food of the Fuegians, "a bread that grows
  on trees" in the coldest forest of the region (from notes-central-south-america.md).
- zombie-ant-fungus: nothing African to add (from notes-sub-saharan-africa.md). Zombie ants are at
  least 48 Ma old (the Messel leaf scars). Zombie fungi on an ant pupa and a fly appear in 99-Ma amber,
  reported in 2025 (from notes-prehistoric.md). Prehistoric has `death-grip-leaf-scars` and
  `paleoophiocordyceps` to cross-reference.
- cookeina:
  - Congolese children throw the cups as a game (from notes-sub-saharan-africa.md). In Tshopo, DR
    Congo, *C. speciosa* is food and an otitis remedy, and almost 40% of informants know the
    throwing game (PMC5809825).
  - The Guéré of Côte d'Ivoire use Cookeina for earache and hiccough (PMC6339280).
  - The Temuan of Peninsular Malaysia eat it and rub it on fish hooks as bait (Wikipedia, Cookeina).
  - The Lacandon of Lacanjá-Chansayab, Chiapas, call *C. sulcipes* and *C. tricholoma* *chak ach*
    and blow into the cup, then hold it to the ear to hear sounds (PMC5011354). Mexican children play
    with them (PMC13505159).
  - *C. tricholoma* β-glucans reduced pain in mice (Carbohydr Polym 2016).
  - The cups pop their spores as they dry, and the colour fades on drying (Wikipedia, Cookeina).
- sea-fan-mould: the lesion is a ring of purple pigment around bare axis. A 2023 St Kitts study found
  mixed micro-organisms in such lesions, not only Aspergillus (Vet Pathol 2023,
  doi:10.1177/03009858231173355).
- cacao-witches-broom: Brazilian accounts claim it was brought to Bahia deliberately (not verified;
  from notes-central-south-america.md).
- leafcutter-ant-fungus: weeded by the ants of the parasite Escovopsis using antibiotic-making
  bacteria (from notes-central-south-america.md; already in `why`).
- Lore from this list for other lists' entries is in notes-central-south-america.md, "Additions to
  cosmopolitan entries".
