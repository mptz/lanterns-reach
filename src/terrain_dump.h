#pragma once
// beacon --dump-terrain DIR (versions.md v0.2.11 step f): the toy terrain as
// images, with no window and no GPU, so its shape can be judged by eye
// before v0.2.12 draws it. Written to DIR:
//   bins.txt               each field's octaves, wavelengths, amplitudes and bins
//   summary.txt            the seed, the viewpoint, timings and what the images show
//   root.png               the viewpoint's whole root, 1,024 units a pixel
//   overview-32768.png     2¹⁵ units around the viewpoint, 64 a pixel
//   overview-8192.png      2¹³ units around it, 16 a pixel
//   level-<size>.png       the column node of each size containing the viewpoint,
//                          its 64² samples: the pyramid's detail, level by level
//   slice-<s>.png          a vertical (x–z) slice through the viewpoint of cube
//                          nodes' Bricks at s = 1, 4 and 16 units a cell
//   density-1.png          the full-detail slice's density (warm solid, cool air)
//   overhang-slice-<s>.png the same at the most overhanging land column of the root
// Maps show `surface` itself (not block tops, rounded to each node's
// spacing), coloured by elevation with hill shading, water by depth;
// overhanging regions (the 2D field `overhang`) are tinted magenta.

#include <cstdint>
#include <string>

struct TerrainDumpOptions {
    std::string dir;
    std::string seed = "lantern";
    std::int64_t x = 0, y = 0;  // the viewpoint's column
};

// Returns 0 on success.
int runTerrainDump(const TerrainDumpOptions& options);
