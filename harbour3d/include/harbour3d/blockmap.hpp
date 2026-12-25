#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace harbour3d {
// A static XZ broad phase. Bake conservative membership into read-only words
// at compile time. The bounds callback is evaluated once per object per cell.
// No runtime allocation, and no dependence on the residency of a mesh page.
struct GridCell {
    float x, z, edge;
    constexpr bool box(float left, float front, float right, float back, float margin) const {
        return right + margin >= x && back + margin >= z &&
               left - margin <= x + edge && front - margin <= z + edge;
    }
    constexpr bool disc(float px, float pz, float reach) const {
        const float dx = px < x ? x - px : px > x + edge ? px - x - edge : 0;
        const float dz = pz < z ? z - pz : pz > z + edge ? pz - z - edge : 0;
        return dx * dx + dz * dz <= reach * reach;
    }
};

template <std::size_t Count, int Edge, int Half, auto Intersects>
class BlockMap {
    static_assert(Count > 0 && Edge > 0 && Half > 0);
    static constexpr int side = Half * 2, origin = Half * Edge;
    static constexpr int words = (Count + 31) / 32;
    using Bits = std::array<uint32_t, words>;
    using Row = std::array<Bits, side>;
    static constexpr Row bake(int row) {
        Row masks{};
        for (int col = 0; col < side; ++col) {
            GridCell cell{float(col * Edge - origin), float(row * Edge - origin), float(Edge)};
            for (std::size_t i = 0; i < Count; ++i)
                if (Intersects(cell, i))
                    masks[col][i / 32] |= uint32_t(1) << (i % 32);
        }
        return masks;
    }
    // Separate constant evaluations keep large maps within Clang's step limit.
    template <std::size_t R> static constexpr Row bakedRow = bake(R);
    template <std::size_t... R>
    static constexpr auto build(std::index_sequence<R...>) {
        return std::array<Row, side>{bakedRow<R>...};
    }
    static constexpr auto cells = build(std::make_index_sequence<side>{});

  public:
    static constexpr std::size_t bytes = sizeof(cells);
    // Descending stable IDs preserve the order of the renderer's ring buckets.
    class Cursor {
        const Bits *mask;
        const uint32_t *reject;
        int word = words;
        uint32_t pending = 0;
      public:
        Cursor(const Bits *row, const uint32_t *hidden) : mask(row), reject(hidden) {}
        int next() {
            while (!pending) {
                if (--word < 0)
                    return -1;
                pending = mask ? (*mask)[word] : ~uint32_t(0);
                if (reject)
                    pending &= ~reject[word];
                if constexpr (Count % 32)
                    if (!mask && word == words - 1)
                        pending >>= 32 - Count % 32;
            }
            const int bit = 31 - __builtin_clz(pending);
            pending ^= uint32_t(1) << bit;
            return word * 32 + bit;
        }
    };
    static Cursor query(float x, float z, bool exhaustive = false, const uint32_t *reject = nullptr) {
        if (!exhaustive && x >= -origin && z >= -origin && x < origin && z < origin) {
            const int ix = int(x + origin) / Edge, iz = int(z + origin) / Edge;
            // Addition just below the positive boundary can round up by one ulp.
            if (ix < side && iz < side)
                return Cursor(&cells[iz][ix], reject);
        }
        return Cursor(nullptr, nullptr);
    }
};
} // namespace harbour3d
