# Notes on the prehistoric fungus candidates

14 entries (tiers 1: 5, 2: 6, 3: 3) in `prehistoric.yaml`. Kept short, as the spec asks.

## Cross-references, not entries
- `prototaxites` is a tree entry, and `tortotubus` names it in `distinct_from`. In 2025 it was argued to be its own lineage, not a fungus.
- **Fossils of living genera** go to their living entries, as in the tree file:
  - *Usnea*-like lichens in Baltic amber (about 34 Ma; Kaasalainen et al. 2020) are lore for `old-mans-beard`.
  - The 100-Ma *Stemonitis* in Burmese amber (Rikkinen et al. 2019) is the only definite Mesozoic slime mould and looks the same as the living genus. No *Stemonitis* (chocolate tube slime) entry exists yet, so cosmopolitan should add one.
- `baltic-amber-tree`, `dominican-amber-tree` and `agathoxylon` (Cerro Cuadrado) are lore links only.

## Left out
- ***Phellinites digiustoi*** (Jurassic "bracket", Cerro Cuadrado): probably the bark of *Araucaria mirabilis* (Hibbett et al. 1997).
- **Princeton chert ectomycorrhizae** (48.7 Ma, on *Pinus*; LePage et al. 1997): the first fossil ectomycorrhizae, but the fungi are undescribed. It could be a tier-3 entry if mycorrhizae matter for worldgen.
- **Microscopic fossils with nothing to picture:** *Palaeancistrus* (Pennsylvanian clamp connections) and the other 40-odd Rhynie chert fungi (chytrids, oomycetes).
- **Nematophytes** (*Nematothallus*) and the 2.4-Ga Ongeluk filaments: not shown to be fungi.
- **The Carboniferous "coal gap"** (white rot evolving late; Floudas et al. 2012, disputed by Nelsen et al. 2016): there is no fossil to make an entry of, but it is lore for wood decay.

## Contested (said so in `why`)
- Fungus at all: `ourasphaira`, `tappania`.
- Higher fungi or not: `tortotubus`.
- Lichen or plant: `spongiophyton`.
- Fungus or alga, and whether the spike is global: `reduviasporonites`. Newer chemistry favours a fungus.
- `winfrenatia`'s partners were reinterpreted in 2009, but it is not doubted to be a lichen.

## Spec problems
- **Kinds have no value for microscopic fossils.** Six entries use `mould` for hyphae, spores and mycorrhizae inside plants. A `microfossil` kind, or a sentence in the spec, would be more honest.
- **`period`** needs an age in Ma as well as a name, e.g. `{name: Early Devonian, ma: [410, 407]}`. *Tappania* spans about 1,630–800 Ma, and grouped amber entries differ by about 10 Myr.
- **Trace fossils.** `death-grip-leaf-scars` is evidence of a fungus, not the fungus itself, so `rank: group` is a stretch.
- **`status`** is `prehistoric` here, but the tree file uses `extinct` for the same case. The two catalogues should agree.

## Worth flagging to the designer
- **Fungus on fungus on fungus:** a 100-Ma amber mushroom infected by a parasite that is itself parasitized (Poinar & Buckley 2007).
- **Mushroom-eating beetles:** Burmese amber holds four mushroom forms alongside rove beetles specialised for eating them, about 99 Ma (Cai et al. 2017).
- **Zombie ants:** at least 48 Ma old (Messel leaf scars), and zombie fungi on an ant pupa and a fly appear in 99-Ma amber (2025).
- **The fungal spike:** fungi may have briefly dominated land as the end-Permian forests died. This is a strong image for a blighted dimension.
- **The oldest mushroom is stone, not amber:** *Gondwanagaricites*, 115–113 Ma, in Brazil.
