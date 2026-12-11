# Step-2 review: central-south-america (plants)

120 entries before (tiers 1: 28, 2: 57, 3: 35), 122 after (tiers 1: 28, 2: 58, 3: 36); groups shrub
38 (31%), graminoid 12, forb 68, fern 4. The header was regenerated with `tools/plants_check.py
--header`. The checker reports 0 errors and 0 warnings.

## A. Changes made

**The merge pass's new entries**
- `peyote` (added by the merge pass per the ruling): its tier (1), inclusion and group (`forb`, a small
  cactus) are right, and north-america no longer holds it, so there is no duplicate. The `why` was
  five lines long, so I cut it to the mescaline, Wirikuta and the Native American Church. The Sahagún
  and Nahuatl lore moves to C.
- `sisal` (split from `maguey`; henequen moved in by the merge pass): moving henequen in is right by
  the grouping rule. It is a narrow-leaved fibre agave grown in rows like sisal and used the same way.
  The tell is the leaves: henequen's are grey-green with widely spaced teeth, sisal's are smooth
  green. I couldn't support the "green gold" claim. It is not on Wikipedia's *Agave fourcroydes* or
  *Sisal* pages (I checked both), so I removed it from `names` and from `why`. These parts were
  confirmed and kept:
  - the name comes from the port of Sisal in Yucatán;
  - the Yucatán plantations now grow henequen;
  - sisal was the leading binder and baler twine;
  - dartboards are made of it;
  - Brazil is the largest producer, followed by Tanzania and Kenya. `why` now names only Brazil.

  Sources: en.wikipedia.org/wiki/Sisal and en.wikipedia.org/wiki/Agave_fourcroydes.

**Corrections**
- `damiana`: "said to have gone into the first margaritas" was wrong. Wikipedia says the liqueur is
  used in place of triple sec in margaritas, popular in Los Cabos. The bottle is shaped like a
  *pregnant* woman. Wikipedia also flags the aphrodisiac claim as uncited folklore, and `why` already
  says "reputed". Source: en.wikipedia.org/wiki/Turnera_diffusa.
- `diviners-sage`: "the strongest natural psychedelic by dose" is now "the most potent natural
  hallucinogen known". Salvinorin A is a kappa-opioid dissociative, not a classic psychedelic.
- `dieffenbachia`: I dropped the name "mother-in-law's tongue". That is mainly the snake plant's
  name, and sub-saharan-africa's `snake-plant` uses it. I added the Brazilian name comigo-ninguém-pode.
- `cattleya`: added *Guarianthe skinneri* (guaria morada, national flower of Costa Rica, formerly a
  Cattleya and alike in look) to `stands_for`.

**Additions (2)**
- `culantro` (*Eryngium foetidum*), tier 2, forb, inclusion edible, product and cultural. This is a
  staple herb of the region and is in no list: the recao of Puerto Rican sofrito and the shado beni
  of Trinidad, and it later went into Vietnamese and Thai cooking. It is `distinct_from` coriander
  (middle-east-central-asia).
- `loroco` (*Fernaldia pandurata*), tier 3, forb, inclusion edible and cultural. Its flower buds are
  a staple of Guatemala, Honduras and El Salvador, where they fill pupusas. Wikipedia says it is
  herbaceous, hence `forb`. Source: en.wikipedia.org/wiki/Fernaldia_pandurata.

**Checked and left alone**
- Boundary: no scientific name collides with the tree catalogue. The tree list's *Lonchocarpus
  longistylus* (balché) and *Fuchsia excorticata* are different plants from `barbasco` and
  `fuchsia`.
- Duplicates: I grepped every list by scientific name and by `stands_for` members and found none.
- Tiers: every tier-3 entry has two criteria or a lookalike pair. Lookalikes are two-way, and
  `taro` links back to `tannia`.
- Spot-checked from memory with no change needed: the Sipán peanuts, guaraná's caffeine, the
  Q'eswachaka rope, toquilla (UNESCO 2012), the Cattley packing story, Paxton's lily house and Edmond
  Albius.
- No dangerous forager confusion was found missing for this region that I could source. The pairs
  in the list are chaya/mala-mujer, maize/teosinte and tannia/taro.

## B. Notes for other lists
- **oceania `giant-water-lily`** (*Nymphaea gigantea*) has the same common name as `victoria`
  ("giant water lily"). The two look nothing alike, so no link is needed. If names must be unique,
  oceania could lead with "Australian giant water lily".
- **oceania `taro`** lists "tannia" among its `names`. That is the main name of my `tannia`
  (*Xanthosoma*), its lookalike pair. Suggest dropping it from taro's names: the confusion belongs
  in the pair, not the names.
- **middle-east-central-asia `coriander`**: add `distinct_from: culantro` (the American
  saw-toothed herb with the same smell), if wanted.
- **north-america `catclaw-acacia`** and my `cats-claw` both carry "uña de gato". They are different plants
  (*Senegalia greggii*, *Uncaria*), and both names are real. No change needed.
- **My notes file** (notes-central-south-america.md) still says peyote went to north-america. The
  ruling overrides it, but I didn't edit the notes, being outside this review's scope.

## C. Lore for step 3
- `peyote`: peyotl is the Nahuatl name, and Aztec use is recorded by Sahagún. The Wixárika
  pilgrimage to Wirikuta is in San Luis Potosí (from the step-1 notes).
- `sisal`: its native origin is uncertain, probably Chiapas, not Yucatán (no herbarium records
  there). It is a sterile hybrid propagated by bulbils and suckers, as henequen is. Henequen fibre is
  coarser than sisal and was pulped for paper in the 1920s (Wikipedia, *Sisal* and *Agave
  fourcroydes*). The "green gold" (oro verde) name of the Yucatán henequen boom is widely repeated
  but unsourced so far. Restore it only with a source.
- `damiana`: the damiana margarita of Los Cabos. It grows from southern Texas to South America and
  the Caribbean (Wikipedia, *Turnera diffusa*).
- `dieffenbachia`: comigo-ninguém-pode, "with me no one can", kept by Brazilian doorways against
  the evil eye (general knowledge, to check).
- `morning-glory`: east-asia's notes give *Ipomoea nil* (asagao), bred into mutant forms in Edo
  Japan, with the Iriya morning-glory fairs.
- `chili-pepper`, `sweet-potato`: east-asia's notes give gochugaru, Sichuan and Hunan, and Aoki
  Kon'yō's satsuma-imo famine crop. South-southeast-asia's notes give the bhut jolokia.
- `pineapple`: piña cloth of the Philippines. `water-hyacinth`: Bangladesh's floating gardens.
  `tobacco`: the Iranian Tobacco Protest of 1891–92 (middle-east-central-asia notes) and bidis.
- `cattleya`: monja blanca (*Lycaste skinneri*), Guatemala's national flower, is still unentered.
  It looks different from a cattleya, so it is a later split if one is wanted.
