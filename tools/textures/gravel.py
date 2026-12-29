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
on fine grit. Pebbles on an edge are a function of that edge's (axis,
label) alone, centred on the seam, so same-label edges continue them
(their colour too); they stay out of the corners, which only grit fills
(a corner is shared by four tiles that each know two of its edges).
"""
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
    def make(seed):
        def pebbles(key, count, lo, hi, rmin=1.8, rmax=2.5):  # at least 1.8: a smaller one halved at a seam reads as a "+"
            out = []
            for k in range(count):
                u = lo + h01(key, k, 1) * (hi - lo)
                r = rmin + h01(key, k, 2) * (rmax - rmin)
                out.append((u, r, h01(key, k, 3), pick(h01(key, k, 4), kind.pebbles)))
            return out

        # Edge pebbles per (axis, label): axis 0 = N/S edges (u along x), 1 = E/W.
        # Pebbles keep their 16-texel sizes at 12 (v0.2.40); their places scale.
        s = N / 16
        edge = {(a, l): pebbles(seed + 100 + 2 * a + l, 2, 4.5 * s, 11.5 * s) for a in (0, 1) for l in (0, 1)}
        inner = [[(2.5 + h01(seed + 200 + t, k, 0) * (N - 5.0), 2.5 + h01(seed + 200 + t, k, 1) * (N - 5.0),
                   1.3 + h01(seed + 200 + t, k, 2) * 1.0, h01(seed + 200 + t, k, 3),
                   pick(h01(seed + 200 + t, k, 4), kind.pebbles)) for k in range(3)]
                 for t in range(16)]

        def pebble_colour(colour, shade, dx, dy, r):
            v = 0.84 + 0.30 * shade - (dx + dy) / (2 * r) * 0.12  # lighter toward the top left
            if (dx * dx + dy * dy) ** 0.5 > r - 0.8:
                v -= 0.14  # the rim
            return tuple(c * v for c in colour)

        def px(t, x, y):
            cx, cy = x + 0.5, y + 0.5
            hits = []
            labels = {"n": t & 1, "e": (t >> 1) & 1, "s": (t >> 2) & 1, "w": (t >> 3) & 1}
            for side, axis, centre in (("n", 0, lambda u: (u, 0.0)), ("s", 0, lambda u: (u, float(N))),
                                       ("w", 1, lambda u: (0.0, u)), ("e", 1, lambda u: (float(N), u))):
                for u, r, shade, colour in edge[(axis, labels[side])]:
                    px0, py0 = centre(u)
                    hits.append((px0, py0, r, shade, colour))
            hits.extend(inner[t])
            for px0, py0, r, shade, colour in hits:
                dx, dy = cx - px0, cy - py0
                if dx * dx + dy * dy < r * r:
                    return pebble_colour(colour, shade, dx, dy, r)
            v = 0.88 + 0.24 * h01(seed + t, x, y)
            return tuple(c * v for c in kind.grit)
        return px
    return make


def definition(kind):
    return ('{ "ulid": "%s", "name": "%s", "symmetry": "uniform",\n'
            '  "textures": { "+z": { "matched": "%s.png", "edges": "nsew" } } }\n' % (kind.ulid, kind.name, kind.name))


DEFINITIONS = [("gravel/%s.json" % k.name, definition(k)) for k in KINDS]  # (path, text)

TEXTURES = [("gravel/%s" % k.name, tile_set(gravel_set(k), 16), atlas_size(16), k.seed) for k in KINDS]
