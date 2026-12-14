# Notes on the North American plant candidates

**After review** (step 2 and the central pass). Now 109 entries (tiers 1: 29, 2: 59, 3: 21;
shrub 33, graminoid 12, forb 60, fern 4). Superseded below: `peyote` is in
central-south-america by the owner's ruling, not dropped by a checker tie; prairie crocus is
folded into a `pasqueflower` genus entry here (with the European pasqueflower), not kept
separate or sent to europe-mediterranean; `cardinal-flower` is its own entry, split from
`indian-tobacco`; heartbreak grass is east-asia's `heartbreak-grass`. Of the cuts,
`indian-grass`, `groundnut`, `black-cohosh`, `mock-orange`, `white-snakeroot`, `wood-lily` and
`hemp-dogbane` were added in review. Europe-mediterranean's `dog-rose`, `mistletoe` and
`bramble` now hold the American roses, *Phoradendron leucarpum* and the American brambles.
`forget-me-not` is europe-mediterranean's.

101 entries (tiers 1: 28, 2: 54, 3: 19) in `north-america.yaml`; groups shrub 32
(32%), graminoid 11 (11%), forb 54 (53%), fern 4, moss 0. The region is the tree
catalogue's: Canada, the United States and the temperate and arid north of Mexico
(the Chihuahuan and Sonoran deserts, Baja). Florida's subtropical plants (coontie,
ghost orchid, sawgrass, Spanish moss) are here too, as they are for trees.

Cosmopolitan already holds most of the boreal and arctic plants of this region (the
Vaccinium berries, Labrador tea, bearberry, bunchberry, fireweed, cloudberry,
sweetgrass, ostrich fern, the lady's slippers, water hemlock, false hellebore,
wapato, wokas), so this list is weighted to the temperate woods, prairie, deserts,
chaparral and the Southeast.

## Lookalike ids expected from other regions
- `lily-of-the-valley` (europe-mediterranean): for `ramps`. Appalachia has its
  own American lily of the valley (*Convallaria pseudomajalis*, often sunk in *C.
  majalis*), which grows in the same woods as ramps; the European entry should
  list `ramps` in its lookalikes as well as `wild-garlic`.
- `poison-hemlock` (europe-mediterranean): for `biscuitroot` and `yampa`, the
  edible western umbellifers. Poison hemlock is naturalised across the West where
  both are dug.
- Linked here and back already: `death-camas` with `chives` (cosmopolitan), as
  notes-cosmopolitan expected, and with `camas` and `wild-onion`; `poison-ivy`
  with `fragrant-sumac` and `virginia-creeper`; `american-grape` with `moonseed`.
- **Pairs I could not link, because the other half is in cosmopolitan and its
  list does not link back** (the checker would fail): please add these to
  cosmopolitan.yaml or say how to handle them:
  - `water-hemlock` with `yampa` and `biscuitroot` (the classic western
    confusion; *Cicuta douglasii* grows in yampa meadows);
  - `false-hellebore` with `ramps` (green false hellebore, *Veratrum viride*,
    comes up in the same Appalachian woods at the same time) and with
    `skunk-cabbage` (young leaves).
- Ids in `distinct_from`, not candidates yet: `sacred-lotus` (east-asia or
  south-southeast-asia), `pasqueflower` (europe-mediterranean), `rice` (east-asia
  or south-southeast-asia). `squash` now exists in central-south-america.

## Left for the regions (borderline calls)
- **central-south-america:** agave and maguey (pulque, tequila, mezcal and
  Mayahuel are central Mexican; lore for it below); lechuguilla could be a
  member of that entry; tobacco (cosmopolitan sent it to the tropics; lore
  below); maize, beans and the Mesoamerican squashes; chia; tepary bean (a
  Sonoran crop, but folded into beans unless that drafter splits it).
