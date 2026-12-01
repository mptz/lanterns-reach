# Step-2 review: cosmopolitan

130 entries before, 132 after (tiers 1: 35, 2: 70, 3: 27).

## A. Changes made

- **Retag:** `panama-disease` `mould` -> `parasite` (a wilt; the host's damage is what shows). Every other
  pathogen already matched the mould/parasite rule. Rusts, mildews, tar spot, noble rot and potato blight
  (white sporulation on the leaf lesions) stay `mould`. Chestnut blight (cankers), Dutch elm disease (wilt),
  ergot, chytrid, the insect killers and witches' broom stay `parasite`. Nothing needed `microfossil` or `null`.
- **No merges into cosmopolitan ids** in merges.md, and no range-only duplicates within the list. No fossils, so
  `status` is unchanged.
- **stands_for absorbed from regional notes** (all names checked on GBIF as accepted; `rank` set to `group`
  where an entry had been `species`):
  - `oyster-mushroom`: + Pleurotus opuntiae, P. australis.
  - `honey-fungus`: + Armillaria luteobubalina, A. novae-zelandiae.
  - `king-alfreds-cakes`: + Daldinia eschscholtzii.
  - `saffron-milkcap`: + Lactarius sanguifluus, L. hatsudake.
  - `cauliflower-fungus`: + Sparassis latifolia.
  - `destroying-angel`: + Amanita exitialis.
  - `death-cap` (now `group`): + A. subjunquillea.
  - `panther-cap`: + A. ibotengutake.
  - `giant-puffball` (now `group`): + Langermannia wahlbergii.
  - `barometer-earthstar`: + Astraeus odoratus, A. asiaticus, with the name *het thob*. Raised to tier 2,
    `edible` and `cultural` added and `why` extended, as south-southeast-asia asked.
- **Back-links added** (all reciprocal):
  - `death-cap`: greencracked-brittlegill, gurumelo, coccora, marbled-death-cap, slender-caesar.
  - `destroying-angel`: caesars-mushroom, gurumelo, ovoid-amanita, paddy-straw-mushroom, slender-caesar.
  - `fly-agaric`: yema-amanita, coccora.
  - `grisette`: latin-american-death-cap, east-asian-death-cap.
  - `galerina`: aztec-psilocybe, landslide-mushroom, zapotec-psilocybe, flying-saucer-mushroom, subs.
  - `deadly-conocybe`: mexican-psilocybe.
  - `oyster-mushroom`: moonlight-mushroom, ghost-fungus.
  - `chicken-of-the-woods`: jack-o-lantern.
  - `scarlet-caterpillarclub`: poison-fire-coral.
  - `earthball`: black-truffle.
  - `yellowfoot`: deadly-webcap.
  - `fibrecap`: st-georges-mushroom.
  - `livid-pinkgill`: aborted-entoloma.
  - `field-mushroom`: marbled-death-cap.
  - `yellow-stainer`: almond-mushroom.
  - `false-parasol`: termite-mushroom.
- **Dangling refs:** none in the original list. Links I had just added to `american-caesars-mushroom` and to
  `pacific-golden-chanterelle` / `eastern-chanterelle` were removed again, because parallel reviewers merged
  those entries (into central-south-america's `yema-amanita` and europe-mediterranean's `chanterelle`, which
  already link `fly-agaric` and `false-chanterelle`).
- **Additions:** `stemonitis` (chocolate tube slime, genus, slime-mould, tier 2, striking and prehistoric) and
  `flowerpot-parasol` (Leucocoprinus birnbaumii, agaric, tier 2, striking, poisonous and well-known).
- **Not added:** a general sooty mould (see B). Two link requests were declined:
  - `false-chanterelle` -> `jack-o-lantern` (europe-mediterranean asked). Both are chanterelle lookalikes, but
    nobody forages one for the other, and jack-o-lantern doesn't link back.
  - `death-cap`/`destroying-angel` -> `coccora`/`american-caesars-mushroom` beyond what those entries reciprocate.
- Header recomputed by script; file parses.

## B. Notes for other lists

- **Designer decision: the pathogen-origin rule.** Six pathogens are still in cosmopolitan although each has a
  homeland or a regional story. Under "goes to the region it came from, where its lore is", candidates to move:
  - `coffee-rust` (Hemileia vastatrix): East African origin, around Lake Victoria (1861). The big story is
    Ceylon (1867–1890, coffee to tea), so south-southeast-asia or sub-saharan-africa.
  - `panama-disease`: Southeast Asian origin with the bananas. The Gros Michel story is Central American, so
    south-southeast-asia or central-south-america.
  - `chestnut-blight`: from East Asia. Its story is the American chestnut, so north-america.
  - `potato-blight`: from Mexico or the Andes. Its story is Ireland, so europe-mediterranean.
  - `dutch-elm-disease` (Asia; Europe and North America) and `chytrid` (Korean origin; worldwide declines)
    have no single home and can reasonably stay.

  The regions resolved the same conflict by lore, not by origin: europe-mediterranean took grape downy mildew and
  plane canker, north-america took white pine blister rust. I haven't moved anything, since that means editing
  other lists.
- **Designer decision: pantropical.** `golden-cap` (Psilocybe cubensis) is pantropical, and by the pantropical rule
  it would go to central-south-america (Mazatec San Isidro; described from Cuba) with Thai and Balinese lore added.
  It is left in cosmopolitan because cultivation has made it worldwide. `false-parasol` reaches warm-temperate
  lawns everywhere, so it stays.
- **oceania beech-sooty-mould:** a general sooty mould was not added. It looks the same (a black film on honeydew),
  and by the separate-range rule it is the same entry. Suggest oceania broaden `beech-sooty-mould` to all sooty
  moulds:
  - stands_for: Capnodium, Scorias, Aethaloderma, Trichomerium, after Wikipedia "Sooty mold".
  - lore: on citrus, mango and tea leaves, under aphid-infested lime and pecan trees.
  - Or the designer moves it here as `sooty-mould`, with the NZ beech honeydew as its lore.
  - Requested by south-southeast-asia's notes.
- **east-asia:** Amanita exitialis is now in `destroying-angel`'s stands_for and A. subjunquillea in `death-cap`'s.
  south-southeast-asia suggested east-asia add them, so don't add them as separate entries. Sparassis latifolia
  (`cauliflower-fungus`), L. hatsudake (`saffron-milkcap`) and A. ibotengutake (`panther-cap`) are likewise absorbed.
- **central-south-america yema-amanita:** now stands for A. jacksonii (the American Caesar's). North-america's
  notes wanted it linked to `destroying-angel` (white egg stage). If you agree, add `destroying-angel` to its
  lookalikes and I'd reciprocate.
- **europe-mediterranean tree-moss:** middle-east-central-asia's note that *Pseudevernia furfuracea* was ground
  into bread flour in 19th-century Cairo was addressed to `old-mans-beard`. It is the tree-moss species, so the lore
  belongs on `tree-moss`.
- **sub-saharan-africa maize-ear-rot:** offered to cosmopolitan. Fumonisin was discovered in South Africa, which is
  homeland lore, so it is better left where it is.
- **sub-saharan-africa sorghum-ergot vs `ergot`:** the pearl-millet ergot (Claviceps fusiformis) is kept as lore on
  `ergot`, not in stands_for, so it stays consistent with sorghum ergot having its own entry. If the designer groups
  grass ergots by symptom, both fold into `ergot`.

## C. Lore for step 3

### Merges (from merges.md)
- oyster-mushroom: the king oyster (europe-mediterranean) is distinct: a thick-stemmed solitary mushroom on
  umbellifer roots in open ground, not shelves on wood (from merges.md, east-asia and middle-east-central-asia
  king-oyster).
- oyster-mushroom, chicken-of-the-woods: the eastern jack-o'-lantern (now in `jack-o-lantern`) causes most American
  chanterelle-type poisonings and links to both (from merges.md, north-america:eastern-jack-o-lantern).
- bakers-yeast: kefir grains are rubbery curds, not a powder or paste (from merges.md, kefir-grains).
- tinder-fungus: agarikon is chalky and on larch; the tinder fungus is grey, hoof-shaped and on broadleaves (from
  merges.md, agarikon).
- jelly-ear: the hairy cloud ear (hakeke, Auricularia cornea) is thicker, with a velvety back; New Zealand exported it
  to China in 1870s–1950s (from merges.md, oceania:hakeke).

### By entry
- aflatoxin-mould: Iranian pistachios are the textbook aflatoxin crop; EU border rejections are routine (from
  notes-middle-east-central-asia.md).
- aflatoxin-mould: Kenya 2004, acute aflatoxicosis from home-stored maize, 125 deaths (from notes-sub-saharan-africa.md).
- bakers-yeast: ferments Andean chicha (maize) and cacao beans; pulque is mainly bacterial (Zymomonas) with yeasts
  (from notes-central-south-america.md).
- bakers-yeast: sake yeast (Kyokai strains); the Tibetan lager-yeast link (from notes-east-asia.md).
- bakers-yeast: sherry's flor is a film of S. cerevisiae strains on wine (a strain, so a note) (from
  notes-europe-mediterranean.md).
- bakers-yeast: earliest wine from Neolithic Georgia (Gadachrili Gora, about 6000 BC), still made in buried clay qvevri;
  beer and wine residues at Godin Tepe, Iran, 4th millennium BC; Mesopotamian beer goddess Ninkasi (from
  notes-middle-east-central-asia.md).
- bakers-yeast: Vegemite (Melbourne, 1922) is made from spent brewer's yeast (from notes-oceania.md).
- bakers-yeast: sorghum beer (umqombothi, chibuku), palm wine, Ethiopian tej and injera rely on wild yeasts; injera's
  starter (ersho) species unconfirmed (from notes-sub-saharan-africa.md).
- barometer-earthstar: Thai market het pho / het thob (Astraeus odoratus, A. asiaticus) collapsed in; costly as it
  cannot be cultivated; eaten young and boiled. Sal-forest phutka / rugra of Chhattisgarh and Jharkhand probably the
  same group (unconfirmed) (from notes-south-southeast-asia.md).
- birch-bolete: Russian podberezovik (from notes-europe-mediterranean.md).
- bitter-oyster: 'foxfire', the Appalachian glowing wood; foxfire lit the gauges of Bushnell's submarine Turtle (1775)
  (from notes-north-america.md).
- black-aspergillus: dominates the pile-fermentation of ripe Pu'er tea (from notes-east-asia.md).
- black-morel: picker camps follow western burns (from notes-north-america.md).
- blue-cheese-mould: Roquefort ripened in the Combalou caves (from notes-europe-mediterranean.md).
- brettanomyces: Belgian lambic and gueuze (from notes-europe-mediterranean.md).
- brettanomyces: the most abundant yeast in traditional Kyrgyz kumis (mare's milk, 0.7–2.5% alcohol; Herodotus's
  Scythians, Rubruck's 'cosmos'), with Monosporozyma (ex Kazachstania) unispora; kumis has no single organism, so no
  entry (from notes-middle-east-central-asia.md).
- brown-roll-rim: the mycologist Julius Schäffer died after eating it in 1944 (from notes-europe-mediterranean.md).
- button-mushroom: Kennett Square, Pennsylvania, grows about half the US crop (from notes-north-america.md).
- button-mushroom: Solan, Himachal Pradesh, calls itself India's "Mushroom City" (from notes-south-southeast-asia.md).
- cauliflower-fungus: East Asian Sparassis latifolia (hanabiratake) cultivated in Japan and Korea (from notes-east-asia.md).
- chaga: Russian folk tea; Solzhenitsyn's Cancer Ward (from notes-europe-mediterranean.md).
- chestnut-blight: came from East Asia, where native chestnuts tolerate it (from notes-east-asia.md).
- chicken-of-the-woods: L. gilbertsonii on eucalyptus in California often causes gastric upset (from
  notes-north-america.md).
- chicken-of-the-woods: jack-o-lantern is a lookalike (from notes-europe-mediterranean.md, notes-north-america.md).
- chytrid: Panamanian golden frogs survive only in captivity; Monteverde's golden toad vanished from 1989, chytrid a
  suspected cause (from notes-central-south-america.md).
- chytrid: genetic work traces Bd's origin to the Korean peninsula (from notes-east-asia.md).
- chytrid: described in 1998 from dying frogs in Queensland and Panama; drove several Australian frogs extinct (from
  notes-oceania.md).
- chytrid: the earlier "out of Africa" hypothesis (spread with the Xenopus trade; earliest case a 1938 X. laevis), a
  good red herring for lore (from notes-sub-saharan-africa.md).
- coffee-rust: the 2012–13 epidemic swept Central American plantations (from notes-central-south-america.md).
- coffee-rust: first reported in Ceylon in 1867, named from Ceylon material in 1869 ("Devastating Emily"); by 1890 it
  had destroyed Ceylon's coffee and the estates turned to tea, perhaps why Britain drinks tea (from
  notes-south-southeast-asia.md).
- coffee-rust: of East African origin; first reported around Lake Victoria in 1861, in Congo by 1918, West Africa in the
  1950s (from notes-sub-saharan-africa.md).
- common-puffball, giant-puffball: the circles painted round the base of Blackfoot tipis are 'dusty stars', puffballs
  (from notes-north-america.md).
- common-puffball, giant-puffball: Māori ate young puffballs (pukurau); check before adding (from notes-oceania.md).
- crottle: dyed Harris tweed (from notes-europe-mediterranean.md).
- death-cap: Emperor Charles VI's death in 1740 after a dish of mushrooms (Voltaire: it "changed the destiny of
  Europe"); Claudius's death (AD 54) is traditionally a poisoned dish of caesars-mushroom (from
  notes-europe-mediterranean.md).
