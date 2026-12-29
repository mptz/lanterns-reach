"""Gravel blocks (geology/soils-and-sediments; v0.2.41), for the global
worldgen palette.

Gravel is pieces of rock (a pebble of grey granite is still grey granite),
so unlike sand it keeps the colour of the rock it came from: one gravel
per stone superclass (tools/textures/stone.py), broken local rock for
scree under cliffs, rubble and till (a red cliff sheds red gravel), and
one mixed gravel of rounded pebbles of many rocks, for rivers and shingle
beaches, which gather rock from a whole catchment (`gravel` before). Its
pebbles' colours are the superclasses' own. Flint gravel (near chalk) is
for chunk palettes. Written to assets/blocks/gravel/.

| Block | Where | Look |
|---|---|---|
| gravel_white … gravel_rose | below and around its superclass's rock | angular pieces of that rock on its own grit |
| gravel_mixed (the default) | rivers, shingle beaches, the sea floor near shore | rounded pebbles of many rocks on brown-grey grit |

Each block's faces are one `matched` nsew set of 16 tiles (symmetry
`uniform`; tile = N | E << 1 | S << 2 | W << 3): a jumble of packed,
overlapping pebbles of 3 to 5 texels, each a tilted ellipse, with fine
fragments in shadow between them (`gravel_set` says how edges continue;
a corner, shared by four tiles that each know two of its edges, is left
to the tiles' own pebbles and grit).
"""
import math
from dataclasses import dataclass

from textures import stone
from textures.common import N, atlas_size, h01, pick, tile_set


@dataclass(frozen=True)
class Kind:
    name: str
    ulid: str
    pebbles: tuple    # ((r, g, b), weight): a pebble's colour, one per pebble
    grit: tuple       # (r, g, b)
    seed: int
    rounded: bool = False  # worn round (river and beach gravel), else broken rock: elongated, angular


def mean(colours):
    total = sum(w for _, w in colours)
    return tuple(sum(c[i] * w for c, w in colours) / total for i in range(3))


def from_stone(s, ulid, seed):
    """A superclass's gravel: its rock's colours for the pebbles, a darker
    tone of them for the grit (dark enough that the pebbles read)."""
    return Kind("gravel_" + s.name[len("stone_"):], ulid, s.colours, tuple(c * 0.62 for c in mean(s.colours)), seed)


STONES = {s.name: s for s in stone.KINDS}
ULIDS = {"white": "01MB1CAC7E409G4BQJYB985NCJ", "cream": "01MB1CAC82V62ESR2AYXM50SMV", "tan": "01MB1CAC8QSW9AHA5YR3FGWFXY",
         "red": "01MB1CAC98GAAR7DN5Z6BSS6N4", "grey": "01MB1CAC9ZNBRC2BXJDPFEMADW", "charcoal": "01MB1CACAMZ05HYFD43ZPRJYTA",
         "olive": "01MB1CACBA2MEXBFR8TSHQ4B2D", "rose": "01MB1CCRT50AK8QJCYZ3WFVK67"}

KINDS = [from_stone(STONES["stone_" + c], ULIDS[c], 19001 + 24 * i) for i, c in enumerate(ULIDS)] + [
    Kind("gravel_mixed", "01M8F3N34M3986D3R50903C7NP",
         tuple((mean(STONES["stone_" + c].colours), w)
               for c, w in (("grey", 0.35), ("tan", 0.20), ("charcoal", 0.20), ("white", 0.15), ("red", 0.10))),
         (98, 92, 82), seed=47514, rounded=True),
]


