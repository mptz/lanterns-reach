"""Specific rocks (geology/rock-superclasses; arc 5, after v0.2.43): the
raw blocks that the eight stone superclasses (tools/textures/stone.py)
resolve into up close. Raw only: cracked comes from mining, and polished
and brick are crafted (`geology/rock-blocks`). Written to
assets/blocks/rock/.

Each rock's texture reads as that rock at 1" a texel: mostly grain and
speckle texel by texel (a granite's crystals are smaller than a texel), with
the few features that are larger (bedding, foliation and gneiss's bands;
phenocrysts, vesicles, pebbles, clasts and spots; veins) drawn at their
size. A member may be lighter or darker than its superclass (slate darker
than grey): at a distance, under haze, members blend into the superclass
colour, and up close they add detail and variety
(`geology/rock-superclasses`). tools/texture_sheet.py --rocks shows each
superclass beside its members, with their average colours.

| Superclass | Members |
|---|---|
| grey | granite, granodiorite, diorite, andesite, shale, slate, phyllite, schist, gneiss |
| white | chalk, marble, quartzite, pumice |
| cream | limestone, dolostone, tuff, carbonatite |
| tan | sandstone, arkose, conglomerate, siltstone |
| red | red sandstone, red mudstone, rhyolite |
| charcoal | gabbro, amphibolite, basalt, obsidian, kimberlite, chert |
| olive | serpentinite, peridotite, greenstone, soapstone |
| rose | pink granite, orange granite, syenite, trachyte |

**Oriented rocks** (bedded sedimentary rocks and foliated metamorphic rocks,
`geology/rock-blocks`) are `column` blocks whose axis is the bedding's or
foliation's normal: horizontal beds until worldgen has a dip field. Their
ends (the bedding plane) are a `random` set of 8 tiles; their sides a
`matched` nsew set of 16 (tile = N | E << 1 | S << 2 | W << 3) in which the
laminae and bands are functions of the east and west edges' labels at
those edges, so they continue from block to block along a bed; across the
north and south edges nothing continues (beds are parallel to them). The
other rocks are `uniform` with one `random` set of 8 tiles; their features
either fit inside a tile (pebbles, clasts, spots, veins that fade out
before the edges) or are a texel or two (speckle wraps within its tile, so
a crystal cut at an edge reads as a smaller one).
"""
import math
from dataclasses import dataclass

from textures.common import N, atlas_size, h01, noise, pick, tile_set

SUPERCLASSES = ("grey", "white", "cream", "tan", "red", "charcoal", "olive", "rose")


# --- colours -----------------------------------------------------------------

def mean(colours):
    total = sum(w for _, w in colours)
    return tuple(sum(c[i] * w for c, w in colours) / total for i in range(3))


def scaled(c, v):
    return tuple(ch * v for ch in c)


def mixed(a, b, t):
    return tuple(x + (y - x) * t for x, y in zip(a, b))


# --- tiles as canvases -------------------------------------------------------

class Canvas:
    """One tile being drawn: texels c[y][x], the tile index, and for matched
    sets the labels of its edges."""

    def __init__(self, t, labels):
        self.t = t
        self.labels = labels  # {"n", "e", "s", "w"} -> 0 or 1, or None for a random set
        self.c = [[(0.0, 0.0, 0.0)] * N for _ in range(N)]

    def put(self, x, y, colour):
        self.c[y % N][x % N] = colour


def recipe_set(steps, matched):
    """make(seed) -> px(tile, x, y) for tile_set: each tile drawn by the steps
    in order, step i keyed by seed + 1009 * (i + 1), so adding a step to the
    end moves nothing before it. A single step may be given bare."""
    if callable(steps):
        steps = (steps,)

    def make(seed):
        tiles = {}

        def px(t, x, y):
            if t not in tiles:
                labels = {"n": t & 1, "e": (t >> 1) & 1, "s": (t >> 2) & 1, "w": (t >> 3) & 1} if matched else None
                cv = Canvas(t, labels)
                for i, step in enumerate(steps):
                    step(cv, seed + 1009 * (i + 1))
                tiles[t] = cv.c
            return tiles[t][y][x]
        return px
    return make


# --- steps -------------------------------------------------------------------
# Each returns step(canvas, key). Keys mix in the tile index where the
# content is the tile's own, and only edge labels where it must continue.

