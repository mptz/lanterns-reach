"""Soil blocks (geology/soils-and-sediments; v0.2.41): the world's topsoils
and subsoils, for the global worldgen palette.

Soil is a product of climate, organisms, relief, parent material and time;
a profile is a few feet deep, so at 1-ft blocks digging shows it. A
topsoil's colour is mostly its organic matter (black under grassland, brown
under forest, bleached grey under conifers); a subsoil's mostly iron and
water (yellow-brown, red, rust, blue-grey) or lime (pale, white nodules).
Five of each, combined, give the world's main profiles. There are no
biomes (`worldgen/field-driven-features`): worldgen will choose a profile
from the fields; the conditions below are what each block is for. Soils
that follow the rock or a locality rather than climate (terra rossa over
limestone, loess, volcanic ash soil) belong in chunk palettes, not here;
sands, gravels and clays are their own groups. Written to
assets/blocks/soil/, a block's definition beside its texture.

Topsoils:

| Block | Where | Look | Soil science |
|---|---|---|---|
| soil_loam (the default; `dirt` before) | temperate forest and meadow | mid brown, crumbly | the temperate default |
| soil_black_earth | prairie and steppe | near-black crumbs; thick (2-3 ft) | chernozem, the most fertile |
| soil_podzol | cold conifer forest, sandy acid ground | ash-grey bleached grains, a thin layer | podzol's bleached (E) layer, taken as its topsoil |
| soil_peat | bog, moor, wet tundra | dark brown, fibrous | peat (fuel) |
| soil_desert | arid and semi-arid | pale buff, gritty | desert soil |

Subsoils:

| Block | Under | Look | Soil science |
|---|---|---|---|
| subsoil_clay | loam | yellow-brown clay | clay-rich subsoil |
| subsoil_laterite | loam in the humid tropics | brick red with dark iron nodules | laterite (hardens in air; bauxite) |
| subsoil_rust | podzol | orange-rust | podzol's rusty (B) layer |
| subsoil_gley | peat; waterlogged ground | blue-grey with rust mottles | gley (poor drainage) |
| subsoil_caliche | black earth (deeper) and desert soil | pale with white lime nodules; hard | hardpan (blocks roots) |

Profiles, top to bottom, with the grass kinds (tools/textures/grass.py):
meadow or sward / loam / clay; prairie or steppe / black earth / caliche;
conifer forest / podzol / rust; tropics (sward, savanna) / loam /
laterite; desert / desert soil / caliche; moor or tundra / peat / gley.

Each block's faces are one `random` set of 8 tiles (symmetry `uniform`): a
base of the kind's colours texel by texel, and the feature that makes it
recognisable (crumbs, fibres, grains, nodules, mottles), each inside its
tile, so any tile meets any other without a seam.
"""
from dataclasses import dataclass

from textures.common import N, atlas_size, h01, tile_set


@dataclass(frozen=True)
class Feature:
    shape: str        # speck (single texels) | crumb (1-3 texels) | nodule (1-6, ragged) | mottle (a soft blotch, blended) | fibre (a 2-3 strand)
    colour: tuple     # (r, g, b)
    amount: float     # speck: the share of texels; the others: how many a tile


@dataclass(frozen=True)
class Kind:
    name: str
    ulid: str
    colours: tuple    # ((r, g, b), weight): the base, texel by texel
    features: tuple   # Feature, ...
    seed: int


def pick(u, weighted):
    total = sum(w for _, w in weighted)
    acc = 0.0
    for value, w in weighted:
        acc += w / total
        if u < acc:
            return value
    return weighted[-1][0]


KINDS = [
    # Topsoils.
    Kind("soil_loam", "01M8F3N34KP3V5GR6YZN05KRG3",
         (((112, 84, 58), 0.5), ((96, 72, 48), 0.3), ((130, 100, 70), 0.2)),
         (Feature("crumb", (78, 58, 40), 7), Feature("speck", (150, 120, 88), 0.04)), seed=23757),
    Kind("soil_black_earth", "01MB17P010WEY0638HK9970HMP",
         (((52, 44, 38), 0.5), ((40, 34, 30), 0.3), ((66, 56, 46), 0.2)),
         (Feature("crumb", (80, 68, 56), 7), Feature("speck", (28, 24, 22), 0.05)), seed=24001),
    Kind("soil_podzol", "01MB17P01T4KWA8PW6F6RT2HVD",
         (((168, 160, 150), 0.5), ((150, 142, 134), 0.3), ((186, 180, 170), 0.2)),
         (Feature("speck", (96, 90, 86), 0.06), Feature("speck", (214, 210, 202), 0.06)), seed=24025),
    Kind("soil_peat", "01MB17P02KCQQA54BVZTCJMCJ0",
         (((64, 44, 30), 0.5), ((52, 36, 26), 0.3), ((82, 58, 38), 0.2)),
         (Feature("fibre", (118, 90, 56), 8), Feature("speck", (40, 28, 20), 0.05)), seed=24049),
    Kind("soil_desert", "01MB17P03EZZ7TDVD7DTE7V64T",
         (((186, 160, 124), 0.5), ((168, 142, 110), 0.3), ((200, 180, 146), 0.2)),
         (Feature("crumb", (140, 120, 96), 4), Feature("speck", (214, 198, 166), 0.05)), seed=24073),
    # Subsoils.
    Kind("subsoil_clay", "01MB17P04CDNCHWQ02EMAM0ZP5",
         (((168, 122, 70), 0.5), ((150, 106, 60), 0.3), ((182, 140, 84), 0.2)),
         (Feature("mottle", (140, 98, 56), 2), Feature("speck", (126, 88, 50), 0.03)), seed=24097),
    Kind("subsoil_laterite", "01MB17P053KRQNF0JWV5NW61H3",
         (((166, 74, 44), 0.5), ((148, 62, 38), 0.3), ((184, 90, 54), 0.2)),
         (Feature("nodule", (92, 40, 28), 4), Feature("speck", (200, 118, 70), 0.03)), seed=24121),
    Kind("subsoil_rust", "01MB17P05XYYGYSDSCBPQN4CV1",
         (((176, 104, 48), 0.5), ((156, 88, 40), 0.3), ((192, 122, 60), 0.2)),
         (Feature("mottle", (140, 72, 34), 2), Feature("speck", (120, 64, 30), 0.03)), seed=24145),
    Kind("subsoil_gley", "01MB17P06FZ47JMDPRDFGXQ3XV",
         (((122, 132, 128), 0.5), ((106, 116, 114), 0.3), ((138, 146, 140), 0.2)),
         (Feature("mottle", (164, 100, 52), 3), Feature("speck", (90, 98, 96), 0.03)), seed=24169),
    Kind("subsoil_caliche", "01MB17P071CDE73H806TRJX6YY",
         (((204, 194, 170), 0.5), ((188, 176, 150), 0.3), ((176, 160, 130), 0.2)),
         (Feature("nodule", (238, 234, 224), 4), Feature("speck", (160, 146, 120), 0.03)), seed=24193),
]


