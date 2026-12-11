# Step-2 review: europe-mediterranean

111 entries before (tiers 1: 31, 2: 60, 3: 20). 117 after (tiers 1: 31, 2: 67, 3: 19). Groups:
shrub 32 (27%), graminoid 12, forb 69, fern 4, moss 0. The header was regenerated with
`tools/plants_check.py --header`, and the checker reports 925 candidates, 0 errors, 0 warnings.

## A. Changes made

### Claims checked in the merge-pass additions
- **`cauliflower`:** cut Mark Twain's "cabbage with a college education". Neither the Cauliflower
  page nor the Pudd'nhead Wilson page on en.wikipedia carries it (see C). Also cut "broccoli came
  out of Italy", which the page doesn't support. The `why` now says that cauliflower arose in the
  Mediterranean, probably from broccoli, and that Romanesco curds grow as fractals
  (en.wikipedia Cauliflower).
- **`kale`:** the lore holds (en.wikipedia Kale): the Scottish kailyard, the Kohlfahrt winter
  hike, Dutch boerenkoolstamppot, caldo verde made with finely sliced kale, and sweeter after
  frost. The wording is tightened to what the page says.
- **`pot-marigold`:** left as it was. Its claims (pottage, colouring butter and cheese in place
  of saffron, calendula salves) are standard and not doubtful.

### Corrections elsewhere
- **`bluebell`:** "about half the world's bluebells grow in Britain" is now "a quarter to a half,
  in Britain and Ireland". The starchy bulbs gave glue for bookbinding. The fletching use is cut
  because the page doesn't carry it (en.wikipedia Hyacinthoides non-scripta).
- **`dyers-greenweed`:** Lincoln green was woad-blue wool overdyed with weld or dyers' broom
  (en.wikipedia Lincoln green). The old text made Kendal green its product and conflated the two
  greens.
- **`sweet-vernal-grass`:** "an early cause of hay fever" (ambiguous) is now "its pollen is a cause
  of hay fever".
- Checked and kept: `meadowsweet`. Piria obtained salicylic acid from its buds in 1838, and
  aspirin is named from *Spiraea* (en.wikipedia Filipendula ulmaria).

### Retiers
- **`cauliflower`:** tier 3 to 2. With broccoli folded in, it is one of the most widely eaten
  vegetables, clearly well known and distinct.

### Grouping
- **`wild-oat`:** keeps *Avena sterilis*. The overlap with middle-east-central-asia's `oats` is
  settled by look. *A. sterilis* is an awned, shattering weed oat that looks and behaves like
  *A. fatua*, not like the crop. That makes it a member of `wild-oat`, and its being the crop's
  ancestor is lore. Its `stands_for` line and `why` now say so (see B).
- **`myrtle-leaved-sumac`:** takes *Coriaria japonica* (dokuutsugi, one of Japan's three great
  poison plants) in `stands_for`, as east-asia's notes asked; it looks the same. It is now
  `distinct_from` oceania's `tutu`, a taller New Zealand Coriaria with its own lore.

### Additions (6, all tier 2)
- **`carnation`** (*Dianthus caryophyllus*): the clavel, Spain's flower, which also flavoured
  sops-in-wine. It names Portugal's Carnation Revolution of 1974. `distinct_from` east-asia's
  `fringed-pink`.
- **`madonna-lily`** (*Lilium candidum*): Minoan frescoes and the Annunciation lily. It was cut in
  drafting, but no list holds it.
- **`milk-thistle`** (*Silybum marianum*): white-marbled leaves and the Virgin's-milk legend.
  Silibinin from it is given against death-cap poisoning, which links to fungi.
  `distinct_from` `spear-thistle`.
- **`forget-me-not`** (*Myosotis*, genus): the drafter left it for north-america, but no list took
  it. The drowned-knight legend is German, and Alaska's state flower is noted in `why`.
- **`rapeseed`** (*Brassica napus*, with the swede): the yellow fields of European springs, oil
  and canola. `distinct_from` `indian-mustard` and `cabbage`.
- **`giant-fennel`** (*Ferula communis*): Prometheus's narthex and the thyrsus, with poisonous
  chemotypes in Sardinia (en.wikipedia Ferula communis). The page documents no human confusion
  with `fennel`, so it is `distinct_from`, not a lookalike.