def grain(colours, contrast=0.5, jitter=0.12):
    """Texel by texel one of `colours`, drawn toward their mean by
    `contrast` (1: as given; low reads as fine-grained, high as crystals or
    sand grains), each texel's lightness jittered by `jitter`."""
    m = mean(colours)

    def step(cv, key):
        for y in range(N):
            for x in range(N):
                c = mixed(m, pick(h01(key + cv.t, x, y), colours), contrast)
                cv.c[y][x] = scaled(c, 1.0 + jitter * (h01(key + 50 + cv.t, x, y) - 0.5))
    return step


def mottle(amount, cell=4, tint=None):
    """Soft patches within the tile (wrapping, period one tile): lightness
    by `amount`, or toward `tint` by up to `amount`."""
    def step(cv, key):
        n = noise(key + cv.t, cell, period=N)
        for y in range(N):
            for x in range(N):
                v = n(x, y)
                if tint is None:
                    cv.c[y][x] = scaled(cv.c[y][x], 1.0 + amount * (2 * v - 1))
                else:
                    cv.c[y][x] = mixed(cv.c[y][x], tint, amount * v)
    return step


SHAPES = {
    "dot": ((0, 0),),
    "h2": ((0, 0), (1, 0)),
    "v2": ((0, 0), (0, 1)),
    "h3": ((0, 0), (1, 0), (2, 0)),
    "sq": ((0, 0), (1, 0), (0, 1), (1, 1)),
    "ell": ((0, 0), (1, 0), (0, 1)),
}


def speckle(colours, share, shapes=("dot",), jitter=0.10):
    """Crystals, grains or flecks: at each texel with probability `share`,
    one of `shapes` (SHAPES) in one of `colours` ((r, g, b), weight),
    wrapping within the tile."""
    def step(cv, key):
        for y in range(N):
            for x in range(N):
                if h01(key + cv.t, x, y) >= share:
                    continue
                shape = SHAPES[shapes[int(h01(key + 7 + cv.t, x, y) * len(shapes))]]
                c = scaled(pick(h01(key + 13 + cv.t, x, y), colours), 1.0 + jitter * (h01(key + 17 + cv.t, x, y) - 0.5))
                for dx, dy in shape:
                    cv.put(x + dx, y + dy, c)
    return step


def vesicles(share, depth=0.5):
    """Gas holes: a texel in shadow, its lower-right neighbour a little
    lighter (the hole's far wall, lit from the top left)."""
    def step(cv, key):
        for y in range(N):
            for x in range(N):
                if h01(key + cv.t, x, y) < share:
                    cv.c[y][x] = scaled(cv.c[y][x], depth)
                    if h01(key + 3 + cv.t, x, y) < 0.5:
                        x2, y2 = (x + 1) % N, (y + 1) % N
                        cv.c[y2][x2] = scaled(cv.c[y2][x2], 1.10)
    return step


def inside_tile(key, r):
    """A centre for a feature of radius r wholly inside the tile."""
    lo, hi = r + 0.3, N - r - 0.3
    return lo + h01(key, 0, 0) * (hi - lo), lo + h01(key, 0, 1) * (hi - lo)


def pebbles(colours, count, rmin, rmax):
    """Pebbles or clasts wholly inside the tile: tilted ellipses, lighter
    toward the top left, the lower-right rim in shadow (as gravel's)."""
    def step(cv, key):
        for k in range(count):
            kk = key + 97 * cv.t + 7 * k
            a = rmin + h01(kk, 1, 0) * (rmax - rmin)
            b = a * (0.65 + 0.3 * h01(kk, 2, 0))
            th = h01(kk, 3, 0) * math.pi
            ct, st = math.cos(th), math.sin(th)
            cx, cy = inside_tile(kk, a)
            colour = pick(h01(kk, 4, 0), colours)
            shade = 0.9 + 0.2 * h01(kk, 5, 0)

            def inside(dx, dy):
                u, v = dx * ct + dy * st, -dx * st + dy * ct
                return (u / a) ** 2 + (v / b) ** 2 < 1.0

            for y in range(N):
                for x in range(N):
                    dx, dy = x + 0.5 - cx, y + 0.5 - cy
                    if inside(dx, dy):
                        v = shade - (dx + dy) / (2 * a) * 0.16
                        if not inside(dx + 1, dy + 1):
                            v -= 0.14
                        v *= 1.0 + 0.08 * (h01(kk, x, y + 20) - 0.5)
                        cv.c[y][x] = scaled(colour, v)
    return step


