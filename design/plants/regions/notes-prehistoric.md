# Notes on the prehistoric plant candidates

**After review** (step 2 and the central pass). Now 14 entries (tiers 1: 4, 2: 8, 3: 2; shrub
2, graminoid 1, forb 4, fern 6, moss 1). Superseded below: `caytonia` was added in review to
fill the Jurassic gap, so it is no longer left out. Aethophyllum is gone from the tree
catalogue's `voltzia` stands_for.

13 entries (tiers 1: 4, 2: 7, 3: 2) in `prehistoric.yaml`, all `status: extinct`;
groups shrub 1, graminoid 1, forb 4, fern 6, moss 1. The periods run from the
Silurian to the Paleocene: Silurian-Devonian (cooksonia, baragwanathia), Early
Devonian Rhynie chert (rhynia, aglaophyton, asteroxylon), Middle Devonian
(metzgeriothallus), Carboniferous-Permian (lyginopteris, sphenophyllum), Middle
Triassic (aethophyllum), Early Cretaceous (montsechia, archaefructus),
Cretaceous (cretaceous-grasses) and Paleocene (limnobiophyllum). Fossil claims
checked one page at a time on English Wikipedia (German for Aethophyllum).

**Boundary with the tree and fungus lists.** Nothing here duplicates
design/trees/regions/prehistoric.yaml or design/fungi/regions/prehistoric.yaml;
`distinct_from` points at voltzia, calamites, lepidodendron and medullosa
(trees) and glomites and paleopyrenomycites (fungi, found inside aglaophyton
and asteroxylon). Pleuromeia, the 2 m Triassic lycopsid, is already a tree
entry. Medullosa's foliage (Neuropteris, Alethopteris), the commonest seed-fern
leaves of the Carboniferous floor, belongs to that tree entry, so the seed ferns
here are the scrambling lyginopterids.

## Lookalike ids expected from other regions
None. The one pair (rhynia and aglaophyton) is inside this list. Ids in
`distinct_from` all exist already (common-reed, duckweed, field-horsetail,
common-liverwort and the tree and fungus ids above).

## Left out or left for the regions
- **Weichselia reticulata** (Middle Jurassic to Cenomanian fern of the
  Iguanodon and Spinosaurus beds): grew like a tree fern, up to about 8.5 m, so
  it is the tree catalogue's call, not this list's.
- **Shrubby bennettites** (Wielandiella, the divaricate Williamsoniaceae):
  the tree entry `williamsonia` already stands for slender, branched bennettites;
  I couldn't check Wielandiella on Wikipedia.
- **Raiguenrayun**, an Eocene daisy head from Patagonia: no Wikipedia page, so
  not checked and left out; Asteraceae pollen from Late Cretaceous Antarctica is
  the Asteraceae page's oldest record.
- Zosterophyllum, Psilophyton, Horneophyton (in `rhynia`), Nematothallus,
  Callistophyton, Caytonia: left out to keep near the target and avoid more
  Devonian entries.
- Living genera with deep fossil records stay modern entries; their lore is
  below.

## Lore for other regions' entries
- `field-horsetail` (cosmopolitan): horsetails are the last of a group that
  once included the tree-sized Calamites and the scrambling Sphenophyllum of
  the coal swamps. (Wikipedia, Sphenophyllales; trees prehistoric.yaml.)
- `stags-horn-clubmoss` (cosmopolitan): clubmosses go back to Baragwanathia and
  Asteroxylon, Silurian-Devonian, over 400 Ma, and their kin Lepidodendron and
  Sigillaria laid down much of the Carboniferous coal. (Wikipedia, Baragwanathia,
  Asteroxylon.)
- `whisk-fern` (oceania): its leafless forked green stems with sporangia were
  long compared with Rhynia and the other rhyniophytes and called a living fossil
  of them, a view molecular work has dropped (general knowledge, not rechecked).
- `common-liverwort` (cosmopolitan): the oldest liverwort fossil,
  Metzgeriothallus, is Middle Devonian, about 385 Ma, and already had oil-body
  cells like living liverworts. (Wikipedia, Metzgeriothallus.)
- `duckweed` (cosmopolitan): floating relatives with leaves to 4 cm,
  Limnobiophyllum, grew in the Paleocene of Alberta and Saskatchewan, and the
  lineage goes back to the Maastrichtian of Patagonia (Aquaephyllum). (Wikipedia,
  Lemnoideae.)
- `common-reed` (cosmopolitan): Phragmites fossils are known from the Late
  Cretaceous Laramie and Black Creek formations of North America. (Wikipedia,
  Poaceae.)
- `mosquito-fern` (cosmopolitan): the Azolla event, about 49 Ma in the Eocene,
  when Azolla blooms on a freshened Arctic Ocean are thought to have drawn down
  carbon dioxide over some 800,000 years (general knowledge, not rechecked).
- `royal-fern` (europe-mediterranean): a Jurassic royal-fern rhizome from Sweden,
  about 180 Ma, is preserved so well that its cell nuclei and chromosomes show
  (general knowledge, not rechecked).

## Questions for the designer
- **Group for the early spore plants.** The living lists put clubmosses,
  horsetails and whisk fern under `fern`, so I put the rhyniophytes (cooksonia,
  rhynia), the pre-vascular aglaophyton, the lycophytes (baragwanathia,
  asteroxylon) and sphenophyllum there too: 6 of 13. Should the Devonian plants
  get a `forb` or their own group instead?
- **Group shares.** The list can't keep to the spec's shares; fossil herb-layer
  plants are mostly spore plants, and there are few non-tree fossil shrubs that
  aren't already tree entries. One shrub (lyginopteris).
- **cretaceous-grasses** is a group entry built on phytoliths (in dinosaur teeth
  and dung), not on whole plants; acceptable, or should early grasses wait for a
  named macrofossil?
- Devonian weight: six of thirteen entries are Silurian-Devonian, three from the
  Rhynie chert. The spec names Rhynia and Aglaophyton, so I kept both and added
  Asteroxylon; cut it if the list should spread further.
