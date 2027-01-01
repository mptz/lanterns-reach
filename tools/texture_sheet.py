#!/usr/bin/env python3
"""Contact sheets of block textures, for reviewing them by eye (stdlib only).

usage: texture_sheet.py OUT.png BLOCK [BLOCK ...]   (BLOCK: a definition's path
                                                     under assets/blocks, no .json)
       texture_sheet.py --rocks OUT-DIR             one sheet per stone superclass:
                                                     the superclass, then its
                                                     specific rocks (tools/textures/rock.py)

Each block is one row: a wall of 4 x 4 blocks for each of its faces (its
top, and its side if that differs), tiles chosen as the engine chooses them
(`random` by a hash of the block, `matched` by hashed edge labels, so seams
show if a set doesn't meet itself), then a swatch of its average colour,
which is what it looks like far away (render/block-textures: the 1 x 1
mip). The legend (the rows' blocks, top to bottom) is printed.
Reads only PNGs written by tools/textures/common.py (filter 0).
"""
import json
import os
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # tools/textures

from textures.common import N, SET_COLS, write_png  # noqa: E402

ASSETS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "blocks")
WALL = 4        # blocks across a wall
SCALE = 4       # screen pixels per texel
GAP = 6
BACKGROUND = (40, 40, 44)


def read_png(path):
    data = open(path, "rb").read()
    pos, idat, w = 8, b"", 0
    while pos < len(data):
        length, tag = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + length]
        if tag == b"IHDR":
            w, h, _, colour_type = struct.unpack(">IIBB", body[:10])
            channels = 4 if colour_type == 6 else 3
        elif tag == b"IDAT":
            idat += body
        pos += 12 + length
    raw = zlib.decompress(idat)
    stride = w * channels + 1
    rows = []
    for y in range(h):
        line = raw[y * stride:(y + 1) * stride]
        assert line[0] == 0, "only filter 0 (tools/textures/common.py's writer)"
        rows.append([tuple(line[1 + x * channels:1 + x * channels + 3]) for x in range(w)])
    return rows


def mix32(x):
    """lowbias32, as shaders/variants.glsl's variantMix."""
    x &= 0xFFFFFFFF
    x ^= x >> 16
    x = (x * 0x7FEB352D) & 0xFFFFFFFF
    x ^= x >> 15
    x = (x * 0x846CA68B) & 0xFFFFFFFF
    x ^= x >> 16
    return x


def hashed(i, j, salt):
    """A hash of a block or edge position, as variants.glsl's variantHash
    (common.h01's linear mixing repeats along diagonals of small grids)."""
    h = mix32(i ^ 0x9E3779B9)
    h = mix32(h ^ j)
    return mix32(h ^ salt)


class Face:
    """One face texture of a definition: its atlas and how a tile is chosen."""

    def __init__(self, directory, spec):
        if isinstance(spec, str):
            self.file, self.kind, self.count = spec, "single", 1
        elif "random" in spec:
            self.file, self.kind, self.count = spec["random"], "random", spec["tiles"]
        else:
            self.file, self.kind = spec["matched"], spec["edges"]
            self.count = 16 if self.kind == "nsew" else 4
        self.atlas = read_png(os.path.join(directory, self.file))

    def texel(self, tile, x, y):
        return self.atlas[(tile // SET_COLS) * N + y][(tile % SET_COLS) * N + x]

    def wall(self, seed):
        """WALL x WALL blocks of texels, rows from the top."""
        def label(kind, i, j):
            return hashed(i, j, seed + kind) & 1

        out = [[None] * (WALL * N) for _ in range(WALL * N)]
        for bj in range(WALL):
            for bi in range(WALL):
                if self.kind == "single":
                    tile = 0
                elif self.kind == "random":
                    tile = hashed(bi, bj, seed) % self.count
                else:
                    # Horizontal edge (bi, bj) is block (bi, bj)'s top; vertical edge (bi, bj) its left.
                    north, south = label(1, bi, bj), label(1, bi, bj + 1)
                    west, east = label(2, bi, bj), label(2, bi + 1, bj)
                    tile = {"ns": north | (south << 1), "ew": east | (west << 1),
                            "nsew": north | (east << 1) | (south << 2) | (west << 3)}[self.kind]
                for y in range(N):
                    for x in range(N):
                        out[bj * N + y][bi * N + x] = self.texel(tile, x, y)
        return out

    def mean(self):
        px = [self.texel(t, x, y) for t in range(self.count) for y in range(N) for x in range(N)]
        return tuple(sum(p[i] for p in px) / len(px) for i in range(3))


def faces(block):
    path = os.path.join(ASSETS, block + ".json")
    spec = json.load(open(path))["textures"]
    directory = os.path.dirname(path)
    out = [Face(directory, spec["+z"])]
    for key in ("-y", "+y", "+x", "-x"):
        if key in spec:
            out.append(Face(directory, spec[key]))
            break
    return out


def sheet(out, blocks):
    wall = WALL * N * SCALE
    rows = [faces(b) for b in blocks]
    width = GAP + 2 * (wall + GAP) + wall // 2 + GAP
    height = GAP + len(rows) * (wall + GAP)
    img = [[BACKGROUND] * width for _ in range(height)]

    def paint(x0, y0, texels):
        for y, line in enumerate(texels):
            for x, c in enumerate(line):
                for dy in range(SCALE):
                    row = img[y0 + y * SCALE + dy]
                    for dx in range(SCALE):
                        row[x0 + x * SCALE + dx] = c

    for r, fs in enumerate(rows):
        y0 = GAP + r * (wall + GAP)
        for k, face in enumerate(fs[:2]):
            paint(GAP + k * (wall + GAP), y0, face.wall(7000 + 31 * k))
        mean = fs[0].mean() if len(fs) == 1 else tuple((a + b) / 2 for a, b in zip(fs[0].mean(), fs[1].mean()))
        x0 = GAP + 2 * (wall + GAP)
        for y in range(y0, y0 + wall):
            for x in range(x0, x0 + wall // 2):
                img[y][x] = mean
        print("  %-28s mean %s" % (blocks[r], tuple(round(c) for c in mean)))
    write_png(out, lambda x, y: img[y][x], (width, height))


def main(argv):
    if len(argv) >= 2 and argv[0] == "--rocks":
        from textures import rock
        os.makedirs(argv[1], exist_ok=True)
        for superclass in rock.SUPERCLASSES:
            members = ["rock/" + k.name for k in rock.KINDS if k.superclass == superclass]
            out = os.path.join(argv[1], "rocks_%s.png" % superclass)
            print(out)
            sheet(out, ["stone/stone_" + superclass] + members)
        return 0
    if len(argv) < 2:
        print(__doc__)
        return 2
    sheet(argv[0], argv[1:])
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
