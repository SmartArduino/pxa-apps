#pragma once
#include <cstdint>

namespace harbour3d {
// Short presses belong to the event stream. A release changes held state,
// never the queued actions. Keep simultaneous bits in one entry so explicit
// chords (e.g. map + guide) are atomic.
struct PressQueue {
    static constexpr unsigned capacity = 8;
    uint32_t pending[capacity]{};
    unsigned first = 0, count = 0;
    void clear() { first = count = 0; }
    void push(uint32_t bits) {
        if (!bits) return;
        // Bound latency under overload. Prefer the most recent intent.
        if (count == capacity) pop();
        pending[(first+count++)%capacity] = bits;
    }
    uint32_t pop() {
        if (!count) return 0;
        uint32_t value = pending[first];
        first = (first+1)%capacity;
        --count;
        return value;
    }
    // Independent movement edges can share a gameplay tick with an action.
    // Never merge two taps, or commit a second menu selection in one frame.
    uint32_t take(uint32_t movement) {
        auto bits = pop();
        while (count && !(pending[first]&bits) &&
               (!(bits&~movement) || !(pending[first]&~movement)))
            bits |= pop();
        return bits;
    }
};
} // namespace harbour3d
