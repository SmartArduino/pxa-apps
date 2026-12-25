#pragma once
#include <cstddef>
#include <cstdlib>
#include <span>
#include <cstdint>
#include <new>
#include <type_traits>

namespace harbour3d {
// Total linear memory, including static data, stack and the existing heap.
// The returned pages form a module-lifetime arena. Grow once, after the
// renderer has acquired its separate host buffers, never in a draw loop.
struct MemoryBudget {
    static constexpr unsigned page = 65536, MiB = 16 * page;
    static constexpr unsigned tiers[] = {10*MiB, 8*MiB, 6*MiB, 5*MiB, 4*MiB, 52*page};
    unsigned initial = 0, committed = 0;
    std::span<std::byte> storage{};
    template<class Grow>
    static MemoryBudget select(unsigned current, Grow grow) {
        for (auto target : tiers) {
            if (target <= current) break;
            if (auto *base = grow((target - current) / page))
                return {current, target, {base, target - current}};
        }
        return {current, current, {}};
    }
    std::span<std::byte> take(unsigned bytes) {
        if (bytes > storage.size()) return {};
        auto block = storage.first(bytes);
        storage = storage.subspan(bytes);
        return block;
    }
    // A failed request must leave both padding and payload available to the next cache.
    template<class T> std::span<T> takeArray(std::size_t count) {
        static_assert(std::is_nothrow_default_constructible_v<T> && std::is_trivially_destructible_v<T>);
        auto padding = (-reinterpret_cast<std::uintptr_t>(storage.data())) & (alignof(T)-1);
        if (!count || padding > storage.size() || count > (storage.size()-padding)/sizeof(T))
            return {};
        auto *data = ::new (static_cast<void *>(storage.data()+padding)) T[count];
        storage = storage.subspan(padding+sizeof(T)*count);
        return {data,count};
    }
#ifdef __wasm__
    static MemoryBudget acquire() {
        // wasi-libc sbrk advances in 64 KiB pages. Keep a real free chunk
        // for later tasks/decoders before claiming the tail for caches.
        auto *guard = static_cast<unsigned char *>(std::malloc(512*1024));
        if (!guard) {
            unsigned current = __builtin_wasm_memory_size(0) * page;
            return {current, current, {}};
        }
        static_cast<volatile unsigned char *>(guard)[0] = 0;
        auto result = select(__builtin_wasm_memory_size(0) * page, [](unsigned pages) -> std::byte * {
            auto first = __builtin_wasm_memory_grow(0, pages);
            return first == std::size_t(-1) ? nullptr : reinterpret_cast<std::byte *>(first * page);
        });
        std::free(guard);
        return result;
    }
#endif
};
} // namespace harbour3d