- death-cap: now with native coast live oak in California; 14 poisoned in the Bay Area in Dec 2016 (from
  notes-north-america.md).
- death-cap: two deaths in Canberra (New Year 2012, gathered under city oaks); the 2023 Leongatha (Victoria) beef
  Wellington poisoning, three dead, Erin Patterson convicted 2025 (from notes-oceania.md).
- death-cap: under planted oaks and pines in the Western Cape; a Tanzanian market study shows it beside paddy straw as a
  warning (from notes-sub-saharan-africa.md).
- death-cap: Amanita subjunquillea belongs here (from notes-east-asia.md); slender-caesar is a lookalike (Lao and Hmong
  poisonings in North America) (from notes-south-southeast-asia.md).
- destroying-angel: Amanita exitialis (Guangzhou destroying angel) causes many deaths in southern China (from
  notes-east-asia.md).
- destroying-angel: A. virosa is the main killer in western Iran; Kermanshah's 2018 cyclopeptide outbreak, 283 patients
  and 8 deaths; 92.5% of the province's 2014–18 cases in spring (PMID 36163273; Karami Matin et al., Front Public Health
  2022) (from notes-middle-east-central-asia.md).
- destroying-angel: A. bisporigera is the main deadly mushroom of the East (from notes-north-america.md).
- dutch-elm-disease: came from East Asia, where native elms tolerate it (from notes-east-asia.md).
- dyeball: Aboriginal people put tarry young Pisolithus on wounds and ate very young ones in need; a major eucalypt
  partner (from notes-oceania.md).
