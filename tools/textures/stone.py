"""Stone's textures (render/block-textures). For now the dev recipe as it
was (v0.2.40): grey per-texel noise with dark flecks, a `random` set of 8
tiles; no feature is larger than a texel, so any tile meets any other.
"""
from textures.common import atlas_size, h01, tile_set


def stone_set(seed):
    def px(t, x, y):
        v = h01(seed + t, x, y) * 34 + h01(seed + 50 + t, x, y) * 14 - 24
        if h01(seed + 101 + t, x, y) < 0.07:  # dark flecks
            v -= 22
        g = 104 + v
        return (g, g, g + 4)
    return px


TEXTURES = [  # (file name, generator, (width, height), seed)
    ("stone_set", tile_set(stone_set, 8), atlas_size(8), 15838),
]
