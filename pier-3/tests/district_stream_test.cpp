#include "district_reader.hpp"
#include "../district_visibility.hpp"
#include "../simulation.hpp"

using namespace tide;

namespace {
void validate(const DistrictStream &stream, const DistrictGroup &g) {
    assert(stream.ready(g.page));
    auto mesh = stream.mesh(g);
    auto &entry = districtPages[g.page ? g.page - 1 : 0];
    assert(g.localFirst + g.count <= (g.page ? entry.faces : std::size(districtFaces)));
    for (unsigned i = 0; i < g.count; ++i) {
        const auto &face = mesh.faces[i];
        const auto &b = districtBounds[&g - districtGroups];
        for (auto point : face.vertex) {
            assert(point < (g.page ? entry.points : std::size(districtPoints)));
            const auto &p = mesh.points[point];
            assert(p.x >= b.x0 && p.x <= b.x1 && p.y >= b.y0 && p.y <= b.y1 &&
                   p.z >= b.z0 && p.z <= b.z1);
        }
        assert(face.surface < std::size(districtSurfaces) + (g.page ? entry.surfaces + entry.variants : 0));
        if (auto v = mesh.lightOverride(face.surface)) {
            assert(g.page && v->base < mesh.variantStart);
            for (int k = 0; k < 4; ++k)
                assert((v->day[k] & 63) && (v->night[k] & 63));
        }
        auto &surface = mesh.surface(face.surface);
        assert(surface.material < COUNT);
        // Whole-period UV jumps are invisible at the corners but turn
        // into severe stretching inside a reassembled street rectangle.
        if (g.range == 145 && g.x == -2500 && std::abs(g.z - 2500) <= 5000 &&
            (surface.material == ROAD || surface.material == ASPHALT ||
             surface.material == SIDEWALK || surface.material == TAPE)) {
            float q = (surface.material == SIDEWALK ? .5f : .32f) * 256 / 200;
            const auto &a = mesh.points[face.vertex[0]];
            for (int k = 1; k < 4; ++k) {
                const auto &p = mesh.points[face.vertex[k]];
                assert(std::abs(surface.uv[2*k] - surface.uv[0] - (p.x-a.x)*q) <= 1.01f);
                assert(std::abs(surface.uv[2*k+1] - surface.uv[1] + (p.z-a.z)*q) <= 1.01f);
            }
        }
        if (surface.flags & 128) {
            assert(surface.material == QUARTER || surface.material == FRONTAGE);
            bool floor = surface.uv[0] < ShopIsland::start*16;
            int base = surface.uv[0]/(24*16);
            if (floor)
                assert((g.lighting >> 4) && surface.normal[1] == 127);
            else
                assert(base >= 7 && base < (surface.material == QUARTER ? 12 : 11));
            for (int k=0; k<4; ++k) {
                int u=surface.uv[k*2], v=surface.uv[k*2+1];
                if (floor) {
                    assert(u >= 0 && u <= 160*16 && v >= 0 && v <= 200*16);
                } else {
                    assert(u >= (24*base+1)*16 && u <= (24*base+23)*16);
                    assert(v >= 16 && v <= 23*16);
                }
            }
        }
        // The tram windows are actual walls. Removing any one of them
        // as a distant detail would expose the street on the other side.
        if (g.leading == MOTOR)
            assert(!(surface.flags & (16 | 64)));
        if (!i)
            assert(g.leading == surface.material);
    }
}
unsigned missing(const DistrictStream &stream, float x, float z) {
    unsigned count = 0;
    for (auto &g : districtGroups) {
        float dx = x - g.x * .005f, dz = z - g.z * .005f;
        float radius = DistrictStream::detailRange(g) + g.radius * .005f;
        if (g.page && dx * dx + dz * dz <= radius * radius && !stream.ready(g.page))
            ++count;
    }
    return count;
}
void checkBlockMaps() {
    // Use the original unrestricted distance/collision tests as oracles.
    // Samples include both sides of boundaries, the south hill and the harbour.
    unsigned visits = 0, total = 0;
    for (int row = -18; row <= 16; ++row)
        for (int col = -20; col <= 20; ++col)
            for (float epsilon : {-.001f, 0.f, .001f}) {
                Vec p{col*8.f+epsilon, row*8.f-epsilon};
                auto groups = DistrictGrid::query(p.x,p.z);
                int id = groups.next();
                for (int j = int(std::size(districtGroups))-1; j >= 0; --j) {
                    auto &g = districtGroups[j];
                    float dx = p.x - g.x*.005f, dz = p.z - g.z*.005f;
                    float reach = groupRange(g) + g.radius*.005f;
                    ++total;
                    if (id == j) {
                        id = groups.next();
                        ++visits;
                    } else
                        assert(dx*dx + dz*dz > reach*reach);
                }
                assert(id == -1);
                auto grid = detail::StreetGrid::query(p.x,p.z);
                id = grid.next();
                auto check = [&](int i, const auto &bounds) {
                    if (id == i)
                        id = grid.next();
                    else
                        assert(!detail::hitsRect(p, detail::carRadius*detail::carRadius, bounds));
                };
                for (int i = int(std::size(detail::streetFixtures))-1; i >= 0; --i)
                    check(i + std::size(blocks), detail::streetFixtures[i]);
                for (int i = int(std::size(blocks))-1; i >= 0; --i)
                    check(i, blocks[i]);
                assert(id == -1);
            }
    assert(visits < total);
    printf("Blockmap %u / %u candidates, %zu + %zu bytes, no false rejection\n",
           visits, total, DistrictGrid::bytes, detail::StreetGrid::bytes);
}
void checkVisibility() {
    unsigned before=0, after=0;
    for (int row=0; row<streetVisibility.side; ++row)
        for (int col=0; col<streetVisibility.side; ++col) {
            const float edge=streetVisibility.edge;
            const float x=(col-streetVisibility.side/2)*edge, z=(row-streetVisibility.side/2)*edge;
            auto cell=streetVisibility.reject(x,1,z);
            assert(cell == streetVisibility.mask[row*streetVisibility.side+col]);
            auto all=DistrictGrid::query(x,z);
            auto vis=DistrictGrid::query(x,z,false,cell);
            int id=vis.next();
            for (int j; (j=all.next())>=0;) {
                ++before;
                if (id==j) {
                    ++after;
                    id=vis.next();
                    continue;
                }
                auto &g=districtGroups[j];
                assert(cell[j/32] & (1u << (j%32)));
                // Water, support, and switched geometry have no wall-based exclusions.
                if (districtSupport(j) || g.lod==255 || g.range==150 || g.stages!=7 || g.lighting!=3)
                    assert((!harbour3d::GridCell{x,z,edge}.disc(g.x*.005f,g.z*.005f,
                                                              groupRange(g)+g.radius*.005f)));
            }
            assert(id==-1);
        }
    assert(after < before);
    printf("PVS: %u of %u blockmap candidates retained in %d cells\n",after,before,
           streetVisibility.side*streetVisibility.side);
}
void checkFrustum() {
    // Independent reference: clip every AABB corner in floating-point view
    // space. Rejecting a box is legal only if all eight corners fail one
    // common plane, including when the camera is inside a long building.
    unsigned rejected = 0, visible = 0, contained = 0;
    for (int i = 0; i < 160; ++i) {
        float yaw = i * .4351f, pitch = .78f * std::sin(i * .328f);
        float s = std::sin(yaw), c = std::cos(yaw), sp = std::sin(pitch), cp = std::cos(pitch);
        float x = 112 * std::sin(i * .351f), z = 96 * std::cos(i * .211f), y = (i % 23) - .5f;
        float u = (i % 3 == 0 ? .39f : i % 3 == 1 ? .78f : 1.18f), v = .58f;
        DistrictFrustum lens(x, y, z, s, c, sp, cp, u, v, .16f);
        for (const auto &b : districtBounds) {
            const bool retained = lens.visible(b,114);
            const bool inside = lens.contains(b,155.f-.16f);
            if (retained) {
                ++visible;
                if (!inside) continue;
            }
            int outside = 63;
            for (int j = 0; j < 8; ++j) {
                float dx = (j & 1 ? b.x1 : b.x0) * .005f - x;
                float dy = (j & 2 ? b.y1 : b.y0) * .005f - y;
                float dz = (j & 4 ? b.z1 : b.z0) * .005f - z;
                float side = dx*c - dz*s, along = dx*s + dz*c;
                float down = -dy*cp - along*sp, depth = along*cp - dy*sp;
                if (inside) {
                    assert(depth>=.16f && depth<=155.f && std::abs(side)<=u*depth &&
                           std::abs(down)<=v*depth);
                }
                outside &= (depth < .16f) | ((depth > 114) << 1) | ((side < -u*depth) << 2) |
                           ((side > u*depth) << 3) | ((down < -v*depth) << 4) | ((down > v*depth) << 5);
            }
            if (inside) ++contained;
            if (!retained) {
                assert(outside);
                ++rejected;
            }
        }
    }
    assert(rejected > visible && visible > 1000 && contained > 0);
    printf("Frustum %u rejected, %u retained, %u inside projection bounds\n",
           rejected, visible, contained);
}
void sweep(bool expanded) {
    DistrictStream stream;
    alignas(4) static std::byte storage[DistrictStream::allPages];
    if (expanded) {
        assert(!stream.expand(std::span(storage).subspan(1)));
        assert(stream.expand(storage));
    }
    unsigned faces = 0;
    for (auto &group : districtGroups) {
        assert(group.first == faces);
        auto i=&group-districtGroups;
        unsigned first=(faces+7)&~7u;
        for (auto j=pavementStarts[i];j<pavementStarts[i+1];++j,first+=8) {
            assert(group.range==145 && !group.page && first+8<=faces+group.count);
            auto box=pavementClusters[j];
            for (auto k=first;k<first+8;++k)
                for (auto v : districtFaces[group.localFirst+k-faces].vertex) {
                    auto p=districtPoints[v];
                    assert(p.x>=box.x0 && p.x<=box.x1 && p.y>=box.y0 && p.y<=box.y1 &&
                           p.z>=box.z0 && p.z<=box.z1);
                }
        }
        faces += group.count;
        float x = group.x * .005f, z = group.z * .005f;
        stream.plan(x, z, x, z);
        districtTest::drain(stream);
        assert(!missing(stream, x, z));
        validate(stream, group);
    }
    assert(faces == districtFaceCount);
    assert(!stream.expand(storage) && !stream.stats.errors);
    if (expanded)
        assert(!stream.stats.evictions && stream.stats.loads == DistrictStream::pageCount &&
               stream.stats.bytes == districtFileBytes && stream.used() == stream.budget());
    else
        assert(stream.stats.evictions);
    assert(stream.stats.highWater <= stream.budget());
    printf("All %u faces, %u loads, %u evictions, peak %u / %u bytes\n", faces, stream.stats.loads,
           stream.stats.evictions, stream.stats.highWater, stream.budget());
}
void offshore() {
    DistrictStream cold;
    cold.plan(19,106,19,106);
    assert(cold.awaitingSupport());
    districtTest::drain(cold);
    assert(!cold.awaitingSupport());
    DistrictStream stream;
    stream.plan(-16, 12, -16, 12);
    districtTest::drain(stream);
    int count = 0;
    for (const auto &g : districtGroups)
        if (g.z > 20000 && g.x > 2600 && g.x < 4900 && g.range <= 31) {
            ++count;
            assert(g.page && !stream.ready(g.page));
        }
    assert(count >= 3);
    stream.plan(6, 86, 6.6f, 102.5f);
    districtTest::drain(stream);
    for (const auto &g : districtGroups)
        if (g.z > 20000 && g.x > 2600 && g.x < 4900 && g.range <= 31)
            validate(stream,g);
}
void failures() {
    DistrictStream stream;
    stream.plan(-20, 17, -20, 17);
    auto job = stream.request();
    assert(job.data.size());
    assert(!stream.complete(0, districtFileBytes));
    assert(!stream.revision);
    job = stream.request();
    assert(job.data.size() && !stream.complete(1, districtFileBytes + 1));
    do {
        job = stream.request();
        assert(job.data.size());
        std::fill(job.data.begin(), job.data.end(), std::byte{0});
    } while (stream.complete(job.data.size(), districtFileBytes));
    assert(stream.stats.errors == 3 && !stream.stats.loads && !stream.revision);
    for (int i = 0; i < 31; ++i)
        stream.plan(-20, 17, -20, 17);
    assert(districtTest::read(stream, 1));
    assert(!stream.revision); // Partial records must not leak into rendering.
    stream.plan(115, -117, 115, -117);
    assert(districtTest::read(stream, 1));
    assert(!stream.revision); // The old request is now obsolete.
    while (districtTest::read(stream, 79)) {}
    assert(!missing(stream, 115, -117) && stream.stats.errors == 3);
    stream.plan(-20, 17, -20, 17);
    districtTest::drain(stream);
    assert(!missing(stream, -20, 17));
}
void drive(const Vec *route, unsigned length) {
    DistrictStream stream;
    stream.plan(route[0].x, route[0].z, route[0].x, route[0].z);
    districtTest::drain(stream);
    unsigned start = stream.stats.bytes, frames = 0, late = 0;
    for (unsigned k = 1; k < length; ++k) {
        auto a = route[k - 1], b = route[k];
        int steps = int(std::ceil(std::hypot(a.x - b.x, a.z - b.z)));
        float dx = (b.x - a.x) / steps, dz = (b.z - a.z) / steps;
        for (int i = 1; i <= steps; ++i) {
            float x = a.x + i * dx, z = a.z + i * dz;
            stream.plan(x, z, x + dx * 18, z + dz * 18);
            late += !!missing(stream, x, z);
            ++frames;
            districtTest::read(stream);
        }
    }
    printf("Driving %u frames, %u late, %u bytes after warmup, %u evictions\n", frames, late,
           stream.stats.bytes - start, stream.stats.evictions);
    assert(!stream.stats.errors && !late);
}
} // namespace
int main() {
    assert(std::filesystem::file_size(districtTest::binary()) == districtFileBytes);
    unsigned next = 0, vertex = std::size(districtPoints);
    for (auto &p : districtPages) {
        assert(p.offset == next && p.firstPoint == vertex);
        next += p.stored();
        vertex += p.points;
    }
    assert(next == districtFileBytes && vertex <= 65536);
    checkBlockMaps();
    checkVisibility();
    checkFrustum();
    sweep(false);
    sweep(true);
    offshore();
    failures();
    drive(lineStops, std::size(lineStops));
    constexpr Vec across[] = {{-135, -52}, {110, -52}, {110, -120}, {-106, -120},
                              {-106, 33}, {110, 33}, {110, -52}, {-135, -52}};
    drive(across, std::size(across));
    constexpr Vec docks[] = {freightDepot, quayStops[0], quayStops[1], quayStops[2],
                             {-125, 87}, {-110, 87}, {-110, -120}};
    drive(docks, std::size(docks));
    printf("Base and directory %zu, cache and bookkeeping %zu bytes\n",
           sizeof(districtPoints) + sizeof(districtFaces) + sizeof(districtSurfaces) +
               sizeof(districtGroups) + sizeof(districtBounds) + sizeof(districtPages) + sizeof(districtLods),
           sizeof(DistrictStream));
}
