# Step-2 review: middle-east-central-asia

78 entries before (tiers 1: 17, 2: 33, 3: 28). 79 after (tiers 1: 17, 2: 33, 3: 29). Groups:
shrub 23 (29%), graminoid 8, forb 47, fern 0, moss 1. The header was regenerated with
`tools/plants_check.py --header`, and the checker reports 937 candidates, 0 errors, 0 warnings.

## A. Changes made

### Settled with europe-mediterranean
- **`oats`:** *Avena sterilis* is out of `stands_for` and "wild red oat" is out of `names`. It stays
  in `wild-oat`, where it belongs by look (an awned, shattering weed oat). The ancestry is now lore in
  the `why`. The two-way lookalike `oats` and `wild-oat` stays.

### The merge pass's moves and additions
- **`barberry`:** *Berberis integerrima*, the seedless (bidaneh) barberry, is now in `stands_for`. It
  is the main source of zereshk, not *B. vulgaris*. The `why` now says that Iran is the largest
  producer, around Qaen and Birjand in South Khorasan. The wheat-rust story and the bans (all of
  Canada, some US states) hold (en.wikipedia Berberis vulgaris).
- **`carrot`:** the origin claim holds. The domestic carrot has one origin in Central Asia, probably
  Iran and Afghanistan, and the early roots were purple, with yellow and red recorded by the 11th
  century. The orange carrot came from Dutch growers (the Long Orange dates from the early 18th
  century) (en.wikipedia Carrot). Wording softened to "purple or yellow" and "Dutch growers".
  Added `distinct_from` `poison-hemlock`, since en.wikipedia Conium maculatum names cultivated
  carrots among the plants confused with hemlock (see B).
- **`saffron-crocus`:** the `why` is trimmed to the core facts: the stigmas, Iran's roughly 90%, the
  sterile triploid from a wild Greek crocus, Akrotiri, and the `autumn-crocus` lookalike. The
  Kashmir, Greek, Roman and Spanish lore goes to step 3 (C). The lookalike is two-way.

### Corrections
- **`mallow`:** cut "what besieged Jerusalem foraged in 1948". en.wikipedia Malva doesn't carry it.
  It now says khubeza patties and stuffed mallow are Levantine dishes and that the plant is foraged
  in hungry times, as in Gaza during the war (en.wikipedia Malva). Added the spelling "khubeza".
- **`rhazya` and `syrian-rue`:** dropped "harmel" from `rhazya`'s names, because it is the North
  African name for *Peganum*. The two now name each other in `distinct_from`, since both are called
  harmal.

### Addition (1)
- **`syrian-rhubarb`** (*Rheum ribes*, tier 3, forb; edible, medicinal, cultural): the rivas or rêwas
  of Iran, Kurdistan and Turkey. The stems are peeled and eaten raw in spring or stewed as khoresh
  rivas, and the root is a folk medicine (en.wikipedia Rheum ribes). It is `distinct_from` east-asia's
  `chinese-rhubarb`. No list held a western Asian rhubarb.

### Checked and kept
- **Tiers:** every tier-3 entry has two or more criteria, and the tier-1 entries are iconic crops or
  plants strong on several criteria. No retiers.
- **Groups:** all follow form.
- **Boundary:** I grepped design/trees/regions/*.yaml for every scientific name and every binomial in
  `stands_for`. There are no hits. The genus hits (Rosa, Senna, Rhododendron) are other species.
- **Duplicates:** the only real overlap was *Avena sterilis* (fixed above).
- **Claims:** the other `why`s are standard or already checked by the drafter. Examples are Tarkhuna
  from 1887, Xenophon's mad honey, Job's malluah, Kuwait's arfaj, Jordan's black iris and Israel's
  anemone. I left them as they were.

## B. Notes for other lists
- **europe-mediterranean `poison-hemlock`:** en.wikipedia Conium maculatum says cultivated carrots are
  confused with hemlock. Make `carrot` and `poison-hemlock` a two-way lookalike (danger: deadly), and
  move it out of `carrot`'s `distinct_from`. The same page names fennel and parsley. Anise seed
  confused with hemlock seed is not on the page, so I have not proposed `anise`.
- **europe-mediterranean `bee-orchid`:** add *Ophrys caucasica* to `stands_for`. This is xarı bülbül,
  Azerbaijan's emblem of Shusha and Karabakh (general knowledge, not checked). By look it belongs in
  the Ophrys entry, not in a new one here.
- **europe-mediterranean `forget-me-not`:** a forget-me-not is the emblem of the Armenian Genocide
  centennial (2015) (general knowledge, not checked).
- **Missing from every list, both europe-mediterranean's by lore:** dill (*Anethum graveolens*,
  south-west Asian but with Russian, Scandinavian and Ukrainian lore) and caraway (*Carum carvi*).
  The step-1 notes left dill to europe-mediterranean, but no list holds it. Sea squill (*Drimia
  maritima*), also left there, is missing too.
- **east-asia `chinese-rhubarb`:** optionally add `distinct_from` `syrian-rhubarb`.

## C. Lore for step 3
- `barberry`: about 85% of zereshk comes from Qaen and 15% from Birjand. South Khorasan is the main
  area of both zereshk and saffron production (en.wikipedia Berberis vulgaris).
- `carrot`: early domestic carrots were grown in Iran for their leaves and seeds. Simeon Seth (11th
  century) describes red and yellow carrots. The House of Orange story behind orange carrots lacks
  evidence (en.wikipedia Carrot).
- `saffron-crocus` (cut from the `why`): Kashmir's Pampore saffron; Greek and Roman rooms and baths
  scented with it; the saffron of Spanish paella; its wild parent is *Crocus cartwrightianus*.
- `syrian-rhubarb`: eaten raw as a salad in northern Balochistan; used in Iran as a sedative and mood
  enhancer; Hebrew ribes hermoni, "rhubarb of Mount Hermon"; Azerbaijani qarağat rəvəndi
  (en.wikipedia Rheum ribes). Mashya and Mashyana grew from a plant, but en.wikipedia gives an
  unnamed tree, not rhubarb, so it does not belong here unless another source names it.
- `mallow`: foraging khubeza in the 1948 siege of Jerusalem is general knowledge, not on
  en.wikipedia Malva. Check Hebrew Wikipedia or the siege page before using it.
- `hyacinth`: the Greek Hyacinthus myth (europe-mediterranean's notes).
- `pea`: Mendel (europe-mediterranean's notes). `ephedra`: the 2004 US supplement ban, and
  E. gerardiana as a soma candidate (east-asia and south-southeast-asia notes).
- `damask-rose`: the attar of Kannauj. `senna`: Tinnevelly senna of Tamil Nadu. `chickpea`,
  `lentil`: chana and masoor dal (south-southeast-asia's notes).
