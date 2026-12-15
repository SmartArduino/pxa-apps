// SPDX-License-Identifier: MIT
#include "../screen.hpp"
#include "../runtime.hpp"
#include <cassert>
#include <cstdlib>

int main() {
  using namespace dewfield_screen;
  using namespace pocket;
  const auto watch = fit(412, 412, 1, 284 * 65536 / 160, true);
  assert(watch.scene.w == 206 && watch.scene.h == 206);
  assert(watch.ui.w == 336 && watch.ui.h == 336);
  const auto portrait = fit(240, 427, 2, 2 * 65536, false);
  assert(portrait.scene.w == 216 && portrait.scene.h == 384);
  assert(portrait.ui.w == 240 && portrait.ui.h == 427);
  assert(fit(412, 412, 1, 65536, false).ui.w > watch.ui.w);
  Axis axis;
  for (auto surface : {Size{176,176}, Size{240,240}, Size{320,240}, Size{240,427},
                       Size{400,240}, Size{412,412}, Size{480,480}, Size{272,480},
                       Size{390,454}, Size{480,320}, Size{368,448}}) {
    for (bool circle : {true,false}) {
      if (circle && surface.w != surface.h) continue;
      for (int host : {1,2,4}) for (int dpi : {0,120,160,192,240,284,320,480}) {
        auto p = fit(surface.w, surface.h, host, dpi * 65536 / 160, circle);
        WIDTH = p.ui.w; HEIGHT = p.ui.h;
        camera_width = p.scene.w; camera_height = p.scene.h;
        assert(std::min(WIDTH, HEIGHT) >= (circle ? 320 : 240));
        assert(std::max(WIDTH, HEIGHT) <= 480);
        axis.fit(WIDTH, surface.w);
        assert(axis(-1) == 0 && axis(WIDTH + 1) == surface.w);
        for (int x = 0; x <= WIDTH; ++x)
          assert(axis(x) == x * surface.w / WIDTH);
        assert(camera_width <= farm::MapW * farm::Tile && camera_height <= farm::MapH * farm::Tile);
        assert(std::abs(camera_width * surface.h - camera_height * surface.w)
               <= std::max(surface.w, surface.h));
        for (int x = 0; x < surface.w; ++x)
          assert(std::abs(scene_x(x * WIDTH / surface.w) - x * camera_width / surface.w) <= 1);
        for (int y = 0; y < surface.h; ++y)
          assert(std::abs(scene_y(y * HEIGHT / surface.h) - y * camera_height / surface.h) <= 1);
      }
    }
  }
}
