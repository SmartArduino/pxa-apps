/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdint.h>
#include <string.h>

/* A wall-clocked mixer must not wait for the sink: time spent waiting would
 * itself generate another batch of frames. Keep the unsent packet for the
 * next call, sliding it forward only as newer source frames arrive. */
static inline unsigned port_pcm_keep_latest(int16_t *packet, unsigned capacity,
    unsigned channels, const int16_t *samples, unsigned frames) {
  if (!frames) return 0;
  unsigned keep = frames < capacity ? capacity - frames : 0;
  if (keep)
    memmove(packet, packet + frames * channels, keep * channels * sizeof(*packet));
  unsigned take = capacity - keep;
  memcpy(packet + keep * channels, samples + (frames - take) * channels,
         take * channels * sizeof(*packet));
  return frames;
}
