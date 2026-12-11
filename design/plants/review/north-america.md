# Step-2 review: north-america

102 entries before, 109 after (tiers 1: 29, 2: 59, 3: 21). The groups are now shrub 33 (30%),
graminoid 12, forb 60 (55%) and fern 4. The header was regenerated with `tools/plants_check.py
--header`, and the checker reports 0 errors and 0 warnings across all lists (919 candidates).

## A. Changes made
**The merge pass's entries, checked**
- `pasqueflower` is a genus entry holding *P. nuttalliana* (*P. patens*) and *P. vulgaris*. The
  merge is sound: the two look alike and are used alike, and a separate range does not make a
  separate entry. I **retiered it 2 -> 1**: it meets four criteria, and it is the floral emblem
  of Manitoba and South Dakota as well as the European Easter flower with its barrow legend.
  The legend was checked on Wikipedia, *Pulsatilla vulgaris*, which says it "sprang up in places
  that had been soaked by the blood of Romans or Danes" and "often appear[s] on old barrows".
  Where it sits is a designer call (see below).
- `cardinal-flower`: tier 3 (flowers, poisonous) is correct. The `why` holds up against
  Wikipedia, *Lobelia cardinalis*. It is "primarily pollinated by the ruby-throated
  hummingbird", it contains lobeline and lobelanine (nausea, vomiting, convulsions), the
  Penobscot "smoked the dried leaves as a substitute for tobacco", and the name, in use by 1629,
  is "likely" from cardinals' vestments. `indian-tobacco` keeps great blue lobelia as a group
  entry, and the two link each other in `distinct_from`.

**Retiers:** `pasqueflower` 2 -> 1 (above).

**Corrections**
- `locoweed`: the `why` said swainsonine "gave Spanish and English the word". That has it
  backwards: the plant is named from the Spanish *loco*, 'crazy'. Rewritten.
- `sunflower`: "Ukraine, whose national flower it is" made it sound like an official flower.
  Softened to "a national symbol".
- `little-bluestem`: added that it is the state grass of Kansas and Nebraska, and the
  inclusion tag `cultural`.
- `barrel-cactus`: dropped the golden barrel (*Echinocactus grusonii*), which is endemic to
  central Mexico, outside this region, and a different genus. *Ferocactus emoryi* replaces it.
- `sacred-datura`: corrected the spelling *Datura inoxia* to *innoxia* to match the other list
  that holds it (see B).
- `ramps`: removed "ramson" from `names`. Ramsons is wild garlic, *Allium ursinum*, so the name
  would mislead.
- Checked and kept: the 97% water-loss claim on `resurrection-fern` (Wikipedia, *Pleopeltis
  polypodioides*: "up to 97% … most other plants would die after losing only 8–12%").

**Additions (7)**, all gaps of cultural weight: state and provincial flowers and grasses, a
notorious poison, a staple, cordage and a major medicine.
- `white-snakeroot` (*Ageratina altissima*), tier 2, poisonous and cultural: its tremetol
  passes into milk and caused milk sickness, which killed Nancy Hanks Lincoln.
- `wood-lily` (*Lilium philadelphicum*), tier 2: the floral emblem of Saskatchewan, with edible
  bulbs.
- `mock-orange` (*Philadelphus lewisii*), tier 2, shrub: Idaho's state flower (syringa), named
  for Lewis, with arrow shafts and soap.
- `groundnut` (*Apios americana*), tier 2: the eastern Native tuber vine. The Pilgrims story is
  marked "said to".
- `hemp-dogbane` (*Apocynum cannabinum*), tier 2: the main Native cordage fibre, and a cardiac
  poison.
- `black-cohosh` (*Actaea racemosa*), tier 2: a major herbal medicine, mostly dug wild in
  Appalachia. It is `distinct_from` `dolls-eyes`, its relative in the same genus.
- `indian-grass` (*Sorghastrum nutans*), tier 3, ecological and cultural: one of the four
  tallgrass dominants, and the state grass of Oklahoma and South Carolina. The drafter had cut
  it for budget.

These were written from general knowledge and not fetched, since none of the claims looked
doubtful. Step 3 should source them.

**Cuts and merges:** none.

**Boundary and duplicates:** I grepped every scientific name and every `stands_for` binomial
against design/trees/regions and the other plant lists. There is no tree collision. The only
true duplicate is *Datura innoxia* (see B). Every other cross-list mention is a `distinct_from`
reference.

## B. Notes for other lists
- **Duplicate, *Datura innoxia*:** it is in both `sacred-datura` here and `datura-metel`
  (south-southeast-asia) `stands_for`. It is native to Mexico and the Southwest and looks like
  *D. wrightii* (grey downy leaves, huge white dusk trumpets, nodding spiny fruit). I propose
  that south-southeast-asia drop it from `datura-metel`.
- **dog-rose (europe-mediterranean):** still lacks the native American wild roses the drafter
  sent it. These are *Rosa acicularis* (Alberta's floral emblem), *R. arkansana* and *R. blanda*
  (the wild prairie rose of Iowa and North Dakota). Add them to `stands_for` with that lore.
- **mistletoe (europe-mediterranean):** the American mistletoe *Phoradendron leucarpum*
  (*P. serotinum*) has the same look (evergreen paired leaves, white berries) and the same
  Christmas kissing use. It is Oklahoma's state floral emblem and the US's Christmas mistletoe.
  It belongs in `stands_for`.
- **bramble (europe-mediterranean):** *Rubus armeniacus* (Himalayan blackberry, the bramble of
  the Pacific Northwest) and *R. allegheniensis* are not yet listed. Neither are the eastern
  dewberries.
- **ostrich-fern (cosmopolitan) and `cinnamon-fern`:** cinnamon fern's woolly fiddleheads are
  picked by mistake for ostrich fern's. They are linked only in `distinct_from`. If cosmopolitan
  agrees, the two could become a two-way lookalike pair (`danger: mild`).
- The other lookalike back-links (ramps, yampa, biscuitroot, death camas) are all in place.

## C. Lore for step 3
- *Pulsatilla vulgaris*: blood of Romans or Danes, old barrows and boundary banks (Wikipedia,
  *Pulsatilla vulgaris*).
- *Lobelia cardinalis*: the Penobscot smoked and perhaps chewed the leaves. The name was in use
  by 1629. Great blue lobelia is bee-pollinated, while cardinal flower is
  hummingbird-pollinated (Wikipedia, *Lobelia cardinalis*).
- Resurrection fern: it typically loses about 76% of its water in dry spells and up to 97% in
  experiments (Wikipedia, *Pleopeltis polypodioides*).

109 entries at the end (tiers 1: 29, 2: 59, 3: 21).

## For the designer
- **Pasqueflower's home.** It sits in north-america, but most of its folklore (the Easter name,
  Danes' blood, the barrows) is English, while the emblems are Canadian and American. By the
  culture-first rule it is close. I left it here as the merge pass placed it.
- **Asteraceae is over budget.** With `white-snakeroot` it is at 7 against about 2.5. Each
  entry earns its place by a state flower, a landscape or a poison. If cuts are needed,
  `rabbitbrush` (tier 3) goes first.
