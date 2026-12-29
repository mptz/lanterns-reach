"""Shared parts of the block-texture generators (stdlib only): the size,
hashing and noise, variant-set atlases, the PNG writer and the seeded
writer. Every generator is deterministic: a texture's seed is fixed with
it, never its position in a list, so moving a recipe moves no other
texture.
"""
import math
import os
import struct
import zlib

N = 12          # texels per face edge (blocks.h kTextureSize); the recipes scale with it
                # (at 16 they give the textures before v0.2.40), gravel's pebbles excepted
SET_COLS = 4    # a variant set's atlas has 4 tiles per row
N_EDGE, E_EDGE, S_EDGE, W_EDGE = 1, 2, 4, 8


def clamp8(v):
    return max(0, min(255, int(v)))


def h01(seed, x, y):
    """Deterministic hash of (seed, x, y) in [0, 1)."""
    v = (seed * 0x9E3779B1 + x * 0x85EBCA77 + y * 0xC2B2AE3D) & 0xFFFFFFFF
    v ^= v >> 15
    v = (v * 0x2C1B3C6D) & 0xFFFFFFFF
    v ^= v >> 12
    v = (v * 0x297A2D39) & 0xFFFFFFFF
    v ^= v >> 15
    return v / 2**32


def smooth(t):
    return t * t * (3 - 2 * t)


def noise(seed, cell, period=None):
    """Value noise in [0, 1] on a `cell`-texel lattice, evaluated at texel
    centres. With `period` (texels) it wraps; otherwise it is defined over the
    whole plane (negative coordinates included)."""
    def lattice(i, j):
        if period:
            n = period // cell
            i, j = i % n, j % n
        return h01(seed, i & 0xFFFF, j & 0xFFFF)

    def at(x, y):
        fx, fy = (x + 0.5) / cell, (y + 0.5) / cell
        i, j = math.floor(fx), math.floor(fy)
        tx, ty = smooth(fx - i), smooth(fy - j)
        a = lattice(i, j) * (1 - tx) + lattice(i + 1, j) * tx
        b = lattice(i, j + 1) * (1 - tx) + lattice(i + 1, j + 1) * tx
        return a * (1 - ty) + b * ty
    return at


def column_noise(seed, cell):
    """Noise varying smoothly along y (lattice every `cell` texels) and
    independently per column x: grain."""
    def at(x, d):
        f = (d + 0.5) / cell
        j = math.floor(f)
        t = smooth(f - j)
        return h01(seed, x & 0xFFFF, j & 0xFFFF) * (1 - t) + h01(seed, x & 0xFFFF, (j + 1) & 0xFFFF) * t
    return at


# Atlases of N x N tiles, 4 per row, tile i at column i % 4, row i / 4.

def tile_set(make, count):
    """make(seed) -> px(tile, x, y); returns an atlas function (unused slots black)."""
    def atlas(seed):
        px = make(seed)

        def at(X, Y):
            t = (Y // N) * SET_COLS + X // N
            return px(t, X % N, Y % N) if t < count else (0, 0, 0)
        return at
    return atlas


def atlas_size(count):
    return (N * SET_COLS, N * ((count + SET_COLS - 1) // SET_COLS))


def write_png(path, px, size):
    w, h = size
    raw = bytearray()
    channels = len(px(0, 0))
    for y in range(h):
        raw.append(0)  # filter: none
        for x in range(w):
            raw.extend(clamp8(c) for c in px(x, y))

    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        return c + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    color_type = 6 if channels == 4 else 2
    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, color_type, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(bytes(raw), 9))
    png += chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def write_all(out_dir, textures):
    """textures: (file name, make(seed) -> px(x, y), (width, height), seed)."""
    for name, make, size, seed in textures:  # a name may hold a subdirectory ("grass/grass_meadow")
        path = os.path.join(out_dir, name + ".png")
        os.makedirs(os.path.dirname(path), exist_ok=True)
        write_png(path, make(seed), size)


def pick(u, weighted):
    """The entry of `weighted` ((value, weight), ...) that u in [0, 1) falls on."""
    total = sum(w for _, w in weighted)
    acc = 0.0
    for value, w in weighted:
        acc += w / total
        if u < acc:
            return value
    return weighted[-1][0]


def grain_set(colours, flecks, contrast):
    """A `random` set's tiles of fine grain (stone, sand, clay): texel by
    texel one of `colours` ((r, g, b), weight), or a fleck ((r, g, b),
    share of texels), drawn toward the colours' mean by `contrast` (1: as
    given; low reads as solid rock or clay, high as loose grains). Nothing
    is larger than a texel, so any tile meets any other. make(seed) ->
    px(tile, x, y), for tile_set."""
    total = sum(w for _, w in colours)
    mean = tuple(sum(c[i] * w for c, w in colours) / total for i in range(3))

    def toward_mean(c):
        return tuple(m + contrast * (ch - m) for ch, m in zip(c, mean))

    def make(seed):
        def px(t, x, y):
            c = pick(h01(seed + t, x, y), colours)
            for k, (fleck, share) in enumerate(flecks):
                if h01(seed + 101 + 7 * k + t, x, y) < share:
                    c = fleck
                    break
            v = 1.0 + contrast * 0.12 * (h01(seed + 50 + t, x, y) - 0.5)
            return tuple(ch * v for ch in toward_mean(c))
        return px
    return make


def plain_definition(name, ulid, texture):
    """A uniform block's definition: one `random` set of 8 tiles on every face."""
    return ('{ "ulid": "%s", "name": "%s", "symmetry": "uniform",\n'
            '  "textures": { "+z": { "random": "%s.png", "tiles": 8 } } }\n' % (ulid, name, texture))