def spots(colour, chance, rmin, rmax, strength=0.85):
    """Round spots with soft edges, wholly inside the tile, in `chance` of
    tiles (up to two): reduction spots in red mudstone."""
    def step(cv, key):
        for k in range(2):
            kk = key + 97 * cv.t + 7 * k
            if h01(kk, 0, 9) >= chance:
                continue
            r = rmin + h01(kk, 1, 0) * (rmax - rmin)
            cx, cy = inside_tile(kk, r)
            for y in range(N):
                for x in range(N):
                    d = math.hypot(x + 0.5 - cx, y + 0.5 - cy)
                    if d < r + 0.5:
                        t = strength * min(1.0, (r + 0.5 - d) / 0.8)
                        cv.c[y][x] = mixed(cv.c[y][x], colour, t)
    return step


def veins(colour, chance, strength, count=2):
    """Thin veins, each a gentle curve 7 to 12 texels long, in `chance` of
    tiles, strongest in the middle and fading out at both ends and before
    the tile's edges, so no vein is cut at a seam."""
    def step(cv, key):
        for k in range(count):
            kk = key + 97 * cv.t + 7 * k
            if h01(kk, 0, 9) >= chance:
                continue
            length = 7 + h01(kk, 1, 0) * 5
            th = h01(kk, 2, 0) * math.pi
            bend = (h01(kk, 3, 0) - 0.5) * 0.9
            cx, cy = 3 + h01(kk, 4, 0) * (N - 6), 3 + h01(kk, 5, 0) * (N - 6)
            s_strength = strength * (0.6 + 0.4 * h01(kk, 6, 0))
            best = {}
            steps = 40
            for i in range(steps + 1):
                s = i / steps
                u = (s - 0.5) * length
                ang = th + bend * (s - 0.5) * 2
                px_, py_ = cx + u * math.cos(ang), cy + u * math.sin(ang)
                x, y = math.floor(px_), math.floor(py_)
                if not (0 <= x < N and 0 <= y < N):
                    continue
                edge = min(x + 0.5, N - x - 0.5, y + 0.5, N - y - 0.5)  # texels to the nearest edge
                w = math.sin(math.pi * s) * min(1.0, max(0.0, (edge - 0.5) / 1.5))
                best[(x, y)] = max(best.get((x, y), 0.0), w)
            for (x, y), w in best.items():
                cv.c[y][x] = mixed(cv.c[y][x], colour, s_strength * w)
    return step


def glints(colour, share):
    """Single bright texels: mica flakes, a glassy sheen, quartz."""
    def step(cv, key):
        for y in range(N):
            for x in range(N):
                if h01(key + cv.t, x, y) < share:
                    cv.c[y][x] = mixed(cv.c[y][x], colour, 0.6 + 0.4 * h01(key + 5 + cv.t, x, y))
    return step


# Oriented rocks' sides (matched nsew): what crosses the east and west edges
# is a function of that edge's label alone, at the edge; inside the tile it
# is blended from west to east, with a bulge of the tile's own that is zero
# at both edges.

def across(x):
    """(west weight's complement, bulge) at column x: w from 0 at the west
    edge to 1 at the east edge, smoothly; the bulge 0 at both."""
    w = (x + 0.5) / N
    w = w * w * (3 - 2 * w)
    return w, 4 * w * (1 - w)


def laminae(amount, partings=0.0, parting_colour=None, wave=0.0, own=0.6, smooth_rows=True):
    """Bedding or foliation on a side: each row's lightness varies by up to
    `amount`, the rows' profile at each edge from its label, so laminae
    continue along a bed. `own` is how far a tile departs from the blend in
    its middle; `wave` displaces the rows by up to that many texels in the
    middle (wavy foliation). With `partings` (a strength), a thin parting
    (mixed toward `parting_colour`) runs along the bed: each label puts it
    at a row of its own at that edge, within a few rows of the other
    label's, and it steps smoothly from the west edge's row to the east
    edge's across the tile, so it continues from block to block as a wavy
    line."""
    def profile(key, label):
        raw = [2 * h01(key, label, y) - 1 for y in range(-1, N + 1)]
        if not smooth_rows:
            return raw[1:-1]
        return [(raw[y] + 2 * raw[y + 1] + raw[y + 2]) / 4 * 1.6 for y in range(N)]

    def step(cv, key):
        lw, le = cv.labels["w"], cv.labels["e"]
        pw, pe = profile(key, lw), profile(key, le)
        mid = profile(key + 11 + cv.t, 0)
        shift = wave * (2 * h01(key + 23, cv.t, 0) - 1)
        row0 = 1 + h01(key + 37, 0, 0) * (N - 2)
        part = [row0, row0 + 1.5 + h01(key + 37, 1, 0) * 1.5]

        def sample(prof, yf):
            y0 = math.floor(yf)
            f = yf - y0
            return prof[y0 % N] * (1 - f) + prof[(y0 + 1) % N] * f

        for x in range(N):
            w, bulge = across(x)
            dy = shift * bulge
            for y in range(N):
                yf = y - dy
                base = sample(pw, yf) * (1 - w) + sample(pe, yf) * w
                v = base + own * bulge * (sample(mid, yf) - base)
                c = scaled(cv.c[y][x], 1.0 + amount * v)
                if partings:
                    row = part[lw] * (1 - w) + part[le] * w + dy
                    d = abs(y + 0.5 - (row % N))
                    if d < 1.0:
                        c = mixed(c, parting_colour, partings * (1.0 - d))
                cv.c[y][x] = c
    return step


