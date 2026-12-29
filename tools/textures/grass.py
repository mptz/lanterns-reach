"""Grass's textures (render/block-textures; v0.2.41). The whole block is
grass (symmetry `column`): its top and bottom a speckle, its four sides
vertical streaks.

- **Top** (`grass_set`, `random`, 8 tiles): every texel one of the
  palette's greens, with its brightness varied and a few dark texels. No
  feature is larger than a texel and nothing has a direction, so any tile
  meets any other, turned any way.
- **Sides** (`grass_side_set`, `matched` ns, 4 tiles: N label | S label << 1):
  each texel column a run of streaks, each streak one green, its top texel
  lighter, staggered against the column to its left (seldom the green
  beside it, its ends not level with that column's). Faces side by side
  need no matching. A streak crosses every N and S edge: its colour is a function
  of the edge's label and the column alone, the same for the face above
  and the face below, so stacked blocks show no seam; how far it reaches
  into each face is the face's own, so faces sharing a label don't repeat.

A kind of grass is a parameter set (`Kind`): its palette and weights, its
streak lengths. Kinds for other conditions come later; `DEFAULT` sits in
the middle of the 2 to 5 texel range of typical lengths.
"""
from dataclasses import dataclass

from textures.common import N, atlas_size, h01, tile_set

YELLOW_GREEN = (150, 162, 70)
OLIVE = (108, 118, 54)
VERDANT = (70, 128, 58)


@dataclass(frozen=True)
class Kind:
    palette: tuple            # (r, g, b) greens
    weights: tuple            # each green's share, top and streaks alike
    lengths: tuple            # (streak length in texels, weight)
    dark: float = 0.06        # the top's share of dark texels
    beside: float = 0.35      # the sides: how often a streak may keep the green beside it
                              # (0 stripes the columns; 1, pure chance, makes patches)


DEFAULT = Kind(palette=(YELLOW_GREEN, OLIVE, VERDANT), weights=(0.25, 0.35, 0.40),
               lengths=((2, 0.25), (3, 0.40), (4, 0.25), (5, 0.10)))  # mean 3.2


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


def top_set(kind):
    greens = list(zip(range(len(kind.palette)), kind.weights))

    def make(seed):
        def px(t, x, y):
            c = kind.palette[pick(h01(seed + t, x, y), greens)]
            v = 0.86 + 0.20 * h01(seed + 50 + t, x, y)
            if h01(seed + 101 + t, x, y) < kind.dark:
                v *= 0.72
            return shaded(c, v)
        return px
    return make


def side_set(kind):
    greens = list(zip(range(len(kind.palette)), kind.weights))
    # A crossing streak's part on one side of the edge: 1 to 3 texels, so
    # the two parts together keep to the kind's lengths (2 to 6).
    parts = [(n - 1, w) for n, w in kind.lengths if 2 <= n <= 4]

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
            column alone; seldom the colour of column x − 1's (Kind.beside)."""
            if (label, x) not in seam_colours:
                left = seam_colour(label, x - 1) if x > 0 else None
                keep = h01(seed + 320 + label, x, 0) < kind.beside
                seam_colours[(label, x)] = choose(seed + 300 + label, x, 0, greens, lambda c: keep or c != left)
            return seam_colours[(label, x)]

        columns = {}

        def column(t, x):
            """Column x of tile t as (start, length, tip, colour) runs, top to
            bottom; `tip`: the run holds its streak's top texel. The N edge's
            streak ends here (its tip is in the face above); the S edge's
            starts here. Each column is made against the one to its left
            (v0.2.41): a streak's colour is seldom one the left column has
            beside it (Kind.beside), and its ends avoid the left column's, so
            neighbouring blades are staggered rather than forming patches."""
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
                colour = choose(seed + 400 + t, x, 2 * k + 1, greens, lambda c: keep or c not in beside)
                runs.append((y, part, True, colour))
                y, k = y + part, k + 1
            runs.append((end, s_above, True, seam_colour(south, x)))
            columns[(t, x)] = runs
            return runs

        def px(t, x, y):
            for start, part, tip, colour in column(t, x):
                if start <= y < start + part:
                    v = 0.94 + 0.06 * h01(seed + t, x, y)
                    if tip and y == start:
                        v += 0.08  # the streak's lit tip
                    return shaded(kind.palette[colour], v)
            raise AssertionError("column not covered")
        return px
    return make


TEXTURES = [  # (file name, generator, (width, height), seed)
    ("grass_set", tile_set(top_set(DEFAULT), 8), atlas_size(8), 31676),
    ("grass_side_set", tile_set(side_set(DEFAULT), 4), atlas_size(4), 31677),
]