- ergot: St Anthony's fire in medieval Europe; LSD first made from it in Basel (1938); the 1951 Pont-Saint-Esprit
  poisoning often blamed on it, but disputed (from notes-europe-mediterranean.md).
- ergot: the pearl-millet (bajra) ergot of India, Claviceps fusiformis, a separate host species (from
  notes-south-southeast-asia.md).
- false-morel: sold in Finland with mandatory preparation warnings (from notes-europe-mediterranean.md).
- false-parasol: the poisonous mushroom most often eaten in North America (lawns of the South and Midwest) (from
  notes-north-america.md).
- false-parasol: listed as edible in Republic of Congo and Nigeria records (FAO, Boa 2004); it mimics termite-mushroom
  (from notes-sub-saharan-africa.md); Chlorophyllum poisonings in Malaysia (same notes, addressed to termite-mushroom).
- fly-agaric: Bernard Lowy (Mycologia, 1974) recorded Quiché Maya beliefs linking it to the thunderbolt in highland
  Guatemala; the yellow-orange form in Mexican pine woods is the confusion for yema-amanita (from
  notes-central-south-america.md).
- fly-agaric: Siberian shamanic use (Koryak, Chukchi, Khanty), including drinking the urine of those who had eaten it;
  reindeer seek it out (from notes-europe-mediterranean.md).