def bands(colours, count=2, width=(1.0, 2.2), wave=1.0, contrast=0.8):
    """Gneiss's bands on a side: `count` bands of `colours`, each band's
    centre and half-width at an edge from that edge's label, blended across
    the tile with a bulge of its own, so bands continue along the foliation
    and swell and pinch between blocks."""
    m = mean(colours)

    def edge(key, label):
        return [((k + 0.5) * N / count + (h01(key, label, k) - 0.5) * N / count * 0.7,
                 width[0] + h01(key + 1, label, k) * (width[1] - width[0])) for k in range(count)]

    def step(cv, key):
        ew, ee = edge(key, cv.labels["w"]), edge(key, cv.labels["e"])
        for x in range(N):
            w, bulge = across(x)
            for k in range(count):
                centre = ew[k][0] * (1 - w) + ee[k][0] * w + wave * bulge * (2 * h01(key + 5 + cv.t, k, 0) - 1)
                half = ew[k][1] * (1 - w) + ee[k][1] * w + 0.5 * bulge * (h01(key + 7 + cv.t, k, 0) - 0.5)
                for y in range(N):
                    if abs(y + 0.5 - centre) < half:
                        c = mixed(m, pick(h01(key + 9 + cv.t, x, y), colours), contrast)
                        cv.c[y][x] = scaled(c, 1.0 + 0.1 * (h01(key + 13 + cv.t, x, y) - 0.5))
    return step


# --- the rocks ---------------------------------------------------------------

@dataclass(frozen=True)
class Kind:
    name: str
    ulid: str
    superclass: str
    seed: int
    top: tuple          # steps: the faces of a uniform rock, the ends of an oriented one
    side: tuple = ()    # steps: an oriented rock's sides (matched nsew); empty for a uniform rock


BLACK = (38, 38, 42)
WHITE_FELDSPAR = (214, 210, 202)
QUARTZ = (136, 134, 136)

