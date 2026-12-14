# Notes on the oceania plant candidates

**After review** (step 2 and the central pass). Now 95 entries (tiers 1: 21, 2: 54, 3: 20;
shrub 38, graminoid 11, forb 40, fern 5, moss 1). Superseded below: `uluhe` is in east-asia's
`urajiro` and `underground-orchid` is cut, so the fern and orchid counts are one lower;
`whisk-fern` stays; Paterson's curse is here as `patersons-curse`; `aibika`,
`hawaiian-lobelia`, `coprosma`, `lignum`, `pikopiko` and `pimelea` were added in review.
`greater-yam` and `gloriosa-lily` are now a two-way lookalike, no longer only distinct_from
(its old text, for step 3: its tubers are dug and eaten in mistake for yams). `taro` no longer
carries the name tannia.

91 entries (tiers 1: 21, 2: 51, 3: 19) in `oceania.yaml`; groups shrub 33 (36%), graminoid
11 (12%), forb 41 (45%), fern 5, moss 1. Australia has about half the entries, New Zealand
a quarter, Hawaiʻi and the rest of Polynesia, Melanesia and New Guinea the rest.

**The boundary.** The tree catalogue's oceania list already holds a lot of what would be
shrubs here: banksia (with Banksia marginata), bottlebrush, tea-tree, mānuka (with kānuka),
waratah, grass-tree, mallee, ti, pandanus, kawakawa, horopito, noni, quandong and the
cycads, and `stinging-tree` has gympie-gympie (Dendrocnide moroides) in its stands_for. All
are left out and cross-referenced where it matters (`grevillea`, `kava`, `ongaonga`,
`mountain-pepper`, `gymea-lily`, `australian-mistletoe`, `king-fern`, `kiekie`). Coconut,
waru (Hibiscus tiliaceus) and the bamboos are in other regions' tree lists; prickly pear is
in central-south-america's trees.

## Lookalike ids expected from other regions
- `tannia` (central-south-america) is linked from `taro` both ways now.
- Within this list: `taro` and `giant-taro` (cunjevoi); `poison-pea` and
  `egg-and-bacon-pea`.
- Pairs I wanted but could not make without editing another list: `murnong` with
  cosmopolitan's `cats-ear` (flatweed replaced murnong on the Victorian plains and is dug in
  mistake for it; murnong's buds nod before opening), and `pigface` with sub-saharan-africa's
  `sour-fig` (they hybridise on Australian coasts). Both are in `distinct_from` for now.
- Every id in `distinct_from` resolves as of the last checker run (`flax` is now in
  middle-east-central-asia).

## Taro, giant taro and greater yam
south-southeast-asia and I were drafting at the same time and each dropped these three in
favour of the other; their notes now record them as oceania's, so I have restored them,
folding in their names and stands_for (dasheen, arbi, gabi, keladi; Alocasia odora and
cucullata; lesser yam, ube) and `gloriosa-lily` in `greater-yam`'s distinct_from, as their
notes asked. Their lore (patra, laing, ube halaya) belongs on these entries. Whether origin
(probably South or Southeast Asia for both) should move them is in the questions.

## Left for the regions (borderline calls)
- **south-southeast-asia (now there):** sugarcane (domesticated in New Guinea; its sugar story
  is Indian and Atlantic), Nepenthes (`tropical-pitcher-plant`; New Guinea has many species),
  bird's nest fern, cogon grass (kunai, the grass of New Guinea's highland and Markham valley
  grasslands), beach spinifex (Spinifex sericeus of Australian beaches is its near twin),
  rattan (the lawyer canes, wait-a-while, of Queensland rainforest), the vireya rhododendrons,
  turmeric (ʻōlena), betel.
