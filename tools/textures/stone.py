"""Stone appearance superclasses (geology/no-generic-stone; v0.2.41): the
worldgen palette's stone, by look, not by geology.

There is no generic stone in the playable world: every rock cell will be a
specific rock (granite, shale, basalt, ...), chosen from geology's own
fields, independent of present climate (`geology/generation-sketch`).
"Stone" exists only as a coarse-LOD superclass that refinement resolves to
a specific rock and that is never obtainable
(`invariant/world/superclasses-unobtainable`). Far away, grain, speckle and
bedding vanish into one average colour, so a few superclasses grouped by
hue, value and warmth stand in for many rocks: a distant cliff looks like
the rock that is there, and doesn't change colour on approach as long as
the superclass is derived from the same inputs that choose the near rock
(`core/authority-derived-split`). Until the specific rocks and the
geology fields exist (later in arc 5) these are what worldgen places,
near and far. The palette is from the lanterns-reach-ideas note
`ideas/lod-stone-superclasses.md`; its first mapping of the design's draft
rocks (`geology/rock-suites`) is below. A rock may fall in more than one
class: its colour depends on the place (iron, weathering) as well as its
name. Written to assets/blocks/stone/.

| Block | Look | Stands for (far away) |
|---|---|---|
| stone_white | chalk white | chalk, pale limestone, light marble, bleached travertine |
| stone_cream | warm cream or buff | cream limestone, dolostone, pale sandstone, tuff, pumice |
| stone_tan | tan or ochre | tan and brown sandstone, arkose, siltstone, conglomerate, chert |
| stone_red | terracotta or red | red sandstone, red shale and mudstone, iron-rich rock |
| stone_grey (the default; `stone` before) | cool light-to-mid grey | granite, diorite, andesite, gneiss, most limestones, slate, phyllite, quartzite |
| stone_charcoal | dark charcoal | basalt, gabbro, dark slate and shale, obsidian, peridotite |
| stone_olive | olive or weathered green | serpentinite, greenschist, schist, glauconitic rock |
| stone_rose | pink or rose crystalline | pink granite, rhyolite, reddish gneiss |

Eight, the note's practical count: more classes help only for standout
formations (salt flats, gypsum, a purple or golden band), which can be
added as landmarks when they exist. Each block's faces are one `random`
set of 8 tiles (symmetry `uniform`): a fine grain of the class's colours
texel by texel and a few flecks (the dark and light minerals most of its
rocks show), nothing larger than a texel, since a superclass stands for
many textures and should read as their average. The grain is low in
contrast (high inter-texel contrast reads as sand), except for olive and
rose, whose rocks (serpentinite and schist, pink granite) are
deliberately speckled.
"""
from dataclasses import dataclass

from textures.common import atlas_size, h01, tile_set


@dataclass(frozen=True)
class Kind:
    name: str
    ulid: str
    colours: tuple    # ((r, g, b), weight): the grain, texel by texel
    flecks: tuple     # ((r, g, b), share of texels)
    seed: int
    contrast: float = 0.4  # between texels: 1 the colours as given; low reads as rock, high as sand


KINDS = [
    Kind("stone_white", "01MB1BGRM8FSVA59T5WDGEG4WM",
         (((214, 210, 198), 0.5), ((200, 196, 184), 0.3), ((226, 222, 212), 0.2)),
         (((176, 172, 162), 0.05),), seed=15900),
    Kind("stone_cream", "01MB1BGRMX020M0P698MB4K5KZ",
         (((204, 188, 152), 0.5), ((190, 174, 138), 0.3), ((216, 202, 168), 0.2)),
         (((170, 154, 120), 0.05), ((228, 218, 194), 0.03)), seed=15924),
    Kind("stone_tan", "01MB1BGRNG5QE26T2VQP4KEZAD",
         (((176, 142, 96), 0.5), ((160, 126, 84), 0.3), ((192, 158, 110), 0.2)),
         (((136, 104, 70), 0.05), ((206, 182, 140), 0.03)), seed=15948),
    Kind("stone_red", "01MB1BGRP6NVJBTW1GBCZSV2GB",
         (((156, 82, 58), 0.5), ((138, 70, 50), 0.3), ((172, 96, 68), 0.2)),
         (((110, 54, 40), 0.05), ((196, 132, 98), 0.03)), seed=15972),
    Kind("stone_grey", "01M8F3N34NT0J4AT96PQW8A0GH",
         (((132, 132, 134), 0.5), ((116, 116, 118), 0.3), ((148, 148, 150), 0.2)),
         (((88, 88, 92), 0.06), ((176, 176, 176), 0.03)), seed=15838),
    Kind("stone_charcoal", "01MB1BGRPXAXPE5EJGW43MWVZH",
         (((64, 64, 66), 0.5), ((54, 54, 58), 0.3), ((76, 76, 78), 0.2)),
         (((104, 104, 106), 0.04),), seed=15996),
    Kind("stone_olive", "01MB1BGRQJMS5SPB5XSVRY4YNR",
         (((98, 110, 84), 0.5), ((86, 96, 74), 0.3), ((112, 124, 96), 0.2)),
         (((52, 62, 48), 0.07), ((150, 162, 128), 0.05)), seed=16020, contrast=1.0),  # deliberately speckled
    Kind("stone_rose", "01MB1BGRR4R0XM4TZKQFD4HNZG",
         (((178, 140, 130), 0.5), ((160, 124, 116), 0.3), ((192, 156, 144), 0.2)),
         (((70, 64, 64), 0.05), ((220, 214, 208), 0.04)), seed=16044, contrast=1.0),  # deliberately speckled
]


def pick(u, weighted):
    total = sum(w for _, w in weighted)
    acc = 0.0
    for value, w in weighted:
        acc += w / total
        if u < acc:
            return value
    return weighted[-1][0]


def stone_set(kind):
    total = sum(w for _, w in kind.colours)
    mean = tuple(sum(c[i] * w for c, w in kind.colours) / total for i in range(3))

    def toward_mean(c):  # the kind's contrast: each colour drawn toward the mean
        return tuple(m + kind.contrast * (ch - m) for ch, m in zip(c, mean))

    def make(seed):
        def px(t, x, y):
            c = pick(h01(seed + t, x, y), kind.colours)
            for k, (fleck, share) in enumerate(kind.flecks):
                if h01(seed + 101 + 7 * k + t, x, y) < share:
                    c = fleck
                    break
            v = 1.0 + kind.contrast * 0.12 * (h01(seed + 50 + t, x, y) - 0.5)
            return tuple(ch * v for ch in toward_mean(c))
        return px
    return make


def definition(kind):
    return ('{ "ulid": "%s", "name": "%s", "symmetry": "uniform",\n'
            '  "textures": { "+z": { "random": "%s.png", "tiles": 8 } } }\n' % (kind.ulid, kind.name, kind.name))


DEFINITIONS = [("stone/%s.json" % kind.name, definition(kind)) for kind in KINDS]  # (path, text)

TEXTURES = [("stone/%s" % kind.name, tile_set(stone_set(kind), 8), atlas_size(8), kind.seed) for kind in KINDS]