- **east-asia:** ginseng. American ginseng (*Panax quinquefolius*) looks and is
  used like *P. ginseng*, and its story is the trade to China, so by the grouping
  rule it belongs in that entry's `stands_for` (see questions). Ephedra too: Mormon
  tea and Brigham tea (*Ephedra nevadensis*, *E. viridis*) look like ma huang, whose
  lore is far larger; I left the genus there. Kudzu, Japanese honeysuckle,
  multiflora rose, Japanese knotweed (all major invaders here).
- **europe-mediterranean:** the dog rose entry should absorb the native wild roses
  (*Rosa acicularis*, Alberta's provincial flower; *R. arkansana* and *R. blanda*,
  the wild prairie rose of Iowa and North Dakota); blackberries (Himalayan
  blackberry, from the Caucasus, is the bramble of the Pacific Northwest; dewberries
  and *R. allegheniensis* in the East); currants and gooseberries (the native
  *Ribes*); red elderberry (*Sambucus racemosa*, circumboreal); pasqueflower
  (prairie crocus kept separate here, see questions); the European columbine
  (Colorado's is kept here). Invaders of North America whose home is Europe:
  garlic mustard, wild parsnip (the burns), Queen Anne's lace, chicory, ox-eye
  daisy, spotted knapweed, Scotch broom, English ivy, leafy spurge.
- **Taken here although they are invasive elsewhere or have wider lore:**
  `tumbleweed` and `cheatgrass` (Eurasian, but their cultural weight in the West
  strongly outweighs that at home); `sweet-clover` (as cosmopolitan proposed);
  `elodea` (native here; its invasion story is European, which should add lore
  rather than duplicate); `sunflower` (domesticated here, but now Ukraine's and
  Russia's oil crop; cosmopolitan could claim it under the several-regions rule);
  `pumpkin` (one of the Three Sisters, with Halloween and Thanksgiving lore; the
  Mesoamerican squashes left to central-south-america); `spanish-moss` (ranges to
  Argentina, but its lore is the Deep South); `spartina` (its invasive lore is
  Chinese, British and Pacific).

## Lore for other regions' entries
All from general knowledge, checked against Wikipedia where doubtful.
- **cosmopolitan:**
  - `bearberry` and `red-osier-dogwood`: kinnikinnick, the Algonquian smoking
    mixture of their leaves and bark with tobacco.
  - `sweetgrass`: one of the four sacred medicines of many Anishinaabe and Cree
    teachings, with tobacco, sage and cedar.
  - `ostrich-fern`: Tide Head, New Brunswick, calls itself the fiddlehead capital
    of the world.
  - `blueberry`: the western huckleberries (*Vaccinium membranaceum*, *V. ovatum*;
    *V. parvifolium*, red huckleberry, is red) belong in `stands_for`; huckleberry is
    Idaho's state fruit and a grizzly-bear food; wild blueberry is Maine's state
    fruit (lowbush barrens raked by hand).
  - `cranberry`: Massachusetts, Wisconsin and New Jersey bogs, flooded for the wet
    harvest; Thanksgiving sauce.
  - `wild-strawberry`: the Anishinaabe heart berry (ode'imin) and the Haudenosaunee
    strawberry ceremony.
  - `raspberry`: black raspberry (*Rubus occidentalis*) belongs in `stands_for`.
  - `fireweed`: floral emblem of Yukon; fireweed honey and jelly in Alaska.
  - `purple-saxifrage` is the floral emblem of Nunavut; `mountain-avens`
    (*Dryas integrifolia*) of the Northwest Territories.
  - `bunchberry`: chosen as Canada's national flower in Canadian Geographic's
    2017 poll (never adopted).
  - `cloudberry`: bakeapple, in Newfoundland and Labrador.
  - `violet`: the common blue violet is state flower of Illinois, New Jersey, Rhode
    Island and Wisconsin. `red-clover`: Vermont's state flower.
  - `meadow-grass`: Kentucky bluegrass gives the Bluegrass State and bluegrass
    music their names.
  - `purple-loosestrife`: a wetland invader across North America, controlled with
    *Galerucella* leaf beetles.
  - `hogweed`: cow parsnip (*Heracleum maximum*) is North America's.
  - `labrador-tea`: Hudson's Bay tea of the fur traders.
  - `water-hemlock`: spotted water hemlock is often called the most toxic plant
    in North America.
- **central-south-america:** agave: the Mescalero Apache are named for roasting
  mescal (agave hearts) in pits; lechuguilla (*Agave lechuguilla*) is the
  indicator plant of the Chihuahuan Desert, gives ixtle fibre, and poisons stock.
  Tobacco: the sacred tobacco of the Plains and the Haudenosaunee, *Nicotiana
  rustica* grown in the East, wild *N. attenuata* and *N. quadrivalvis* in the West,
  and John Rolfe's Virginia crop. Maize, beans and squash: the Three Sisters of
  the Haudenosaunee. Nopal: the eastern prickly pear (*Opuntia humifusa*) and
  *O. engelmannii* of the deserts belong in its `stands_for` (I kept chollas
  separate, being visibly different).
- **east-asia:** ginseng: American ginseng was dug in Appalachia ("sang") and
  shipped to Canton from the 1780s; Wisconsin grows most of the cultivated crop.
  Kudzu: "the vine that ate the South", planted for erosion control in the 1930s.
- **europe-mediterranean:** St John's wort: Klamath weed of California, the
  classic case of biocontrol by *Chrysolina* beetles in the 1940s. Ragweed
  (here) is spreading in Hungary and the Rhône valley. Tree-catalogue `elder` and
  `hazel` already hold the American species.

## Merges by look, and cuts
- **Merges:** the poison oaks into `poison-ivy`; skunkbush into `fragrant-sumac`;
  buffalo grass into `blue-grama` (both short curly shortgrass, the sod of sod
  houses); Christmas fern into `sword-fern`; western into eastern skunk cabbage;
  the flame azalea into `american-rhododendron`; cardinal flower into
  `indian-tobacco` (same genus; a looser merge, see questions); the Texas
  bluebonnet into `lupine`; the mariposas into `sego-lily`.
- **Big families against budget (scaled to ~10%):**
  - wild grasses 8 (~8): big and little bluestem, switchgrass, blue grama,
    bluebunch wheatgrass, cheatgrass, Indian ricegrass, cordgrass; plus wild
    rice (cereal) and rivercane (bamboo). Indian grass cut.
  - sedges and rushes 1 (~2): sawgrass.
  - orchids 1 (~2.5): ghost orchid; the lady's slippers are cosmopolitan.
  - Asteraceae other than crops and herbs 6 (~2.5): goldenrod, ragweed,
    black-eyed Susan, balsamroot, and the shrubs big sagebrush and rabbitbrush
    (purple coneflower counted as an herb, sunflower and Jerusalem artichoke as
    crops). Over: North America is the heart of the temperate daisies, and each
    of these makes a landscape or a state flower. Asters, compass plant, blanket
    flower, Joe-Pye weed, brittlebush and mule's ears cut.
  - legume herbs 4 (~2.5): lupine, locoweed, sweet clover, prairie turnip.
    Groundnut (*Apios*) cut.
  - succulents 4 (~2.5): barrel cactus, cholla, banana yucca, sotol (peyote
    dropped, see questions). Over
    because the deserts are a third of the region; lechuguilla, hedgehog cactus,
    night-blooming cereus and dudleyas cut, and prickly pears left in the tree
    catalogue's `nopal`.
  - rhododendrons and heathers 2 (~1): mountain laurel and the rhododendron group.
  - pondweeds and small aquatics 2 (~1.5): Canadian waterweed, American lotus.
  - ferns and allies 4 (~4); mosses 0 (5 are left for the other regions, and no
    North American moss beats the cosmopolitan three).
- **Cut to stay near 100:** Indian grass, asters, compass plant, groundnut,
  brittlebush, cenizo, black cohosh, soap plant (*Chlorogalum*), lechuguilla,
  trumpet creeper, greenbriers, trout lily, spring beauty, wild ginger, red
  baneberry, aronia, sweetfern, yerba santa, desert chia, shooting star,
  penstemons, licorice fern, the Eastern Agricultural Complex seed crops
  (goosefoot, sumpweed, maygrass).
- **Boundary:** the tree catalogue holds serviceberry, chokecherry, witch hazel,
  staghorn and poison sumac, yaupon, saw and dwarf palmetto, toyon, cascara,
  ocotillo, Joshua tree and soaptree yucca, mesquite, elder (with *Sambucus
  canadensis*), hazel (with *Corylus americana*), nopal and the cycads; none is
  duplicated. Chamise, manzanita, catclaw and rivercane are not in it.

## Questions for the designer
- **Peyote** was drafted here and also, at the same time, by central-south-america
  (`peyote`, *Lophophora williamsii*). To keep the checker clean I dropped mine.
  My case for North America: its whole range is the Chihuahuan Desert of Texas and
  northern Mexico, inside this region's extent, and its lore is split between the
  Native American Church (US and Canada) and the Wixárika pilgrimage to Wirikuta
  (San Luis Potosí, at the edge of that desert). If it moves here, my draft was tier
  1: psychoactive, cultural, medicinal, striking.
- **Pumpkin against squash.** central-south-america's `squash` is *Cucurbita pepo*
  with the other squashes as members; my `pumpkin` is the field-pumpkin form of the
  same species, kept as visibly different (huge ribbed orange fruit) and separately
  used (jack-o'-lanterns, pie), with the eastern domestication and Three Sisters lore.
  Fold it into `squash` if the cultivated-form rule is read more strictly.
- **The two missing link-backs** above (`water-hemlock` with yampa and biscuitroot,
  `false-hellebore` with ramps and skunk cabbage) need an edit to
  cosmopolitan.yaml, which I was not to touch.
- **American ginseng.** By the grouping rule it is a member of the East Asian
  ginseng entry (same look, same use), and I left it out. It is one of the most
  storied plants of Appalachia, though; if range plus a separate trade story
  should count, it could be a North American entry.
- **Prairie crocus and pasqueflower** are two species that look much alike (and
  *Pulsatilla patens* is also Eurasian). I kept prairie crocus for Manitoba and
  South Dakota; merge it into Europe's pasqueflower if one entry is wanted.
- **Group for coontie,** a cycad: not a flowering plant, not a fern. I made it
  `shrub` (a woody stem, mostly buried); it could be `forb` by look. Chollas and the
  rosette succulents (yuccas, sotol) I made `forb` per "succulents and small cacti",
  though chollas reach shrub size with woody skeletons.
- **Rivercane** is a bamboo; the spec puts "the bamboos" in the tree catalogue, but
  this one is not there, so it is here as a graminoid under the "not in the tree
  catalogue comes here" rule.
- **Sunflower** could be cosmopolitan under the several-regions rule (Ukraine,
  Russia, Van Gogh); I kept it for its domestication and Plains lore.
- **`indian-tobacco`** merges cardinal flower by genus rather than by look (scarlet
  spire against a small blue weed); split it or drop the member if that is too loose.
- Several common names in the sources use the word "squaw" (beargrass, yampa,
  partridgeberry); I left them out of `names`.

## Discoveries worth flagging
- **Sweet clover** gave the world warfarin, via cattle bleeding to death on spoiled
  hay.
- **Creosote bush's** King Clone, about 11,700 years old, is one of the oldest
  living things.
- **Skunk cabbage** heats itself enough to melt snow; **mountain laurel** fires
  its pollen with spring-loaded stamens.
- **Partridgeberry's** paired flowers make one berry with two navels.
- **Moonseed** and wild grape: one crescent seed against several round ones.