KINDS = [
    # grey
    Kind("granite", "01MB7GDT446R01SEWNXGXFNSXC", "grey", 52001,
         (grain((((156, 154, 150), 0.40), ((176, 174, 168), 0.25), ((124, 124, 128), 0.35)), contrast=0.9),
          speckle(((BLACK, 0.8), ((70, 66, 62), 0.2)), 0.08, ("dot", "dot", "h2", "v2")),
          speckle(((WHITE_FELDSPAR, 1.0),), 0.04, ("h2", "v2", "dot")))),
    Kind("granodiorite", "01MB7GDT446R01SEWNXGXFNSXD", "grey", 52025,
         (grain((((144, 144, 142), 0.40), ((164, 162, 158), 0.25), ((114, 114, 118), 0.35)), contrast=0.9),
          speckle(((BLACK, 0.7), ((62, 64, 60), 0.3)), 0.14, ("dot", "dot", "h2", "v2", "ell")))),
    Kind("diorite", "01MB7GDT446R01SEWNXGXFNSXE", "grey", 52049,
         (grain((((190, 190, 186), 0.6), ((170, 170, 166), 0.25), ((124, 126, 124), 0.15)), contrast=0.8),
          speckle((((46, 50, 48), 0.7), ((66, 70, 66), 0.3)), 0.13, ("ell", "sq", "h2", "v2", "dot")))),
    Kind("andesite", "01MB7GDT446R01SEWNXGXFNSXF", "grey", 52073,
         (grain((((120, 120, 122), 0.5), ((110, 110, 114), 0.3), ((130, 130, 132), 0.2)), contrast=0.4),
          mottle(0.04),
          speckle((((196, 194, 186), 1.0),), 0.05, ("h2", "v2", "dot", "h3")),
          speckle((((58, 58, 60), 1.0),), 0.03))),
    Kind("shale", "01MB7GDT446R01SEWNXGXFNSXG", "grey", 52097,
         (grain((((112, 114, 118), 0.5), ((102, 104, 108), 0.3), ((122, 124, 128), 0.2)), contrast=0.35),
          mottle(0.04)),
         (grain((((112, 114, 118), 0.5), ((102, 104, 108), 0.3), ((122, 124, 128), 0.2)), contrast=0.35),
          laminae(0.16, partings=0.6, parting_colour=(76, 78, 82)))),
    Kind("slate", "01MB7GDT446R01SEWNXGXFNSXH", "grey", 52121,
         (grain((((80, 84, 92), 0.5), ((72, 76, 84), 0.3), ((90, 94, 102), 0.2)), contrast=0.3),
          mottle(0.05)),
         (grain((((80, 84, 92), 0.5), ((72, 76, 84), 0.3), ((90, 94, 102), 0.2)), contrast=0.3),
          laminae(0.08, smooth_rows=False, own=0.3))),
    Kind("phyllite", "01MB7GDT446R01SEWNXGXFNSXJ", "grey", 52145,
         (grain((((126, 132, 128), 0.5), ((114, 120, 116), 0.3), ((140, 146, 142), 0.2)), contrast=0.4),
          mottle(0.06), glints((160, 166, 162), 0.04)),
         (grain((((126, 132, 128), 0.5), ((114, 120, 116), 0.3), ((140, 146, 142), 0.2)), contrast=0.4),
          laminae(0.12, wave=1.5), glints((160, 166, 162), 0.03))),
    Kind("schist", "01MB7GDT446R01SEWNXGXFNSXK", "grey", 52169,
         (grain((((134, 130, 124), 0.45), ((116, 112, 108), 0.35), ((96, 92, 88), 0.2)), contrast=0.8),
          glints((200, 198, 190), 0.10), speckle((((112, 56, 52), 1.0),), 0.012)),
         (grain((((134, 130, 124), 0.45), ((116, 112, 108), 0.35), ((96, 92, 88), 0.2)), contrast=0.8),
          laminae(0.20, wave=2.0, partings=0.5, parting_colour=(72, 68, 64)),
          glints((200, 198, 190), 0.08), speckle((((112, 56, 52), 1.0),), 0.012))),
    Kind("gneiss", "01MB7GDT446R01SEWNXGXFNSXM", "grey", 52193,
         (grain((((172, 170, 166), 0.45), ((150, 148, 146), 0.25), ((70, 70, 72), 0.3)), contrast=0.9),
          speckle(((BLACK, 1.0),), 0.05, ("h2", "h3"))),
         (grain((((174, 172, 168), 0.5), ((156, 154, 150), 0.35), ((120, 120, 122), 0.15)), contrast=0.8),
          bands((((66, 66, 70), 0.6), ((86, 86, 88), 0.3), ((120, 120, 122), 0.1))),
          speckle(((BLACK, 1.0),), 0.03, ("h2",)))),
    # white
    Kind("chalk", "01MB7GDT446R01SEWNXGXFNSXN", "white", 52217,
         (grain((((232, 230, 222), 0.5), ((222, 220, 210), 0.3), ((240, 238, 232), 0.2)), contrast=0.3),
          mottle(0.025), speckle((((200, 198, 188), 1.0),), 0.03),
          spots((64, 62, 62), 0.12, 1.5, 2.2, strength=0.95))),  # a flint nodule now and then
    Kind("marble", "01MB7GDT446R01SEWNXGXFNSXP", "white", 52241,
         (grain((((226, 224, 220), 0.5), ((214, 212, 208), 0.3), ((236, 234, 230), 0.2)), contrast=0.5),
          veins((156, 156, 162), 0.5, 0.4, count=1), glints((246, 246, 244), 0.04))),
    Kind("quartzite", "01MB7GDT446R01SEWNXGXFNSXQ", "white", 52265,
         (grain((((214, 206, 196), 0.5), ((200, 192, 182), 0.3), ((226, 220, 212), 0.2)), contrast=0.6),
          mottle(0.03), glints((242, 240, 234), 0.06))),
    Kind("pumice", "01MB7GDT446R01SEWNXGXFNSXR", "white", 52289,
         (grain((((216, 214, 206), 0.5), ((204, 202, 194), 0.3), ((226, 224, 216), 0.2)), contrast=0.5),
          vesicles(0.17, depth=0.66))),
    # cream
    Kind("limestone", "01MB7GDT446R01SEWNXGXFNSXS", "cream", 52313,
         (grain((((198, 190, 166), 0.5), ((186, 178, 154), 0.3), ((208, 200, 178), 0.2)), contrast=0.4),
          mottle(0.04), speckle((((224, 218, 202), 1.0),), 0.04, ("h2", "v2", "dot"))),
         (grain((((198, 190, 166), 0.5), ((186, 178, 154), 0.3), ((208, 200, 178), 0.2)), contrast=0.4),
          laminae(0.06, partings=0.35, parting_colour=(142, 134, 116)),
          speckle((((224, 218, 202), 1.0),), 0.03, ("h2", "dot")))),
    Kind("dolostone", "01MB7GDT446R01SEWNXGXFNSXT", "cream", 52337,
         (grain((((208, 186, 148), 0.5), ((196, 174, 138), 0.3), ((218, 198, 162), 0.2)), contrast=0.7),
          vesicles(0.02, depth=0.6)),
         (grain((((208, 186, 148), 0.5), ((196, 174, 138), 0.3), ((218, 198, 162), 0.2)), contrast=0.7),
          laminae(0.07), vesicles(0.02, depth=0.6))),
    Kind("tuff", "01MB7GDT455XE0WJRS71C5PKHN", "cream", 52361,
         (grain((((212, 198, 162), 0.5), ((200, 186, 152), 0.3), ((222, 210, 178), 0.2)), contrast=0.4),
          speckle((((234, 228, 208), 0.6), ((122, 114, 102), 0.4)), 0.05, ("dot", "h2", "sq"))),
         (grain((((212, 198, 162), 0.5), ((200, 186, 152), 0.3), ((222, 210, 178), 0.2)), contrast=0.4),
          laminae(0.08),
          speckle((((234, 228, 208), 0.6), ((122, 114, 102), 0.4)), 0.04, ("dot", "h2", "sq")))),
    Kind("carbonatite", "01MB7GDT455XE0WJRS71C5PKHP", "cream", 52385,
         (grain((((202, 186, 152), 0.5), ((190, 174, 140), 0.3), ((214, 200, 168), 0.2)), contrast=0.8),
          speckle((((178, 136, 92), 0.6), ((222, 214, 196), 0.4)), 0.06, ("dot", "h2", "v2")),
          speckle((((62, 58, 54), 1.0),), 0.025))),
    # tan
    Kind("sandstone", "01MB7GDT455XE0WJRS71C5PKHQ", "tan", 52409,
         (grain((((186, 152, 106), 0.5), ((172, 138, 96), 0.3), ((198, 166, 120), 0.2)), contrast=0.9)),
         (grain((((186, 152, 106), 0.5), ((172, 138, 96), 0.3), ((198, 166, 120), 0.2)), contrast=0.9),
          laminae(0.09, partings=0.5, parting_colour=(142, 108, 74)))),
    Kind("arkose", "01MB7GDT455XE0WJRS71C5PKHR", "tan", 52433,
         (grain((((180, 144, 110), 0.5), ((166, 130, 100), 0.3), ((192, 158, 122), 0.2)), contrast=0.9),
          speckle((((196, 150, 122), 0.6), ((222, 212, 198), 0.4)), 0.09, ("dot", "dot", "h2", "v2")),
          speckle((((92, 82, 74), 1.0),), 0.02))),
    Kind("conglomerate", "01MB7GDT455XE0WJRS71C5PKHS", "tan", 52457,
         (grain((((166, 134, 94), 0.5), ((152, 122, 86), 0.3), ((178, 146, 106), 0.2)), contrast=0.9),
          pebbles((((152, 150, 146), 0.3), ((214, 208, 196), 0.2), ((152, 88, 66), 0.15), ((84, 82, 80), 0.15),
                   ((198, 170, 126), 0.2)), 3, 1.7, 2.7))),
    Kind("siltstone", "01MB7GDT455XE0WJRS71C5PKHT", "tan", 52481,
         (grain((((156, 140, 116), 0.5), ((146, 130, 108), 0.3), ((166, 150, 126), 0.2)), contrast=0.5),
          mottle(0.04)),
         (grain((((156, 140, 116), 0.5), ((146, 130, 108), 0.3), ((166, 150, 126), 0.2)), contrast=0.5),
          laminae(0.09, partings=0.35, parting_colour=(120, 106, 88)))),
    # red
    Kind("red_sandstone", "01MB7GDT455XE0WJRS71C5PKHV", "red", 52505,
         (grain((((166, 86, 60), 0.5), ((152, 76, 54), 0.3), ((180, 100, 72), 0.2)), contrast=0.9)),
         (grain((((166, 86, 60), 0.5), ((152, 76, 54), 0.3), ((180, 100, 72), 0.2)), contrast=0.9),
          laminae(0.09, partings=0.5, parting_colour=(124, 60, 44)))),
    Kind("red_mudstone", "01MB7GDT455XE0WJRS71C5PKHW", "red", 52529,
         (grain((((132, 68, 56), 0.5), ((122, 60, 50), 0.3), ((142, 76, 62), 0.2)), contrast=0.35),
          mottle(0.05), spots((150, 156, 132), 0.25, 1.3, 2.1)),
         (grain((((132, 68, 56), 0.5), ((122, 60, 50), 0.3), ((142, 76, 62), 0.2)), contrast=0.35),
          laminae(0.06), spots((150, 156, 132), 0.25, 1.3, 2.1))),
    Kind("rhyolite", "01MB7GDT455XE0WJRS71C5PKHX", "red", 52553,
         (grain((((170, 100, 86), 0.5), ((156, 90, 78), 0.3), ((182, 112, 96), 0.2)), contrast=0.4),
          mottle(0.06),
          speckle((((150, 146, 146), 0.5), ((212, 172, 152), 0.5)), 0.05))),
    # charcoal
    Kind("gabbro", "01MB7GDT455XE0WJRS71C5PKHY", "charcoal", 52577,
         (grain((((58, 60, 58), 0.5), ((48, 50, 50), 0.3), ((70, 72, 70), 0.2)), contrast=0.7),
          speckle((((112, 118, 110), 0.7), ((92, 98, 92), 0.3)), 0.07, ("ell", "h2", "v2", "dot")))),
    Kind("amphibolite", "01MB7GDT455XE0WJRS71C5PKHZ", "charcoal", 52601,
         (grain((((50, 56, 52), 0.6), ((42, 48, 44), 0.25), ((66, 72, 66), 0.15)), contrast=0.8),
          speckle((((116, 120, 114), 1.0),), 0.05, ("dot", "h2"))),
         (grain((((50, 56, 52), 0.6), ((42, 48, 44), 0.25), ((66, 72, 66), 0.15)), contrast=0.8),
          laminae(0.10, wave=1.0),
          speckle((((116, 120, 114), 1.0),), 0.05, ("h2", "h3", "dot")))),
    Kind("basalt", "01MB7GDT455XE0WJRS71C5PKJ0", "charcoal", 52625,
         (grain((((62, 62, 64), 0.5), ((54, 54, 58), 0.3), ((70, 70, 72), 0.2)), contrast=0.4),
          mottle(0.04), vesicles(0.02, depth=0.45), speckle((((90, 104, 66), 1.0),), 0.012))),
    Kind("obsidian", "01MB7GDT455XE0WJRS71C5PKJ1", "charcoal", 52649,
         (grain((((28, 28, 34), 0.5), ((22, 22, 28), 0.3), ((36, 36, 44), 0.2)), contrast=0.3),
          mottle(0.10, cell=6), glints((92, 96, 112), 0.025))),
    Kind("kimberlite", "01MB7GDT455XE0WJRS71C5PKJ2", "charcoal", 52673,
         (grain((((76, 84, 86), 0.5), ((66, 74, 76), 0.3), ((88, 96, 96), 0.2)), contrast=0.6),
          pebbles((((108, 114, 108), 0.4), ((52, 56, 56), 0.35), ((132, 126, 108), 0.25)), 2, 1.9, 2.9),
          speckle((((96, 112, 72), 1.0),), 0.04))),
    Kind("chert", "01MB7GDT455XE0WJRS71C5PKJ3", "charcoal", 52697,
         (grain((((58, 58, 62), 0.5), ((50, 50, 56), 0.3), ((68, 68, 72), 0.2)), contrast=0.25),
          mottle(0.06))),
    # olive
    Kind("serpentinite", "01MB7GDT455XE0WJRS71C5PKJ4", "olive", 52721,
         (grain((((72, 92, 68), 0.4), ((58, 76, 58), 0.3), ((96, 118, 86), 0.3)), contrast=0.7),
          mottle(0.5, cell=4, tint=(50, 66, 52)),
          veins((164, 184, 144), 0.6, 0.45), speckle((((30, 32, 30), 1.0),), 0.03))),
    Kind("peridotite", "01MB7GDT455XE0WJRS71C5PKJ5", "olive", 52745,
         (grain((((114, 126, 72), 0.55), ((100, 112, 62), 0.30), ((84, 90, 58), 0.15)), contrast=0.8),
          speckle((((62, 66, 50), 0.8), (BLACK, 0.2)), 0.08, ("ell", "h2", "v2", "dot")))),
    Kind("greenstone", "01MB7GDT455XE0WJRS71C5PKJ6", "olive", 52769,
         (grain((((100, 110, 92), 0.5), ((90, 100, 84), 0.3), ((110, 120, 102), 0.2)), contrast=0.5),
          mottle(0.05), speckle((((142, 152, 82), 0.7), ((172, 176, 166), 0.3)), 0.04))),
    Kind("soapstone", "01MB7GDT455XE0WJRS71C5PKJ7", "olive", 52793,
         (grain((((118, 126, 112), 0.5), ((110, 118, 104), 0.3), ((126, 134, 120), 0.2)), contrast=0.25),
          mottle(0.06), glints((152, 160, 148), 0.02))),
    # rose
    Kind("pink_granite", "01MB7GDT455XE0WJRS71C5PKJ8", "rose", 52817,
         (grain((((198, 138, 124), 0.40), ((212, 162, 148), 0.15), (WHITE_FELDSPAR, 0.15), (QUARTZ, 0.30)), contrast=0.85),
          speckle((((198, 138, 124), 1.0),), 0.05, ("h2", "v2", "sq")),
          speckle(((BLACK, 1.0),), 0.07, ("dot", "dot", "h2")))),
    Kind("orange_granite", "01MB7GDT455XE0WJRS71C5PKJ9", "rose", 52841,
         (grain((((206, 130, 88), 0.40), ((198, 146, 108), 0.15), (WHITE_FELDSPAR, 0.15), (QUARTZ, 0.30)), contrast=0.85),
          speckle((((206, 130, 88), 1.0),), 0.05, ("h2", "v2", "sq")),
          speckle(((BLACK, 1.0),), 0.06, ("dot", "dot", "h2")))),
    Kind("syenite", "01MB7GDT455XE0WJRS71C5PKJA", "rose", 52865,
         (grain((((172, 142, 134), 0.5), ((156, 126, 118), 0.25), ((188, 162, 152), 0.25)), contrast=0.9),
          speckle((((180, 148, 138), 0.6), ((150, 120, 112), 0.4)), 0.08, ("h2", "v2", "sq")),
          speckle(((BLACK, 0.7), ((58, 62, 54), 0.3)), 0.09, ("dot", "h2")))),
    Kind("trachyte", "01MB7GDT455XE0WJRS71C5PKJB", "rose", 52889,
         (grain((((178, 152, 142), 0.5), ((166, 140, 132), 0.3), ((190, 166, 156), 0.2)), contrast=0.4),
          mottle(0.04),
          speckle((((216, 202, 192), 1.0),), 0.05, ("h2", "h3")),
          speckle((((70, 64, 62), 1.0),), 0.02))),
]


