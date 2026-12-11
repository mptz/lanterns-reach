# Step-2 review: sub-saharan-africa

96 entries before, 101 after (tiers 1: 24, 2: 54, 3: 23). The groups are now shrub 34 (34%),
graminoid 14, forb 51 and fern 2. The header was regenerated with `tools/plants_check.py
--header`. The checker reports 0 errors and 0 warnings across all lists (936 candidates at the
time of the run).

## A. Changes made
**Retiers:** none. The 24 tier-1 entries are each iconic or strong on three or more criteria.
Every tier-3 entry meets two criteria.

**The jute overlap (*Corchorus olitorius*)**
- `jute-mallow` stays here as the leaf vegetable: ewedu, molokhia, lalo and mrenda. The
  species is probably African, and its lore as food is African, Egyptian and Levantine. The
  fibre crop belongs with `jute` (south-southeast-asia), which keeps tossa jute in its
  `stands_for`. This is the spec's cabbage-and-kale case: one species, two forms that look
  different and are used separately. The leaf crop is short and branched. The fibre crop is
  sown thick, so it grows tall and unbranched.
- `jute-mallow` now has `jute` in `distinct_from`, so the two link each other. Its `why` no
  longer claims the stems as "a source of jute fibre". It now says that grown tall for fibre
  it is tossa jute.

**Corrections**
- `krantz-aloe`: dropped *Aloe marlothii* from `stands_for`. It is a single-stemmed aloe up to
  6 m, the same form as the tree catalogue's `bitter-aloe`, so it falls on the tree side. Added
  *A. polyphylla*, the spiral aloe and Lesotho's national plant.
- `leatherleaf-fern`: cut "harvested wild in the Knysna forests". Wikipedia (*Rumohra
  adiantiformis*) describes wild harvest only in Brazil.
- `resurrection-bush`: "green within a day of rain" became "green again when the rains come".
  The Shona meaning is now marked "is said to". Wikipedia (*Myrothamnus flabellifolius*) gives
  no time to revival and no translation of mufandichimuka.
- `calabar-bean`: "and nerve-agent poisoning" became "the antidote to atropine poisoning".
  The nerve-agent use is mostly pyridostigmine, not physostigmine.
- Softened from general knowledge, since the claims were too neat:
  - `busy-lizzie`: "wiped out" became "devastated from 2011".
  - `hoodia`: "the first benefit-sharing agreement" became "a landmark".
  - `gifblaar`: "the most notorious stock poison" became "one of the worst".
  - `gladiolus`: the species are "African, about half of them southern African", not "most
    southern African".
  - `renosterbos`: the rhino name is marked "it is said". Its origin is disputed.
  - `teff`: its grains are now "among the smallest of any cereal". Fonio's are as small.
  - `madagascar-periwinkle`: vinblastine and vincristine are now "among the drugs" that made
    childhood leukaemia mostly survivable.

**Additions (5).** Each fills a gap of cultural or ecological weight.
- `tiger-nut` (*Cyperus esculentus*), tier 2, graminoid. It is in no list: the drafter left it
  for europe-mediterranean and nobody took it. Its lore: tubers in Egyptian tombs, aya chewed in
  West Africa, horchata de chufa in Valencia, and yellow nutsedge, a world-class weed. It is
  placed here with the Nile plants by the papyrus ruling, and it lifts the sedges off 1 against
  a budget of about 2. See the designer note below.
- `kikuyu-grass` (*Cenchrus clandestinus*), tier 3: the East African highland grass named for
  the Kikuyu. It is the lawn and dairy pasture grass of South Africa and Australia, and an
  invasive weed elsewhere.
- `fire-lily` (*Cyrtanthus*), tier 3. It flowers from the ash days after a fynbos burn, the
  fire-adapted bulb this list lacked. The drafter had cut it for budget.
- `african-eggplant` (*Solanum aethiopicum*, garden egg), tier 3: a staple West African
  vegetable, set before guests with kola in Igbo custom. The drafter had cut it for budget.
- `yellow-trumpet` (*Costus spectabilis*), tier 3: Nigeria's national flower, on its coat of
  arms. Wikipedia (*Costus spectabilis*) confirms this and the form: four fleshy leaves flat on
  the ground and single yellow flowers. Before this, of the national flowers in the region
  only South Africa's, Zimbabwe's and Namibia's had entries.

`tiger-nut` and `kikuyu-grass` were written from general knowledge. Step 3 should source the
Egyptian-tomb and Igbo claims.

**Cuts and merges:** none.

**Boundary and duplicates:** I grepped every scientific name and every `stands_for` binomial
against design/trees/regions and the other plant lists.
- **Trees:** none collide. The only hits are the genera *Erica* and *Leucadendron*, which the
  tree catalogue holds as tree heath and silver tree and which `distinct_from` already names.