def blobs(seed, t, f, k):
    """The texels of a tile's features of one kind (f the feature's index):
    each a small shape placed wholly inside the tile."""
    out = set()
    for i in range(int(f.amount)):
        u = lambda j: h01(seed + 700 + 13 * k + t, i, j)
        if f.shape == "crumb":
            cells = [(0, 0)] + ([(1, 0)] if u(2) < 0.5 else []) + ([(0, 1)] if u(3) < 0.4 else [])
        elif f.shape == "nodule":  # 1 to 6 texels, ragged: a grain, a pair, a 2 x 2, a round 3
            form = int(u(2) * 4)
            base = [[(0, 0)], [(0, 0), (1, 0)], [(0, 0), (1, 0), (0, 1), (1, 1)],
                    [(0, 0), (1, 0), (-1, 0), (0, 1), (0, -1), (1, 1)]][form]
            cells = [c for j, c in enumerate(base) if j == 0 or h01(seed + 760 + t, i, j) < 0.8]
        elif f.shape == "mottle":
            r = 1.4 + 0.6 * u(2)
            cells = [(dx, dy) for dx in range(-2, 3) for dy in range(-2, 3)  # a solid core, a ragged rim
                     if dx * dx + dy * dy <= (r - 0.8) ** 2
                     or (dx * dx + dy * dy <= r * r and h01(seed + 750 + t, i, 5 * dx + dy) < 0.6)]
        elif f.shape == "fibre":
            step = [(1, 0), (0, 1), (1, 1), (1, -1)][int(u(2) * 4)]
            cells = [(step[0] * j, step[1] * j) for j in range(2 + int(u(3) * 2))]
        else:
            raise ValueError(f.shape)
        xs = [c[0] for c in cells]
        ys = [c[1] for c in cells]
        # Placed so the whole shape lies inside the tile.
        ox = -min(xs) + int(u(0) * (N - (max(xs) - min(xs))))
        oy = -min(ys) + int(u(1) * (N - (max(ys) - min(ys))))
        out.update((ox + dx, oy + dy) for dx, dy in cells)
    return out


def soil_set(kind):
    def make(seed):
        shapes = {}

        def feature_at(t, x, y):
            for k, f in enumerate(kind.features):
                if f.shape == "speck":
                    if h01(seed + 600 + 7 * k + t, x, y) < f.amount:
                        return f.colour
                    continue
                if (t, k) not in shapes:
                    shapes[(t, k)] = blobs(seed, t, f, k)
                if (x, y) in shapes[(t, k)]:
                    return f.colour
            return None

        def mottled(t, x, y):
            return any(f.shape == "mottle" and (x, y) in shapes.get((t, k), ()) for k, f in enumerate(kind.features))

        def px(t, x, y):
            base = pick(h01(seed + t, x, y), kind.colours)
            c = feature_at(t, x, y)
            if c is None:
                c = base
            elif mottled(t, x, y):  # a mottle blends into the base, texel by texel
                m = 0.45 + 0.45 * h01(seed + 800 + t, x, y)
                c = tuple(m * a + (1 - m) * b for a, b in zip(c, base))
            v = 0.93 + 0.14 * h01(seed + 50 + t, x, y)
            return tuple(ch * v for ch in c)
        return px
    return make


def definition(kind):
    return ('{ "ulid": "%s", "name": "%s", "symmetry": "uniform",\n'
            '  "textures": { "+z": { "random": "%s.png", "tiles": 8 } } }\n' % (kind.ulid, kind.name, kind.name))


DEFINITIONS = [("soil/%s.json" % kind.name, definition(kind)) for kind in KINDS]  # (path, text)

TEXTURES = [("soil/%s" % kind.name, tile_set(soil_set(kind), 8), atlas_size(8), kind.seed) for kind in KINDS]