- fly-agaric: Wasson (1968) argued the Vedic soma / Avestan haoma was fly agaric; Ephedra and Syrian rue are rival
  candidates; a hypothesis, not a fact (from notes-middle-east-central-asia.md).
- fly-agaric: invasive with pine plantations in Australia and New Zealand, now moving into native southern-beech forest
  (from notes-oceania.md).
- fly-agaric: in South African and Malawian pine plantations, recorded as a hallucinogen (from
  notes-sub-saharan-africa.md).
- galerina: flying-saucer-mushroom and subs are lookalikes (from notes-north-america.md, notes-oceania.md).
- giant-puffball: Langermannia wahlbergii is the African counterpart, recorded as a dye in Kenya (from
  notes-sub-saharan-africa.md).
- golden-cap: the Mazatec call it San Isidro (after the farmers' saint), alongside pajaritos and derrumbe (from
  notes-central-south-america.md).
- golden-cap: common on cow dung in Hawaii and northern Australia (from notes-oceania.md).
- golden-cap: Bali and Koh Phangan's tourist mushroom trade (see blue-meanie) (from notes-south-southeast-asia.md).
- hen-of-the-woods: the Konjaku Monogatari tale of nuns and woodcutters who ate mushrooms in the Kitayama hills and
  danced, one folk origin of 'maitake' (the tale's mushroom was probably a laughing Gymnopilus or Panaeolus) (from
  notes-east-asia.md).
