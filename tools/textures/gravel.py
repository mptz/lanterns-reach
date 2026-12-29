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
`uniform`; tile = N | E << 1 | S << 2 | W << 3): pebbles of 3 to 5 texels
on fine grit, each a tilted ellipse. Pebbles on an edge are a function of that edge's (axis,
label) alone, centred on the seam, so same-label edges continue them
(their colour too); they stay out of the corners, which only grit fills
(a corner is shared by four tiles that each know two of its edges).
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
    """Pebbles are tilted ellipses (v0.2.41), at any angle, so they don't
    read as grid-aligned. Broken rock's are elongated (semi-axes 1.6 to 2.6
    texels by 55 to 80% of that), which at this size come out angular, as
    scree is; worn gravel's are larger and nearly round (2.1 to 2.7, 80 to
    95%: smaller round ones round to squares). A texel is a pebble's if its
    centre falls inside the ellipse; the texels whose lower-right neighbour
    falls outside are its shadowed rim."""
    def ellipse(key, k):
        if kind.rounded:
            a = 2.1 + h01(key, k, 5) * 0.6
            b = a * (0.80 + h01(key, k, 6) * 0.15)
        else:
            a = 1.6 + h01(key, k, 5) * 1.0
            b = a * (0.55 + h01(key, k, 6) * 0.25)
        theta = h01(key, k, 7) * math.pi
        return a, b, math.cos(theta), math.sin(theta)

    def make(seed):
        def edge_pebbles(key):
            """The two pebbles of an edge: centred on the seam (the same in
            both faces, being a function of the edge's axis and label),
            clear of the corners."""
            out = []
            for k in range(2):
                a, b, c, sn = ellipse(key, k)
                lo, hi = 1.5 + a, N - 1.5 - a
                u = lo + h01(key, k, 1) * (hi - lo)
                out.append((u, (a, b, c, sn), h01(key, k, 3), pick(h01(key, k, 4), kind.pebbles)))
            return out

        edge = {(a, l): edge_pebbles(seed + 100 + 2 * a + l) for a in (0, 1) for l in (0, 1)}

        def inner_pebbles(t):
            out = []
            key = seed + 200 + t
            for k in range(3):
                shape = ellipse(key, k)
                r = shape[0]  # the bounding radius: the pebble stays inside the tile
                cx = r + h01(key, k, 0) * (N - 2 * r)
                cy = r + h01(key, k, 1) * (N - 2 * r)
                out.append((cx, cy, shape, h01(key, k, 3), pick(h01(key, k, 4), kind.pebbles)))
            return out

        inner = [inner_pebbles(t) for t in range(16)]

        def inside(dx, dy, shape):
            a, b, c, sn = shape
            u, v = dx * c + dy * sn, -dx * sn + dy * c
            return (u / a) ** 2 + (v / b) ** 2 < 1.0

        def pebble_colour(colour, shade, dx, dy, shape):
            v = 0.84 + 0.30 * shade - (dx + dy) / (2 * shape[0]) * 0.20  # lighter toward the top left
            if not inside(dx + 1, dy + 1, shape):
                v -= 0.10  # the shadowed rim, lower right
            return tuple(ch * v for ch in colour)

        def px(t, x, y):
            cx, cy = x + 0.5, y + 0.5
            hits = []
            labels = {"n": t & 1, "e": (t >> 1) & 1, "s": (t >> 2) & 1, "w": (t >> 3) & 1}
            for side, axis, at in (("n", 0, 0.0), ("s", 0, float(N)), ("w", 1, 0.0), ("e", 1, float(N))):
                for u, shape, shade, colour in edge[(axis, labels[side])]:
                    hits.append((u, at, shape, shade, colour) if axis == 0 else (at, u, shape, shade, colour))
            hits.extend(inner[t])
            for px0, py0, shape, shade, colour in hits:
                dx, dy = cx - px0, cy - py0
                if inside(dx, dy, shape):
                    return pebble_colour(colour, shade, dx, dy, shape)
            v = 0.88 + 0.24 * h01(seed + t, x, y)
            return tuple(ch * v for ch in kind.grit)
        return px
    return make


def definition(kind):
    return ('{ "ulid": "%s", "name": "%s", "symmetry": "uniform",\n'
            '  "textures": { "+z": { "matched": "%s.png", "edges": "nsew" } } }\n' % (kind.ulid, kind.name, kind.name))


DEFINITIONS = [("gravel/%s.json" % k.name, definition(k)) for k in KINDS]  # (path, text)

TEXTURES = [("gravel/%s" % k.name, tile_set(gravel_set(k), 16), atlas_size(16), k.seed) for k in KINDS]
