#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace harbour3d {
// Half-open spans into the original buffers. A skinned model keeps its UV,
// normal and weight indices at every distance.
struct MeshRun {
    uint16_t first, end;
};

// Measure the work requested by the visible scene before model reduction.
// The cheaper representation must not cause its own immediate promotion.
struct SceneLoad {
    bool dense = false;
    constexpr bool update(unsigned requested, unsigned enter, unsigned leave) {
        dense = requested >= (dense ? leave : enter);
        return dense;
    }
};
// Keep one byte per model instance. Distances and the hysteresis half-width
// use the same units. Sorted thresholds may change with the projection.
struct MeshLod {
    std::uint8_t level = 0;

    template <std::size_t N>
    constexpr unsigned choose(float distance, const std::array<float, N>& thresholds, float band) {
        static_assert(N > 0 && N <= 255);
        if (level > N)
            level = N;
        while (level < N && distance > thresholds[level] + band)
            ++level;
        while (level && distance <= thresholds[level - 1] - band)
            --level;
        return level;
    }

    constexpr bool far(float distance, float threshold, float band) {
        return choose(distance, std::array{threshold}, band) != 0;
    }
};
} // namespace harbour3d
