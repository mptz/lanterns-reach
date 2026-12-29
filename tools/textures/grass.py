"""Grass blocks (render/block-textures; v0.2.41): ground cover, not plants.

Each block is grass through and through (symmetry `column`): its top and
bottom a speckle, its four sides vertical streaks. Tall and dramatic
grasses (reeds, cane, pampas, papyrus) are shrubs (`flora/plants`), not
these. A grass block need not be one species: each stands for the
ground-cover grasses of a range of conditions, informed by the plants
catalogue (`design/plants/catalog/`, its graminoids' climate bands:
temperature cold | cool-temperate | warm-temperate | subtropical |
tropical, moisture arid | semi-arid | seasonally-dry | subhumid | humid |
wet). There are no biomes (`worldgen/field-driven-features`): worldgen
will choose among the kinds from the fields themselves; the conditions
below are what each kind is for, not a classification. Up to 8 of the
worldgen palette's slots are for grasses. The colours are summer's
(seasons later). Written to assets/blocks/grass/, a block's definition
beside its textures.

The kinds (`KINDS`):

| Block | Conditions | Stands for | Look |
|---|---|---|---|
| grass_meadow (the default) | cool to warm temperate, subhumid to humid | meadow-grass, timothy, cocksfoot, ryegrass, sweet vernal grass | mixed fresh greens, streaks ~3 |
| grass_sward | warm temperate to tropical, humid | bermuda, kikuyu, bahia, zoysia | dense deep green, short |
| grass_prairie | temperate, seasonally dry to subhumid | big and little bluestem, switchgrass, Indian grass | green with blue-green, straw and russet, tall |
| grass_steppe | cold to warm temperate, semi-arid | feather-grass, needle-grass, blue grama, bluebunch wheatgrass, sheepgrass | grey-sage and straw, short, some bare soil |
| grass_savanna | subtropical to tropical, seasonally dry | red oat-grass (Themeda), thatching grass, pili, trachypogon, buffel | gold, tawny and red-brown, tall |
| grass_desert | warm, arid | spinifex, desert bunchgrass, camel-grass, esparto, Mitchell grass, Indian ricegrass | pale straw on sand |
| grass_tundra | cold, any moisture; high elevation | snow tussock, ichu, alpine sedges | olive-brown, tan and rust, short |
| grass_moor | cool, humid to wet | purple moor-grass, cotton-grass, button-grass, soft rush, sedges | dark olive with purple-brown and rust |

Left out: coastal dune and salt marsh (marram, spartina, lyme-grass),
close to steppe's grey-green and, on sand, to desert.

The textures, per kind:
- **Top** (`<block>_top`, `random`, 8 tiles): every texel one of the
  kind's colours (or bare ground, `bare`), its brightness varied, a few
  dark. No feature is larger than a texel and nothing has a direction, so
  any tile meets any other, turned any way.
- **Sides** (`<block>_side`, `matched` ns, 4 tiles: N label | S label << 1):
  each texel column a run of streaks, each one colour (or bare ground),
  its top texel lighter, staggered against the column to its left (seldom
  its colour beside it, `beside`; its ends not level with that column's).
  Faces side by side need no matching. A streak crosses every N and S
  edge: its colour is a function of the edge's label and the column
  alone, the same for the face above and the face below, so stacked
  blocks show no seam; how far it reaches into each face is the face's
  own, so faces sharing a label don't repeat.
"""
from dataclasses import dataclass, field

from textures.common import N, atlas_size, h01, tile_set

# Bare ground between tufts: loam's main colour (tools/textures/soil.py),
# and a placeholder sand until the sands.
SOIL = (112, 84, 58)
SAND = (196, 172, 124)


@dataclass(frozen=True)
class Kind:
    name: str                 # the block's name
    ulid: str                 # the block's ULID
    colours: tuple            # ((r, g, b), weight): the grasses' colours, top and sides alike
    lengths: tuple            # (streak length in texels, weight)
    dark: float = 0.06        # the top's share of dark texels
    beside: float = 0.35      # the sides: how often a streak may keep the colour beside it
                              # (0 stripes the columns; 1, pure chance, makes patches)
    bare: float = 0.0         # the share of bare ground, top and sides
    ground: tuple = SOIL      # its colour
    seed: int = 0             # the textures' seed (each kind its own)
    notes: dict = field(default_factory=dict)