- honey-fungus: the leafless orchid tianma (Gastrodia elata), a major Chinese medicine, lives on Armillaria; growers bury
  it with honey-fungus logs (from notes-east-asia.md).
- honey-fungus: Russian opyonki; the Swiss National Park (Ofenpass) individual, about 35 ha (from
  notes-europe-mediterranean.md).
- honey-fungus: 'foxfire', the Appalachian glowing wood; foxfire lit the gauges of Bushnell's Turtle (1775) (from
  notes-north-america.md).
- honey-fungus: Armillaria luteobubalina kills eucalypts in Australia; A. novae-zelandiae in New Zealand (from
  notes-oceania.md).
- honey-fungus: eaten in Nigeria, Uganda, Mozambique; a root rot of Kenyan tea (from notes-sub-saharan-africa.md).
- jelly-ear: the thin cultivated wood ear (A. heimuer, hei mu er, kikurage) is the bulk of China's crop; the thick hairy
  kind is cloud-ear (from notes-east-asia.md).
- jelly-ear: Southeast Asian jamur kuping, nấm mèo, tainga ng daga are mostly the cloud ear (from
  notes-south-southeast-asia.md).
- jelly-ear: Auricularia eaten widely in Africa (Swahili maghwede); used for boils in DR Congo; the Kumu refuse it (from
  notes-sub-saharan-africa.md).
- king-alfreds-cakes: the tropical Daldinia eschscholtzii (same black balls) is the most-used medicinal fungus in Tshopo,
  DR Congo (spleen illness, wounds; >80% of informants) (from notes-sub-saharan-africa.md).
- king-alfreds-cakes: charcoal-canker (Biscogniauxia) names it in distinct_from (from notes-middle-east-central-asia.md).
- lager-yeast: S. eubayanus found near Bariloche on southern beeches and on llao-llao stromata (from
  notes-central-south-america.md); Tibetan strains have since proved closer (from notes-cosmopolitan.md).