def definition(kind):
    if not kind.side:
        return ('{ "ulid": "%s", "name": "%s", "symmetry": "uniform",\n'
                '  "textures": { "+z": { "random": "%s.png", "tiles": 8 } } }\n' % (kind.ulid, kind.name, kind.name))
    return ('{ "ulid": "%s", "name": "%s", "symmetry": "column",\n'
            '  "textures": { "+z": { "random": "%s_top.png", "tiles": 8 },\n'
            '                "-y": { "matched": "%s_side.png", "edges": "nsew" } } }\n'
            % (kind.ulid, kind.name, kind.name, kind.name))


DEFINITIONS = [("rock/%s.json" % k.name, definition(k)) for k in KINDS]  # (path, text)

TEXTURES = []  # (file name, generator, (width, height), seed)
for _k in KINDS:
    if _k.side:
        TEXTURES.append(("rock/%s_top" % _k.name, tile_set(recipe_set(_k.top, False), 8), atlas_size(8), _k.seed))
        TEXTURES.append(("rock/%s_side" % _k.name, tile_set(recipe_set(_k.side, True), 16), atlas_size(16), _k.seed + 1))
    else:
        TEXTURES.append(("rock/%s" % _k.name, tile_set(recipe_set(_k.top, False), 8), atlas_size(8), _k.seed))
