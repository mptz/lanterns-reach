# Step-2 review: europe-mediterranean

55 entries at the start of this review. Step 1 had 58; `agarikon`, `desert-truffle` and `kefir-grains`
were removed centrally, but the header still said 58. 57 entries after the review. Tiers 1: 9, 2: 19,
3: 29.

## A. Changes made
- **Kinds:** no retags were needed. `ash-dieback`, `cypress-canker` and `plane-canker-stain` stay
  `parasite`, because what shows is host damage (dieback, cankers, a wilt). `grape-downy-mildew`,
  `pear-rust`, `sooty-bark-disease`, `salami-mould` and `radiotrophic-fungus` stay `mould`, because the
  fungus itself shows. The list has no mixed cultures (kefir has gone), no fossils and no `kind: null`.
- **Absorbed from merges.md:**
  - `king-oyster` absorbs both removed king oysters (east-asia and middle-east-central-asia). New names:
    eryngi, eringi, saesongi, seta de cardo, steppe oyster, ferula mushroom, bailinggu. New `stands_for`:
    P. eryngii var. tingitanus and P. tuoliensis. The rank is now `group` and `well-known` is added. The
    `why` now covers the range to Central Asia and the East Asian mass crop. I did not add `ecological`,
    which middle-east-central-asia suggested: a weak root parasite of umbellifers doesn't shape the land.
  - `greencracked-brittlegill` absorbs east-asia's green-cracking-russula. New names: qing tou jun,
    quilted green russula. `cultural` is added, and Yunnan's markets are now in `why`.
  - `jack-o-lantern` absorbs north-america's eastern-jack-o-lantern. The rank is now `group`, with
    `stands_for` O. illudens and O. olivascens; the merges.md copy had split the olivascens line at a
    comma, which I repaired. New names: eastern and western jack-o'-lantern. `well-known` is added. The
    `why` now covers the North American hardwood hosts and the chanterelle poisonings.
