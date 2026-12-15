#pragma once
#include <algorithm>
#include <cstdint>

namespace coast_music {
#include "kart_music.inc"
// IMA WAV restarts each block with its predictor and step index. The fact
// chunk gives the original loop length, excluding padding in the last block.
constexpr int steps[] = {
    7,    8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,   28,
    31,   34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,  118,
    130,  143,   157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,  494,
    544,  598,   658,   724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878, 2066,
    2272, 2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845, 8630,
    9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
constexpr int adjustments[] = {-1, -1, -1, -1, 2, 4, 6, 8};
struct DeltaTable {
    int values[89][8]{};
    constexpr DeltaTable() {
        for (int i = 0; i < 89; ++i) {
            const int step = steps[i];
            for (int m = 0; m < 8; ++m) {
                // Each IMA magnitude bit contributes an individually rounded term.
                values[i][m] = (step >> 3) + ((m & 1) ? step >> 2 : 0)
                             + ((m & 2) ? step >> 1 : 0) + ((m & 4) ? step : 0);
            }
        }
    }
};
constexpr DeltaTable deltas;
struct Cursor {
    int frame = 0, in_block = 0, predictor = 0, index = 0, offset = 0;
    void render(int16_t *dst, int count) {
        for (int i = 0; i < count; ++i) {
            if (!in_block) {
                const uint8_t *header = music_data + offset;
                predictor = int16_t(header[0] | (uint16_t(header[1]) << 8));
                index = header[2];
            } else {
                const int pos = in_block - 1;
                const unsigned byte = music_data[offset + 4 + pos / 2];
                const unsigned code = (pos & 1) ? byte >> 4 : byte & 15;
                const int mag = code & 7, delta = deltas.values[index][mag];
                predictor = std::clamp(predictor + (code & 8 ? -delta : delta), -32768, 32767);
                index = std::clamp(index + adjustments[mag], 0, 88);
            }
            dst[i] = int16_t(predictor / 4); // Music bed under full-level effects.
            if (++in_block == music_block_frames) {
                in_block = 0;
                offset += music_block_bytes;
            }
            if (++frame == music_frames)
                *this = {};
        }
    }
};
} // namespace coast_music
