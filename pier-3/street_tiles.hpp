#pragma once
#include <bit>
#include "surface_sampling.hpp"
#include <pxa/game_upload.hpp>
#include <array>
#include <cstring>

namespace tide {
struct StreetRecord {
    uint32_t offset, checksum;
    uint16_t bytes;
};
#include "generated/street.inc"
static_assert(std::size(streetRecords) == 48);

// The 48 logical cells share one 4x4 physical texture. Half/quarter levels
// always have their own UV islands and never depend on a successful read.
class StreetTiles {
  public:
    static constexpr unsigned side = 192, edge = 48, pixels = edge * edge;
    static constexpr unsigned cacheBytes = pixels * std::size(streetRecords);
    bool expand(std::span<std::byte> memory) {
        if (memory.size() < cacheBytes || pending >= 0) return false;
        decoded = memory.data();
        resident = 0;
        return true;
    }
    static constexpr Material atlas = WHARF;
    static constexpr auto path = "assets/street.bin";
    static constexpr bool source(Material m) { return m == QUARTER || m == WHARF || m == FRONTAGE; }
    static constexpr int id(Material m, int u, int v) {
        constexpr int span = edge * 16;
        return (m == QUARTER ? 0 : m == WHARF ? 16 : 32) +
               std::clamp(v / span, 0, 3) * 4 + std::clamp(u / span, 0, 3);
    }
    struct Request {
        unsigned offset, renderer;
        std::span<std::byte> data;
    };
    struct {
        unsigned uploads = 0, evictions = 0, errors = 0, bytes = 0, hits = 0;
    } stats;
    unsigned revision = 0;
    bool enabled() const { return supported; }
    void reset(bool regionUpload) {
        supported = regionUpload;
        for (auto &cell : cells)
            cell = {};
        bindings.fill(-1);
        pending = -1;
        ++epoch;
        ++revision;
    }
    void beginFrame() { ++frame; }
    void touch(int index, bool near, unsigned area=1) {
        auto &cell=cells[index];
        if (cell.seen!=frame) cell.area=0;
        cell.seen=frame;
        cell.area=std::max(cell.area,area);
        if (near) cell.close=frame;
    }
    struct Demand {
        uint64_t seen=0, close=0;
        unsigned area[std::size(streetRecords)]{};
        void add(int key, bool near, unsigned size) {
            seen |= uint64_t(1)<<key;
            if (near) close |= uint64_t(1)<<key;
            area[key]=std::max(area[key],size);
        }
    };
    void replay(const Demand &d) {
        for (auto mask=d.seen;mask;mask&=mask-1) {
            int key=std::countr_zero(mask);
            touch(key,(d.close>>key)&1,d.area[key]);
        }
    }
    Sampling sample(Material m, int u, int v, Sampling original, unsigned area=1, Demand *d=nullptr) {
        if (!source(m))
            return original;
        const int key = id(m, u, v);
        if (d && original.shift<=1) d->add(key,!original.shift,area);
        if (original.shift) {
            if (original.shift == 1)
                touch(key, false, area); // Warm medium-distance faces before the next approach.
            return original;
        }
        touch(key, true, area);
        const int slot = cells[key].slot;
        if (slot < 0)
            return Sampling::select(m, 1, false);
        return {atlas, ((slot & 3) - (key & 3)) * int(edge),
                ((slot >> 2) - ((key >> 2) & 3)) * int(edge), 0, int(edge)};
    }
    bool waiting() const {
        if (!supported) return false;
        const int key = pending < 0 ? next() : pending;
        return key >= 0 && !cached(key) && (pending < 0 || received < streetRecords[key].bytes);
    }
    Request request() {
        if (!supported)
            return {};
        if (pending < 0) {
            const int key = next();
            if (key < 0 || cached(key)) return {};
            pending = key;
            received = 0;
        }
        if (pending < 0)
            return {};
        auto &r = streetRecords[pending];
        return {r.offset + received, epoch, {raw.data() + received, r.bytes - received}};
    }
    bool complete(const Request &job, unsigned n, unsigned total) {
        if (epoch != job.renderer || pending < 0)
            return true; // A resize replaced the destination while I/O was outstanding.
        auto &r = streetRecords[pending];
        if (!n || n > job.data.size() || total != streetFileBytes || job.offset != r.offset + received)
            return reject();
        received += n;
        stats.bytes += n;
        if (received != r.bytes)
            return true;
        uint32_t hash = 2166136261u;
        for (unsigned i = 0; i < received; ++i)
            hash = (hash ^ uint8_t(raw[i])) * 16777619u;
        if (hash != r.checksum)
            return reject();
        return true;
    }
    // Called only between draw lists. Decode into the renderer's existing
    // upload scratch. Do not change the binding until the Host accepts it.
    bool flush(pxa::game::Renderer &renderer, std::span<std::byte> scratch) {
        // A warm cell can be rebound after an eviction or a display change
        // without reading flash. Never steal an outstanding I/O destination.
        if (pending < 0 && supported && resident) {
            int key = next();
            if (key >= 0 && cached(key)) {
                pending = key;
                received = streetRecords[key].bytes;
            }
        }
        if (pending < 0 || received != streetRecords[pending].bytes)
            return true;
        int slot = victim(cells[pending].close + 2 >= frame);
        if (slot < 0 || cells[pending].seen + 4 < frame) {
            pending = -1;
            return true;
        }
        using Upload = pxa::game::Upload;
        if (scratch.size() < Upload::header_bytes + pixels)
            return reject();
        auto dst = scratch.subspan(Upload::header_bytes, pixels);
        bool hit = cached(pending);
        if (hit)
            std::memcpy(dst.data(), decoded + pending * pixels, pixels);
        else if (received == pixels)
            std::memcpy(dst.data(), raw.data(), pixels);
        else {
            unsigned tail = 15 + pixels / 2;
            for (unsigned i = 0; i < pixels; ++i) {
                unsigned code = (uint8_t(raw[15 + i / 2]) >> (4 * (i & 1))) & 15;
                if (code == 15 && tail >= received)
                    return reject();
                dst[i] = raw[code == 15 ? tail++ : code];
            }
            if (tail != received)
                return reject();
        }
        auto result = Upload(renderer, scratch).update_region({atlas}, (slot & 3) * edge,
                                                               (slot >> 2) * edge, edge, edge, dst);
        if (!result) {
            if (result.error() == pxa::Error::would_block)
                return true;
            return reject();
        }
        if (hit)
            ++stats.hits;
        else if (decoded) {
            std::memcpy(decoded + pending * pixels, dst.data(), pixels);
            resident |= uint64_t(1) << pending;
        }
        if (bindings[slot] >= 0) {
            cells[bindings[slot]].slot = -1;
            ++stats.evictions;
        }
        bindings[slot] = pending;
        cells[pending].slot = slot;
        pending = -1;
        ++stats.uploads;
        ++revision;
        return true;
    }

