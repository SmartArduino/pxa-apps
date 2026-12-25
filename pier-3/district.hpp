#pragma once
#include "materials.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>

namespace tide {
struct DistrictPoint {
    int16_t x, y, z;
};
struct DistrictFace {
    uint16_t vertex[4], surface;
};
struct DistrictSurface {
    int16_t uv[8];
    int8_t normal[3];
    uint8_t day[4], night[4];
    Material material;
    uint8_t flags;
};
struct DistrictVariant {
    uint16_t base;
    uint8_t day[4], night[4];
};
static_assert(sizeof(DistrictVariant) == 10);
struct DistrictBounds {
    int16_t x0, y0, z0, x1, y1, z1;
};
struct DistrictGroup {
    int16_t x, z;
    uint16_t radius, first, count; // Stable face range across page eviction.
    uint8_t range, lighting, stages, lod;
    uint16_t localFirst;
    uint8_t page; // Zero is always resident.
    Material leading;
};
struct DistrictLod {
    int16_t x0, z0, x1, z1, y0, y1;
    Material material;
};
struct DistrictPage {
    uint32_t offset, checksum;
    uint16_t firstPoint, points, surfaces, faces, variants;
    constexpr unsigned prefix() const { return points * 6u + surfaces * 30u + variants * 10u; }
    constexpr unsigned bytes() const { return prefix() + faces * 10u; }
    unsigned stored() const { return prefix() + faces * (points <= 256 ? 6u : 10u); }
};
static_assert(std::endian::native == std::endian::little && sizeof(DistrictPoint) == 6 &&
              sizeof(DistrictFace) == 10 && sizeof(DistrictSurface) == 30);
#include "generated/district.inc"
static_assert(std::size(districtBounds) == std::size(districtGroups));

struct DistrictMesh {
    const DistrictPoint *points;
    const DistrictFace *faces;
    const DistrictSurface *extra;
    uint16_t firstPoint;
    const DistrictVariant *variants = nullptr;
    unsigned variantStart = std::size(districtSurfaces);
    const DistrictVariant *lightOverride(unsigned id) const {
        return id >= variantStart ? variants + (id - variantStart) : nullptr;
    }
    const DistrictSurface &surface(unsigned id) const {
        if (auto v = lightOverride(id))
            id = v->base;
        constexpr unsigned common = std::size(districtSurfaces);
        return id < common ? districtSurfaces[id] : extra[id - common];
    }
};

// One owner, one outstanding asset request. The event loop never moves
// a live read destination. Only completed, verified pages enter the draw list.
class DistrictStream {
  public:
    static constexpr unsigned capacity = 96 * 1024;
    static constexpr unsigned allPages = [] {
        unsigned size = 0;
        for (auto &d : districtPages) size += d.bytes();
        return size;
    }();
    bool expand(std::span<std::byte> memory) {
        if (planned || pending || end || memory.size() < allPages ||
            reinterpret_cast<uintptr_t>(memory.data()) % alignof(DistrictFace)) return false;
        extended = memory.data();
        return true;
    }
    unsigned budget() const { return extended ? allPages : capacity; }
    static constexpr unsigned pageCount = std::size(districtPages);
    static constexpr auto path = "assets/district.bin";
    struct Read {
        unsigned offset;
        std::span<std::byte> data;
    };
    struct Stats {
        unsigned loads = 0, evictions = 0, errors = 0, reads = 0, bytes = 0, highWater = 0;
    } stats;
    unsigned revision = 0;
    bool ready(unsigned page) const { return !page || slots[page].live; }
    unsigned used() const { return end; }
    bool waiting() const { return pending || candidate; }
    DistrictMesh mesh(const DistrictGroup &group) const {
        if (!group.page)
            return {districtPoints, districtFaces + group.localFirst, nullptr, 0};
        const auto &d = districtPages[group.page - 1];
        auto *base = (extended ? extended : pool) + slots[group.page].at;
        auto *extra = reinterpret_cast<const DistrictSurface *>(base + d.points * 6);
        return {reinterpret_cast<const DistrictPoint *>(base),
                reinterpret_cast<const DistrictFace *>(base + d.prefix()) + group.localFirst,
                extra, d.firstPoint, reinterpret_cast<const DistrictVariant *>(extra + d.surfaces),
                unsigned(std::size(districtSurfaces)) + d.surfaces};
    }

