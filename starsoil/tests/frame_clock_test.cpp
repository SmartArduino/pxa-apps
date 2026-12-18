// SPDX-License-Identifier: CC0-1.0
#include "../frame_clock.hpp"
#include <cassert>
#include <cstdio>
int main() {
  starsoil::FrameClock clock;
  starsoil::PaintClock paint;
  constexpr uint64_t start = 3000000123, step = clock.period;
  clock.reset(start);
  unsigned frames = 0, total = 0;
  for (unsigned i = 1; i <= 3600; ++i) {
    auto deadline = start + i * step;
    auto late = (i * 3599) % 15000;
    assert(!clock.advance(deadline - 1));
    auto elapsed = clock.advance(deadline + late);
    assert(elapsed == 16 || elapsed == 17);
    total += elapsed;
    assert(clock.wait_us(deadline + late) == step - late);
    bool frame = paint.due(elapsed);
    assert(frame == !(i & 1));
    frames += frame;
  }
  assert(total == 60001 && frames == 1800);
  auto last = clock.last;
  assert(clock.advance(last + 3 * step + 800) == 50);
  assert(!clock.advance(last + 3 * step + 800));
  assert(clock.advance(last + 500 * step) == 100);
  assert(clock.wait_us(last + 500 * step) == step);
  clock.reset(last + 900 * step);
  assert(!clock.advance(last + 900 * step));
  puts("PASS: 3600 jittered ticks, 1800 draws, bounded catch-up, resume");
}