  private:
    std::byte *decoded = nullptr;
    uint64_t resident = 0;
    bool cached(unsigned key) const { return (resident >> key) & 1; }
    struct Cell {
        unsigned seen = 0, close = 0, retry = 0, area = 0;
        int slot = -1;
    };
    Cell cells[48]{};
    std::array<int, 16> bindings{};
    std::array<std::byte, pixels> raw{};
    unsigned epoch = 0, frame = 64, received = 0;
    int pending = -1;
    bool supported = false;

    int victim(bool near) const {
        int best = -1;
        unsigned oldest = frame;
        for (int i = 0; i < 16; ++i) {
            if (bindings[i] < 0)
                return i;
            auto &cell = cells[bindings[i]];
            // Never alternate between two visible close-ups. The less
            // important face can safely stay on its filtered half-size mip.
            if (cell.close + 3 >= frame || (!near && cell.seen + 12 >= frame))
                continue;
            if (best < 0 || cell.seen < oldest) {
                best = i;
                oldest = cell.seen;
            }
        }
        return best;
    }
    int next() const {
        int best = -1;
        for (int i = 0; i < 48; ++i) {
            auto &cell = cells[i];
            if (cell.slot >= 0 || cell.seen != frame || cell.retry > frame)
                continue;
            // Priority is the biggest clipped face on this page. A quick
            // look behind replaces stale requests without evicting a tile
            // that is still being sampled. Warm-up requests always come last.
            if (best<0 || (cell.close==frame && cells[best].close!=frame) ||
                ((cell.close==frame)==(cells[best].close==frame) && cell.area>cells[best].area))
                best=i;
        }
        return best>=0 && victim(cells[best].close==frame)>=0 ? best : -1;
    }
    bool reject() {
        cells[pending].retry = frame + 60;
        pending = -1;
        ++stats.errors;
        return false;
    }
};
inline StreetTiles streetTiles;
} // namespace tide
