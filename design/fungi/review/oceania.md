# Step-2 review: oceania

36 entries in step 1. 34 at the start of this review, since `myrtle-rust` and `hakeke` were merged
centrally into central-south-america's `myrtle-rust` and east-asia's `cloud-ear`. 34 after. Tiers
1: 9, 2: 18, 3: 7.

## A. Changes made
- **Retags (mould/parasite rule):**
  - `cinnamon-fungus` and `kauri-dieback`: mould -> parasite. What a player sees is host damage
    (dead heath, bleeding collar cankers), as with north-america's `sudden-oak-death`.
  - `hut-rot`: mould -> null. Soft rot works inside the cell walls, and no source I reached
    describes the fungus itself showing on the hut timbers, only darkened, softened wood.
  - Unchanged: `taro-leaf-blight` stays mould (leaf spots with sporulation, as `potato-blight`),
    `beech-sooty-mould` stays mould (the fungus is the coating), and `rapid-ohia-death` (a wilt)
    and `vegetable-caterpillar` (a mummified insect) stay parasite.
  - `myrtle-orange` stays `cup`; central-south-america's Cyttaria are `parasite` (see B).
- **Mixed cultures:**
  - `rock-interior-lichen`: `scientific` is now the label "Antarctic cryptoendolithic lichen
    community". `stands_for` lists the core members: Buellia, Lecidea cancriformis, Acarospora,
    Friedmanniomyces endolithicus and Cryomyces antarcticus (Coleine et al. 2018, Front Microbiol,
    PMC6033990).
  - `beech-sooty-mould`: `scientific` is now the label "honeydew sooty moulds of southern beech
    (Capnodiales and others)". `stands_for` lists the five sooty-mould families described from New
    Zealand by Hughes: Capnodiaceae, Metacapnodiaceae, Euantennariaceae, Antennulariellaceae and
    Chaetothyriaceae (Dhami et al. 2013, PLoS One, PMC3724830).
- **scarlet-bracket, now the pantropical home of Pycnoporus:**
  - `scientific` is Fabisporus sanguineus, the name GBIF accepts for P. sanguineus.
  - `stands_for` lists P. sanguineus as a synonym, plus Trametes coccinea (P. coccineus; Australia,
    New Zealand, East Asia), T. punicea (P. puniceus) and T. cinnabarina (P. cinnabarinus, the
    temperate northern form). GBIF files the last three under Trametes.
  - Names added: cinnabar bracket, Pycnoporus.
  - `why` now covers the whole tropics and adds two more uses: Guajajara stomach medicine in Brazil
    (J Ethnobiol Ethnomed 2026, PMC13505159) and ear medicine in DR Congo (notes-sub-saharan-africa).
  - Including T. cinnabarina is my call: it looks and is used the same, and by the separate-range
    rule it has no separate entry.
- **marbled-death-cap:**
  - Lookalike `eucalyptus-amanita` added, backing sub-saharan-africa's new link.
  - `stands_for` now has subsp. myrtacearum (Hawaii) and the synonym A. reidii (South Africa).
  - `why` corrected: the cap is whitish marbled grey-brown, it carries phallotoxins, and its
    amatoxins are disputed (Hallen 2002 found them, Davison 2017 did not). It was introduced with
    eucalypts to Hawaii, South Africa and tropical African plantations (Fraiture et al. 2019,
    MycoKeys 53, PMC6565643).
  - No new entry was needed for the sub-saharan-africa lookalike: Amanita marmorata is already this
    entry.
- **distinct_from added:**
  - `madness-bolete` -> `little-people-bolete` (east-asia), the Yunnan bolete with the same
    tiny-people visions.
  - `devils-fingers` -> `basket-stinkhorn`, backing europe-mediterranean's link.
- **Checks:**
  - Lookalike symmetry: every link into my ids is now two-way (death-cap, field-mushroom, galerina,
    oyster-mushroom, eucalyptus-amanita).
  - No dangling `lookalikes` or `distinct_from` ids.
  - No fossils. No range-only duplicates within the list.
  - Nothing in merges.md was merged into my ids.
  - Header recomputed, and the file parses.

## B. Notes for other lists
- **south-southeast-asia tub-tao-bolete / oceania salmon-gum-bolete: a duplicate the central merge
  missed.**
  - Wikipedia's Phlebopus marginatus lists P. portentosus and Boletus brevitubus as synonyms. GBIF
    still accepts both names.
  - tub-tao-bolete has already taken P. marginatus into `stands_for`, along with the 29 kg record.
  - Under the pantropical rule, the market and cultivation culture puts it in south-southeast-asia.
  - Recommend removing `salmon-gum-bolete` into `tub-tao-bolete` through merges.md. I left it in
    place for the designer: a removal should be recorded centrally.
  - If merged, the Australian facts go to its lore: the Victorian 29 kg specimen, "bland and rarely
    eaten in Australia".
  - Name note: by priority the species would be P. marginatus (basionym Drummond 1845, Swan River)
    if the synonymy holds.