    // A full circle around the camera covers sudden turns. Velocity and
    // the next shot are extra hints, never allowed to evict visible detail.
    void plan(float x, float z, float aheadX, float aheadZ) {
        auto square = [](float v) { return v * v; };
        if (retry && !--retry) {
            for (auto &s : slots)
                s.failed = false;
            select();
        }
        if (planned && square(x - lastX) + square(z - lastZ) < .5625f &&
            square(aheadX - lastAheadX) + square(aheadZ - lastAheadZ) < 4.f)
            return;
        planned = true;
        lastX = x;
        lastZ = z;
        lastAheadX = aheadX;
        lastAheadZ = aheadZ;
        // A fully expanded pool never evicts a resident page. Exclude
        // those groups from the distance and priority pass on a moving camera.
        if (extended && count==pageCount) return;
        for (auto &s : slots)
            s.rank = cold;
        for (auto &g : districtGroups) {
            if (!g.page || (extended && ready(g.page)))
                continue;
            const float gx = .005f * g.x, gz = .005f * g.z, r = .005f * g.radius;
            const float reach = r + detailRange(g);
            const float d = square(x - gx) + square(z - gz);
            auto &s = slots[g.page];
            if (d <= square(reach + 8)) {
                // A camera cut can move from a street straight into a hold.
                // Service structural geometry under the lens before props.
                // From the pavement the lens can be outside a room's floor
                // radius. Its portal and projecting sign are on separate
                // pages. Make both structural before revealing the new shot.
                const bool entrance = (g.lighting >> 4) ||
                    (g.leading == PANEL && g.count <= 2 && g.range <= 38);
                if ((districtSupport(unsigned(&g - districtGroups)) && d <= square(r + 2.f)) ||
                    (entrance && d <= square(r + 12.f)))
                    s.rank = 0;
                else {
                    unsigned tier = d <= square(reach + 1) ? 1 : 10000;
                    s.rank = std::min<unsigned>(s.rank, tier + unsigned(std::min(9998.f, d)));
                }
            } else {
                const float next = square(aheadX - gx) + square(aheadZ - gz);
                if (next <= square(reach + 2))
                    s.rank = std::min<unsigned>(s.rank, 20000 + unsigned(std::min(9999.f, next)));
                else if (ready(g.page) && d <= square(reach + 14))
                    s.rank = std::min<unsigned>(s.rank, 30000);
            }
        }
        select();
    }
    static constexpr int detailRange(const DistrictGroup &g) {
        return g.lod ? 32 : g.range == 29 ? 21 : g.range == 91 ? 70 : g.range;
    }
    // The caller can finish the initial view before presenting the first
    // frame. Speculative work continues in small batches during play.
    bool awaitingSupport() const {
        if (!pending) return candidate && !slots[candidate].rank;
        if (!slots[pending].rank) return true;
        // A cut may supersede a speculative read already in flight.
        return candidate && !slots[candidate].rank;
    }
    bool urgent() const { return pending || (candidate && slots[candidate].rank < 10000); }
    Read request() {
        if (!pending) {
            if (!candidate || !reserve(candidate)) {
                candidate = 0;
                return {};
            }
            pending = candidate;
            candidate = 0;
            received = 0;
            hash = 2166136261u;
        }
        const auto &d = districtPages[pending - 1];
        return {d.offset + received, {storage() + end + received, std::min(4064u, d.stored() - received)}};
    }
    // A short read is valid. Never advance past the bytes actually returned.
    bool complete(unsigned n, unsigned total) {
        if (!pending)
            return false;
        const auto &d = districtPages[pending - 1];
        if (!n || total != districtFileBytes || n > std::min(4064u, d.stored() - received))
            return reject();
        ++stats.reads;
        stats.bytes += n;
        auto *base = storage() + end;
        for (unsigned i = 0; i < n; ++i)
            hash = (hash ^ uint8_t(base[received + i])) * 16777619u;
        received += n;
        if (slots[pending].rank >= 30000) {
            // A cut or teleport made this request obsolete while it was in flight.
            pending = 0;
            select();
            return true;
        }
        if (received != d.stored())
            return true;
        if (hash != d.checksum)
            return reject();
        auto *records = base + d.prefix();
        const auto *light = reinterpret_cast<const DistrictVariant *>(records - d.variants * 10);
        for (unsigned i = 0; i < d.variants; ++i)
            if (light[i].base >= std::size(districtSurfaces) + d.surfaces)
                return reject();
        if (d.points <= 256) {
            // Expand back-to-front, so the unread packed records survive.
            for (int i = d.faces - 1; i >= 0; --i) {
                auto *p = records + i * 6;
                DistrictFace face{{uint8_t(p[0]), uint8_t(p[1]), uint8_t(p[2]), uint8_t(p[3])}, 0};
                std::memcpy(&face.surface, p + 4, 2);
                std::memcpy(records + i * sizeof(face), &face, sizeof(face));
            }
        }
        slots[pending].at = end;
        slots[pending].live = true;
        order[count++] = pending;
        end += d.bytes();
        ++stats.loads;
        ++revision;
        pending = 0;
        select();
        return true;
    }

