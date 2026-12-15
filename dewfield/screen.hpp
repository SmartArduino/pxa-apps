// SPDX-License-Identifier: MIT
#pragma once
#include "core.hpp"
#include <algorithm>
#include <cstdint>

namespace dewfield_screen {
struct Size { int w, h; };
struct Plan { Size ui, scene; };

// Cache pixel edges once per layout. Adjacent HUD spans must share an
// edge, even when one logical pixel covers a fractional number of pixels.
struct Axis {
  uint16_t edges[481]{};
  int extent = 0;
  void fit(int logical, int physical) {
    extent = logical;
    for (int i = 0; i <= extent; ++i)
      edges[i] = uint16_t(i * physical / logical);
  }
  int operator()(int x) const { return edges[std::clamp(x, 0, extent)]; }
};

// w/h are surface pixels, density is physical pixels per dp. Account for
// integer Host magnification exactly once. Keep room for the fixed-size
// dialog and (on a watch) the chords occupied by the tool and status rows.
inline Plan fit(int w, int h, int host_scale, uint32_t density, bool round) {
  const int edge = std::min(w, h);
  const int minimum = round ? std::clamp(edge, 320, 336) : 240;
  const int native = edge / std::max(1, edge / minimum);
  const uint32_t unit = 65536u * host_scale;
  const uint32_t scale = std::max(unit, density);
  const int dp = int((uint64_t(edge) * unit + scale / 2) / scale);
  const int logical = std::max(minimum, std::min(native, dp));
  Size ui{std::min(480, (w * logical + edge / 2) / edge),
          std::min(480, (h * logical + edge / 2) / edge)};

  // Prefer whole sprite pixels on dense displays. Limit both dimensions
  // together so the camera never samples past the last row of the map.
  Size scene = ui;
  if (edge >= 400 && density >= unit * 3 / 2)
    scene = {(w + 1) / 2, (h + 1) / 2};
  else if (edge < minimum)
    scene = {w, h};
  constexpr int map_w = farm::MapW * farm::Tile, map_h = farm::MapH * farm::Tile;
  if (scene.h > map_h || scene.w > map_w) {
    if (w * map_h <= h * map_w)
      scene = {std::max(1, (w * map_h + h / 2) / h), map_h};
    else
      scene = {map_w, std::max(1, (h * map_w + w / 2) / w)};
  }
  return {ui, scene};
}
} // namespace dewfield_screen
