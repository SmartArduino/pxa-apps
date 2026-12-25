#include "../harbour3d/include/harbour3d/lighting.hpp"
#include "../harbour3d/include/harbour3d/lightmap.hpp"
#include "surface_sampling.hpp"
#include "area_filter.hpp"
#include "street_tiles.hpp"
#include "materials.hpp"
#include "ground_shadow.hpp"
#include "simulation.hpp"
#include "navigation.hpp"
#include <pxa/game_upload.hpp>
#include <cstring>
#include "../harbour3d/include/harbour3d/dial.hpp"
#include <cassert>
namespace tide {
namespace {
using namespace std;
using B = uint8_t;
// The Host consumes uploads synchronously. Borrow the draw-list payload
// between frames instead of pinning a second 48 KiB staging allocation.
struct Scratch {
    B *bytes;
    uint16_t *pal;
    void bind(std::span<std::byte> temp) {
        bytes = reinterpret_cast<B *>(temp.data() + pxa::game::Upload::header_bytes);
        pal = reinterpret_cast<uint16_t *>(bytes);
    }
};
static Scratch staging;
constexpr int seats = 2 * glyphsPerPage;
struct GlyphCache {
    int16_t resident[seats], slot[std::size(glyphs)];
    bool pinned[seats];
    int next = 0, dirty = 0;
    int first[2]{}, last[2]{};
};
GlyphCache cache;
#include "generated/tiles.inc"
#include "generated/actor_tiles.inc"
#include "generated/coach.inc"
#include "generated/rooms.inc"
#include "generated/night_tiles.inc"
#include "generated/set_tiles.inc"
#include "generated/port_tiles.inc"
#include "generated/shore_tiles.inc"
#include "generated/hk_type.inc"
struct Tile {
    const B *bytes;
    size_t length;
    template <size_t N> constexpr Tile(const B (&data)[N]) : bytes(data), length(N) {}
    constexpr Tile(std::nullptr_t) : bytes(nullptr), length(0) {}
    void blit(B *dst, int side, int stride, int rows = 0) const {
        if (!rows) rows = side;
        auto count = size_t(side * rows);
        const B *tail = bytes + (length == count ? 0 : 15 + count / 2);
        for (int y = 0, i = 0; y < rows; ++y)
            for (int x = 0; x < side; ++x, ++i) {
                if (length == count) {
                    dst[y * stride + x] = bytes[i];
                    continue;
                }
                int slot = (bytes[15 + i / 2] >> (4 * (i & 1))) & 15;
                dst[y * stride + x] = slot == 15 ? *tail++ : bytes[slot];
            }
    }
    const B *expand(size_t count, B *dest = staging.bytes) const {
        if (length == count)
            return bytes;
        auto literals = bytes + 15 + count / 2;
        for (size_t i = 0; i < count; ++i) {
            int slot = (bytes[15 + i / 2] >> (4 * (i & 1))) & 15;
            dest[i] = slot == 15 ? *literals++ : bytes[slot];
        }
        return dest;
    }
};
constexpr Tile tiles[] = {
    tile_CEM,   tile_SHUT,     tile_ROAD,   tile_TAPE,     tile_IRON,  tile_PAINT,   tile_HULL,
    nullptr,    tile_WAKE,     tile_WIND,   tile_MOTOR,    tile_CAB,   tile_GLASS,   tile_LAMP,
    tile_NUM,   tile_NOTICE,   tile_TRIM,   tile_DECK,     tile_CRANE, tile_FLEET,   tile_BLACK,
    tile_CLOTH, nullptr,    tile_WALL,   tile_BRICK,    tile_STORE, tile_CURB,    tile_WINDOWS,
    tile_HEAD,  tile_TYRE,     tile_JACKET, tile_SHOE,     tile_NEON,  tile_DETAIL,  tile_WOOD,
    tile_STONE, tile_SIDEWALK, tile_ZIP,    nullptr, tile_DENIM, tile_ASPHALT, nullptr};
static_assert(std::size(tiles) == COUNT);
static_assert([] {
    for (auto page : filtered) {
        auto n = tileSize(page.source);
        if (!StreetTiles::source(page.source) && n > 64 && tiles[page.source].length != size_t(n * n))
            return false;
    }
    return true;
}());

static_assert([] {
    for (auto page : smallPages) {
        int n = tileSize(page.source);
        if (!StreetTiles::source(page.source) && n > 128 && tiles[page.source].length != size_t(n * n))
            return false;
    }
    for (auto page : repeats) {
        int n = tileSize(page.source);
        if (!StreetTiles::source(page.source) && n > 128 && tiles[page.source].length != size_t(n * n))
            return false;
    }
    return true;
}());

int C(int v) {
    return clamp(v, 0, 255);
}
int c565(int r, int g, int b) {
    return (C(r) >> 3) << 11 | (C(g) >> 2) << 5 | C(b) >> 3;
}
int ix(int a, double b) {
    return a * 16 + clamp(int(b), 1, 15);
}
void init(int skyStep = 16, int rain = 0) {
    static_assert(skyLight==39 && std::size(skyColors)==256 && sizeof(skyPixels)==256*128);
    const std::array<harbour3d::FogRamp,4> ramps{{{10}, {17}, {24}, {mist::pavement(skyStep), true}}};
    harbour3d::bakePalette(staging.pal,hue,skyColors,skyStep,rain,mistColor(skyStep,rain),c565,skinRamp,ramps);
    // Indexed sprites read row zero directly. Reserve it for unlit artwork.

    for (int i = 1; i < 16; i++)
        staging.pal[i * 16] = c565(atmosphere[i][0], atmosphere[i][1], atmosphere[i][2]);
}
// Average in colour space, then project back onto the nearest palette ramp.
// Run once at load, keeping the filter footprint inside each atlas cell.
void filterWalls() {
    // Flame and smoke share the unused strip beside the mip levels.
    memset(staging.bytes, 0, filterWidth * filterHeight);
    unsigned seed = 611;
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) {
            seed = 1664525u * seed + 1013904223u;
            float d = (x - 31.5f) * (x - 31.5f) + (y - 31.5f) * (y - 31.5f);
            float edge = d / 900.f + float((seed >> 25) & 127) / 510.f - .11f;
            if (edge < .91f) {
                staging.bytes[160 + x + filterWidth * y] = edge < .11f   ? ix(11, 15)
                                                           : edge < .34f ? ix(4, 15)
                                                           : edge < .59f ? ix(12, 15)
                                                           : edge < .76f ? ix(12, 11)
                                                                         : ix(3, 7);
                staging.bytes[160 + x + filterWidth * (y + 64)] = ix(1, 4 + int(edge * 6));
            }
            // Fracture a dedicated copy of the window tile. Damage travels with the car.
            bool crack = abs((x - 23) * 3 - (y - 18) * 2) < 2 || abs(x - 23 + (y - 18) * 2) < 2 ||
                         (x > 23 && abs(y - 18 + (x - 23) / 4) < 1) ||
                         (y > 18 && abs(x - 23 + (y - 18) / 5) < 1);
            staging.bytes[(96 + y / 2) * filterWidth + x] = crack ? ix(5, 14) : tile_GLASS[y * 64 + x];
        }
    AreaFilter filter;
    for (auto page : filtered) {
        int size = tileSize(page.source);
        // Some 64-square source pages are palette-compressed. Decode in
        // the unused tail of the command buffer, never on top of the mip atlas.
        constexpr size_t offset = filterWidth * filterHeight;
        static_assert(offset + 4096 + pxa::game::Upload::header_bytes <= 49152);
        if (page.source == QUARTER) {
            Tile(tile_QUARTER_1).blit(staging.bytes + page.y * filterWidth + page.x, 96, filterWidth);
            continue;
        }
        auto &src = tiles[page.source];
        const auto *pixels = src.expand(size * size, staging.bytes + offset);
        filter.reduce(pixels, size, size, staging.bytes + page.y * filterWidth + page.x, filterWidth,
                      1, Sampling::island(page.source));
    }
}
// Bake coverage once into lit palette colours. No translucent overlay and
// no per-frame glyph work. A dark lower edge is part of the enamel itself.
void composeSigns(Material slot, int stride) {
    static_assert(sizeof(signCoverage)==signOffsets[26]);
    AreaFilter filter;
    B decoded[192*48];
    const B *paint=Tile(tile_enamel).expand(sizeof(decoded),decoded);
    constexpr int finish[]={1,1,2,3,0,1,3,0,2,3,1,2};
    for (int id=0;id<26;++id) {
        const int k=id>=24 ? Fascia::iceHouse : id%12;
        auto a=id>=24 ? Fascia::street(id==25) : id>=12 ? Fascia::close(k)
                                                  : Fascia{PANEL,(k%3)*64,(k/3)*24,64,24};
        if (a.page!=slot) continue;
        const auto *mask=signCoverage+signOffsets[id];
        assert((signOffsets[id+1]-signOffsets[id])*2==a.width*a.height);
        const int ink=ix(k==3 || k==4 ? 4 : 0,15);
        auto alpha=[&](int j) { return (mask[j/2]>>(4*(j&1)))&15; };
        const int shift=a.width>=128 ? 2 : 1;
        for (int y=0;y<a.height;++y) for (int x=0;x<a.width;++x) {
            int j=y*a.width+x, value=alpha(j);
            int u=finish[k]*48+1+x*45/(a.width-1), v=1+y*45/(a.height-1);
            int base=paint[v*192+u];
            int shade=(x>=shift && y>=shift) ? alpha(j-shift*(a.width+1)) : 0;
            base=(base&240)+max(1,((base&15)*(30-shade)+15)/30);
            B index=value ? ink : base;
            if (value && value!=15) {
                int mixed[3];
                for (int c=0;c<3;++c)
                    mixed[c]=(filter.rgb[ink][c]*value+filter.rgb[base][c]*(15-value)+7)/15;
                index=filter.nearest(mixed);
            }
            staging.bytes[(a.y+y)*stride+a.x+x]=index;
        }
    }
}
// A small tent on the original high-contrast type softens hard stair steps.
// Stop at the printed edge of each light box even on the shared blade atlas.
void softenPrint(const B *src, int width, int height, int cellW, int cellH, int stride) {
    AreaFilter filter;
    for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
        int j=y*width+x;
        B p=src[j];
        B q[]={src[j-(x%cellW!=0)], src[j+((x+1)%cellW!=0)],
               src[j-width*(y%cellH!=0)], src[j+width*((y+1)%cellH!=0)]};
        int sum[3];
        for (int c=0;c<3;++c)
            sum[c]=(12*filter.rgb[p][c]+filter.rgb[q[0]][c]+filter.rgb[q[1]][c]+
                    filter.rgb[q[2]][c]+filter.rgb[q[3]][c]+8)/16;
        staging.bytes[y*stride+x]=filter.nearest(sum);
    }
}
// PANEL has just been uploaded. Reduce its sign strip first, in place,
// before reusing the same staging memory for the packed page.
void detailPage() {
    static_assert(detailWidth * detailRows + pxa::game::Upload::header_bytes <= 49152);
    static_assert(sizeof(tile_NEON) == 128 * 128);
    static_assert(sizeof(tile_RIM) == 4096 && sizeof(tile_GLASS) == 4096 && sizeof(tile_HAIR) == 4096);
    AreaFilter filter;
    auto cell = [](const FilterPage &p) { return staging.bytes + p.y * detailWidth + p.x; };
    // The offline portrait mip was filtered in RGB, before skin indexing.
    // The general filter treats the bottom nibble as brightness.
    static_assert(6*32 <= detailWidth);
    B *small = staging.bytes + detailWidth*detailHeight;
    memset(small, 0, detailWidth*32);
    Tile(tile_HEAD_HALF).blit(small, 128, detailWidth, 32);
    filter.reduce(tile_HAIR, 64, 64, small + 128, detailWidth, 1, 64);
    filter.reduce(tile_RIM, 64, 64, small + 160, detailWidth, 1, 64);
    filter.half(staging.bytes, 192, 96, staging.bytes, 96);
    for (int y = 0; y < 48; y++)
        memcpy(cell(signMips[2]) + y * detailWidth, staging.bytes + y * 96, 96);
    memset(staging.bytes, 0, 160 * detailWidth);
    Tile(tile_FRONTAGE_1).blit(cell(signMips[0]), 96, detailWidth);
    filter.half(tile_NEON, 128, 128, cell(signMips[1]), detailWidth);
    // Cutout vinyl. One opaque label, a dark runout, a broad pair of
    // highlights and a transparent spindle hole. Avoid alternating 1px rings.
    for (int y = 0; y < vinylSide; ++y)
        for (int x = 0; x < vinylSide; ++x) {
            int u = 2 * x - 31, v = 2 * y - 31, r2 = u * u + v * v;
            B index = 0;
            if (r2 > 3 && r2 < 29 * 29) {
                if (r2 < 11 * 11)
                    index = abs(v + 2) < 2 ? ix(6, 12) : ix(4, v > 1 ? 13 : 15);
                else {
                    int shine = max(0, 10 - abs(u + v / 2));
                    index = r2 >= 27 * 27 ? ix(1, 2)
                          : r2 < 15 * 15  ? ix(2, 3)
                                          : ix(2, 3 + shine / 2 + int(r2 > 20 * 20));
                }
            }
            staging.bytes[(vinylY + y) * detailWidth + vinylX + x] = index;
        }
    for (int y = 0; y < 64; y++) {
        // Half the old reflection tile carries a recessed cabin in window
        // coordinates. No extra layer or alpha sorting. The upper half is
        // reserved for parts that only reflect the surrounding skyline.
        for (int x = 0; x < 64; ++x) {
            float u = (x+.5f)/64, v = ((y&31)+.5f)/32;
            float horizon=clamp((.66f-v+.12f*(u-.5f))*4.f,0.f,1.f);
            float level=5.8f+2.4f*(1-v)+3.2f*horizon;
            if (y>=32) {
                // The left half is the front side glass. A short headrest
                // and seat shoulder show through a smoked pane. Keep the
                // fixed lights clear of repeated seats or passengers.
                float a=((x&31)+.5f)/32;
                if (x<32) {
                    float d=abs(a-.30f-.12f*(.63f-v));
                    float head=std::max(d-.098f,abs(v-.551f)-.085f);
                    float seat=std::max(d-.164f-(v-.71f)*.29f,.716f-v);
                    float depth=std::min(head,seat);
                    if (d<.045f && v>.594f && v<.74f) depth=-.045f;
                    level-=clamp(.85f-depth*32.f,0.f,1.f)*2.4f;
                }
                float edge=std::min(std::min(a,1-a),std::min(v,1-v));
                level-=std::max(0.f,1.f-edge*13.f)*2.1f;
                if (edge<.044f && (a<.062f || a>.938f) && v<.085f) level=2.f;
            }
            staging.bytes[y*detailWidth+x]=ix(2,clamp(int(level+.5f),2,13));
        }
        memcpy(staging.bytes + (64 + y) * detailWidth, tile_RIM + y * 64, 64);
        memcpy(staging.bytes + (128 + y) * detailWidth, tile_HAIR + y * 64, 64);
    }
    for (int y = 192; y < detailHeight; y++)
        memset(staging.bytes + y * detailWidth, 0, 64);
    // One shared, feathered footprint, including a zero-index gutter.
    for (int y=0; y<contactH; ++y) for (int x=0; x<contactW; ++x) {
        const float u = (2*x+1-contactW)/float(contactW-2);
        const float v = (2*y+1-contactH)/float(contactH-2);
        const float d = u*u+v*v;
        if (d < 1)
            staging.bytes[(contactV+y)*detailWidth+contactU+x] = ix(2,4+int(8*d));
    }
    // A second light kernel for rain and harbour haze. Reserve only a
    // 16x16 footprint per colour; it is magnified, not redrawn in layers.
    for (Effect color : {NeonRed, Sodium, IceBlue}) {
        constexpr int tint[] = {12, 4, 5};
        for (int y = 0; y < haloSide; ++y)
            for (int x = 0; x < haloSide; ++x) {
                const float u = (x - 7.5f) / 7.5f, v = (y - 7.5f) / 7.5f;
                const float d = u * u + v * v, q = max(0.f, 1 - d);
                int value = int(.48f + 4.f * q * q + 7.f * max(0.f, 1 - 17 * d));
                if (value)
                    staging.bytes[(haloV(color) + y) * detailWidth + haloU(color) + x] =
                        ix(d < .013f ? 11 : tint[color], value);
            }
    }
    // A blended light needs a transparent edge. Dark levels of an
    // additive glow would paint a black ring over the road and tailgate.
    for (int y=0;y<8;++y) for (int x=0;x<16;++x) {
        float u=(x-7.5f)/6.8f, v=(y-3.5f)/3.1f;
        const float d=u*u+v*v;
        auto *pixel=staging.bytes+(lensV+y)*detailWidth+lensU+x;
        if (u*u*u*u+v*v<1) pixel[0]=d<.25f ? ix(12,15) : ix(6,15-4*d);
    }
    // Anchor the reflection in the surface UVs. Neighbouring ripples
    // break up the streak without per-frame noise or a separate upload.
    unsigned seed=971;
    for (int y=1;y<streakHeight-1;++y) {
        seed=seed*1664525u+1013904223u;
        const float k=float(y)/(streakHeight-1);
        const float center=5.5f+(int(seed>>28)-7)*.17f;
        const float span=(1.4f+((seed>>24)&15)*.22f)*(1-.46f*k);
        const float pulse=(.45f+((seed>>19)&31)*.017f)*(1-k*k);
        if (pulse<.25f || (seed&7)==0) continue;
        for (int x=1;x<streakWidth-1;++x) {
            float q=(x-center)/span;
            float heat=pulse*(1-q*q);
            if (heat<.21f) continue;
            staging.bytes[(streakV+y)*detailWidth+streakU+x]=ix(6,6+7*heat);
        }
    }
    // Reduce each facade on its own before packing, so no roof picks up
    // the next island's windows. The scratch tail is reused once per tile.
    static constexpr Tile shore[] = {tile_ESTATE, tile_RIBBON,  tile_CURTAINWALL, tile_GALLERY,
                                     tile_GODOWN, tile_SEAWALL, tile_RIDGE,       tile_HARBOURWATER};
    constexpr int tail = detailWidth * detailRows;
    static_assert(tail + shoreSize * shoreSize + pxa::game::Upload::header_bytes <= 49152);
    static_assert(std::size(shore) == HARBOURWATER - ESTATE + 1);
    for (int y = 160; y < detailHeight; ++y)
        memset(staging.bytes + y * detailWidth + shoreStart, 0, detailWidth - shoreStart);
    for (int i = 0; i < int(std::size(shore)); ++i) {
        auto *pixels = shore[i].expand(shoreSize * shoreSize, staging.bytes + tail);
        for (int y = 0; y < shoreSize; ++y)
            memcpy(staging.bytes + (shoreV(i, false) + y) * detailWidth + shoreU(false),
                   pixels + y * shoreSize, shoreSize);
        filter.half(pixels, shoreSize, shoreSize,
                    staging.bytes + shoreV(i, true) * detailWidth + shoreU(true), detailWidth);
    }
}
void mapTexture(float unit) {
    static_assert(mapStride*mapRows + pxa::game::Upload::header_bytes <= 49152);
    static_assert(beamU+beamWidth == mapStride && chartHeight+plateSide == mapRows);
    std::memset(staging.bytes,0,mapStride*mapRows);
    bearingCache[0]=bearingCache[1]=-1;
    // Build the chart from the collision footprints. The light strokes belong
    // to the road network, the dark coastline to the two playable piers.
    for (int y = 0; y < chartHeight; y++)
        for (int x = 0; x < chartWidth; x++) {
            float z = northEdge - (y + .5f) * chart::worldHeight / chartHeight;
            float a = westEdge + (x + .5f) * chart::worldWidth / chartWidth;
            B &pixel = staging.bytes[y * mapStride + x];
            if (!onLand({a, z})) {
                bool coast = onLand({a - 2, z}) || onLand({a + 2, z}) || onLand({a, z - 1.7f});
                pixel = coast ? ix(5, 15) : 176;
                continue;
            }
            float road = abs(a + 16);
            if (z < nearShore || (z < cargoEnd && a < -80))
                road = min(road, abs(a + 110));
            if (z < nearShore) {
                for (float x0 : {-54, 28, 110})
                    road = min(road, abs(a - x0));
                for (float z0 : {33, -12, -52, -81, -119})
                    road = min(road, abs(z - z0));
            }
            float cover = clamp(.5f + (2.15f-road)/1.65f, 0.f, 1.f);
            B p = cover > 0 ? ix(11, 3.5f+11*cover) : road < 4 ? ix(2, 3) : ix(7, 12);
            if (road >= 4 && z < nearShore && abs(abs(a) - 78) < 1.6f)
                p = ix(8, 10);
            auto building = [&](auto b) {
                if (a >= b.x0 && a < b.x1 && z <= b.z1 && z > b.z0)
                    p = a < b.x0 + 1.7f || z > b.z1 - 1.35f ? ix(2, 6) : ix(2, 4);
            };
            if (abs(a) > 79) {
                for (auto b : extensions)
                    building(b);
                for (auto b : workSites)
                    building(b);
            } else if (z < -75) {
                for (auto b : detail::southLots)
                    building(b);
            } else {
                for (const auto &b : blocks)
                    detail::buildingWalls(b, building);
                for (const auto &s : detail::shops)
                    if (abs(a - s.front()) < 1.25f && abs(z - (s.door0 + s.door1) * .5f) < 1.25f)
                        p = ix(4, 13);
            }
            pixel = p;
        }
    // Soften building silhouettes without interpolating palette addresses.
    // Preserve the road strokes, landmarks and the reserved water entry.
    B above[chartWidth]{};
    for (int y=0; y<chartHeight; ++y) {
        auto *row=staging.bytes+y*mapStride;
        B left=row[0];
        for (int x=0; x<chartWidth; ++x) {
            B p=row[x], up=y ? above[x] : p;
            if ((p>>4)==2 || (p>>4)==7 || (p>>4)==5) {
                B right=row[min(x+1,chartWidth-1)], down=y+1<chartHeight ? row[x+mapStride] : p;
                unsigned level=6*(p&15)+(left&15)+(up&15)+(right&15)+(down&15);
                row[x]=ix(p>>4,(level+5)/10);
            }
            above[x]=left=p;
        }
    }
    // Brass-rimmed key and pause marks, plus the car's twin-lobe footprint.

    const int diameter = hudPixels(12, unit, chipSide);
    harbour3d::Dial::bake(diameter, [&](int x, int y, float r, float, float) {
        auto *p = staging.bytes + (chipV+y)*mapStride+chipU+x;
        *p = harbour3d::Dial::alpha(diameter*.5f-.55f-r, .92f);
        p[chipSide] = harbour3d::Dial::ring(r, diameter*.412f, diameter*.036f);
    });
    for (int y = 0; y < beamRows; ++y)
        for (int x = 0; x < beamWidth; ++x) {
            float k = harbour3d::LowBeam::intensity((x+.5f)/24.f-1.f,(y+.5f)/beamRows);
            int grain = (x*11+y*7+x*y*3) & 15;
            staging.bytes[(beamV+y)*mapStride+beamU+x] =
                k*21 > grain+1 ? ix(11,5+5*k+grain*.12f) : 0;
        }
    // Enamel, aged brass and rivets. Bake at display scale; only constant
    // strips and the flat interior are stretched by the nine-slice draw.
    const int d=bezel(unit).side;
    for (int style=0;style<3;++style) {
        const int trim=style==1 ? 3 : style==2 ? 7 : 4;
        for (int y=0;y<d;++y) for (int x=0;x<d;++x) {
            float a=(min(x,d-1-x)+.5f)*24/d, b=(min(y,d-1-y)+.5f)*24/d;
            float u=max(0.f,4-a), v=max(0.f,4-b);
            float edge=4-std::sqrt(u*u+v*v);
            auto band=[&](float t,float r) {
                return clamp(.5f+(r-abs(t))*d/24.f,0.f,1.f);
            };
            float lip=band(edge-1.12f,.47f), seam=band(edge-2.48f,.23f);
            float stud=band(std::hypot(a-3.23f,b-3.23f),.57f);
            float shine=max(lip*.84f,max(seam*.42f,stud));
            B p=shine>.04f ? ix(stud>lip ? 11 : trim,2.5f+12*shine) :
                edge<1 ? ix(2,1) : ix(2,style==1 ? 3 : 2);
            // Index zero is the transparent key for every slice. Keep the
            // thin dark keyline just inside the brass, never in the cutout.
            staging.bytes[(chartHeight+y)*mapStride+style*plateSide+x]=edge<0 ? 0 : p;
        }
    }
}
// The first 96 columns hold the two moving silhouettes. The 32-square
// fallbacks have a clear gutter on every side, even on shallow UV spans.
void contact(bool car) {
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++) {
            float a = std::abs(x - 15.5f) / 15, b = std::abs(y - 15.5f) / 15;
            float d = a*a*a*a + b*b*b*b;
            if (!car) {
                // A single directional proxy for distant pedestrians. Keep
                // the two feet open and join the shoulders to the head.
                const float t=(y-1.f)/29.f;
                auto capsule=[&](float cx,float lo,float hi,float rx,float ry) {
                    float u=(a-cx)/rx, v=(t-clamp(t,lo,hi))/ry;
                    return u*u+v*v;
                };
                d=min({capsule(0,.103f,.13f,.39f,.095f),
                       capsule(0,.255f,.56f,.65f,.092f),
                       capsule(.70f,.29f,.55f,.26f,.065f),
                       capsule(.31f,.55f,.92f,.26f,.072f)});
            }
            float fade = clamp((d-.06f)*1.18f, 0.f, 1.f);
            fade = fade*fade*(3.f-2.f*fade);
            staging.bytes[(y + (car ? 32 : 0))*128 + 96 + x] =
                d < .99f ? ix(2,(car ? 3 : 4) + int(6.5f*fade)) : 0;
        }
}
} // namespace
// Only replace glyphs not referenced by this frame. Keep the clock,
// numerals and the empty fallback resident, in either language.
void beginText() {
    std::fill_n(cache.pinned, seats, false);
}
int fontSlot(int index) {
    int slot = cache.slot[index];
    if (slot < 0) {
        for (int i = 0; i < seats; i++) {
            int pick = cache.next;
            cache.next = pick > 0 ? pick - 1 : seats - 1;
            int old = cache.resident[pick];
            const auto ch = old >= 0 ? glyphs[old].id : 0;
            if (cache.pinned[pick] || !pick || (ch >= U'0' && ch <= U':') || ch == U'$')
                continue;
            if (old >= 0)
                cache.slot[old] = -1;
            cache.resident[pick] = index;
            cache.slot[index] = slot = pick;
            const int page = pick / glyphsPerPage, local = pick % glyphsPerPage;
            cache.dirty |= 1 << page;
            cache.first[page] = std::min(cache.first[page], local);
            cache.last[page] = std::max(cache.last[page], local);
            break;
        }
    }
#ifndef __wasm__
    assert(slot >= 0 && "Too many distinct glyphs in one HUD frame");
#endif
    if (slot < 0)
        return 0;
    cache.pinned[slot] = true;
    return slot;
}
bool fontChanged() {
    return cache.dirty != 0;
}
pxa::Result<void> flushFont(pxa::game::Renderer &r, std::span<std::byte> temp, int scale) {
    staging.bind(temp);
    pxa::game::Upload up(r, temp);
    const auto cell = fontLayout(scale);
    static_assert(fontLayout(2).pitch()*fontLayout(2).rows()*glyphsPerPage +
                  pxa::game::Upload::header_bytes <= 49152);
    for (int page = 0; page < 2; page++) {
        if (!(cache.dirty & (1 << page)))
            continue;
        // One packed rectangle per dirty page. A single caption change
        // usually touches a few rows. Old hosts still accept full pages.
        const int a = cache.first[page], b = cache.last[page];
        const bool partial = (a || b != glyphsPerPage-1) &&
            r.supports(pxa::game::RenderCapability::region_upload);
        const int lo = partial ? a / cols : 0, hi = partial ? b / cols : atlasRows-1;
        const int x0 = partial && lo == hi ? a % cols : 0;
        const int x1 = partial && lo == hi ? b % cols : cols-1;
        const int width = (x1-x0+1)*cell.pitch(), height = (hi-lo+1)*cell.rows();
        const auto bytes = width*height;
        memset(staging.bytes, 0, bytes);
        for (int i = lo*cols+x0; i <= hi*cols+x1; i++) {
            int id = cache.resident[i + page * glyphsPerPage];
            if (id < 0)
                continue;
            auto src = glyphs[id].coverage + (scale == 1 ? 0 : 25);
            auto *dst = staging.bytes + (i/cols-lo)*cell.rows()*width + (i%cols-x0)*cell.pitch();
            cell.bake(dst, width, src, glyphs[id].id < 128 ? cell.width / 2 : cell.width);
        }
        const pxa::game::AtlasBinding slot{uint8_t(page ? FONT2 : FONT)};
        const auto pixels = std::as_bytes(std::span(staging.bytes, size_t(bytes)));
        auto result = partial ? up.update_region(slot, x0*cell.pitch(), lo*cell.rows(), width, height, pixels)
                              : up.texture(slot, width, height, pixels);
        if (!result)
            return result;
        cache.dirty &= ~(1 << page);
        cache.first[page] = glyphsPerPage;
        cache.last[page] = -1;
    }
    return {};
}
void syncSky(pxa::game::Renderer &r, std::span<std::byte> temp, float daylight, int &previous,
             int rain) {
    int step = std::clamp(int(daylight * 16 + .5f), 0, 16);
    const int key = step + 17 * rain;
    if (key == previous)
        return;
    pxa::game::Upload up(r, temp);
    staging.bind(temp);
    init(step, rain);
    if (!up.palette({staging.pal, 64 * 256}, 64))
        return;
    // Both exposures share one immutable panorama, including in rain.
    previous = key;
}
pxa::Result<void> upload(pxa::game::Renderer &r, std::span<std::byte> temp, int scale, float unit) {
    if (unit <= 0) unit = float(scale);
    using harbour3d::Dial;
    staging.bind(temp);
    init();
    pxa::game::Upload up(r, temp);
    auto result = up.palette({staging.pal, 64 * 256}, 64);
    if (!result)
        return result;
    // Generate only once per upload. The tail of staging is scratch for
    // compressed 64px and 128px sources, separate from the destination atlas.
    constexpr size_t tail = packedSize * packedSize;
    static_assert(tail + 4096 + pxa::game::Upload::header_bytes <= 49152);
    constexpr int mipRows = farRows - farSignRows;
    static_assert(farWidth * mipRows + 128 * 128 + pxa::game::Upload::header_bytes <= 49152);
    auto sendPage = [&](Material slot, int side, int h) {
        return up.texture({uint8_t(slot)}, side, h, std::as_bytes(std::span(staging.bytes, side * h)));
    };
    for (int k = 0; k < int(std::size(packedTiles)); ++k) {
        auto src = tiles[packedTiles[k]].expand(4096, staging.bytes + tail);
        for (int y = 0; y < 64; ++y)
            memcpy(staging.bytes + (k / 3 * 64 + y) * packedSize + k % 3 * 64, src + y * 64, 64);
    }
    static_assert(packedSize*packedHeight+pxa::game::Upload::header_bytes<=49152);
    composeSigns(BLACK,packedSize);
    result = sendPage(BLACK, packedSize, packedHeight);
    if (!result)
        return result;
    {
        AreaFilter filter;
        auto pixels = [](Material m) {
            int n = tileSize(m);
            return tiles[m].expand(n * n, staging.bytes + farWidth * mipRows);
        };
        for (auto p : repeats) {
            int n = tileSize(p.source), side = n >> p.shift;
            // Preserve aggregate grain at the street mip boundary. A 2x2
            // box covers each source texel once with no padding at the wrap.
            const bool road = p.source == ASPHALT || p.source == ROAD;
            filter.reduce(pixels(p.source), n, n, staging.bytes, side, p.shift, road ? 0 : -1);
            result = sendPage(p.slot, side, side);
            if (!result)
                return result;
        }
        memset(staging.bytes, 0, farWidth * farHeight);
        for (auto p : smallPages) {
            if (StreetTiles::source(p.source)) {
                Tile mip = p.source == FRONTAGE ? Tile(tile_FRONTAGE_2)
                         : p.source == QUARTER  ? Tile(tile_QUARTER_2)
                         : p.shift == 1         ? Tile(tile_WHARF_1) : Tile(tile_WHARF_2);
                mip.blit(staging.bytes + p.buildRow() * farWidth + p.x, 192 >> p.shift, farWidth);
                continue;
            }
            int n = tileSize(p.source);
            filter.reduce(pixels(p.source), n, n, staging.bytes + p.buildRow() * farWidth + p.x, farWidth, p.shift,
                          Sampling::island(p.source));
        }
        // Reuse the decoder scratch only after every source has been read.
        std::memmove(staging.bytes + farDetailY * farWidth, staging.bytes + farSignY * farWidth,
                     (mipRows - farSignY) * farWidth);
        // A full row of windows then costs one face on the distant ferry.
        for (auto part : smallPages) {
            if (part.source != WIND && part.source != HULL)
                continue;
            int start = part.source == WIND ? 0 : 128, end = part.source == WIND ? 128 : farWidth;
            for (int y = 0; y < 16; ++y)
                for (int x = start; x < end; x += 16)
                    memcpy(staging.bytes + (farRows + y) * farWidth + x,
                           staging.bytes + (part.y + y) * farWidth + part.x, 16);
        }
        static_assert(farWidth*farHeight+pxa::game::Upload::header_bytes<=49152);
        composeSigns(farPage,farWidth);
        result = sendPage(farPage, farWidth, farHeight);
        if (!result)
            return result;
    }
    // QUARTER and FRONTAGE stream their ordinary near cells through WHARF.
    // Use their vacant physical slots for the two permanently lit interiors.
    // A 160x200 chart has 80x100 and 40x50 mips in its right-hand gutter.
    // Reuse the decoder workspace for small fixtures after compositing.
    {
        constexpr int width = ShopIsland::width, height = ShopIsland::height;
        constexpr Tile fittings[] = {tile_KERBSTONE, tile_GULLY, tile_DOORMAT, tile_SILL, tile_JADETOP,
                                     tile_CALENDAR, tile_CHOPSTICKS, tile_RICEDISH, tile_TEACUP};
        static_assert(width*height + pxa::game::Upload::header_bytes <= 49152);
        AreaFilter filter;
        for (int room = 0; room < 2; ++room) {
            auto *dst = staging.bytes;
            std::memset(dst, 0, width*height);
            auto *scratch = dst + 150*width + 160;
            auto *src = room ? Tile(floor_2).expand(48*48, dst) : Tile(floor_1).expand(48*48, dst);
            // Copy into the tail as rows before the chart overwrites the decoder.
            for (int y = 0; y < 48; ++y)
                memcpy(scratch + y*width, src + y*48, 48);
            // The first 48-square stays contiguous until both mips are ready.
            auto *half = dst + 48*48;
            auto *small = half + 24*24;
            filter.reduce(src, 48, 48, half, 24, 1, 48);
            filter.reduce(src, 48, 48, small, 12, 2, 48);
            for (int y = 0; y < 24; ++y)
                memcpy(scratch + y*width + 48, half + y*24, 24);
            for (int y = 0; y < 12; ++y)
                memcpy(scratch + (24+y)*width + 48, small + y*12, 12);
            harbour3d::lightmap(dst, width, 160, 200, roomLight[room], scratch, 48, 40, 1, width);
            harbour3d::lightmap(dst+160, width, 80, 100, roomLight[room], scratch+48, 24, 20, 0, width);
            harbour3d::lightmap(dst+160+100*width, width, 40, 50, roomLight[room],
                                scratch+48+24*width, 12, 10, 0, width);
            constexpr int side = ShopIsland::size;
            // Keep the decoder outside the upload, including its message header.
            uint8_t temp[side*side];
            for (int i = 0; i < 5 && room*5+i < int(std::size(fittings)); ++i) {
                auto data = fittings[room*5+i].expand(side*side, temp);
                auto target = [&](int level) {
                    return dst + ShopIsland::y(i,level)*width + ShopIsland::x(i,level);
                };
                for (int y = 0; y < side; ++y)
                    memcpy(target(0) + y*width, data + y*side, side);
                for (int level : {1,2})
                    filter.reduce(data, side, side, target(level), width, level, side);
            }
            result = sendPage(room ? FRONTAGE : QUARTER, width, height);
            if (!result)
                return result;
        }
    }
    for (uint8_t i = 0; i < COUNT; ++i) {
        if (packedIndex(Material(i)) >= 0)
            continue;
        if (StreetTiles::source(Material(i))) {
            if (i == StreetTiles::atlas) {
                streetTiles.reset(r.supports(pxa::game::RenderCapability::region_upload));
                if (streetTiles.enabled()) {
                    std::memset(staging.bytes, 0, StreetTiles::side * StreetTiles::side);
                    result = sendPage(StreetTiles::atlas, StreetTiles::side, StreetTiles::side);
                    if (!result)
                        return result;
                }
            }
            continue;
        }
        if (i == HEAD) {
            static constexpr Tile setTiles[] = {
                tile_RIVETS,  tile_STRIPE,   tile_GRATE,     tile_SWITCHBOARD,
                tile_GLAZE,   tile_CROCKERY, tile_REEDGLASS, tile_FORMICA,
                tile_CURTAIN, tile_FIRSTAID, tile_BINDERS,   tile_TOOLS,
                tile_LOUVRES, tile_DOCKETS,  tile_PRODUCE,   tile_TENEMENT};
            static_assert(std::size(setTiles) == TENEMENT - RIVETS + 1);
            static_assert(castPageSize * castPageSize + 1600 + pxa::game::Upload::header_bytes <= 49152);
            const auto *portrait = tiles[HEAD].expand(128 * 128);
            for (int y = 127; y >= 0; --y)
                std::memmove(staging.bytes + y * castPageSize, portrait + 128 * y, 128);
            auto *temp = staging.bytes + castPageSize * castPageSize;
            for (int k = 0; k < int(std::size(setTiles)); ++k) {
                auto *data = setTiles[k].expand(1600, temp);
                for (int y = 0; y < 40; ++y)
                    memcpy(staging.bytes + (setV(k) + y) * castPageSize + setU(k), data + 40 * y, 40);
            }
            result = up.texture({i}, castPageSize, castPageSize,
                                std::as_bytes(std::span(staging.bytes, castPageSize * castPageSize)));
            if (!result)
                return result;
            continue;
        }
        if (i == GLASS)
            continue; // uploaded together with the sign mipmaps below
        if (i == NOTICE) {
            static_assert(dialWidth*dialHeight+pxa::game::Upload::header_bytes<=49152);
            std::memset(staging.bytes,0,dialWidth*dialHeight);
            tiles[i].blit(staging.bytes,64,dialWidth);
            // Keep the faceted map clip wholly behind the opaque rim. Fold
            // the eight ticks into its brass inlay, freeing one full-size
            // stencil for the stick instead of stretching a 40px button.
            const int d = hudPixels(32, unit, 64);
            Dial::bake(d, [&](int x, int y, float r, float a, float b) {
                const float k = d / 32.f;
                auto *p = staging.bytes + y*dialWidth + x;
                p[64] = Dial::ring(r, 14.03f*k, 1.61f*k);
                const float tick = min(b, .707107f*(a-b));
                const float wide = clamp(.5f+.52f*k-tick,0.f,1.f);
                p[64*dialWidth] = Dial::ring(r, 14.06f*k, (.52f+.52f*wide)*k, .94f);
                p[64*dialWidth+64] = Dial::ring(r, 14.62f*k, .62f*k, .89f);
            });
            auto at=[](HudCell c) { return staging.bytes+c.y*dialWidth+c.x; };
            for (int n=0; n<int(std::size(controlMask)); ++n)
                controlMask[n].bake(at(HudCell::button(n)),dialWidth,hudPixels(12,unit,24));
            for (int size : {4,7,9}) {
                const auto bg=HudCell::badge(HudCell::backing,size);
                const int side=hudPixels(size,unit,bg.size);
                Dial::bake(side,[&](int x,int y,float r,float,float) {
                    at(bg)[y*dialWidth+x]=Dial::alpha(side*.5f-.36f-r,.94f,1.35f);
                });
                for (int n=0; n<int(std::size(chartMask)); ++n)
                    if (size!=4 || n==chart::Dot)
                        chartMask[n].bake(at(HudCell::badge(n,size)),dialWidth,side);
            }
            composeSigns(NOTICE,dialWidth);
            result=sendPage(NOTICE,dialWidth,dialHeight);
            if (!result) return result;
            continue;
        }
        if (i == NEON) {
            static_assert(neonWidth*neonHeight+pxa::game::Upload::header_bytes<=49152);
            std::memset(staging.bytes,0,neonWidth*neonHeight);
            softenPrint(tile_NEON,128,128,32,64,neonWidth);
            composeSigns(NEON,neonWidth);
            result=sendPage(NEON,neonWidth,neonHeight);
            if (!result) return result;
            continue;
        }
        if (i == NUM) {
            // Extend the number plate atlas. All eight coachwork charts
            // share the physical binding while retaining their own gutters.
            static constexpr Tile panels[] = {tile_COACH0,tile_COACH1,tile_COACH2,tile_COACH3,
                                               tile_COACH4,tile_COACH5,tile_COACH6,tile_COACH7};
            static_assert(coachWidth*coachWidth+pxa::game::Upload::header_bytes<=49152);
            std::memset(staging.bytes,0,coachWidth*coachWidth);
            static_assert(sizeof(tile_NUM)==4096);
            softenPrint(tile_NUM,64,64,64,64,coachWidth);
            for (int j=1; j<=8; ++j)
                panels[j-1].blit(staging.bytes+((j/3)*coachWidth+j%3)*coachSide,coachSide,coachWidth);
            result=sendPage(NUM,coachWidth,coachWidth);
            if (!result) return result;
            continue;
        }
        if (i == MOTOR) {
            static_assert(192*motorHeight+pxa::game::Upload::header_bytes<=49152);
            tiles[i].blit(staging.bytes,192,192);
            auto *disk=staging.bytes+192*192;
            std::memset(disk,0,192*wheelSide);
            for (int y=0; y<wheelSide; ++y)
                for (int x=0; x<wheelSide; ++x) {
                    float a=x-29.5f, b=y-29.5f, r=std::sqrt(a*a+b*b);
                    if (r>29.94f) continue;
                    auto *p=disk+192*y+x;
                    B rubber=ix(1, r>28.5f ? 2 : r>26 ? 3 : r>24.6f ? 4 : 2);
                    p[0]=r>23.f ? rubber : tile_RIM[(y*64/60)*64+x*64/60];
                    p[60]=r>21.f ? rubber : staging.bytes[(144+int(24+b)) * 192+96+int(24+a)];
                    p[120]=r>22.f ? rubber : ix(2,2);
                }
            result=sendPage(MOTOR,192,motorHeight);
            if (!result) return result;
            continue;
        }
        if (i == FLEET || i == PAINT || i == DETAIL) {
            // The original charts keep their top-left 128 square. Only
            // non-tiling pages are safe to extend this way.
            static constexpr Tile regions[][3] = {{clerkBody, waiBody, distantBody},
                {dockerBody, pedestrianBody, casualtyBody}, {fungBody, localBody, courierLowBody}};
            const auto &a = regions[i == FLEET ? 0 : i == PAINT ? 1 : 2];
            constexpr int stride = wardrobeWidth;
            static_assert(stride * wardrobeHeight + pxa::game::Upload::header_bytes <= 49152);
            tiles[i].blit(staging.bytes, 128, stride);
            a[0].blit(staging.bytes+128, 96, stride, 128);
            a[1].blit(staging.bytes+128*stride, 112, stride, 88);
            a[2].blit(staging.bytes+128*stride+112, 112, stride, 88);
            result = sendPage(Material(i), stride, wardrobeHeight);
            if (!result) return result;
            continue;
        }
        if (i == TYRE) {
            static_assert(actorWidth * actorHeight + pxa::game::Upload::header_bytes <= 49152);
            auto row = [](int y) { return staging.bytes + y * actorWidth; };
            tiles[TYRE].blit(row(0), 64, actorWidth);
            Tile(courierHair).blit(row(64), 64, actorWidth);
            Tile(vendorHair).blit(row(128), 64, actorWidth);
            for (int y = 192; y < actorHeight; ++y)
                memset(row(y), 0, 64);
            // Three padded, keyed sprites in the spare tyre strip. The
            // texture coordinates follow the particle, including its tail.
            for (int y=0; y<16; ++y)
                for (int x=0; x<16; ++x) {
                    float u=(x-7.5f)/7.5f, v=(y-7.5f)/7.5f, r=u*u+v*v;
                    int grain=(x*13+y*37+x*y*9)&15;
                    auto *p = row(193+y)+x+1;
                    if (grain < 12-13*r)
                        p[0] = ix(3,8-2*r+grain*.16f);
                    if (r < .28f || (r < .91f && grain<4))
                        p[18] = ix(r < .09f ? 0 : 5,15-5*r);
                    if (std::abs(v) < .14f+.72f*(1-u*u))
                        p[36] = ix(x>11 ? 0 : x>6 ? 4 : 12,6+x*.8f);
                }
            for (int x=0;x<64;++x) {
                float t=(x-31.5f)/31.5f;
                float grip=std::max(0.f,1.f-t*t);
                row(209)[x]=row(210)[x]=ix(2,1.7f+3.2f*grip+1.2f*t);
            }
            Tile(benchGuestBody).blit(row(211), 64, actorWidth, 36);
            Tile(courierBody).blit(row(0) + 64, 128, actorWidth, 124);
            Tile(vendorBody).blit(row(124) + 64, 128, actorWidth, 124);
            result = sendPage(TYRE, actorWidth, actorHeight);
            if (!result)
                return result;
            continue;
        }
        if (i == PANEL) {
            composeSigns(PANEL,192);
            const B *portraits[] = {tile_CAFE_FACE, tile_DOCK_FACE, tile_SHOP_FACE, tile_HERO_FACE};
            for (int face = 0; face < 4; ++face)
                for (int y = 0; y < 48; y++)
                    memcpy(staging.bytes + 192 * (96 + y) + face * 48, portraits[face] + 48 * y, 48);
            // Pack alpha stencils into the free strip below the portraits.
            // Generate once at upload so a button needs only two sprites.
            const int button = hudPixels(20, unit, 40);
            Dial::bake(button, [&](int x, int y, float r, float, float) {
                auto row = staging.bytes + 192 * (144+y) + x;
                row[0] = Dial::alpha(button*.485f-r, .76f);
                row[40] = Dial::ring(r, button*.431f, button*.031f, .96f);
                row[120] = Dial::alpha(button*.45f-r, .96f);
            });
            const int thumb = hudPixels(14, unit, 40);
            Dial::bake(thumb, [&](int x, int y, float r, float, float) {
                staging.bytes[192*(144+y)+x+80] = Dial::alpha(thumb*.47f-r,.87f);
            });
            // Four 48px islands below the UI. No additional texture binding.
            const B *fabric[] = {tile_HARBOURCOAT, tile_RACER, tile_KITBAG, tile_HATCHPLATE};
            for (int cell = 0; cell < 4; cell++)
                for (int y = 0; y < 48; y++)
                    memcpy(staging.bytes + (184 + y) * 192 + cell * 48, fabric[cell] + y * 48, 48);
            // Paired ribbed reflectors in the free margin below the route plate.
            for (int y = 0; y < 20; y++)
                for (int x = 0; x < 16; x++) {
                    bool trim = x < 2 || x > 13 || y < 2 || y > 17;
                    bool hot = x > 3 && x < 12 && y > 4 && y < 14;
                    staging.bytes[(160 + y) * 192 + 160 + x] = trim  ? ix(6, 7)
                                                               : hot ? ix(12, 15 - (y & 1))
                                                                     : ix(6, 14 - (y & 1));
                }
            // Readable route plate in the unused end of the stencil row.
            constexpr unsigned digits[][5] = {{7, 1, 7, 1, 7}, {7, 1, 2, 2, 2}, {2, 6, 2, 2, 7}};
            for (int y = 0; y < 16; y++)
                for (int x = 0; x < 32; x++) {
                    int k = (x - 3) / 9, col = (x - 3) % 9;
                    bool ink = x >= 3 && k < 3 && col < 6 && y >= 3 && y < 13 &&
                               (digits[k][(y - 3) / 2] & (4 >> (col / 2)));
                    staging.bytes[(144 + y) * 192 + 160 + x] = ink ? ix(1, 1) : ix(4, 15);
                }
            // The last two cockpit islands share the existing page and one upload.
            static_assert(192 * panelHeight + pxa::game::Upload::header_bytes <= 49152);
            for (int y = 0; y < 22; ++y) {
                B *row = staging.bytes + (232 + y) * 192;
                memcpy(row, tile_DASH + y * 56, 56);
                memcpy(row + 56, tile_STEREO + y * 56, 56);
                memset(row + 112, 0, 80);
            }
            result = up.texture({i}, 192, panelHeight,
                                std::as_bytes(std::span(staging.bytes, 192 * panelHeight)));
            if (!result)
                return result;
            detailPage();
            result = up.texture({GLASS}, detailWidth, detailRows,
                                std::as_bytes(std::span(staging.bytes, detailWidth * detailRows)));
            if (!result)
                return result;
            continue;
        }
        int size = tileSize(Material(i));
        auto data = std::span(tiles[i].expand(size * size), size_t(size * size));
        result = up.texture({i}, size, size, std::as_bytes(data));
        if (!result)
            return result;
    }
    const auto send = [&](uint8_t slot, int w, int h) {
        return up.texture({slot}, w, h, std::as_bytes(std::span(staging.bytes, size_t(w * h))));
    };
    std::fill_n(cache.slot, std::size(glyphs), -1);
    for (int i = 0; i < seats; i++) {
        cache.resident[i] = -1;
        if (i < int(std::size(glyphs))) {
            cache.resident[i] = i;
            cache.slot[i] = i;
        }
    }
    cache.dirty = 3;
    for (int page : {0,1}) {
        cache.first[page] = 0;
        cache.last[page] = glyphsPerPage-1;
    }
    cache.next = seats - 1;
    result = flushFont(r, temp, scale);
    if (!result)
        return result;
    mapTexture(unit);
    result = send(MAP, mapStride, mapRows);
    if (!result)
        return result;
    memcpy(staging.bytes, skyPixels, sizeof(skyPixels));
    result = send(SKYLINE, 256, 128);
    if (!result)
        return result;
    filterWalls();
    static_assert(sizeof(tile_NOSE) == 4096 && sizeof(tile_REAR) == 4096);
    for (int y = 0; y < 64; ++y) {
        auto row = staging.bytes + (128 + y) * filterWidth;
        memcpy(row, tile_NOSE + y * 64, 64);
        memcpy(row + 64, tile_REAR + y * 64, 64);
        // Broken ring and foam fan. Reserve the last 32 columns for spray.
        for (int x = 0; x < 64; x++) {
            float u = (x - 31.5f) / 31.f, v = (y - 31.5f) / 31.f;
            float r = std::sqrt(u * u + v * v);
            unsigned salt = unsigned(x * 1433 + y * 63247 + x * y * 537) * 2654435761u;
            float k = (salt >> 24) / 255.f;
            float band = r + .036f * std::sin(15 * u + v * 4) + .052f * k;
            if ((band > .76f && band < .905f && k < .86f) || (band > .59f && band < .69f && k < .44f))
                row[128 + x] = ix(5, 8 + k * 7);
            if (x < 32) {
                float a = std::abs((x - 15.5f) / 15.5f), b = 1 - y / 63.f;
                if (a + .17f * k < .22f + .7f * b && k < .86f - .79f * b)
                    row[192 + x] = ix(k > .55f ? 11 : 5, 10 + 4 * k);
            }
        }
    }
    result = send(DISTANT, filterWidth, filterHeight);
    if (!result)
        return result;
    for (auto &tile : groundTiles) tile.valid=false;
    memset(staging.bytes,0,128*64);
    contact(false);
    contact(true);
    // Keep a transparent gutter between the contact masks and UI stencils.
    memset(staging.bytes + 128 * 64, 0, 128 * 84);
    for (int i=0; i<int(std::size(controlMask)); ++i) {
        auto c=HudCell::prompt(i);
        controlMask[i].bake(staging.bytes+c.y*128+c.x,128,hudPixels(10,unit,c.size));
    }
    static_assert(sizeof(tile_SKIN) == 64 * 64);
    memset(staging.bytes + 128 * 148, 0, 128 * 96);
    for (int y = 0; y < 64; ++y)
        memcpy(staging.bytes + (148 + y) * 128, tile_SKIN + y * 64, 64);
    // Bake the tiny attenuation kernels at load time. The random sequence
    // is fixed in texture space so a stationary reflection cannot flicker.
    unsigned seed = 1995;
    for (Effect id : {NeonRed, Sodium, IceBlue, Sunset, WetRed, WetGold, WetBlue, Vapour}) {
        constexpr int tint[] = {12, 4, 5, 3, 12, 4, 5, 8};
        for (int y = 0; y < 32; ++y) {
            seed = seed * 1664525u + 1013904223u;
            const int ripple = int(seed >> 28) - 7;
            for (int x = 0; x < 32; ++x) {
                seed = seed * 1664525u + 1013904223u;
                const float a = (x - 15.5f) / 15.5f, b = (y - 15.5f) / 15.5f;
                float d = a * a + b * b, q = 1.f - d;
                if (q <= 0)
                    continue;
                int color = tint[id], value;
                if (id <= IceBlue) {
                    value = int(.48f + 6.2f * q * q * q + 11.f * std::max(0.f, 1 - 15 * d));
                    if (d < .011f)
                        color = 11;
                } else if (id == Sunset) {
                    value = d < .037f ? 15 : int(.5f + 6 * q * q * q);
                    if (d < .037f)
                        color = 11;
                } else if (id == Vapour) {
                    if ((seed >> 24) > 130 * q * q)
                        continue;
                    value = 9 + (seed >> 30);
                } else {
                    // Water breaks a reflection into short horizontal bands.
                    // Keep adjacent samples coherent when projected down to
                    // just a few pixels on the road.
                    float u = a + ripple * .013f;
                    float width = std::max(0.f, 1.f - 1.6f * u * u);
                    value = int((8.f + ripple * .48f) * q * width + .5f);
                }
                if (value > 0)
                    staging.bytes[(effectY(id) + y) * 128 + effectX(id) + x] = ix(color, value);
            }
        }
    }
    static constexpr Tile portTiles[] = {
        tile_TREADPLATE, tile_PIERSTONE,    tile_TEACHIPS,   tile_RAINROAD, tile_IRONGATE, tile_WALKUP,
        tile_FERRYCAB,   tile_AWNINGSTRIPE, tile_TAPEDECK,   tile_DAMPFORM, tile_MEDBAG,   tile_BEDCOVER,
        tile_FUSEBOARD,  tile_TUNER,        tile_COUNTERTOP, tile_WHEELDOOR};
    constexpr int pageBytes = shadowWidth * shadowHeight;
    static_assert(std::size(portTiles) == WHEELDOOR - TREADPLATE + 1);
    static_assert(portV(std::size(portTiles) - 1) + portSize <= shadowHeight);
    static_assert(pageBytes + portSize * portSize + pxa::game::Upload::header_bytes <= 49152);
    for (int y = shadowHeight - 1; y >= 0; --y) {
        auto *row = staging.bytes + y * shadowWidth;
        std::memmove(row, staging.bytes + y * 128, 128);
        std::memset(row + 128, 0, shadowWidth - 128);
    }
    for (int k = 0; k < int(std::size(portTiles)); k++) {
        auto *src = portTiles[k].expand(portSize * portSize, staging.bytes + pageBytes);
        for (int y = 0; y < portSize; y++)
            std::memcpy(staging.bytes + (portV(k) + y) * shadowWidth + portU(k), src + y * portSize,
                        portSize);
    }
    return send(SHADOW, shadowWidth, shadowHeight);
}
} // namespace tide