- **Plant lists:** the only true duplicate is *Corchorus olitorius* (settled above). The
  others are `distinct_from` references.
- **Already in the tree catalogue:** iboga, enset, bitter leaf (*Vernonia*) and miracle fruit,
  so I didn't add them.

**Lookalikes:** `white-yam`/`gloriosa-lily`, `hoodia`/`stapelia`, `watermelon`/`colocynth`
and `sour-fig`/`pigface` are all two-way. I found no missing dangerous pair that belongs to
this list.

## B. Notes for other lists
- **south-southeast-asia `jute`:** keep tossa jute (*C. olitorius* grown for fibre) in
  `stands_for`. Its `distinct_from` to `jute-mallow` is now answered here. No change needed
  beyond keeping the fibre lore (hessian, Dundee, Calcutta) on `jute` and the leaf lore on
  `jute-mallow`.
- **middle-east-central-asia:** its notes offer Levantine mulukhiyah for `jute-mallow`. That is
  accepted as lore for step 3, with no split.
- **south-southeast-asia `blue-lotus` lore:** its notes suggest *Nymphaea nouchali* (Sri
  Lanka's nil manel, Bangladesh's shapla) for `blue-lotus`'s `stands_for`. I left it out: the
  two are not obviously one look, and the national-flower lore is South Asian. A central call is
  needed: either it joins `blue-lotus` or south-southeast-asia enters it.
- **south-southeast-asia, the yardlong bean:** its notes offer *Vigna unguiculata
  sesquipedalis* for `cowpea`. Its metre-long pods look different and are used differently
  (eaten green), so by the cultivar rule it belongs in south-southeast-asia as its own entry if
  anywhere, not in `cowpea`'s `stands_for`.
- **europe-mediterranean and cosmopolitan:** `tiger-nut` is now here. Neither should add a
  chufa or nutsedge entry. Europe-mediterranean should add the Valencian horchata lore here.
- **oceania `greater-yam`:** it names `gloriosa-lily` in `distinct_from`. The tuber confusion
  is real (Wikipedia, *Gloriosa superba*), so if oceania wants, it could become a second two-way
  lookalike, `deadly`. For now gloriosa pairs only with `white-yam`.
- **Tree catalogue (for whoever keeps it):** *Aloe marlothii*, the mountain aloe, fits
  `bitter-aloe`'s form (a single stem with a skirt of dead leaves). It is no longer held here.
- **Unclaimed, flagged by the drafter and still in no list:** water lettuce (*Pistia
  stratiotes*), *Cleome gynandra* and *Mondia whitei*. Water lettuce is the only one with weight
  (Nile lore since antiquity, invasive worldwide, origin unsure). Cosmopolitan may want it.

## C. Lore for step 3
- *Myrothamnus flabellifolius*: the leaves and stems are made into tea, spices and lotions. The
  plant is a village medicine for coughs, influenza, mastitis, backache and kidney complaints,
  and is smoked for chest pain and low mood (Wikipedia, *Myrothamnus flabellifolius*).
- *Rumohra adiantiformis*: thousands in Brazil live by wild-harvesting the fronds for florists
  (Wikipedia, *Rumohra adiantiformis*).
- *Costus spectabilis*: it is dormant as a rhizome in the dry season, and its flowers open
  singly and die fast, each soon replaced. It is native from Sierra Leone to Sudan and south to
  Angola and Zimbabwe. It was embroidered for Nigeria on Meghan Markle's wedding veil (Wikipedia,
  *Costus spectabilis*).
- From other notes, to fold in:
  - `jute-mallow`: Levantine mulukhiyah (middle-east-central-asia).
  - `red-oat-grass`: kangaroo grass, Aboriginal burning and native-grain trials (oceania).
  - `sorghum`: gāoliang, baijiu, *Red Sorghum*; `bottle-gourd`: hyōtan, kanpyō, húlu
    (east-asia).
  - `pearl-millet`, `finger-millet`, `okra`, `castor-bean`: Indian lore (south-southeast-asia).
  - `papyrus`: the Hula valley's stand is its northernmost wild one (middle-east-central-asia).

101 entries at the end (tiers 1: 24, 2: 54, 3: 23).

## For the designer
- **Tiger nut's home.** Its lore spans Egypt, West Africa and Spain, and it is a weed on every
  continent. I took it here by the Egypt ruling, as with papyrus. Cosmopolitan is the
  alternative if Valencia's horchata is thought to weigh as much.
- **Jute.** One species, two entries (`jute-mallow` here, tossa jute inside `jute`), on the
  cabbage-and-kale rule. If the rule is read as needing separate entries per species instead,
  tossa jute would come back here and `jute` would hold *C. capsularis* alone. I recommend
  leaving it as it is.
- **Ferns and mosses** are still short (2 and 0), which the rulings accept.