### Boundary, duplicates, lookalikes
- **Boundary:** I grepped design/trees/regions/*.yaml for every scientific name and every
  `stands_for` member. Nothing on this list is in the tree catalogue. Savin, privet,
  dyer's greenweed and heather are distinct from the tree junipers, glossy privet, Etna broom
  and tree heath, and are marked so.
- **Duplicates:** the only real overlap was *Avena sterilis* (above). The other shared names in
  other lists are `distinct_from` mentions only: cabbage, madder, mistletoe, and carrot as a
  separate entry.
- **Lookalikes:** all pairs are two-way (the checker is clean). No new dangerous confusion is
  missing that Wikipedia supports. Mandrake and borage is still unsupported, as the drafter noted.

## B. Notes for other lists
- **middle-east-central-asia `oats`:** drop *Avena sterilis* from `stands_for` and "wild red oat"
  from `names`. The wild ancestor is the awned, shattering weed oat, which is `wild-oat` here by
  look. Keep the ancestry as lore ("domesticated from the wild oat *A. sterilis*, `wild-oat`").
  The two-way lookalike `oats` and `wild-oat` stays.
- **oceania `tutu`:** optionally add `distinct_from` `myrtle-leaved-sumac`, which now holds the
  Mediterranean and Japanese Coriarias.
- **east-asia `fringed-pink`:** optionally add `distinct_from` `carnation`.
- **south-southeast-asia `indian-mustard`:** optionally add `distinct_from` `rapeseed`.
- **north-america:** `forget-me-not` is claimed here. Alaska's lore (*Myosotis alpestris*, the
  state flower) is already in its `why`.
- **central-south-america `marigold`:** its guessed `distinct_from` id `pot-marigold` now exists,
  so nothing more is needed.

## C. Lore for step 3
- `cauliflower`:
  - Mark Twain, "Cauliflower is nothing but cabbage with a college education". This is general
    knowledge, from Pudd'nhead Wilson's Calendar (1894). It is not on en.wikipedia Cauliflower or
    Pudd'nhead Wilson; source it from the text or Wikiquote before using it.
  - A 2024 genomic study finds that cauliflower evolved from broccoli (en.wikipedia Cauliflower).
- `kale` (en.wikipedia Kale):
  - "off one's kail", Scots for too ill to eat;
  - Roman "Sabellian kale" as an ancestor of modern kales;
  - couve galega, the kale of caldo verde;
  - cavolo nero, also called lacinato or dinosaur kale.
- `meadowsweet`: Bayer used salicylic acid from meadowsweet for aspirin in 1899. It was called
  bridewort, strewn in churches for weddings and made into bridal garlands. It is a common spice
  in Scandinavian mead (en.wikipedia Filipendula ulmaria).
- `bluebell`: the bulbs hold mucilage and inulin, and the sap also works as an adhesive
  (en.wikipedia Hyacinthoides non-scripta).
- `giant-fennel` (en.wikipedia Ferula communis):
  - young stems and flower clusters were eaten in Rome and still are in Morocco;
  - the resin of subsp. *brevifolia* is gum ammoniac of Morocco;
  - Swedish *färla* (a school rod) is named from it;
  - ferulic acid is named after it.
- From east-asia's notes:
  - `daffodil`: the Chinese sacred lily (*Narcissus tazetta* var. *chinensis*, shuǐxiān), the
    New Year bulb;
  - `royal-fern`: zenmai, *Osmunda japonica*, a sansai;
  - `liquorice`: gāncǎo (*G. uralensis*);
  - `woad`: bǎnlángēn (*Isatis indigotica*);
  - `feather-grass`: *Stipa krylovii* and *S. grandis* on the Mongolian steppe.
- From middle-east-central-asia's notes:
  - `broad-bean`: ful medames;
  - `madder`: the reds of Persian and Anatolian carpets;
  - `mandrake`: Rachel and Leah's dudaim;
  - `daffodil`: narges in Persian poetry;
  - `sage`: maramiyeh tea;
  - `hyssop`: the Biblical hyssop is probably `zaatar`.
- From prehistoric's notes: `royal-fern`, a Jurassic Osmunda rhizome from Sweden (about
  180 Ma) with its cell nuclei preserved. This was not rechecked.
- From oceania's notes: `gorse`, `heather`, `ragwort`, `bramble`, `ivy` and `mistletoe` as New
  Zealand and Australian invaders (gorse planted for hedges, heather released in Tongariro for
  grouse).