# The kinds' typical streak lengths span 2 to 5 texels.
SHORT = ((2, 0.55), (3, 0.35), (4, 0.10))                 # mean 2.6
MEDIUM = ((2, 0.25), (3, 0.40), (4, 0.25), (5, 0.10))     # mean 3.2
TALL = ((3, 0.20), (4, 0.40), (5, 0.40))                  # mean 4.2

KINDS = [
    Kind("grass_meadow", "01M8F3N34M3986D3R50903C7NN",
         (((150, 162, 70), 0.25), ((108, 118, 54), 0.35), ((70, 128, 58), 0.40)), MEDIUM, seed=31676),
    Kind("grass_sward", "01MB15Q7W449MYDSAKB8ER67CP",
         (((52, 112, 48), 0.45), ((66, 132, 56), 0.35), ((40, 90, 42), 0.20)), SHORT, dark=0.03, seed=31700),
    Kind("grass_prairie", "01MB15Q7WQ3JH0VRGPV82E4B7R",
         (((96, 128, 60), 0.40), ((84, 112, 84), 0.25), ((168, 150, 90), 0.25), ((140, 92, 60), 0.10)), TALL, seed=31724),
    Kind("grass_steppe", "01MB15Q7XD839FQ4GQ28C8P4C2",
         (((128, 138, 96), 0.45), ((176, 164, 112), 0.35), ((110, 112, 72), 0.20)), SHORT, bare=0.10, seed=31748),
    Kind("grass_savanna", "01MB15Q7Y289ARM219T5F7S2ZV",
         (((190, 160, 92), 0.40), ((160, 120, 68), 0.30), ((130, 86, 56), 0.15), ((120, 130, 64), 0.15)), TALL, seed=31772),
    Kind("grass_desert", "01MB15Q7YRZYW4GNNP14TF620F",
         (((206, 186, 120), 0.45), ((220, 206, 160), 0.25), ((150, 150, 110), 0.30)), MEDIUM, bare=0.25, ground=SAND,
         seed=31796),
    Kind("grass_tundra", "01MB15Q7ZBM2H4E3K3HSDBRFSK",
         (((112, 108, 62), 0.40), ((156, 136, 88), 0.25), ((130, 84, 52), 0.15), ((88, 104, 60), 0.20)),
         ((2, 0.45), (3, 0.45), (4, 0.10)), seed=31820),
    Kind("grass_moor", "01MB15Q7ZXQVZYCY0VXWBFEY08",
         (((78, 90, 48), 0.40), ((100, 76, 70), 0.25), ((138, 96, 58), 0.15), ((170, 150, 100), 0.20)),
         ((3, 0.45), (4, 0.45), (5, 0.10)), seed=31844),
]
BARE = -1  # a colour index: bare ground


def pick(u, weighted):
    """The entry of `weighted` ((value, weight), ...) that u in [0, 1) falls on."""
    total = sum(w for _, w in weighted)
    acc = 0.0
    for value, w in weighted:
        acc += w / total
        if u < acc:
            return value
    return weighted[-1][0]


def shaded(colour, v):
    return tuple(c * v for c in colour)


def colour_weights(kind):
    """(index, weight) over the kind's colours and, with `bare`, bare ground."""
    grass = [(i, w * (1.0 - kind.bare)) for i, (_, w) in enumerate(kind.colours)]
    return grass + ([(BARE, kind.bare)] if kind.bare else [])


def colour_of(kind, index):
    return kind.ground if index == BARE else kind.colours[index][0]


def top_set(kind):
    weights = colour_weights(kind)

    def make(seed):
        def px(t, x, y):
            c = pick(h01(seed + t, x, y), weights)
            v = 0.86 + 0.20 * h01(seed + 50 + t, x, y)
            if c != BARE and h01(seed + 101 + t, x, y) < kind.dark:
                v *= 0.72
            return shaded(colour_of(kind, c), v)
        return px
    return make