- lions-mane: bear's head tooth (Hericium americanum) left out as lore here (from notes-north-america.md).
- livid-pinkgill: aborted-entoloma is a lookalike (from notes-north-america.md).
- many-headed-slime (or slime moulds generally): Minakata Kumagusu, Japan's slime-mould naturalist, and Emperor Shōwa's
  study of slime moulds (from notes-east-asia.md).
- morel: Patagonian morels harvested in Argentina and Chile (from notes-central-south-america.md).
- morel: Turkey a leading exporter of wild morels (from notes-europe-mediterranean.md).
- morel: big wild-morel trade from Iran, Afghanistan and the Hindu Kush (with the Himalayan gucchi) (from
  notes-middle-east-central-asia.md).
- morel: Minnesota's state mushroom (1984); Midwestern and Appalachian hunting and festivals (Boyne City, MI); folk names
  'merkels', 'dryland fish', 'hickory chickens' (from notes-north-america.md).
- morel: Kashmiri and Himachali gucchi, dried and sold at very high prices (from notes-south-southeast-asia.md).
- noble-rot: Tokaji aszú and Sauternes (from notes-europe-mediterranean.md).
- oakmoss: Balkan oakmoss harvested for Grasse (from notes-europe-mediterranean.md).
- old-mans-beard: Arabic ushna (lichen mixes) shipped from the Aegean to Alexandria for embalming; claims of ancient
  Egyptian lichen bread lack archaeological support. (The Cairo bread-flour lichen is Pseudevernia, i.e. tree-moss.)
  (from notes-middle-east-central-asia.md).
- old-mans-beard: Usnea is sold in Indian bazaars with the charila lichens (from notes-south-southeast-asia.md).
- old-mans-beard: the rock-dwelling Antarctic Usnea is oceania's antarctic-beard-lichen (from notes-oceania.md).
- old-mans-beard: Usnea-like lichens in Baltic amber (about 34 Ma; Kaasalainen et al. 2020) (from notes-prehistoric.md).
- oyster-mushroom: Pleurotus opuntiae, hongo de maguey of agave and nopal in Mexico (from notes-central-south-america.md).
- oyster-mushroom: ghost-fungus is a lookalike (at least one poisoning); P. australis, the native brown oyster (from
  notes-oceania.md).
- oyster-mushroom: India's dhingri; P. pulmonarius sold as "Indian oyster"; Indonesian jamur tiram (from
  notes-south-southeast-asia.md).
- oyster-mushroom: small-farm oyster growing a development staple (Zimbabwe, Tanzania); P. cystidiosus and P. djamor
  eaten wild (from notes-sub-saharan-africa.md).
- oyster-mushroom: moonlight-mushroom (Omphalotus japonicus) is the Japanese lookalike (from east-asia.yaml back-link).
- panama-disease: the Gros Michel collapse played out on Central American "banana republic" plantations (from
  notes-central-south-america.md).
- panama-disease: koa wilt in Hawaii is another forma specialis; check before adding (from notes-oceania.md).
- panama-disease: TR4 spread through Southeast Asian Cavendish plantations from the 1990s (from
  notes-south-southeast-asia.md).
- panama-disease: TR4 has reached Mozambique (from notes-sub-saharan-africa.md).
- panther-cap: Japanese ibotengutake (A. ibotengutake) gave ibotenic acid its name (isolated in Japan, 1960s) (from
  notes-east-asia.md).
- parasol, field-mushroom: eaten in Zambia, Ghana and Kenya (from notes-sub-saharan-africa.md).
- penicillin-mould: the 1943 Peoria cantaloupe strain (NRRL 1951) behind wartime mass production (from
  notes-north-america.md).
- penicillin-mould: Howard Florey, who turned penicillin into a drug, was Australian (from notes-oceania.md).
- potato-blight: whether it originated in the Toluca valley of Mexico or the Andes is still debated (from
  notes-central-south-america.md).
- reindeer-lichen: winter food of the caribou herds (from notes-north-america.md).
- rock-tripe: Chinese shi'er ('stone ear', Huangshan), Korean seogi; iwatake gathered on ropes from cliffs (from
  notes-east-asia.md).
