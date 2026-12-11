# Step-2 review: cosmopolitan

103 entries before, 107 after (tiers 1: 29, 2: 56, 3: 22; groups shrub 17, graminoid 14, forb 65,
fern 8, moss 3). The header was regenerated with the checker, and `tools/plants_check.py` reports 0 errors
and 0 warnings across the catalogue (931 candidates at the time of the run).

## A. Changes made

**Corrections to `why`, checked on Wikipedia**
- `arctic-willow`: the catkin-fluff wick was wrong. Per en *Salix arctica*, decayed flowers (suputiit) are
  mixed with moss for the kudlik (qulliq) wick, and young shoots are eaten. The text now says that.
- `bearberry`: "to tan leather in Scandinavia and Russia" is supported by neither en *Arctostaphylos
  uva-ursi* nor sv *Mjölon*. Replaced with what sv *Mjölon* does give: a dye, yellow, grey with alum and
  black with iron vitriol.
- `bogbean`: "Scandinavian beer" is now "Swedish beer" (en *Menyanthes*: Westrogothia peasants used the
  leaves in place of hops). "Famine bread" is now "emergency flour" (the page says an "unpalatable flour
  for emergency use").
- `marsh-marigold`: the claim "strewn on doorsteps in Ireland on May Eve against fairies and witches" is
  not on en *Caltha palustris*. en *Beltane* lists marsh marigold among the yellow flowers put at doors and
  windows for Beltane, and the text now says that.
- `haircap-moss`: dropped "rope", which I didn't check. Brooms, baskets and mattress stuffing stay.

**Fields**
- `raspberry` stands_for: added *Rubus occidentalis*, the black raspberry (north-america's notes).
- `blueberry` stands_for: added the western huckleberries *V. membranaceum* and *V. ovatum*
  (north-america's notes).
- `lingonberry` distinct_from: added `partridgeberry` (north-america, *Mitchella repens*). The two share a
  name in Newfoundland and are both red-berried evergreens of the forest floor.
- `barnyard-grass` distinct_from: added `kodo-millet`. Its stands_for holds *Echinochloa frumentacea*,
  Indian barnyard millet, and "barnyard millet" is also one of this entry's names.
- `jimsonweed` distinct_from: added `datura-metel`. south-southeast-asia keeps the pair as distinct, not as
  lookalikes, because the danger is the same on both sides.
- `chives` distinct_from: added `chinese-chives` (flat leaves, white flowers, a garlic smell).

**Additions (4)**
- `glasswort` (*Salicornia*, group, forb, tier 2: edible, product, ecological). It grows in salt marshes
  across the Northern Hemisphere and southern Africa. It is eaten as marsh samphire in Britain and as sea
  asparagus or beach asparagus in North America, and its ash was a source of soda ash for glass and soap
  until the Leblanc process. Source: en *Salicornia*. No list had it.
- `lyme-grass` (*Leymus arenarius* with *L. mollis*, graminoid, tier 2: ecological, product, edible). It
  binds dunes round the north. Icelanders harvested it as a wild grain by the 12th century (en *Leymus
  arenarius*), and Yupik and Inuit weave its leaves into baskets, mats and fish-drying ropes (en *Leymus
  mollis*). It is distinct from `marram-grass` (europe-mediterranean) and `sheepgrass` (east-asia).
- `roseroot` (*Rhodiola rosea*, forb, tier 3: medicinal, edible). east-asia cut it as circumboreal. The
  shoots are cooked like spinach, and it is sold as golden root in Russia and eastern Europe and used to
  flavour vodka. The text says plainly that there is no good clinical evidence that it works (en *Rhodiola
  rosea*). The rose smell of the cut root is general knowledge: the name says so, but the page doesn't.
- `arctic-bramble` (*Rubus arcticus*, forb, tier 3: edible, cultural, flowers). It is the Finnish
  mesimarja of liqueur, the Swedish åkerbär (provincial flower of Norrbotten) and the Alaskan nagoonberry.
  This comes from general knowledge and was not rechecked. It was in the pilot's cut list, and the
  catalogue now has room.

**Checked and left alone**
- No retiers, merges, splits or group changes were needed.
- Every scientific name and stands_for member was grepped against the tree catalogue and all plant lists.
  Nothing in this list collides with either.
- Tier-3 entries all meet two criteria or are half of a lookalike pair.
- Spot-checks that held without a fetch, as well-attested claims: chives as the only Allium native to both
  hemispheres, the Jamestown datura of 1676, the borscht–hogweed origin, ingenol mebutate (2012), Timothy
  Hanson, the four US violet states, Iceland's holtasóley, and the El Sidrón yarrow.

## B. Notes for other lists

**Cosmopolitan entries whose lore is mostly one region's.** These are proposals for the central pass, by
the ruling that a plant native on several continents goes to the region whose lore it mainly carries.
- Strong, to **europe-mediterranean**. Each is a European native, now a weed or native elsewhere too,
  whose lore is all European.
  - `buttercup`: butter under the chin.
  - `broad-leaved-dock`: "nettle in, dock out", Chaucer.
  - `scarlet-pimpernel`: poor man's weatherglass, Orczy.
  - `harebell`: bluebell of Scotland, witches' thimbles; nothing North American.
  - `bog-myrtle`: gruit, Scottish midges.
- Weaker, a designer call. The lore here is also European, but these are boreal plants of the kind this
  list was built from, and moving them all would thin the circumboreal set.
  - `ribwort-plantain`: soldiers, landnam pollen.
  - `marsh-marigold`: Beltane, the Marian name.
  - `twinflower`: Linnaeus.
  - `bog-rosemary`: Linnaeus's Andromeda. If it moves, it should go with `labrador-tea`'s lookalike link
    intact.
  - `bogbean`: Swedish beer.
  - `butterwort`: tätmjölk.
- **Keep here:** the rest have lore in two or more regions. Examples: `self-heal` (Europe and China),
  `burdock` (Velcro and gobō), `white-clover` and `wood-sorrel` (the shamrock and katabami), `hogweed`
  (borscht, Kamchatka, pushki), `violet` (Napoleon and four US states).

**Regional entries that ought to be cosmopolitan**
- **east-asia `sweet-flag`:** the strongest case. Its stands_for already holds *Acorus americanus*, rat
  root. Its lore spans Japan (shōbu-yu), Korea (Dano), India (vacha), the Cree and Ojibwe rat root, and
  European calamus (candied root, Whitman's *Calamus* poems). That is a plant with lore everywhere.
- **east-asia `buckwheat`:** a judgement call. Origin and soba are East Asian, but grechka and kasha in
  Russia and Ukraine and the Breton galettes give it large European lore as well, which is the cannabis and
  cotton pattern.
- **south-southeast-asia `nut-grass`:** a weak case ("the world's worst weed", worldwide). The musta and
  nagarmotha lore is Indian, so I would leave it.

**Duplicates and back-links**
- **north-america `sacred-datura` and south-southeast-asia `datura-metel`:** both list *Datura innoxia* in
  `stands_for`. One of them should drop it. *D. innoxia* is American, so sacred-datura is the natural
  home.
- **The name "dhatura":** it is on both `jimsonweed` (here) and `datura-metel`. The Shiva offering is
  mainly *D. metel*. I kept the name and lore here, since both species are offered, but the central pass
  may prefer to drop "dhatura" from `jimsonweed`.
- **north-america `partridgeberry`:** may add `lingonberry` to `distinct_from` (the shared Newfoundland
  name).
- **europe-mediterranean `marram-grass` and east-asia `sheepgrass`:** may add `lyme-grass` to
  `distinct_from`.
- **east-asia's notes:** list Rhodiola as cut. It is now `roseroot` here.
- **south-southeast-asia `kodo-millet`:** may add `barnyard-grass` to `distinct_from`.

## C. Lore for step 3

**Facts found in this review**
- `arctic-willow`: decayed flowers (suputiit) mixed with moss for kudlik wicks. Twigs are fuel. The shoots,
  eaten raw, are high in vitamin C. Medicinal uses: toothache, bleeding, diarrhoea. (en *Salix arctica*)
- `bearberry`: a dye in Sweden, yellow, grey with alum, black with iron vitriol (sv *Mjölon*). Kinnikinnick
  is especially western First Nations. There is no good evidence for the urinary use (en *Arctostaphylos
  uva-ursi*).
- `bogbean`: Westrogothia (Västergötland) beer kept from souring by the leaves. In China it is a "sleeping
  herb" (*Guangdong Xin Yu*, 1678). (en *Menyanthes*)
- `marsh-marigold`: Beltane door and window flowers, which "evoked fire" (en *Beltane*). The name is Mary's
  gold, from Easter church use. It is edible cooked but not raw, from protoanemonin (en *Caltha
  palustris*).
- `glasswort`: tétines de souris among French speakers in Atlantic Canada, and crow's foot greens in Nova
  Scotia. Low-sodium salts are made from it in India (Saloni, from *S. brachiata*) and Korea. Experimental
  biodiesel farms grow it in Saudi Arabia, Eritrea and Sonora. (en *Salicornia*)
- `lyme-grass`: cutting it was a penal offence under 17th- and 18th-century British dune laws, and it was
  used for thatch and rough cloth (en *Leymus arenarius*). The Kwakwaka'wakw lined lupine-root cooking boxes
  with it, and Inuit used it to insulate boots (en *Leymus mollis*).
- `roseroot`: names include Aaron's rod and orpin rose. Rosavins are highest in Russian material, and the
  FDA has issued warnings over supplement claims (en *Rhodiola rosea*).

**Lore from other lists' notes to fold into these records.** All of it is there, with its source:
- From central-south-america: totora and the Uros (`common-club-rush`), verdolagas with pork
  (`purslane`), Peruvian brown cotton, toloache (`jimsonweed`), amapola in Sinaloa, Chilean sphagnum
  exports, Utricularia humboldtii in tepui bromeliads.
- From east-asia: Dangun's mugwort, the nanakusa herbs (`shepherds-purse`, `common-chickweed`), the white
  hare of Inaba (`cattail`), Shinto asa (`cannabis`), misohagi at Obon (`purple-loosestrife`), igusa farms,
  warabi-mochi, Japan's three poisonous plants, the Kamchadal hogweed spirit, sugigoke, dāngguī and ashitaba
  (`angelica`), the katabami crest, tùsīzǐ.
- From north-america: kinnikinnick, the four sacred medicines (`sweetgrass`), Tide Head, the huckleberry
  and Maine state fruits, the cranberry bogs, ode'imin, the Canadian Geographic 2017 bunchberry poll, the
  NWT and Nunavut emblems, Hudson's Bay tea, the Bluegrass State.
- From europe-mediterranean: the Reinheitsgebot and henbane beer (`hops`), the Gazi poppy goddess, Athens'
  violet.
- From middle-east-central-asia: Afghan and Iranian opium, the Scythian hemp of Herodotus, the Aral cotton,
  the mudhif reed houses (`common-reed`), fattoush and khorfeh (`purslane`).
- From oceania: aruhe fernroot (`bracken`), raupō pollen cakes, pūhā boil-up, the Rapa Nui totora,
  Tasmanian poppies, flatweed and murnong, New Zealand sphagnum exports, pōpolo (`black-nightshade`).
- From south-southeast-asia: bhang at Holi, Bengal opium, Harappan cotton and khadi.
- From sub-saharan-africa: dagga and Lesotho's 2017 licence, Kano dye pits, managu, kweek, Typha on the
  Niger irrigation schemes.
- From prehistoric: Calamites and Sphenophyllum (`field-horsetail`), Baragwanathia (`stags-horn-clubmoss`),
  Metzgeriothallus (`common-liverwort`), Limnobiophyllum (`duckweed`), the Cretaceous Phragmites, the
  Azolla event.
- **Unchecked, keep or soften at the records stage:** `white-water-lily` as a medieval anaphrodisiac for
  monks.