def gravel_set(kind):
    """Gravel as a jumble (v0.2.41): many pebbles of a constrained range of
    sizes, packed and overlapping, each drawn over the ones before it, on a
    grit of fine fragments in the pebbles' own colours, darker, so the gaps
    read as small stones in shadow rather than a background. Each pebble is
    an ellipse at a random tilt (not grid-aligned): broken rock's elongated,
    which at this size reads as angular scree; worn gravel's nearly round
    (`rounded`). A texel is a pebble's if its centre falls inside it; the
    texels whose lower-right neighbour falls outside are its shadowed rim,
    which also sets a pebble on top of the one it covers.

    Edges: the pebbles along an edge are a function of its (axis, label)
    alone, centred on the seam and clear of the corners, the bottom layer;
    a tile's own pebbles lie wholly inside it, over them. So the texels at
    a seam are the edge's pebbles' in both faces, and they continue."""
    def ellipse(key, k):
        if kind.rounded:
            a = 1.7 + h01(key, k, 5) * 0.8
            b = a * (0.80 + h01(key, k, 6) * 0.15)
        else:
            a = 1.5 + h01(key, k, 5) * 0.9
            b = a * (0.60 + h01(key, k, 6) * 0.25)
        theta = h01(key, k, 7) * math.pi
        return a, b, math.cos(theta), math.sin(theta)

    def make(seed):
        def edge_pebbles(key):
            out = []
            for k in range(3):
                shape = ellipse(key, k)
                lo, hi = 1.0 + shape[0], N - 1.0 - shape[0]
                u = lo + (k + h01(key, k, 1)) / 3 * (hi - lo)  # spread along the edge
                out.append((u, shape, h01(key, k, 3), pick(h01(key, k, 4), kind.pebbles)))
            return out

        edge = {(a, l): edge_pebbles(seed + 100 + 2 * a + l) for a in (0, 1) for l in (0, 1)}

        def inner_pebbles(t):
            out = []
            key = seed + 200 + t
            for k in range(10):
                shape = ellipse(key, k)
                r = shape[0]  # the bounding radius: inside the tile, clear of the seam
                cx = r + 0.5 + h01(key, k, 0) * (N - 2 * r - 1)
                cy = r + 0.5 + h01(key, k, 1) * (N - 2 * r - 1)
                out.append((cx, cy, shape, h01(key, k, 3), pick(h01(key, k, 4), kind.pebbles)))
            return out

        inner = [inner_pebbles(t) for t in range(16)]

        def inside(dx, dy, shape):
            a, b, c, sn = shape
            u, v = dx * c + dy * sn, -dx * sn + dy * c
            return (u / a) ** 2 + (v / b) ** 2 < 1.0

        def pebble_colour(colour, shade, dx, dy, shape):
            v = 0.86 + 0.24 * shade - (dx + dy) / (2 * shape[0]) * 0.18  # lighter toward the top left
            if not inside(dx + 1, dy + 1, shape):
                v -= 0.14  # the shadowed rim, lower right
            return tuple(ch * v for ch in colour)

        def px(t, x, y):
            cx, cy = x + 0.5, y + 0.5
            layers = []
            labels = {"n": t & 1, "e": (t >> 1) & 1, "s": (t >> 2) & 1, "w": (t >> 3) & 1}
            for side, axis, at in (("n", 0, 0.0), ("s", 0, float(N)), ("w", 1, 0.0), ("e", 1, float(N))):
                for u, shape, shade, colour in edge[(axis, labels[side])]:
                    layers.append((u, at, shape, shade, colour) if axis == 0 else (at, u, shape, shade, colour))
            layers.extend(inner[t])
            for px0, py0, shape, shade, colour in reversed(layers):  # the topmost first
                dx, dy = cx - px0, cy - py0
                if inside(dx, dy, shape):
                    return pebble_colour(colour, shade, dx, dy, shape)
            # Grit: fragments in the pebbles' colours, in shadow.
            c = pick(h01(seed + 300 + t, x, y), kind.pebbles)
            v = 0.52 + 0.22 * h01(seed + t, x, y)
            return tuple(ch * v for ch in c)
        return px
    return make


def definition(kind):
    return ('{ "ulid": "%s", "name": "%s", "symmetry": "uniform",\n'
            '  "textures": { "+z": { "matched": "%s.png", "edges": "nsew" } } }\n' % (kind.ulid, kind.name, kind.name))


DEFINITIONS = [("gravel/%s.json" % k.name, definition(k)) for k in KINDS]  # (path, text)

TEXTURES = [("gravel/%s" % k.name, tile_set(gravel_set(k), 16), atlas_size(16), k.seed) for k in KINDS]