  private:
    static constexpr uint16_t cold = 65535;
    struct Slot {
        uint32_t at = 0;
        uint16_t rank = 0;
        bool live = false, failed = false;
    };
    alignas(4) std::byte pool[capacity]{};
    std::byte *extended = nullptr;
    std::byte *storage() { return extended ? extended : pool; }
    Slot slots[pageCount + 1]{};
    uint8_t order[pageCount]{};
    unsigned count = 0, end = 0, pending = 0, received = 0, hash = 0, candidate = 0;
    unsigned retry = 0;
    bool planned = false;
    float lastX = 0, lastZ = 0, lastAheadX = 0, lastAheadZ = 0;

    void select() {
        candidate = 0;
        unsigned rank = 30000;
        for (unsigned i = 1; i <= pageCount; ++i)
            if (slots[i].rank < rank && !ready(i) && !slots[i].failed && i != pending) {
                candidate = i;
                rank = slots[i].rank;
            }
    }
    bool reject() {
        ++stats.errors;
        slots[pending].failed = true;
        pending = 0;
        retry = 30;
        select();
        return false;
    }
    bool reserve(unsigned page) {
        const auto required = districtPages[page - 1].bytes();
        if (end + required > budget()) {
            // Retain the 6 m exit band when possible. Only compact under
            // pressure, never for every boundary crossing.
            unsigned available = budget() - end;
            const auto threshold = std::max<unsigned>(10000, slots[page].rank + 1u);
            for (unsigned j = 0; j < count; ++j)
                if (slots[order[j]].rank >= threshold)
                    available += districtPages[order[j] - 1].bytes();
            if (available < required)
                return false;
            unsigned dst = 0, kept = 0;
            for (unsigned j = 0; j < count; ++j) {
                auto id = order[j];
                auto &s = slots[id];
                unsigned bytes = districtPages[id - 1].bytes();
                if (s.rank == cold || (s.rank >= threshold && end + required > budget())) {
                    s.live = false;
                    end -= bytes;
                    ++stats.evictions;
                } else {
                    if (s.at != dst)
                        std::memmove(storage() + dst, storage() + s.at, bytes);
                    s.at = dst;
                    dst += bytes;
                    order[kept++] = id;
                }
            }
            count = kept;
            ++revision;
        }
        stats.highWater = std::max(stats.highWater, end + required);
        return true;
    }
};

inline DistrictStream district;
} // namespace tide