def side_set(kind):
    weights = colour_weights(kind)
    # A crossing streak's part on one side of the edge: 1 to 3 texels, so
    # the two parts together keep to the kind's lengths.
    parts = [(n - 1, w) for n, w in kind.lengths if 2 <= n <= 4] or [(1, 1.0)]

    def make(seed):
        def choose(key, x, k, weighted, ok):
            """A weighted pick that satisfies ok(value): the first of a few
            hashed draws that does, else the first draw."""
            first = None
            for r in range(6):
                v = pick(h01(key, x, 16 * k + r), weighted)
                if first is None:
                    first = v
                if ok(v):
                    return v
            return first

        seam_colours = {}

        def seam_colour(label, x):
            """The colour of the streak across an edge of this label at column
            x: all the two faces must agree on, so a function of label and
            column alone; seldom the colour of column x − 1's (`beside`)."""
            if (label, x) not in seam_colours:
                left = seam_colour(label, x - 1) if x > 0 else None
                keep = h01(seed + 320 + label, x, 0) < kind.beside
                seam_colours[(label, x)] = choose(seed + 300 + label, x, 0, weights, lambda c: keep or c != left)
            return seam_colours[(label, x)]

        columns = {}

        def column(t, x):
            """Column x of tile t as (start, length, tip, colour) runs, top to
            bottom; `tip`: the run holds its streak's top texel. The N edge's
            streak ends here (its tip is in the face above); the S edge's
            starts here. Each column is made against the one to its left."""
            if (t, x) in columns:
                return columns[(t, x)]
            north, south = t & 1, (t >> 1) & 1
            left = column(t, x - 1) if x > 0 else []
            left_ends = {start for start, _, _, _ in left}
            n_below = choose(seed + 510 + t, x, 0, parts, lambda n: n not in left_ends)
            s_above = choose(seed + 500 + t, x, 0, parts, lambda n: N - n not in left_ends)
            runs = [(0, n_below, False, seam_colour(north, x))]
            y, k, end = n_below, 0, N - s_above
            while y < end:  # the tile's own streaks between
                length = choose(seed + 400 + t, x, 2 * k, kind.lengths,
                                lambda n: y + n >= end or y + n not in left_ends)
                part = min(length, end - y)
                beside = {c for start, run, _, c in left if start < y + part and y < start + run}
                keep = h01(seed + 420 + t, x, k) < kind.beside
                colour = choose(seed + 400 + t, x, 2 * k + 1, weights, lambda c: keep or c not in beside)
                runs.append((y, part, True, colour))
                y, k = y + part, k + 1
            runs.append((end, s_above, True, seam_colour(south, x)))
            columns[(t, x)] = runs
            return runs

        def px(t, x, y):
            for start, part, tip, colour in column(t, x):
                if start <= y < start + part:
                    v = 0.94 + 0.06 * h01(seed + t, x, y)
                    if tip and y == start and colour != BARE:
                        v += 0.08  # the streak's lit tip
                    return shaded(colour_of(kind, colour), v)
            raise AssertionError("column not covered")
        return px
    return make


def definition(kind):
    """The block's definition (JSON text), beside its textures."""
    return ('{ "ulid": "%s", "name": "%s", "symmetry": "column",\n'
            '  "textures": { "+z": { "random": "%s_top.png", "tiles": 8 },\n'
            '                "-y": { "matched": "%s_side.png", "edges": "ns" } } }\n'
            % (kind.ulid, kind.name, kind.name, kind.name))


DEFINITIONS = [("grass/%s.json" % kind.name, definition(kind)) for kind in KINDS]  # (path, text)

TEXTURES = [entry for kind in KINDS for entry in (  # (file name, generator, (width, height), seed)
    ("grass/%s_top" % kind.name, tile_set(top_set(kind), 8), atlas_size(8), kind.seed),
    ("grass/%s_side" % kind.name, tile_set(side_set(kind), 4), atlas_size(4), kind.seed + 1),
)]