- rock-tripe: several Umbilicaria species on Antarctic rock (from notes-oceania.md).
- saffron-milkcap: Japanese hatsutake (L. hatsudake), the first autumn milkcap under pine (from notes-east-asia.md).
- saffron-milkcap: rovelló / níscalo, centre of Catalan and Spanish autumn foraging; the bloody milkcap (L. sanguifluus);
  ryzhik in Russia, salted raw (from notes-europe-mediterranean.md).
- saffron-milkcap, slippery-jack: foraged under planted Aleppo pine in Israel and the Levant (from
  notes-middle-east-central-asia.md).
- saffron-milkcap, slippery-jack: the 'pine mushrooms' of Australian and NZ radiata plantations, picked by Polish,
  Italian and other immigrant families (from notes-oceania.md).
- scarlet-caterpillarclub: Japanese sanagitake and Korean dongchunghacho; the poison fire coral is mistaken for it (from
  notes-east-asia.md).
- slippery-jack: fruits in Chile's pine plantations, exported dried (from notes-central-south-america.md).
- slippery-jack: Russian maslyata (from notes-europe-mediterranean.md).
- spectacular-rustgill: Japanese o-waraitake, 'big laughing mushroom' (from notes-east-asia.md).
- split-gill: also eaten in Yunnan (already in why) (from notes-east-asia.md).
- split-gill: kanglayen in Manipur (in paaknam pancakes), pasi in Mizoram; Malay cendawan kukur, Indonesian jamur gerigit
  (from notes-south-southeast-asia.md).
- split-gill: eaten across West and Central Africa (Benin, Ghana, DR Congo, Malawi, Madagascar); in DR Congo young
  mothers avoid it for fear of crib death (from notes-sub-saharan-africa.md).
- stemonitis: the ~100-Ma Burmese amber sporocarps (Rikkinen, Grimaldi & Schmidt 2019, Sci. Rep. 9: 19730) are the only
  definite Mesozoic slime mould and indistinguishable from the living genus; the authors credit cryptobiosis (dormant
  stages lasting years) and selection for wind dispersal (from notes-prehistoric.md; Europe PMC abstract).
- sunburst-lichen: Xanthoria parietina on Macquarie Island shore rocks; the orange lichens of penguin and petrel rocks
  (X. elegans, Caloplaca) could go here or in a polar entry (from notes-oceania.md).
- tinder-fungus: amadou hats and bags still made in Corund (Korond), Romania; Ötzi carried it (from
  notes-europe-mediterranean.md).
- velvet-shank: enokitake, Japanese and Chinese bottle cultivation (F. filiformis) (from notes-east-asia.md).
- wheat-stem-rust: Ug99 left East Africa for Yemen (2006) and Iran (2007), towards South Asia's wheat belt; the Fertile
  Crescent is also where wheat's pathogens began (see septoria-tritici-blotch) (from notes-middle-east-central-asia.md).
- white-muscardine: jiang can, silkworms killed by Beauveria, a Chinese medicine (from notes-east-asia.md).
- willow-bracket: Aboriginal people breathed the smoke of burning Phellinus for sore throats and drank its scrapings for
  coughs, fevers and diarrhoea (species unidentified) (from notes-oceania.md).
- wolf-lichen: the yellow of Tlingit Chilkat weaving (from notes-north-america.md).
- woolly-milkcap: Russian volnushka, salted after soaking (from notes-europe-mediterranean.md).
- yellowfoot: lookalike of deadly-webcap, the classic Scandinavian confusion (from notes-europe-mediterranean.md).
- flowerpot-parasol: first recorded by Bolton in a hothouse near Halifax (1785, as Agaricus luteus); named by Corda (1839)
  for the garden inspector Birnbaum, who found it among pineapples in Count Salm's Prague greenhouse; tiny pale sclerotia
  on the soil surface spoil orchid pots; Hennings (1898) thought it came from South America (Wikipedia, Leucocoprinus
  birnbaumii). Suggested for cosmopolitan by notes-central-south-america.md and notes-south-southeast-asia.md.
