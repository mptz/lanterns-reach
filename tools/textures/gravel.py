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
| gravel_white … gravel_rose | below and around its superclass's rock | angular-looking pebbles of that rock on its own grit |
| gravel_mixed (the default) | rivers, shingle beaches, the sea floor near shore | rounded pebbles of many rocks on brown-grey grit |

Each block's faces are one `matched` nsew set of 16 tiles (symmetry
`uniform`; tile = N | E << 1 | S << 2 | W << 3): pebbles of 3 to 5 texels
on fine grit, each a rounded box on the texel grid (its corners cut). Pebbles on an edge are a function of that edge's (axis,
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
         (98, 92, 82), seed=47514),
]


def gravel_set(kind):
    """Pebbles are rounded boxes on the texel grid (v0.2.41): w x h texels,
    3 to 5 a side but never 3 x 3, their corner texels removed, so each
    reads as round (a disc that small rounds to a square or a "+")."""
    sizes = [(3, 4), (4, 3), (4, 4), (4, 5), (5, 4), (5, 5), (3, 5), (5, 3)]

    def snap(c, w):
        """A centre on the grid for an extent w: on a texel boundary if w is
        even, a texel's centre if odd."""
        return round(c) if w % 2 == 0 else math.floor(c) + 0.5

    def make(seed):
        def edge_pebbles(key, axis):
            """The two pebbles of an edge: centred on the seam (so their
            extent across it is even: half in each face), clear of the
            corners."""
            out = []
            for k in range(2):
                along, across = sizes[int(h01(key, k, 2) * len(sizes))]
                across = 4  # 2 texels in each face
                lo, hi = 2 + along / 2, N - 2 - along / 2
                u = snap(lo + h01(key, k, 1) * (hi - lo), along)
                out.append((u, along, across, h01(key, k, 3), pick(h01(key, k, 4), kind.pebbles)))
            return out

        edge = {(a, l): edge_pebbles(seed + 100 + 2 * a + l, a) for a in (0, 1) for l in (0, 1)}

        def inner_pebbles(t):
            out = []
            for k in range(3):
                key = seed + 200 + t
                w, h = sizes[int(h01(key, k, 2) * len(sizes))]
                cx = snap(w / 2 + h01(key, k, 0) * (N - w), w)
                cy = snap(h / 2 + h01(key, k, 1) * (N - h), h)
                out.append((cx, cy, w, h, h01(key, k, 3), pick(h01(key, k, 4), kind.pebbles)))
            return out

        inner = [inner_pebbles(t) for t in range(16)]

        def inside(dx, dy, w, h):
            ax, ay = abs(dx), abs(dy)
            if ax >= w / 2 or ay >= h / 2:
                return False
            return not (ax > w / 2 - 1 and ay > h / 2 - 1)  # the corner texels

        def pebble_colour(colour, shade, dx, dy, w, h):
            v = 0.84 + 0.30 * shade - (dx / w + dy / h) * 0.24  # lighter toward the top left
            if dx > w / 2 - 1 or dy > h / 2 - 1:
                v -= 0.10  # the shadowed rim, lower right only (all round reads as a ring)
            return tuple(c * v for c in colour)

        def px(t, x, y):
            cx, cy = x + 0.5, y + 0.5
            hits = []
            labels = {"n": t & 1, "e": (t >> 1) & 1, "s": (t >> 2) & 1, "w": (t >> 3) & 1}
            for side, axis, at in (("n", 0, 0.0), ("s", 0, float(N)), ("w", 1, 0.0), ("e", 1, float(N))):
                for u, along, across, shade, colour in edge[(axis, labels[side])]:
                    if axis == 0:
                        hits.append((u, at, along, across, shade, colour))
                    else:
                        hits.append((at, u, across, along, shade, colour))
            hits.extend(inner[t])
            for px0, py0, w, h, shade, colour in hits:
                dx, dy = cx - px0, cy - py0
                if inside(dx, dy, w, h):
                    return pebble_colour(colour, shade, dx, dy, w, h)
            v = 0.88 + 0.24 * h01(seed + t, x, y)
            return tuple(c * v for c in kind.grit)
        return px
    return make


def definition(kind):
    return ('{ "ulid": "%s", "name": "%s", "symmetry": "uniform",\n'
            '  "textures": { "+z": { "matched": "%s.png", "edges": "nsew" } } }\n' % (kind.ulid, kind.name, kind.name))


DEFINITIONS = [("gravel/%s.json" % k.name, definition(k)) for k in KINDS]  # (path, text)

TEXTURES = [("gravel/%s" % k.name, tile_set(gravel_set(k), 16), atlas_size(16), k.seed) for k in KINDS]
