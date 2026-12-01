# Step-2 review: east-asia

`east-asia.yaml`: 50 entries at step 1, 48 after the central merges (`king-oyster`,
`green-cracking-russula` removed), 48 now (tiers 1: 11, 2: 23, 3: 14). The assigned Mycena chlorophos
was added and then removed on instruction: it went into south-southeast-asia's `glowing-bonnet`, and its
Japanese lore is in section B.

## A. Changes made
- **Retag:** `bamboo-red-ball` parasite -> mould (the pink stroma is the fungus itself, not host
  damage). The other host-borne entries were checked and kept: `bakanae`, `jiaobai-smut`,
  `japanese-oak-wilt`, `caterpillar-fungus` and `cicada-flower` stay parasite; `rice-blast` stays mould.
- **Mixed cultures:** `qu` now has a descriptive `scientific` (qu starter community) and lists its members
  in `stands_for` (Rhizopus oryzae, Mucor, Aspergillus, Monascus, Saccharomycopsis fibuligera,
  S. cerevisiae, lactic acid bacteria and Bacillus). It also gains `distinct_from: ragi`. `katsuobushi-mould`
  and `tofu-mould` were already `group` with a main organism. No other entry is a consortium.
- **Merges absorbed:**
  - `rice-blast` (from south-southeast-asia): names neck blast, rotten neck, wheat blast; the wheat
    lineage in `stands_for`; `distinct_from: rice-brown-spot`; tier 2 -> 1; `why` now has the 85 countries,
    the 60 million people and wheat blast in Bangladesh in 2016.
  - `fu-ling` (from north-america's `tuckahoe`): now `rank: group`. Names tuckahoe and Indian bread are added,
    and the stray name "fu-ling (American relative)" is dropped. `stands_for` now holds Pachyma hoelen (the
    basionym), Wolfiporia cocos (the tuckahoe, a member species; basionym Sclerotium cocos) and W. extensa
    (an American name that Ginns treated as W. cocos; GBIF accepts both). On the naming: Fries
    (1822) already kept the Chinese Pachyma hoelen apart from the American Sclerotium cocos. Wu et al. (2020,
    Front. Microbiol.) neotypified P. hoelen and showed by multigene phylogeny that it is a separate species
    from the North American fungus; genome comparisons agree. The current name is Wolfiporia hoelen (Fr.)
    Y.C. Dai & V. Papp, 2021, and GBIF accepts it. W. cocos and W. extensa are names of the American tuckahoe
    and are misapplied to fu ling (Papp & Dai 2022, Mycology 13:207, PMID 35938080). The two look alike, have
    the same habit and are used alike, so under the separate-range rule they are one entry. The north-america
    reviewer cited a 2025 genome paper that dates the split to about 48.5 Ma (Xie et al., Plant Physiol.
    Biochem., PMID 40543148), and I checked it against the abstract. `why` says this.
  - `reishi` (from north-america's `hemlock-varnish-shelf`, merged by that reviewer): names hemlock varnish
    shelf and hemlock reishi; Ganoderma tsugae and G. oregonense in `stands_for` (both GBIF-accepted).
    Wikipedia says G. tsugae "closely resembles" G. lucidum and is used for the same teas and extracts, with
    the conifer host the only tell. `why` now mentions both stand-ins, and the host line reads "at stumps,
    mostly of hardwoods".
  - `cloud-ear` (from oceania's `hakeke`): names hakeke, Taranaki wool and pepeiao; inclusion `product`;
    `why` now has the 1870s–1950s New Zealand export trade to China begun by Chew Chong.
- **Reishi:** `scientific` stays Ganoderma sichuanense. This is verified: Du et al. 2023 (J. Fungi 9:323)
  re-examined the holotype and made G. lingzhi a later synonym, and GBIF agrees. The European G. lucidum
  goes into `stands_for` under the separate-range rule (same lacquered stalked bracket, same use), and `why`
  is reworded to match.
- **Fixed:** `shii-torch-mushroom` was called "green pepe (Hachijo)", but green pepe is the Ogasawara name
  for Mycena chlorophos. It is replaced with the Hachijō name hato-no-hi ("pigeon's fire"). Its `why`
  wrongly said "tiny white, glows all over": the cap is purple-brown and the gills and stem glow (ja.wikipedia,
  after Corner's description). It is found only in Japan.
- **Addition: none.** Mycena chlorophos was added and then removed (see the header). `shii-torch-mushroom`
  now names `glowing-bonnet` in `distinct_from`.
- **Back-links:** none were missing. Every entry elsewhere that names one of these ids as a lookalike is
  named back (`black-truffle` <-> `chinese-black-truffle`; the rest are internal).
- **Dangling:** none. `blackening-brittlegill` and `tawny-funnel` now exist in europe-mediterranean.
  There are no self-references or duplicates.
- Header recomputed and the file parses.

## B. Notes for other lists
- **europe-mediterranean poison-funnel / east-asia dokusasako: a missed merge.** Paralepistopsis amoenolens
  and P. acromelalga are sister species. Both are tawny funnel caps that fruit in autumn and cause the same
  acromelalgia, so the separate-range rule makes them one entry. Japan's is the classic case (acromelic acid
  takes its name from it). I left `dokusasako` in place; the designer should choose which id survives.
  Either way, the survivor takes `tawny-funnel` and `trooping-funnel` as lookalikes.
- **europe-mediterranean king-oyster:** add Pleurotus tuoliensis (bailinggu, the pure-white king oyster on
  Ferula from Tuoli, Xinjiang; a premium Chinese crop; GBIF accepts the name) to `stands_for`. Add eringi
  (Japan), saesongi (Korea) and bailinggu to `names`. Lore from the removed east-asia entry: wild from the
  Mediterranean to Central Asia, it is a mass crop of Korea, Japan and China.
- **europe-mediterranean greencracked-brittlegill:** add the names qing tou jun and quilted green russula.
  Lore from the removed east-asia entry: one of Yunnan's best-loved market mushrooms, where a green cap means
  checking for the death cap's ring and volva.
- **cosmopolitan (and notes-cosmopolitan, notes-europe-mediterranean):** the name for reishi is Ganoderma
  sichuanense, not G. lingzhi (Du et al. 2023, J. Fungi 9:323; GBIF lists G. lingzhi as a synonym). The
  European G. lucidum and the American G. tsugae are now in `reishi`'s `stands_for`, so a separate
  G. lucidum entry should not be added. The `distinct_from` reishi lines in `artists-conk` and `basal-stem-rot`
  still read correctly. North-america also suggests the American hardwood reishis (G. sessile, G. curtisii);
  I have not verified those, so they are not added yet.
- **cosmopolitan lookalike back-links:** add `moonlight-mushroom` to `oyster-mushroom` (it is Japan's most
  common mushroom poisoning, mistaken for oyster and shiitake), `east-asian-death-cap` to `grisette`, and
  `poison-fire-coral` to `scarlet-caterpillarclub` (mistaken for cordyceps or reishi in Japan and Korea).
  The links run one way at present.
- **cosmopolitan stands_for (separate-range rule; all names GBIF-accepted):** `death-cap` + Amanita
  subjunquillea (East Asian, olive-yellow, deadly); `destroying-angel` + Amanita exitialis (the Guangzhou
  destroying angel, many deaths in southern China); `panther-cap` + Amanita ibotengutake (Japan; ibotenic acid
  takes its name from it); `cauliflower-fungus` + Sparassis latifolia (cultivated as hanabiratake in Japan and
  Korea). Lactarius hatsudake (hatsutake) has wine-red milk, so it is lore for `saffron-milkcap` rather than
  a member.
- **europe-mediterranean stands_for:** `porcini` + Boletus bainiugan (Yunnan's niuganjun, sold as Chinese
  porcini); `caesars-mushroom` + Amanita caesareoides (Japanese tamagotake, the Far East); `poplar-fieldcap` +
  Cyclocybe chaxingu (cha shu gu, the "tea-tree mushroom", a large Chinese crop; Agrocybe chaxingu in GBIF).
- **europe-mediterranean ash-dieback:** add as lore that it is native and nearly harmless on Manchurian ash
  (`manchurian-ash` is a tree id), which is how its East Asian origin was found.
- **south-southeast-asia glowing-bonnet: Japanese lore for Mycena chlorophos.** Add the names yakōtake
  (夜光茸, "night-light mushroom") and green pepe (the Ogasawara name, used in tourism; the east-asia list had
  wrongly given it to M. lux-coeli, now fixed). Its type is from Japan: Charles Wright collected it in the
  Bonin Islands in October 1854 on the North Pacific Exploring Expedition, and Berkeley & Curtis described it
  in 1860. Agaricus cyanophos, collected nearby a few weeks later, is a synonym, and Desjardin et al.
  lectotypified it in 2010. On Hachijō-jima and in the Bonins it grows mainly on the rotting leaf stalks of the
  pygmy date palm (Phoenix roebelenii); elsewhere in Japan it grows on Livistona, bamboo and dead broadleaf
  wood, from Sendai southwards on the Pacific side. On Hachijō it fruits only in the rainy spells (June–July,
  September–October) at about 88% humidity, usually the day after rain. The Hachijō Visitor Center features
  it, and it is a draw for glowing-mushroom night walks. A cap glows for about three days. About ten caps give
  enough light to read small print, and it is often called Japan's brightest mushroom. It is getting scarcer
  in Japan as its habitat shrinks. It first fruited in cultivation at Hiroshima Botanical Garden in 2009, and
  growing kits are now sold. It is not toxic, but watery and musty, so it is not eaten. Japanese work found
  its luminescence substrate (hispidin, at Nagoya University). It was on a Samoan stamp (1985). It smells of
  ammonia. To tell it apart: a pale grey, very slimy cap; cap and gills glow, the stem hardly at all; a disc at
  the stem base. Sources: en.wikipedia (Mycena chlorophos) and ja.wikipedia (ヤコウタケ).
- **east-asia shii-torch-mushroom vs south-southeast-asia glowing-bonnet: keep them separate.** A player can
  tell them apart without a microscope. M. lux-coeli has a dry, powdery, purple-brown bell cap 1.5–2.5 cm
  across, gills edged purple-brown, and a stem without a basal disc. Its gills and stem glow, and it grows on
  rotting shii (Castanopsis) trunks. The glowing bonnets (M. chlorophos, M. illuminans and kin) have pale grey
  to white, very slimy caps. Their cap and gills glow, the stem hardly at all, and they grow on twigs, leaf
  litter and palm stalks. Cap colour, slime, which parts glow, and substrate all differ, and ja.wikipedia
  separates the two by these tells. They are not one look split by range, so the separate-range rule does not
  apply (they also grow together on Hachijō). `glowing-bonnet` should name `shii-torch-mushroom` in
  `distinct_from` (I added the reverse).
- **south-southeast-asia tub-tao-bolete / oceania salmon-gum-bolete:** they share the names "tropical black
  bolete" and "salmon gum mushroom" and the same 80 cm and 29 kg record. They look like one fungus split by
  range. Phlebopus portentosus is the one cultivated in Yunnan (black niuganjun), so the record probably
  belongs to only one of the two names. Reconcile them, or merge them under the separate-range rule.
- **north-america white-matsutake:** central-south-america's Mexican matsutake (Tricholoma mesoamericanum,
  white, exported to Japan) fits this entry better than the brown Asian `matsutake`.
- **Missing everywhere:** (1) kombucha. Spec "Mixed cultures" names it as an example, and the
  europe-mediterranean and middle-east-central-asia notes both pass it to east-asia. Its Manchurian origin is
  legend only, and the rubbery pellicle is what a player sees. The designer should decide whether it is
  cosmopolitan (spread by people) or east-asia. (2) The umbrella polypore (Polyporus umbellatus, zhuling):
  Holarctic, a major Chinese medicine whose sclerotia are dug, and an edible in Europe and North America. A
  cosmopolitan candidate.

## C. Lore for step 3
- rice-blast: (merged from south-southeast-asia) "The worst disease of rice, in 85 countries: grey
  spindle-shaped leaf lesions and rotted necks that drop the ear, destroying enough rice each year to feed some
  60 million people; a wheat-adapted lineage from Brazil reached Bangladesh in 2016." Names neck blast, rotten
  neck, wheat blast. (from merges.md)
- rice-blast: rice blast crossed hosts, and wheat blast went from Brazil to Bangladesh in 2016. The Bengal
  famine of 1943 is tied to brown spot (`rice-brown-spot`), not blast; the two are told apart by lesion shape.
  The one-fungus-one-name rule gives Pyricularia oryzae, not Magnaporthe. (from notes-south-southeast-asia.md)
- fu-ling: (merged from north-america's tuckahoe) "A buried, bark-skinned sclerotium as big as a coconut on
  the roots of southern pines, white and starchy inside, dug and eaten as 'Indian bread' by some Native
  American peoples of the South." Names tuckahoe, Indian bread, China root, poria. (from merges.md)
- fu-ling: the Chinese W. hoelen genome (strain XJ28, 59.87 Mb) diverged from the American strain MD104
  about 48.5 Ma; CYP5035D1C31 makes its pachymic acid (Xie et al. 2025, PMID 40543148). (from
  review/north-america.md, verified)
- fu-ling: Wikipedia treats Wolfiporia extensa (W. cocos, Poria cocos) as one species, but a Pachyma split of
  the Asian fungus has been proposed. It has since been made: W. hoelen versus the American W. cocos (Papp &
  Dai 2022). Fries described the two apart in 1822, and Murrill confirmed this from a Chinese drug-store
  specimen (1917). (from notes-north-america.md, completed from Papp & Dai 2022)
- cloud-ear: (merged from oceania's hakeke) "Brown rubbery ears with a velvety back, first described from
  Oʻahu; from the 1870s to the 1950s New Zealanders gathered it from bush logs for export to China, a trade
  begun in Taranaki by the merchant Chew Chong. Eaten across the Pacific and Southeast Asia as wood ear."
  Names hakeke, hairy wood ear, black wood ear, Taranaki wool, pepeiao. (from merges.md; also
  notes-oceania.md)
- cloud-ear: the Southeast Asian jamur kuping (Indonesia), nấm mèo (Vietnam) and tainga ng daga
  (Philippines) are mostly the cloud ear, not the jelly ear. (from notes-south-southeast-asia.md, addressed to
  `jelly-ear`)
- glowing-bonnet (now holding Mycena chlorophos): Japan's glowing M. chlorophos also lives on Pacific islands
  and in northern Australia (notes-oceania.md); its cultural home is Hachijō-jima, but it is common in
  Malaysia and Indonesia (notes-south-southeast-asia.md). The full Japanese lore is in section B.
- shii-torch-mushroom: (research) It was found on Hachijō-jima in 1950 by Haneda Yata and described by Corner.
  It is now also recorded from Miyake-jima, Kii, Kyushu, Amami, Yakushima and Okinawa, and is endemic to Japan.
  The Hachijō name before description was hato-no-hi; Imazeki proposed the name "Hachijō yakōtake". It grows
  on rotting Castanopsis sieboldii (`shii`). (ja.wikipedia シイノトモシビタケ)
- caterpillar-fungus: yarsagumba (Nepal), yartsa guenboob (Bhutan). Nepal legalised collection in 2001. Seven
  harvesters were killed in Manang in 2009 and 19 villagers convicted in 2011. In the civil war, Maoists and
  government forces fought over the trade. In Indian villages one fungus was worth more than a day's wage
  (BBC, 2012). (from notes-south-southeast-asia.md)
- caterpillar-fungus: oceania's `vegetable-caterpillar` (Ophiocordyceps robertsii, āwheto) names it in
  `distinct_from`. (from notes-oceania.md)
- caterpillar-fungus: cosmopolitan's `scarlet-caterpillarclub` (Cordyceps militaris) is grown on grain in
  China and sold as a cheap stand-in. Cosmopolitan suggested south-southeast-asia might own the entry (it is
  Himalayan), but it stays here. (from notes-cosmopolitan.md)
- matsutake: Bhutan's matsutake festivals (Ura in Bumthang, Genekha). Given from memory; verify.
  (from notes-south-southeast-asia.md)
- matsutake: European matsutake (Scandinavia) is the same species, so it is lore here. (from
  notes-europe-mediterranean.md)
- matsutake: the Mexican matsutake (Tricholoma mesoamericanum) is exported to Japan. It is lore here or on
  `white-matsutake`; see section B. (from notes-central-south-america.md)
- matsutake: the American T. murrillianum is a separate entry (`white-matsutake`). When pine wilt cut Japan's
  harvest, Pacific Northwest exports became a rural industry. (from notes-north-america.md and the
  north-america yaml)
- reishi: true Ganoderma lucidum is European, and the Asian reishi is not it (now in `stands_for`). (from
  notes-europe-mediterranean.md)
- reishi: Ganoderma is used medicinally in Ghana and DR Congo (for impotence). (from notes-sub-saharan-africa.md)
- reishi: (merged from north-america's hemlock-varnish-shelf) "Lacquered red-brown fans with a white rim on
  dead hemlock and other conifers; the North American reishi, picked and sold for the same teas and
  extracts." The soft young margin can be sautéed (Wikipedia, G. tsugae). If the conifer host counts as a
  visible tell, the designer may restore it as an entry. (from review/north-america.md)
- reishi: named in `distinct_from` by `artists-conk` (cosmopolitan) and `basal-stem-rot`
  (south-southeast-asia, the oil-palm Ganoderma). (from notes-cosmopolitan.md, notes-south-southeast-asia.md
  and the yamls)
- bamboo-fungus: used in DR Congo love magic, to sow discord between lovers, and medicinal there. (from
  notes-sub-saharan-africa.md, addressed as `bridal-veil-stinkhorn`)
- red-yeast-rice: Philippine angkak colours burong isda (fermented rice and fish) red. (from
  notes-south-southeast-asia.md)
- koji: Indonesian kecap and tauco are Aspergillus ferments. (from notes-south-southeast-asia.md)
- qu: south-southeast-asia's `ragi` is the sister starter: dry rice-flour cakes with a yeast, Amylomyces and
  Mucor. Its Rhizopus moulds are under `tempeh-mould`, and in India "ragi" also means finger millet. (from
  notes-south-southeast-asia.md)
- golden-oyster: it has escaped cultivation into US forests. (from notes-north-america.md)
- chinese-black-truffle: a lookalike of `black-truffle` for market fraud (a harmless double); Périgord truffle
  prices make the substitution worthwhile. (from notes-europe-mediterranean.md, which calls it
  `chinese-truffle`)
- dokusasako: it is the sister of europe-mediterranean's `poison-funnel` (P. amoenolens, the Maurienne
  acromelalgia cases: weeks to months of burning pain in the hands and feet). See the merge in section B.
  (from notes-europe-mediterranean.md and the europe-mediterranean yaml)
- shiitake: central-south-america's `yanomami-mushroom` (Lentinula raphanica) names it in `distinct_from`.
  (from notes-central-south-america.md)
- reishi, shiitake, matsutake, koji, red-yeast-rice, snow-fungus, cloud-ear, caterpillar-fungus: cosmopolitan
  left all of these to east-asia, and all are here. (from notes-cosmopolitan.md)
- king-oyster (now europe-mediterranean) and bailinggu: Pleurotus tuoliensis goes to east-asia as a major
  Chinese crop. It went with the king-oyster merge instead; see section B. (from
  notes-middle-east-central-asia.md)