- **central-south-america myrtle-rust** (lore from the merged oceania entry):
  - Name ʻōhiʻa rust. It reached Hawaii before Australia.
  - Detected in Australia in April 2010 on the New South Wales central coast (PLoS One 2017,
    PMC5697815). In New Zealand from 2017.
  - It threatens pōhutukawa and rātā.
  - In Australia it has caused the rapid decline of Rhodamnia rubescens (scrub turpentine) and
    Rhodomyrtus psidioides (native guava) (Mol Ecol 2025, PMC12329637). Its pandemic biotype
    infects over 480 Myrtaceae and has functionally extinguished some east-coast species (Mol Plant
    Pathol 2026, PMC12874498).
- **east-asia cloud-ear** (lore from the merged hakeke):
  - Names hakeke, Taranaki wool and pepeiao (Hawaiian).
  - First described from Oʻahu.
  - From the 1870s to the 1950s New Zealanders gathered it from bush logs for export to China, a
    trade begun in Taranaki by the merchant Chew Chong.
  - Eaten across the Pacific.
- **central-south-america Cyttaria (darwins-fungus, llao-llao, diguene) and oceania myrtle-orange:
  one kind is needed.**
  - I keep `cup`. The Kinds rule reserves `parasite` for the host's damage showing, and what a
    player sees and picks is the fungus's own fruit body (the gall is under it).
  - If the designer merges the Cyttaria by the separate-range rule (central-south-america's review
    raises it), `myrtle-orange` is in the same position: pitted orange balls on southern-beech galls
    in the austral spring, told apart by host and range.
  - I would keep them separate: different host trees for worldgen, and lore of their own
    (Aboriginal food and drink in Tasmania).
- **cosmopolitan: the proposal to broaden `beech-sooty-mould` to all sooty moulds.** This needs the
  designer's decision.
  - The New Zealand beech coating is a black felt on trunks and branches. It is tied to the
    honeydew of the beech scale (kākā, tūī, wasps, honeydew honey).
  - Leaf sooty moulds on citrus, mango and tea are a thin film.
  - Two ways: either broaden mine (stands_for Capnodium, Scorias, Aethaloderma, Trichomerium; lore
    on crops), or put a cosmopolitan `sooty-mould` entry with the NZ beech system as its lore.
  - I made no change. Being on a beech trunk instead of a leaf may not be a visible enough
    difference to keep them apart.
- **south-southeast-asia, central-south-america, sub-saharan-africa:** Pycnoporus was unclaimed in
  all three step-1 notes. It now lives in oceania's `scarlet-bracket`, so its tropical lore goes
  there, not into a new entry.
- **Podaxis:** north-america, middle-east-central-asia and sub-saharan-africa all left it to
  oceania. It stays in `desert-shaggy-mane`. Their lore is in C.
- **Taro leaf blight and P. cinnamomi under the pathogen-origin rule:**
  - P. colocasiae probably came from South or Southeast Asia. P. cinnamomi's homeland is usually
    put in Asia too.
  - Both stay here because the lore is here: the Samoan crash, jarrah dieback. south-southeast-asia
    agrees for taro.
- **Missing fungi:** none found that clearly meet the criteria and sit nowhere. Mycena chlorophos
  (Pacific islands, northern Australia) is now in south-southeast-asia's `glowing-bonnet`.
  Panaeolus cyanescens (Hawaii) is south-southeast-asia's `blue-meanie`.

## C. Lore for step 3
- cinnamon-fungus: it also drives "la seca", the decline of Iberian holm and cork oak (from
  notes-europe-mediterranean.md).
- cinnamon-fungus: it also kills fynbos proteas and silver trees in the Cape (from
  notes-sub-saharan-africa.md).
- cinnamon-fungus: one of the oceania fungi cosmopolitan expected to be supplied here (jarrah
  dieback) (from notes-cosmopolitan.md).
- desert-shaggy-mane: on South African termite mounds, and used as a dye in Kenya. Its stronger
  lore is Aboriginal (from notes-sub-saharan-africa.md).
- desert-shaggy-mane: grows in the North American Southwest, but matters more in Africa and
  Australia (from notes-north-america.md).
- desert-shaggy-mane: Podaxis, Battarrea phalloides and Phellorinia herculeana, the desert stalked
  puffballs, grow in arid lands worldwide. Their culture is documented only in Australia (body
  paint) and South Africa (from notes-middle-east-central-asia.md). Battarrea is used as medicine
  and cosmetic in Namibia (from notes-sub-saharan-africa.md). Phellorinia was used for Aboriginal
  body decoration, with too little data for an entry (from notes-oceania.md).
- devils-fingers: has spread through Europe; one of cosmopolitan's expected oceania entries (from
  notes-cosmopolitan.md). Named in europe-mediterranean `basket-stinkhorn`'s distinct_from (from
  notes-europe-mediterranean.md).
