"""Clay blocks (geology/soils-and-sediments; v0.2.41), for the global
worldgen palette: clay beds, the potter's and brickmaker's clay, not the
clay-rich subsoil of a soil profile (`subsoil_clay`, tools/textures/soil.py).

Clay is weathering's product: feldspar's remains, coloured by what the
water did to its iron. Iron oxidised gives red clay, the common one; iron
leached away from granite in a humid climate leaves white kaolin (china
clay); iron reduced in waterlogged beds gives grey-blue ball clay. How the
stone superclasses feed them: grey and rose granites weather to kaolin
where it is humid and to red or brown clay elsewhere; charcoal basalt to a
dark, iron-rich red clay; limestone leaves red terra rossa (a soil, for
chunk palettes). Written to assets/blocks/clay/.

| Block | Where | Look |
|---|---|---|
| clay_red | common, iron-rich | brick red |
| clay_kaolin | from granite in humid climates | white (china clay) |
| clay_grey | waterlogged or reduced beds | grey-blue (ball clay) |

Each block's faces are one `random` set of 8 tiles (symmetry `uniform`):
fine, smooth and low in contrast (clay has no grains to see), with faint
mottles of a second tone.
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
    contrast: float = 0.35


KINDS = [
    Kind("clay_red", "01MB1CACF1TWBGP6ZZY6CK1DD8",
         (((164, 82, 56), 0.5), ((150, 72, 50), 0.3), ((176, 94, 64), 0.2)),
         (((138, 64, 46), 0.06),), seed=18001),
    Kind("clay_kaolin", "01MB1CACFK7BQVZ9VV6S6G10BV",
         (((226, 222, 212), 0.5), ((216, 212, 200), 0.3), ((234, 232, 224), 0.2)),
         (((220, 206, 172), 0.06),), seed=18025),
    Kind("clay_grey", "01MB1CACGDC4REJ0R75VR32W17",
         (((128, 138, 144), 0.5), ((116, 126, 134), 0.3), ((140, 150, 154), 0.2)),
         (((150, 156, 160), 0.06),), seed=18049),
]


DEFINITIONS = [("clay/%s.json" % k.name, plain_definition(k.name, k.ulid, k.name)) for k in KINDS]  # (path, text)

TEXTURES = [("clay/%s" % k.name, tile_set(grain_set(k.colours, k.flecks, k.contrast), 8), atlas_size(8), k.seed)
            for k in KINDS]
