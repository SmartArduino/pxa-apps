// SPDX-License-Identifier: CC0-1.0
#pragma once
#include <cstdint>

namespace starsoil {
// Anchor deadlines to the previous tick, independent of render time and
// scheduler jitter. Collapse missed ticks into one bounded simulation call.
struct FrameClock {
  static constexpr uint64_t period = 16667;
  uint64_t last = 0;
  uint32_t fraction = 500;
  void reset(uint64_t now) { last = now; fraction = 500; }
  uint32_t advance(uint64_t now) {
    if (now < last || now - last < period)
      return 0;
    const uint64_t delta = (now - last) / period * period;
    last += delta;
    const uint32_t us = uint32_t(delta > 100000 ? 100000 : delta) + fraction;
    fraction = us % 1000;
    return us / 1000;
  }
  uint64_t wait_us(uint64_t now) const {
    return now < last + period ? last + period - now : 0;
  }
};

// 30 Hz in thousandths of a frame. Round to the nearest millisecond so
// 16/17 ms input steps don't produce a short frame every ~1.7 seconds.
struct PaintClock {
  uint32_t phase = 15;
  bool due(uint32_t ms) {
    phase += ms * 30;
    if (phase < 1000) return false;
    phase %= 1000;
    return true;
  }
};
}