- **east-asia:** paper mulberry is a tree (east-asia's trees); its tapa, siapo and kapa lore is
  Polynesian and should be added there.
- **central-south-america:** sweet potato (kūmara; see lore), prickly pear (the Cactoblastis
  campaign in Queensland), lantana, bindii (Soliva sessilis, the lawn prickle of Australian
  childhood, from South America; not entered).
- **sub-saharan-africa:** kangaroo grass is `red-oat-grass`; buffel grass stays there.
- **europe-mediterranean:** gorse, broom, blackberry, ragwort, heather: the great New Zealand
  and Australian invaders, with lore below. Paterson's curse is the exception: I claimed it
  here under the invasives rule, since as purple viper's-bugloss it has little prominence at
  home and in Australia it has a name, a nickname and a honey industry (see questions).

## Lore for other regions' entries
From general knowledge, checked against Wikipedia where doubtful.
- **sub-saharan-africa:** `red-oat-grass` is kangaroo grass across Australia, the dominant
  grass of the pre-settlement grasslands and grassy woodlands of the south-east, kept by
  Aboriginal burning; its seed was ground for flour, and it is being trialled again as a
  native grain. Buffel grass's invasion of Central Australia fuels hotter fires.
- **cosmopolitan:** `bracken` is aruhe, Māori fernroot, a staple beaten and roasted;
  `cattail` is raupō (pollen cakes, pungapunga); `sow-thistle` is pūhā, still the green of
  boil-up; `common-club-rush` lore: the totora reeds of Rapa Nui (crater-lake reed boats and
  floats); `opium-poppy`: Tasmania grows a large share of the world's legal poppy alkaloids;
  `cats-ear`: flatweed, the stringhalt of horses, and murnong's replacement; `sphagnum`: New
  Zealand's West Coast harvests sphagnum for export; `black-nightshade`: pōpolo in Hawaiʻi,
  eaten and used in medicine; `ryegrass`: New Zealand's dairy pasture.
- **central-south-america:** `sweet-potato` is kūmara/ʻuala, in Polynesia before Europeans
  (the Polynesian–South American contact debate), grown by Māori in stone-walled gardens and
  stored in rua pits; the most important staple of the New Guinea highlands. `pampas-grass` is
  a pest in New Zealand, kept out by law. `lantana`: Queensland and New South Wales thickets.
- **europe-mediterranean:** `gorse` covers huge areas of New Zealand after being planted for
  hedges; `heather` was released in Tongariro National Park for grouse; `ragwort` and
  `bramble` are notifiable weeds in Australia and New Zealand; `ivy` and `mistletoe` (the
  Australian mistletoes are `australian-mistletoe`).
- **north-america:** `lupine`: Russell lupins along South Island braided rivers.
- **south-southeast-asia:** `sugarcane` was domesticated in New Guinea, and garden canes are
  still grown there; `cogon-grass` is kunai; `rattan` is the wait-a-while of Queensland;
  `tropical-pitcher-plant` has many New Guinea species.

## Big families against budget
- **Australian sclerophyll shrubs (~20):** 13 (`grevillea`, `hakea`, `shrub-wattle`,
  `emu-bush`, `boronia`, `common-heath`, `geraldton-wax`, `egg-and-bacon-pea`, `poison-pea`,
  `pituri`, `muntries`, `sturts-desert-rose`, `bush-tomato`), plus the tree catalogue's
  banksia, bottlebrush, tea-tree, waratah and grass-tree. By look: the yellow-and-red bush
  peas are one group (Dillwynia, Pultenaea, Daviesia), kept apart from the poison peas only
  because of the poison; the shrub wattles are one entry for wattleseed and witchetty bush;
  Grevillea and Hakea split because Hakea keeps woody fruits. Correa, Isopogon and
  Petrophile (drumsticks), smokebush, geebung (Persoonia), mint bush and Hibbertia were cut.
- **Orchids (~2–3):** 4 (`cooktown-orchid` for the epiphytic Dendrobium, `greenhood` for the
  ground orchids with the spider orchids folded in, `hammer-orchid`, `underground-orchid`).
  One over; the underground orchid is the one to cut.
- **Asteraceae (~2):** 3 (`paper-daisy`, `murnong`, `vegetable-sheep`).
- **Legume herbs (~2):** 2 (`sturts-desert-pea`, `darling-pea`).
- **Succulents (~2):** 2 (`pigface`, `parakeelya`).
- **Wild grasses (~7):** 7 (`spinifex`, `mitchell-grass`, `native-millet`, `snow-tussock`,
  `toetoe`, `pili-grass`, `pitpit`); kangaroo grass is `red-oat-grass`.
- **Sedges and rushes (~2):** 3 (`pingao`, `bush-onion`, `button-grass`) plus `lomandra`,
  grass-like but not a sedge. Gahnia (cutty grass) and Eleocharis dulcis cut.
- **Tropical forest understory (~2):** `ant-plant`, `giant-taro`, `red-ginger`,
  `shampoo-ginger`, `kava` arguably; gympie-gympie is the tree list's.
- **Ferns (~4):** 5 (`nardoo`, `elkhorn-fern`, `king-fern`, `uluhe`, `whisk-fern`); the
  silver fern and mamaku are trees. One over; uluhe or whisk fern can go.
- **Pondweeds and small aquatics (~1):** `water-ribbons`, with `giant-water-lily`.
- **Mosses:** 1 (`dawsonia`).
- Also cut: Hawaiian lobelias (Clermontia, Cyanea; striking, many extinct), ʻākia (fish
  poison), mokihana, aibika (Abelmoschus manihot, Melanesia's main leaf vegetable), Gahnia,
  rangiora, the Campbell Island megaherbs (Pleurophyllum, Bulbinella rossii), NZ edelweiss,
  mulla-mulla, bloodroot (Haemodorum, also an id clash with north-america's `bloodroot`).

## Questions for the designer
- **Taro and greater yam**: origin (South or Southeast Asia) against Pacific lore (Hāloa
  and poi, Abelam and Trobriand yams). I kept them here; south-southeast-asia agrees but
  flags it too.
- **Paterson's curse** claimed for oceania under the invasives exception; send it to
  europe-mediterranean if the bar is higher.
- **Silversword as `shrub`.** It is a rosette on a short woody stem; the silversword alliance
  runs from cushions to trees. `forb` would also be defensible.
- **Pili grass** is pantropical; I took it for Hawaiian thatch and the Queensland speargrass
  country, as no other region claimed it.
- **Lookalike pairs across lists** need the other list's owner to add the back link
  (`murnong`–`cats-ear`, `pigface`–`sour-fig`).

## Discoveries worth flagging
- **Poison peas make 1080**: Gastrolobium makes the same fluoroacetate used in poison baits,
  and Western Australia's native animals tolerate it where introduced ones die.
- **Nicotiana benthamiana**, a desert tobacco chewed in Central Australia, is now the standard
  laboratory plant for making proteins and vaccines.
- **Corkwood plantations** in Queensland supply much of the world's scopolamine.
- **The underground orchid** flowers below the soil and was found by a farmer's plough.
- **Nardoo** killed Burke and Wills by thiaminase, not by want of food.
- **Kava** is sterile: every plant is a clone spread by people.
