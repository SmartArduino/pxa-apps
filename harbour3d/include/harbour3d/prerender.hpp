#pragma once
#include "memory.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <pxa/game.hpp>
#include <array>
#include <cstring>
#include <span>
#include <type_traits>

namespace harbour3d {
// Object-space material data survives camera motion and atlas relocation.
// A stable face id selects the slot. The key describes only inputs used
// during preparation. Bypass the cache for animated UVs or local lights.
template<class Corner> class SurfaceCache {
public:
    using Corners = Corner[4];
private:
    struct Entry {
        uint32_t key = 0;
        Corners corners;
    };
    std::span<Entry> entries{};
public:
    bool bind(MemoryBudget &budget, size_t faces) {
        entries = budget.takeArray<Entry>(faces);
        return !entries.empty();
    }
    // Key zero is the live path. An uncacheable frame must never dirty the
    // saved corners. The next static frame can reuse the last result.
    template<class Prepare>
    const Corners &get(size_t id, uint32_t key, Corners &scratch, Prepare prepare) {
        if (!key || id >= entries.size()) {
            prepare(scratch);
            return scratch;
        }
        auto &e = entries[id];
        if (e.key != key) {
            prepare(e.corners);
            e.key = key;
        }
        return e.corners;
    }
};

struct SavedFace {
    std::array<pxa::game::Vertex, 4> vertices;
    uint16_t face;
    uint8_t material;
    bool affine, scanline;
    bool cutout = false;
    void draw(pxa::game::Frame &frame) const {
        frame.textured_quad({material}, vertices,
                            {.affine_uv = affine, .painter = scanline, .transparent_index0 = cutout,
                             .lit_palette = true});
    }
};

// A clipped polygon can produce several commands, and wall subdivision
// makes the cost unknown until projection. Stage a complete group before
// publishing any of it. Cache hits and fresh projections use the same path.
template <std::size_t Capacity> class FaceBatch {
    SavedFace faces[Capacity];
    std::size_t count = 0, limit = 0;
public:
    static constexpr std::size_t quadBytes = 56;
    void begin(std::size_t bytes) {
        count = 0;
        limit = std::min(Capacity, bytes / quadBytes);
    }
    void append(const SavedFace &face) {
        if (count < limit)
            faces[count] = face;
        ++count;
    }
    bool fits() const { return count <= limit; }
    std::size_t bytes() const { return count * quadBytes; }
    bool publish(auto &&emit) const {
        if (!fits()) return false;
        for (std::size_t i = 0; i < count; ++i) emit(faces[i]);
        return true;
    }
};

// Each adaptive split observes a threshold on the command buffer. Reuse the
// result only while the new starting offset would make all the same decisions.
struct BudgetRange {
    std::size_t low = 0, high = SIZE_MAX;
    bool accepts(std::size_t start) const { return low <= start && start <= high; }
    bool fits(std::size_t start, std::size_t cost, std::size_t limit) {
        if (cost > limit) return false;
        if (start <= limit-cost) { high=std::min(high,limit-cost); return true; }
        low=std::max(low,limit-cost+1);
        return false;
    }
};

// Repeated-view display lists, including empty groups. Metadata remembers
// any texture requests the live pass would have made. Buffers are borrowed.
template<class Dependencies> class GroupCache {
public:
    struct Entry {
        std::span<const SavedFace> faces{};
        Dependencies demand{};
        BudgetRange range{};
        unsigned epoch = 0;
    };
private:
    std::span<Entry> slots{};
    std::span<SavedFace> storage{};
    std::size_t used = 0;
    unsigned epoch = 1;
public:
    bool bind(MemoryBudget &arena, std::size_t groups, std::size_t capacity) {
        auto trial=arena;
        auto index=trial.takeArray<Entry>(groups);
        if (index.empty()) return false;
        auto data=trial.takeArray<SavedFace>(capacity);
        if (data.empty()) return false;
        arena=trial;
        slots=index;
        storage=data;
        used=0;
        return true;
    }
    bool enabled() const { return !slots.empty(); }
    void clear() {
        used=0;
        if (++epoch == 0) {
            for (auto &entry:slots) entry.epoch=0;
            epoch=1;
        }
    }
    const Entry *find(std::size_t id, std::size_t start) const {
        if (id>=slots.size()) return nullptr;
        const auto &entry=slots[id];
        return entry.epoch==epoch && entry.range.accepts(start) ? &entry : nullptr;
    }
    template<std::size_t N>
    bool store(std::size_t id, const FaceBatch<N> &batch, const Dependencies &requests,
               BudgetRange range={}) {
        if (id>=slots.size() || slots[id].epoch==epoch || !batch.fits() ||
            batch.bytes()/batch.quadBytes > storage.size()-used) return false;
        auto start=used;
        batch.publish([&](const SavedFace &face){ storage[used++]=face; });
        slots[id]={storage.subspan(start,used-start),requests,range,epoch};
        return true;
    }
};

// Cache complete projected faces, including clipping fans and wall splits.
// The index occupies one word per hash bucket. Never publish the prefix of
// a face when a fan runs past the end of the fixed storage.
class FaceCache {
    static constexpr unsigned indexBits = 9, capacity = 1u << indexBits;
    static constexpr unsigned maxRun = 1u << (16-indexBits);
    SavedFace saved[capacity];
    uint16_t slot[2048]{};
    unsigned used = 0, pending = 0;
public:
    void clear() { used = pending = 0; }
    bool full() const { return used == capacity; }
    void append(SavedFace piece) {
        if (used + pending < capacity && pending < maxRun) {
            // Slots survive clear(). Only run heads may match a lookup.
            piece.face = 0xffff;
            saved[used + pending] = piece;
        }
        ++pending;
    }
    void commit(uint16_t id) {
        if (pending && pending <= maxRun && used + pending <= capacity) {
            saved[used].face = id;
            slot[id % std::size(slot)] = uint16_t(used | ((pending-1) << indexBits));
            used += pending;
        }
        pending = 0;
    }
    std::span<const SavedFace> find(uint16_t id) const {
        unsigned entry = slot[id % std::size(slot)], start = entry & (capacity-1);
        unsigned count = 1 + (entry >> indexBits);
        if (id == 0xffff || start + count > used || saved[start].face != id) return {};
        return {saved + start, count};
    }
};

// Cached geometry only. Keep a list after a repeated view, invalidate on
// pose, asset or light changes, and never replay a partial recording.
template <class Asset, class State, class Pose> class DisplayList {
    static_assert(std::is_trivially_copyable_v<Pose>);
    const Asset *asset = nullptr;
    State key{};
    Pose pose{};
    std::span<SavedFace> storage{};
    size_t used = 0;
    bool ready = false, capturing = false;

  public:
    using Key = State;
    void invalidate() {
        asset = nullptr;
        ready = capturing = false;
        used = 0;
    }
    bool begin(const Asset *id, const State &view, const Pose &rig, std::span<SavedFace> faces) {
        if (!id || asset != id || key != view || std::memcmp(&pose, &rig, sizeof(Pose)) ||
            storage.data() != faces.data() || storage.size() != faces.size()) {
            invalidate();
            asset = id;
            key = view;
            pose = rig;
            storage = faces;
            return false;
        }
        if (ready)
            return false;
        used = 0;
        capturing = true;
        return true;
    }
    bool append(SavedFace face) {
        if (!capturing || used == storage.size()) {
            invalidate();
            return false;
        }
        storage[used++] = face;
        return true;
    }
    void finish() {
        ready = capturing;
        capturing = false;
    }
    bool valid() const { return ready; }
    bool replay(pxa::game::Frame &f) const {
        if (!ready)
            return false;
        for (const auto &q : storage.first(used))
            q.draw(f);
        return true;
    }
};


// One independent recording per instance. Keep the index and all faces in
// the same optional arena. A failed bind never consumes the fallback budget.
template <class List, size_t FacesPerInstance>
class InstanceLists {
    struct Entry {
        List list{};
        SavedFace faces[FacesPerInstance];
    };
    std::span<Entry> entries{};
public:
    bool bind(MemoryBudget &budget, size_t count) {
        entries=budget.takeArray<Entry>(count);
        return !entries.empty();
    }
    List *begin(size_t id, const auto *asset, const auto &key, const auto &pose, List *&record) {
        record=nullptr;
        if (id>=entries.size()) return nullptr;
        auto &e=entries[id];
        if (e.list.begin(asset,key,pose,e.faces)) record=&e.list;
        return e.list.valid() ? &e.list : nullptr;
    }
};
} // namespace harbour3d