- **Absorbed from parallel reviews (at the coordinator's request):**
  - `chanterelle` takes north-america's removed `eastern-chanterelle` and `pacific-golden-chanterelle`.
    New `stands_for`: C. formosus, C. cascadensis, C. roseocanus, C. flavus, C. phasmatis,
    C. appalachiensis, C. tenuithrix, C. enelensis and C. lateritius. New names: golden, Pacific golden,
    western, eastern golden and smooth chanterelle, duraznillo, hongo amarillo. New `distinct_from`:
    california-chanterelle and cinnabar-chanterelle. The `why` now gives the North American range.
  - `porcini` adds the American kings (B. edulis var. grandedulis, B. chippewaensis, B. variipes,
    B. barrowsii) and Yunnan's B. bainiugan, as north-america and east-asia asked.
  - `caesars-mushroom` adds Amanita caesareoides (tamagotake), as east-asia asked. The rank is now `group`.
  - `poplar-fieldcap` adds Cyclocybe chaxingu (cha shu gu, the tea tree mushroom), as east-asia asked.
    The rank is now `group`. GBIF and Species Fungorum still accept the name Agrocybe chaxingu.
  - `aspen-bolete` adds Leccinum albostipitatum (the aspen form) and L. vulpinum (the conifer form). These
    are the European segregates that Wikipedia says differ mainly by host.
- **Assigned additions (tier 3):**
  - `blackening-brittlegill`, Russula nigricans. Inclusion: lookalike, striking. Lookalike:
    `deadly-blackening-russula`. On the name: Species Fungorum and GBIF now file R. nigricans Fr. as a
    synonym of R. adusta, and en.wikipedia redirects to R. adusta. But the European Compactae revision
    (De Lange et al. 2023, Persoonia 51:152, doi:10.3767/persoonia.2023.51.04) keeps R. nigricans as a
    separate species on type sequences, and so does the 2026 Wellcome genome note
    (doi:10.12688/wellcomeopenres.28091.1). I kept R. nigricans. The Japanese lore (kurohatsu, eaten
    traditionally, told from nisekurohatsu by its blackening) is from ja.wikipedia.
  - `tawny-funnel`, Paralepista flaccida, with Lepista inversa folded in. Inclusion: lookalike, edible.
    Lookalikes: `poison-funnel` and `dokusasako`. Sources: en.wikipedia (the Maurienne victims took
    P. amoenolens for P. flaccida or the common funnel) and ja.wikipedia (kobumino-kayatake looks very
    like dokusasako).
- **Back-links added:** `chanterelle` -> `woolly-chanterelle`; `jack-o-lantern` -> `california-chanterelle`;
  `poison-funnel` -> `tawny-funnel`. A script over all ten lists finds no entry that names one of my ids
  without a link back. Every lookalike of mine is now returned too.
- **References:** `jack-o-lantern` briefly pointed at `eastern-chanterelle`, which north-america has
  since removed; that link is gone. New `distinct_from` lines: `amanita-proxima` vs `smiths-amanita` (the
  same kidney toxin but a different look), `poison-funnel` vs `dokusasako`, `blackening-brittlegill` vs
  `charcoal-burner`, `tawny-funnel` vs `trooping-funnel`. There are no dangling ids, self-references or
  duplicate items.
- **Kept apart (designer's call):** `fools-webcap` and `deadly-webcap`. Both are rusty orellanine webcaps of
  autumn, but they differ in visible habitat (oak and beech vs wet conifer and bog) and in cap shape
  (rubellus has a pointed umbo). So the reason for two entries is more than range.
- **Header** recomputed by script, and the file parses.

## B. Notes for other lists
- **east-asia dokusasako / europe-mediterranean poison-funnel:** east-asia calls this a missed merge, and
  I'm not sure it is one. They are sisters with the same toxin and season. But ja.wikipedia says
  P. amoenolens is smaller and paler (cream to pale yellow-brown, under fir) than the redder-brown
  dokusasako, so a player can tell them apart. I kept both, with a `distinct_from`. If the designer
  merges them, dokusasako should survive (acromelic acid is named from it), and the Maurienne cases of
  1996 and after become its lore.
- **east-asia dokusasako:** its `why` says "Mistaken for the edible tawny funnel". ja.wikipedia says
  P. flaccida looks very like it (it differs in growing under conifers and in its warted spores). But the
  recorded mistakes were for akahatsu (Lactarius akahatsu), naratake (Armillaria) and chichitake
  (Lactifluus volemus). "Very like the tawny funnel" would be safer.
- **east-asia deadly-blackening-russula:** its lookalike is Russula nigricans. See A for the conflict
  over that name (Species Fungorum/GBIF vs Persoonia 2023).
- **central-south-america yema-amanita:** now that it holds A. jacksonii, it differs from
  `caesars-mushroom` only by range and host. By the separate-range rule it would merge into
  `caesars-mushroom`, which already takes the East Asian A. caesareoides; the Mexican market lore would
  come with it. Designer's call. north-america raised the same question.
- **central-south-america caribbean-lattice-stinkhorn:** Clathrus crispus is a red lattice like
  `basket-stinkhorn` (C. ruber). The visible tell is the ridged rims around its meshes. If that doesn't
  count as a tell, the separate-range rule merges it into `basket-stinkhorn`. Designer's call.
- **north-america agarikon** (European lore from the removed europe-mediterranean entry): a chalky,
  bitter, beehive-shaped conk on ancient larch in the Alps and Siberia, and on Atlas cedar in Morocco.
  It is Dioscorides' agarikon. European apothecaries sold it for centuries as 'agaricum' (white agaric),
  as a purgative and against the sweats of consumption. Now rare in Europe.
- **middle-east-central-asia terfez** (European lore from the removed desert-truffle): Iberian names
  criadilla de tierra and turma. Terfezia arenaria partners rockroses (Helianthemum) on sandy soils of
  Iberia and the Maghreb. It is gathered in Extremadura and Andalusia, and in Morocco, Algeria and Libya
  (terfass). The "thunder truffle" belief is classical as well as Arab: Plutarch's *Table Talk* (4.2)
  asks why truffles are thought to come from thunder. Plutarch is cited from memory, so check it.
- **middle-east-central-asia kefir-grains** (European lore): the word is North Caucasian (Karachay-Balkar
  gıpı, Ossetian k'æpy, Mingrelian kipuri). Kefir is part of Circassian cuisine. It became a Soviet
  staple, is the base of okroshka soup, and spread from the former Soviet Union to the rest of Europe by
  the early 21st century (en.wikipedia "Kefir"). The removed entry said the grains were kept within
  Caucasian families; that is unverified.
- **middle-east-central-asia charcoal-canker:** Biscogniauxia mediterranea is also a main agent of cork
  and holm oak decline in Sardinia, Iberia and North Africa. This is lore for its range.
- **cosmopolitan powdery-mildew** (Erysiphe necator in `stands_for`): grape powdery mildew (oïdium)
  reached Europe from America in the 1840s and ravaged French and Madeiran vineyards in the early 1850s.
  It was controlled by dusting with sulphur. This pairs with my `grape-downy-mildew`.
- **cosmopolitan potato-blight:** cosmopolitan suggests it moves here under the pathogen-origin rule,
  since its story is Ireland. I would take it if the designer agrees; I did not add it.
- **Spec wording (designer):** the pathogen-origin rule says "the region it came from, where its lore
  is". For American organisms whose story is European (grape downy mildew, plane canker stain, sooty bark
  disease), those two halves point to different regions. I kept all three here by lore. cosmopolitan's
  review asks for the same ruling.
- **chanterelle's home (designer):** with the American goldens in, `chanterelle` is Holarctic. It could
  move to cosmopolitan, as north-america suggests. Also: the schema example in design/fungi.md ("the
  American chanterelles are their own entries") is now out of date. And the smooth chanterelle
  (C. lateritius) has a nearly smooth underside, which is a visible difference, so it could be split out.
- **Missing everywhere, this region (candidates, not added):**
  - Winter truffle (Tuber brumale). It grows naturally in black-truffle orchards of southern Europe and
    is sold mixed with the Périgord truffle, so it is a harmless trade double. Tier 3, lookalike of
    `black-truffle`.
  - Kombucha, the tea fungus. The spec's "Mixed cultures" section names it, and nobody has it.
    Europe-mediterranean lore: chaynyi grib in Russia. east-asia's review asks for the same decision
    (east-asia or cosmopolitan).
  - Weaker candidates, tier 3 if wanted: amethyst deceiver (Laccaria amethystina; striking violet, and
    it accumulates arsenic), clouded funnel (Clitocybe nebularis; common, edible for some and poisonous
    for others), field blewit or blue legs (Lepista personata; once sold in English Midlands markets,
    from memory), white saddle (Helvella crispa; central-south-america asked about it).

## C. Lore for step 3
- caesars-mushroom: Claudius's death (AD 54) is traditionally put down to a poisoned dish of Caesar's
  mushroom (from notes-europe-mediterranean.md, under death-cap).
- caesars-mushroom: the Japanese tamagotake (A. caesareoides) is the Far Eastern member (from
  notes-east-asia.md; applied to stands_for).
- caesars-mushroom: Georgian (Caucasus) foraging species are lore here; specifics unverified (from
  notes-middle-east-central-asia.md).
- caesars-mushroom: named in the distinct_from of `yema-amanita` (central-south-america) and
  `zambian-slender-caesar` (sub-saharan-africa) (from notes-central-south-america.md and
  notes-sub-saharan-africa.md).
- porcini: Yunnan's niuganjun (Boletus bainiugan and others), sold as Chinese porcini, collapses into it
  (from notes-east-asia.md; applied).
- porcini: the American kings B. edulis var. grandedulis, B. chippewaensis, B. variipes and B. barrowsii
  are members; B. rex-veris stays apart as `spring-king-bolete` because it fruits at snowmelt (from
  notes-north-america.md; applied).
- porcini: Mexican pancitas are king boletes (from notes-central-south-america.md, via north-america's
  review).
- porcini: exported from South African, Zimbabwean and Swazi pine plantations since the 1970s (from
  notes-sub-saharan-africa.md).
- black-truffle: grown in Tasmania (first harvest 1999) and at Manjimup, Western Australia, now one of
  the biggest producers; check the figures (from notes-oceania.md).
- black-truffle: the Chinese black truffle (Tuber indicum) is its harmless market double. It has been
  exported cheaply since the 1990s, passed off as or mixed with Périgord truffles, and has escaped into
  Italian truffle orchards (from notes-europe-mediterranean.md and east-asia's `chinese-black-truffle`).
- chanterelle (from the removed north-america goldens; north-america review B): the main commercial
  chanterelle of the Pacific Northwest, commonest in 40- to 60-year-old second growth, with Douglas-fir
  and western hemlock; Oregon's state mushroom (1999). Corner described C. formosus in 1966, but
  "C. cibarius" stayed in use until Redhead et al. (1997). The eastern species were split by DNA from
  2010 (C. flavus 2013); they grow with eastern oaks and mixed hardwoods, and the jack-o'-lantern fruits in
  the same woods in the same months.
- chanterelle: Mexican names duraznillo and hongo amarillo for the American chanterelles (from
  notes-central-south-america.md; applied to names).
- chanterelle: the Austrian 1997 fool's webcap case (already in `why`) (from the step-1 list).
- jack-o-lantern (from merges.md, north-america:eastern-jack-o-lantern): big pumpkin-orange clusters at
  the base of hardwood stumps and over buried roots, with sharp true gills that glow faint green. The
  illudins cause hours of violent vomiting, mostly in people who took it for chanterelles. This is the
  North American chanterelle poisoning. O. olivascens is the western (Californian) form.
- jack-o-lantern: oceania's `ghost-fungus` and south-southeast-asia's `nambi` name it in distinct_from as
  the orange glowing Omphalotus of the north (from notes-oceania.md and notes-south-southeast-asia.md).
- jack-o-lantern: glows on olive roots, a night marker in Mediterranean groves (from
  notes-europe-mediterranean.md).
- king-oyster (from merges.md, east-asia:king-oyster): a fat white stem under a small brown cap, wild on
  the roots of eryngo and giant fennel from the Mediterranean to Central Asia, but a mass crop of Korea,
  Japan and China. The white bailinggu of Xinjiang's Tian Shan (P. tuoliensis, from Tuoli, on Ferula) is
  a premium relative.
- king-oyster (from merges.md, middle-east-central-asia:king-oyster): grows in open steppe and dry hills
  on the dying roots of eryngo and giant fennel (Ferula, the asafoetida genus), through Anatolia, Iran
  and Central Asia. Now one of the world's major cultivated mushrooms.
- king-oyster: Puglian cardoncello and Spanish seta de cardo; its range runs from the Atlantic to western
  Asia (from notes-middle-east-central-asia.md).
- greencracked-brittlegill (from merges.md, east-asia:green-cracking-russula): a green cap that cracks
  into a patchwork of verdigris tiles. It is one of Yunnan's best-loved market mushrooms, and a green cap
  means foragers must check for the death cap's ring and volva.
- ash-dieback: native and nearly harmless on Manchurian ash (`manchurian-ash`), which is how its East
  Asian origin was found (from notes-east-asia.md and east-asia's review).
- poplar-fieldcap: the Chinese tea tree mushroom (Cyclocybe chaxingu, cha shu gu), a big Chinese crop,
  shares the entry (from notes-east-asia.md; applied).
- devils-bolete: named in `madness-bolete`'s distinct_from as the European bolete it resembles (from
  notes-oceania.md).
- basket-stinkhorn: named in `caribbean-lattice-stinkhorn`'s distinct_from (from
  notes-central-south-america.md).
- orchil: Roccella montagnei was collected on Indian coasts for orchil; unverified (from
  notes-south-southeast-asia.md).
- orchil: the orchil trade drew on Cape Verde, Angola, Mozambique and Madagascar (from
  notes-sub-saharan-africa.md and sub-saharan-africa's review).
- orchil: the 19th-century trade also drew Roccella from the Galápagos and the Pacific coast of South
  America (the Galápagos orchilla concessions); from memory and unsourced (from central-south-america's
  review).
- tree-moss: Pseudevernia furfuracea was ground into bread flour in 19th-century Cairo, and Arabic *ushna*
  (a lichen mix) was shipped from the Aegean to Alexandria for embalming; claims of an ancient Egyptian
  lichen bread have no archaeological support (from notes-middle-east-central-asia.md, addressed to
  `old-mans-beard`; reassigned in the middle-east-central-asia and cosmopolitan reviews).
- blackening-brittlegill: old fruit bodies are often parasitised by the piggyback toadstools Asterophora
  lycoperdoides and A. parasitica (Japanese yaguratake). In Japan it was long eaten, though raw it
  causes stomach upset and newer guides call it poisonous; elsewhere it is treated as inedible or only
  for pickling after parboiling. Its flesh reddens and then blackens through tyrosine oxidation, and it
  contains nigricanin (en.wikipedia, Russula adusta page; ja.wikipedia クロハツ). Japanese local names
  kurojiware and shichibei.
- tawny-funnel: forms fairy rings. Its flaccida form grows under broadleaves and its inversa form under
  conifers. It contains clitolactone (a slug antifeedant) and clitocine (an insecticidal nucleoside), and
  its 2,6-diaminopurine corrects nonsense mutations in the lab (Nature Communications; via en.wikipedia).
- poison-funnel: the Maurienne (Savoie) cases began in 1996. The victims took it for the common funnel
  or for P. flaccida, and the erythromelalgia lasted from 8 days to 5 months, in one case three years
  (en.wikipedia; ja.wikipedia). It contains acromelic acids.
