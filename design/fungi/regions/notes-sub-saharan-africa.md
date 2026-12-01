# Notes on the sub-saharan-africa fungus candidates

27 entries (tiers 1: 6, 2: 11, 3: 10) in `sub-saharan-africa.yaml`. Short of the 30–60
aim on purpose: African ethnomycology is thinly published, and I left out what I couldn't source.

## Additions to cosmopolitan entries
- `death-cap`: under planted oaks and pines in the Western Cape; the Tanzanian market study shows it beside paddy straw as a warning.
- `false-parasol`: listed as *edible* in Republic of Congo and Nigeria records (FAO, Boa 2004); it mimics `termite-mushroom` (lookalike added there; please link back).
- `fly-agaric`: in South African and Malawian pine plantations, recorded as a hallucinogen.
- `aflatoxin-mould`: Kenya 2004, acute aflatoxicosis from home-stored maize, 125 deaths.
- `coffee-rust`: of East African origin; first reported around Lake Victoria in 1861, crossed to Congo by 1918, reached West Africa in the 1950s.
- `chytrid`: the earlier "out of Africa" hypothesis (spread with the *Xenopus* frog trade; earliest case a 1938 *X. laevis*) is a good red herring for lore.
- `panama-disease`: Tropical Race 4 has reached Mozambique.
- `king-alfreds-cakes`: the tropical *Daldinia eschscholtzii* (same black balls) is the most-used medicinal fungus in Tshopo, DR Congo (spleen illness, wounds; >80% of informants). Add it to stands_for.
- `split-gill`: eaten across West and Central Africa (Benin, Ghana, DR Congo, Malawi, Madagascar); in DR Congo young mothers avoid it for fear of crib death.
- `jelly-ear`: Auricularia spp. eaten widely (Swahili *maghwede*); used for boils in DR Congo; the Kumu refuse it.
- `honey-fungus`: Armillaria eaten in Nigeria, Uganda, Mozambique; a root-rot of Kenyan tea.
- `giant-puffball`: *Langermannia wahlbergii* is the African counterpart, recorded as a dye in Kenya.
- `oyster-mushroom`: small-farm oyster growing is a development project staple (Zimbabwe, Tanzania); *P. cystidiosus* and *P. djamor* eaten wild.
- `bakers-yeast`: sorghum beer (umqombothi, chibuku), palm wine and Ethiopian tej and injera depend on wild yeasts; I couldn't confirm species for injera's starter (*ersho*), so no entry.
- `parasol`, `field-mushroom`: eaten in Zambia, Ghana and Kenya.

## Lookalikes and references to other regions
- `paddy-straw-mushroom` (south-southeast-asia): grown on oil-palm waste in Ghana and Nigeria; *Volvariella esculenta* is a West African relative. Swahili *uyogambuyu kifuko*.
- `marbled-death-cap`? (*Amanita marmorata*, oceania): an Australian amanita introduced with eucalyptus to South Africa, probably deadly; it is the lookalike of `eucalyptus-amanita`. I didn't know its id so it's not in `lookalikes`.
- `caesars-mushroom` (europe-mediterranean) in `zambian-slender-caesar`'s distinct_from; `desert-truffle` (middle-east-central-asia, Terfezia/Tirmania; Botswana records *T. boudieri* too) in `kalahari-truffle`'s.
- `porcini` (europe-mediterranean): exported from South African, Zimbabwean and Swazi pine plantations since the 1970s.
- `reishi` (east-asia): Ganoderma is medicinal in Ghana and DR Congo (impotence).
- `bridal-veil-stinkhorn` (east-asia): used in DR Congo love magic, to sow discord between lovers; medicinal there.
- `zombie-ant-fungus` (central-south-america): nothing African to add.
- `termite-mushroom` is mine; south-southeast-asia should add Asian lore (Philippine *kabuting punso*, Malaysian *cendawan busut*; Chlorophyllum poisonings in Malaysia).
- europe-mediterranean's orchil (Roccella): the orchil trade drew on Cape Verde, Angola, Mozambique and Madagascar.
- oceania's *Phytophthora cinnamomi*: also kills fynbos proteas and silver-trees in the Cape.

## Pantropical fungi I flagged rather than claimed
- *Lentinus squarrosulus*: eaten from Benin to Mozambique, a luck charm in DR Congo; equally eaten in SE Asia. Claim in south-southeast-asia or here, not both.
- *Cookeina speciosa / sulcipes* (hairy tropical cups): Congolese children throw them as a game; probably central-south-america.
- *Pycnoporus sanguineus* (cinnabar bracket, now *Fabisporus sanguineus* in GBIF): ear medicine in DR Congo; unclaimed.
- *Marasmius crinis-equi* (horsehair fungus): worn as jewellery in DR Congo; unclaimed.
- *Podaxis pistillaris*: on South African termite mounds and a dye in Kenya; its stronger lore is Aboriginal (oceania). *Battarrea* (medicine and cosmetic in Namibia) is cosmopolitan in dry lands.
- Black Sigatoka I *did* claim (tier 3) for the East African highland bananas; central-south-america may want it for the export plantations. Dedupe.
- `maize-ear-rot` (Fusarium verticillioides) is cosmopolitan in range; I claimed it because fumonisin was discovered in South Africa. Move it to cosmopolitan if you prefer.

## Borderline calls and gaps
- No well-known cassava fungal disease (the big ones are viral, or bacterial in banana). No trace of St Helena or Indian Ocean fungi beyond Madagascar.
- Afrocantharellus was a genus in 2012 and is now a subgenus; GBIF still uses the genus name. I used *Cantharellus*. GBIF accepts *Pleurotus tuber-regium*; older papers say *Lentinus*.
- No native African amatoxin poisoning case reports found. The deadly pair rests on toxin chemistry (Fraiture 2019, MycoKeys 53; Codjia 2020, Front. Microbiol.).
- Not entered for lack of sources: the Namib's wandering lichens (*Xanthomaculina*), *Mattirolomyces austroafricanus*, *Amanita praeclara* (recorded as insecticidal in Malawi), *Termitomyces globulus* (an "animal poison" in Nigeria).
- Ethiopia and Kenya show little traditional mushroom eating (FAO); the eating belt is the miombo, the Congo basin and West Africa.

## Spec ambiguities
- Pathogens of the same visible symptom (cocoa black pod: *P. megakarya* and pantropical *P. palmivora*) are grouped by symptom, per Grouping; say whether this is intended.
- "Kind" for a medicinal fungus whose form I couldn't verify (`engleromyces`, set `crust`) should be allowed `null` in candidate lists.

## Discoveries worth flagging
- **Mushroom mothers:** in Tanzania women are about 76% of pickers (*mama uyoga*), and they mark termite mounds to reserve the next flush; the marks are respected.
- **Orphan taboo:** in DR Congo children may not eat *Termitomyces robustus* "for fear of becoming orphans".
- **The king tuber** is carved into toy-car tyres by Congolese children, and its powder scares birds from rice fields.
- **Omajowa** (Herero) stands for growth and prosperity in Namibia; the giant termite mushroom's cap is a metre across.
- **A safe death-cap relative:** Rwandans eat *A. bweyeyensis* in quantity from old eucalyptus plantations; it has the toxin gene but makes no toxin.
- **Termite combs weed themselves:** when a colony fails, Xylaria fingers burst from the mound, a visible sign of a dead nest.
- **Smoked mushrooms keep three years** above Tanzanian hearths; sun-dried over a year.
