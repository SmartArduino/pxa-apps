#pragma once
#include <cstddef>
#include <cstdint>

namespace harbour3d {
// A set bit is a proof that no visible ray from the camera cell reaches
// this group. Unknown space (including high cameras) never rejects anything.
template <int Edge, int Half, size_t Objects> struct Visibility {
    static constexpr int side = Half * 2, edge = Edge;
    static constexpr size_t objects = Objects;
    static constexpr size_t words = (Objects + 31) / 32;
    static_assert(Edge > 0 && Half > 0 && Objects > 0);
    float bottom, top;
    uint32_t mask[side * side][words];
    const uint32_t *reject(float x, float y, float z) const {
        constexpr int extent = Edge * Half;
        if (!(y >= bottom && y <= top && x >= -extent && x < extent &&
              z >= -extent && z < extent))
            return nullptr;
        int i = int(x + extent) / Edge, j = int(z + extent) / Edge;
        return i < side && j < side ? mask[j * side + i] : nullptr;
    }
};
} // namespace harbour3d