- ghost-fungus: one of cosmopolitan's expected oceania entries (from notes-cosmopolitan.md). It is
  linked to europe-mediterranean's `jack-o-lantern` (distinct_from), and is a lookalike of
  `oyster-mushroom`, with at least one poisoning recorded (from notes-oceania.md).
- marbled-death-cap: an Australian amanita introduced with eucalyptus to South Africa, probably
  deadly, and the lookalike of `eucalyptus-amanita` (from notes-sub-saharan-africa.md).
  - It grows with A. bweyeyensis, which Rwandans eat peeled, in the same eucalyptus plantations of
    Rwanda, Burundi and Tanzania. Fraiture et al. warn foragers not to confuse them.
  - Told apart by its whitish cap marbled with grey-brown radial streaks and its globose bulb.
  - Its phallotoxins are confirmed. Amatoxins: Hallen et al. 2002 found them (as A. reidii),
    Davison et al. 2017 did not.
  - The Hawaiian subspecies myrtacearum grows under Eucalyptus and Casuarina equisetifolia (Miller
    et al. 1996).
  - (Fraiture et al. 2019, MycoKeys 53: 93–125, PMC6565643)
- salmon-gum-bolete: Phlebopus portentosus, the "black niuganjun", is cultivated in Yunnan. It is
  pantropical, and Australia's largest mushroom, with caps to 80 cm (from notes-east-asia.md).
- salmon-gum-bolete: Thai names hed tub tao and hed har; sold in markets in northern Thailand, Laos
  and Myanmar; one of the very few boletes grown in culture (south-southeast-asia.yaml
  `tub-tao-bolete`). Its review adds that Boletus portentosus was described by Berkeley and Broome
  in 1873 from Ceylon, and that Watling (2001) merged it into P. marginatus (from
  review/south-southeast-asia.md). All of this goes to whichever entry survives.
- scarlet-bracket:
  - Pantropical and unclaimed in step 1 (from notes-central-south-america.md and
    notes-south-southeast-asia.md).
  - Used as an ear medicine in DR Congo; GBIF has P. sanguineus as Fabisporus sanguineus (from
    notes-sub-saharan-africa.md).
  - The Guajajara of Maranhão, Brazil, use it occasionally as medicine, mainly for gastrointestinal
    complaints (J Ethnobiol Ethnomed 2026, PMC13505159).
  - P. sanguineus is 1–5 mm thick and P. cinnabarinus 5–15 mm: the only field tell (Wikipedia,
    Pycnoporus). Its red pigments are phenoxazinones (cinnabarin, tramesanguin).
  - Cinnabarin has antibacterial and antiviral activity (Smânia et al. 1995, 2003).
- myrtle-orange: the New Zealand Cyttaria has no Māori name in my sources. The step-1 brief
  wrongly linked the beech strawberry with pūtawa, which is white punk (from notes-oceania.md).
  - Central-south-america's review adds that Cyttaria stromata are sugar-rich and carry wild yeasts
    (PLoS One 2019, PMC6353571; Front Microbiol 2021, PMC8334367). Lore for all Cyttaria.
- mesophellia: long-footed potoroos live on up to 91% fungi (from notes-oceania.md).
- sky-blue-mushroom: its blue pigment genes are being studied as a source of food dye (from
  notes-oceania.md).
- kauri-dieback: the 2017 rāhui on the Waitākere Ranges is a real case of a tapu closing a forest to
  stop a disease. Boot-wash stations at the forest edge make a world hook (from notes-oceania.md).
- taro-leaf-blight: started in Southeast Asia; kept here for the Samoan crash (from notes-oceania.md;
  south-southeast-asia review agrees).
- white-basket-fungus, white-punk: both also grow in Chile and Argentina; placed here for the Māori
  and Aboriginal lore (from notes-oceania.md).
- madness-bolete: the 2025 search failed to find it, and whether it is psychoactive at all is
  unresolved (from notes-oceania.md). Heim was drawn to it because it resembles the devil's bolete.
  Its Wahgi name, gegwantsyi ngimbl, contains ngimbl, 'pain', for its intense bitterness. The
  indoles Hofmann found would have to be as potent as LSD to explain the effects (Wikipedia,
  Boletus manicus; Thomas 2003, J Psychoactive Drugs).
- rock-interior-lichen: Friedmanniomyces endolithicus is endemic to Victoria Land and marks the
  harshest, shady south-facing rocks. Cryomyces survives −20 to 90 °C and strong UV (Coleine et al.
  2018, PMC6033990; Life 2020, PMC7175349). The lichen-dominated communities rely on snowmelt, not
  dew or frost (Planta 2026, PMC13128787).
- beech-sooty-mould: New Zealand's sooty-mould community supports endemic invertebrates, including
  endemic beetle families (Cyclaxyridae) with Cretaceous amber relatives (Proc R Soc B 2019,
  doi:10.1098/rspb.2019.2176). Sooty moulds from seven genera grow on Nothofagus in New Zealand
  (McKenzie et al. 2000, via Dhami et al. 2013).
