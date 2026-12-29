"""Sand blocks (geology/soils-and-sediments; v0.2.41), for the global
worldgen palette.

Sand is not ground-up rock but what survives the grinding: at sand size a
rock falls apart into its minerals, and weathering and transport destroy
the weak ones (feldspar to clay, the dark minerals to clay and iron
oxide), leaving quartz, hard and nearly colourless. So mature sand, far
from its source, is quartz, white to gold by its iron staining, whatever
rock it came from (grey granite mountains feed tan beaches); grey sand is
immature, near young mountains and glaciers, its feldspar and dark grains
still in it; black sand is basalt or volcanic glass worn into a beach
before it breaks down. Some sand isn't from bedrock at all: carbonate sand
is shell and coral, following warm seas. Rare sands (olivine, garnet,
magnetite, gypsum) are for chunk palettes. How the stone superclasses
feed them: tan and red sandstones fall apart into quartz sand; grey and
rose granites give grey sand near their source, quartz far away; charcoal
basalt gives black sand near its source; the white and cream limestones
dissolve rather than crumble and give little sand. Written to
assets/blocks/sand/.

| Block | Where | Look |
|---|---|---|
| sand_quartz (the default) | mature sand: most beaches, dunes and rivers | tan to gold |
| sand_red | deserts | iron-coated quartz, orange-red |
| sand_grey | near young mountains and glaciers | salt-and-pepper grey |
| sand_black | near basalt and volcanoes | black, a few glints |
| sand_carbonate | warm coasts | white to pinkish white: shell and coral |

Each block's faces are one `random` set of 8 tiles of grains (symmetry
`uniform`), at full contrast: inter-texel contrast is what reads as loose
grains (stone's is low).
"""
from dataclasses import dataclass

from textures.common import atlas_size, grain_set, plain_definition, tile_set


@dataclass(frozen=True)
class Kind:
    name: str
    ulid: str
    colours: tuple    # ((r, g, b), weight)
    flecks: tuple     # ((r, g, b), share of texels)
    seed: int
    contrast: float = 1.0


KINDS = [
    Kind("sand_quartz", "01MB1CACBWW27KP96MXR4Y1GB1",
         (((204, 182, 138), 0.5), ((188, 166, 122), 0.3), ((218, 200, 160), 0.2)),
         (((150, 132, 100), 0.04), ((234, 228, 212), 0.05)), seed=17001),
    Kind("sand_red", "01MB1CACCFKHP61QQ07Q7DZ484",
         (((196, 120, 72), 0.5), ((178, 104, 62), 0.3), ((210, 138, 88), 0.2)),
         (((150, 84, 50), 0.04), ((226, 172, 122), 0.04)), seed=17025),
    Kind("sand_grey", "01MB1CACD7A070SXVZDJ1M6T0P",
         (((150, 148, 142), 0.5), ((132, 130, 126), 0.3), ((168, 166, 160), 0.2)),
         (((66, 66, 70), 0.12), ((214, 210, 202), 0.10)), seed=17049),
    Kind("sand_black", "01MB1CACDT0ZK6CB0T7WJDPDZF",
         (((52, 50, 52), 0.5), ((42, 40, 44), 0.3), ((66, 64, 66), 0.2)),
         (((110, 108, 110), 0.05), ((160, 160, 168), 0.02)), seed=17073),
    Kind("sand_carbonate", "01MB1CACEF7B2TXDCW3ZS1EZCG",
         (((232, 226, 212), 0.5), ((222, 214, 198), 0.3), ((242, 238, 228), 0.2)),
         (((228, 194, 188), 0.05), ((196, 188, 172), 0.04)), seed=17097),
]


DEFINITIONS = [("sand/%s.json" % k.name, plain_definition(k.name, k.ulid, k.name)) for k in KINDS]  # (path, text)

TEXTURES = [("sand/%s" % k.name, tile_set(grain_set(k.colours, k.flecks, k.contrast), 8), atlas_size(8), k.seed)
            for k in KINDS]
