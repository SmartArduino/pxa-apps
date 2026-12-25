// The source sheets are sRGB albedo. Import each UV island at its in-game resolution.
#include "../area_filter.hpp"
#include <cstdint>
#include <png.h>
#include <algorithm>
#include <cassert>
#include <climits>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <array>
#include <vector>
#include <string>
#include <string_view>
#include <stdexcept>
#include <filesystem>

struct Tile {
    const char *material;
    int x, y, w, h, size;
    float exposure;
    int height = 0;
};
// Substitute UV islands from one painted sheet without adding another page
// to the resident atlas. The 4px border belongs to neither neighbouring tile.
struct Source {
    png_image image{};
    std::vector<unsigned char> pixels;
    explicit Source(const char *path) {
        image.version = PNG_IMAGE_VERSION;
        if (!png_image_begin_read_from_file(&image, path)) {
            std::perror(path);
            std::exit(1);
        }
        image.format = PNG_FORMAT_RGB;
        pixels.resize(PNG_IMAGE_SIZE(image));
        if (!png_image_finish_read(&image, nullptr, pixels.data(), 0, nullptr))
            std::exit(1);
    }
};
// Local 15-entry colour dictionary. An escape nibble consumes one literal
// from the tail, so there is no second quantisation or per-frame decoding.
using Bytes = std::vector<unsigned char>;
static Bytes pack(const Bytes &pixels) {
    int freq[256]{}, inverse[256];
    std::array<unsigned char, 256> colors{};
    for (int i = 0; i < 256; ++i) {
        colors[i] = i;
        inverse[i] = 15;
    }
    for (auto c : pixels)
        ++freq[c];
    std::stable_sort(colors.begin(), colors.end(), [&](auto a, auto b) { return freq[a] > freq[b]; });
    std::vector<unsigned char> packed(colors.begin(), colors.begin() + 15);
    for (int i = 0; i < 15; ++i)
        inverse[colors[i]] = i;
    for (size_t i = 0; i < pixels.size(); i += 2)
        packed.push_back(inverse[pixels[i]] | (inverse[pixels[i + 1]] << 4));
    for (auto c : pixels)
        if (inverse[c] == 15)
            packed.push_back(c);
    return packed.size() < pixels.size() ? packed : pixels;
}
static void emit(const Bytes &pixels, bool compress) {
    auto data = compress ? pack(pixels) : pixels;
    for (size_t i = 0; i < data.size(); ++i) {
        printf("%d,", data[i]);
        if (i % 64 == 63)
            puts("");
    }
    puts("};");
}
// World, quay and shopfront share a pool of independently addressable islands.
static int nearestInk(const unsigned char *rgb) {
    int index = 1, best = INT_MAX;
    for (int i = 1; i < 256; ++i) {
        if (i % 16 == 0)
            continue;
        int dist = 0;
        for (int k = 0; k < 3; k++) {
            int diff = rgb[k] - tide::paletteRGB(i, k);
            dist += (k == 1 ? 4 : 2) * diff * diff;
        }
        if (dist < best) {
            index = i;
            best = dist;
        }
    }
    return index;
}

// Compare luminance within one diffuse ramp. Nearest RGB on the world
// palette jumps between orange and pale pink as an arm turns towards the sun.
static int skinInk(const unsigned char *rgb) {
    auto luma = [](const unsigned char *c) { return 3*c[0] + 6*c[1] + c[2]; };
    int value = luma(rgb), shade = 1;
    while (shade < 15 && 2*value >= luma(tide::skinRamp[shade]) + luma(tide::skinRamp[shade+1]))
        ++shade;
    return shade * 16;
}
static int portraitInk(const unsigned char *rgb) {
    // Keep the eye whites, dark brows, facial hair and coloured lips.
    return rgb[0] >= 76 && rgb[0] > rgb[1]+17 && rgb[1] > rgb[2]+9 &&
           5*rgb[1] > 2*rgb[0] ? skinInk(rgb) : nearestInk(rgb);
}
static void portraitMip(const Bytes &src) {
    // Four separate 64px charts become one horizontal strip. Clamp the
    // four-tap tent to each portrait, including the jaw and nape margins.
    Bytes mip;
    constexpr int weights[] = {1,2,2,1};
    for (int y=0; y<32; ++y) for (int x=0; x<128; ++x) {
        int sum[3]{};
        for (int j=0; j<4; ++j) for (int i=0; i<4; ++i) {
            int u = (x/32%2)*64 + std::clamp(2*(x%32)+i-1,0,63);
            int v = (x/64)*64 + std::clamp(2*y+j-1,0,63);
            for (int c=0; c<3; ++c)
                sum[c] += weights[i]*weights[j]*src[3*(128*v+u)+c];
        }
        unsigned char rgb[3];
        for (int c=0; c<3; ++c) rgb[c]=(sum[c]+18)/36;
        mip.push_back(portraitInk(rgb));
    }
    std::puts("static const unsigned char tile_HEAD_HALF[]={");
    emit(mip,true);
}

static Tile portCell(const char *name, int i, const Source &source) {
    int x = i % 4 * source.image.width / 4, y = i / 4 * source.image.height / 4;
    return {name,
            x + 6,
            y + 6,
            int(source.image.width / 4) - 12,
            int(source.image.height / 4) - 12,
            30,
            i == 2   ? .97f
            : i == 3 ? 1.3f
                     : 1.14f};
}
static Tile setCell(const char *name, int i) {
    return {name, i % 4 * 1254 / 4 + 5, i / 4 * 1254 / 4 + 5, 303, 303, 40, 1.17f};
}
static Bytes extract(const Source &src, Tile t) {
    const auto &image = src.image;
    const auto &pixels = src.pixels;
    int height = t.height ? t.height : t.size;
    Bytes raw;
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < t.size; x++) {
            int rgb[3] = {}, count = 0;
            for (int j = t.y + y * t.h / height; j < t.y + ((y + 1) * t.h + height - 1) / height; ++j)
                for (int i = t.x + x * t.w / t.size; i < t.x + ((x + 1) * t.w + t.size - 1) / t.size; ++i) {
                    for (int k = 0; k < 3; ++k)
                        rgb[k] += pixels[3 * (j * image.width + i) + k];
                    ++count;
                }
            for (int &channel : rgb) {
                channel = std::min(255, int(t.exposure * channel / count + 0.5f));
                raw.push_back(channel);
            }
        }
    }
    return raw;
}

// Invert the actual Blender unwrap. The source is four frontal albedos,
// while the destination has tapered jaws and space for the temples.
static Bytes unwrapPortraits(const Source &src) {
    struct Knot { int u,v,s,t; };
    Knot mesh[][3] = {
#include "../generated/head_uv.inc"
    };
    static_assert(std::size(mesh)==80);
    for (auto &tri : mesh) for (auto &k : tri)
        k.u += std::lround(16.f*std::max(0,85-k.u)/85) - std::lround(16.f*std::max(0,k.u-170)/85);
    const int width=src.image.width, size=width/2;
    assert(width==int(src.image.height) && width==2*size);
    Bytes result(128*128*3);
    for (int y=0; y<64; ++y) for (int x=0; x<64; ++x) {
        int rgb[4][3]{};
        // A small multisample kernel runs offline, including across the
        // nose and lip diagonals. Extend the closest chart into the gutter.
        constexpr int samples=6;
        for (int j=0; j<samples; ++j) for (int i=0; i<samples; ++i) {
            float u=(x+(i+.5f)/samples-1)*255/62, v=(y+(j+.5f)/samples-1)*255/62;
            float sx=0, sy=0, best=1.e9f;
            for (const auto &tri:mesh) {
                auto [a,b,c]=tri;
                float d=(b.u-a.u)*(c.v-a.v)-(b.v-a.v)*(c.u-a.u);
                assert(d!=0);
                float s=((u-a.u)*(c.v-a.v)-(v-a.v)*(c.u-a.u))/d;
                float t=((v-a.v)*(b.u-a.u)-(u-a.u)*(b.v-a.v))/d;
                float r=1-s-t, outside=-std::min({r,s,t});
                if (outside>=best) continue;
                best=outside;
                sx=(r*a.s+s*b.s+t*c.s)*.001f;
                sy=(r*a.t+s*b.t+t*c.t)*.001f;
                if (outside<=0) break;
            }
            int px=std::clamp(int(sx*size),0,size-1), py=std::clamp(int(sy*size),0,size-1);
            for (int face=0; face<4; ++face) {
                const auto *texel=src.pixels.data()+3*((py+size*(face/2))*width+px+size*(face%2));
                for (int ch=0; ch<3; ++ch) rgb[face][ch]+=texel[ch];
            }
        }
        for (int face=0; face<4; ++face) {
            auto *dst=result.data()+3*((y+64*(face/2))*128+x+64*(face%2));
            for (int ch=0; ch<3; ++ch)
                dst[ch]=std::min(255,int(.5f+rgb[face][ch]*1.02f/(samples*samples)));
        }
    }
    return result;
}

// Compose opaque materials before mip generation. Apply the same padding as
// the atlas exporter so adjacent islands cannot leak through a minified edge.
struct Laminate {
    int side;
    Bytes rgb;
    explicit Laminate(int n) : side(n), rgb(3 * n * n) {}
    void stamp(const char *name, int x, int y, int w, int h, float light = 1.f) {
        const Source src((std::string("art/baked/") + name + ".png").c_str());
        stamp(src.pixels, src.image.width, src.image.height, x, y, w, h, light);
    }
    void stamp(const Bytes &pixels, int sw, int sh, int x, int y, int w, int h, float light = 1.f) {
        assert(x >= 0 && y >= 0 && x + w <= side && y + h <= side);
        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; ++i) {
                int sum[3]{}, count = 0;
                for (int v = j * sh / h; v < ((j + 1) * sh + h - 1) / h; ++v)
                    for (int u = i * sw / w; u < ((i + 1) * sw + w - 1) / w; ++u) {
                        for (int k = 0; k < 3; ++k)
                            sum[k] += pixels[3 * (v * sw + u) + k];
                        ++count;
                    }
                for (int k = 0; k < 3; ++k)
                    rgb[3 * ((y + j) * side + x + i) + k] =
                        std::clamp(int(light * sum[k] / count + .5f), 0, 255);
            }
    }
    void jamb() {
        int w = std::max(2, side / 16);
        stamp("CEM", 0, 0, w + 1, side, 1.08f);
        stamp("IRON", w + 1, 0, 1, side, .64f);
        stamp("IRON", 0, 0, side, w + 1);
    }
    void store(const char *name, Bytes &atlas, int cell) const {
        assert(side == 48);
        png_image tile{};
        tile.version = PNG_IMAGE_VERSION;
        tile.format = PNG_FORMAT_RGB;
        tile.width = tile.height = side;
        auto file = std::string("art/baked/") + name + ".png";
        if (!png_image_write_to_file(&tile, file.c_str(), 0, rgb.data(), 0, nullptr))
            std::exit(1);
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x) {
                int i = std::clamp(y, 1, side - 2) * side + std::clamp(x, 1, side - 2);
                atlas[y * 192 + cell * side + x] = nearestInk(rgb.data() + 3 * i);
            }
    }
};
static void streetComposites(Bytes &atlas) {
    // Sign enamel is already embedded in tile_enamel. Reuse those four
    // otherwise unreachable stream cells without allocating another page.
    Laminate tile(48);
    tile.stamp("BRICK", 0, 0, 48, 48);
    tile.jamb();
    tile.store("BRICKBAY", atlas, 0);
    tile.stamp("TEAWINDOW", 0, 0, 48, 48);
    tile.stamp("WOOD", 0, 33, 48, 2);
    for (int j = 0; j < 3; ++j)
        tile.stamp("TILEGREEN", 16 * j, 35, 16, 13);
    tile.jamb();
    tile.store("TEABAY", atlas, 1);
    tile.stamp("IRON", 0, 0, 48, 48);
    tile.stamp("TRIM", 6, 4, 36, 40, .7f);
    tile.stamp("SHUT", 8, 5, 32, 37, .75f);
    tile.store("GRATING", atlas, 2);
    tile.stamp("TRIM", 0, 0, 48, 48);
    // Read both originals so a clean city bake needs no earlier --sets or --port
    // pass.
    const Source port("art/textures/port_detail.png");
    auto deck = portCell("TAPEDECK", 8, port);
    tile.stamp(extract(port, deck), deck.size, deck.size, 9, 5, 30, 38);
    auto speaker = setCell("GRATE", 2);
    auto grille = extract(Source("art/textures/story_sets.png"), speaker);
    for (int x : {2, 40})
        tile.stamp(grille, speaker.size, speaker.size, x, 8, 6, 32);
    tile.store("TAPEUNIT", atlas, 3);
}
// Generate both resident mip levels with the exact same filter as the game.
static std::array<Bytes, 48> streets;
static void bakeStreet(const char *page, Bytes &atlas, int first) {
    if (first == 32) {
        puts("static const unsigned char tile_enamel[]={");
        emit(Bytes(atlas.begin(), atlas.begin() + 192 * 48), true);
        streetComposites(atlas);
    }
    tide::AreaFilter filter;
    for (int shift : {1, 2}) {
        int side = 192 >> shift;
        Bytes mip(side * side);
        filter.reduce(atlas.data(), 192, 192, mip.data(), side, shift, 48);
        printf("static const unsigned char tile_%s_%d[]={\n", page, shift);
        emit(mip, true);
    }
    for (int id = 0; id < 16; ++id) {
        Bytes raw;
        for (int y = 0; y < 48; ++y) {
            auto row = atlas.begin() + ((id / 4) * 48 + y) * 192 + (id % 4) * 48;
            raw.insert(raw.end(), row, row + 48);
        }
        // The lightmapped room floors are needed before async streaming begins.
        if (!first && (id == 1 || id == 2)) {
            printf("static const unsigned char floor_%d[]={\n", id);
            emit(raw, true);
        }
        streets[first + id] = pack(raw);
    }
}
static void saveStreets() {
    std::ofstream data("assets/street.bin", std::ios::binary);
    std::ofstream index("generated/street.inc");
    index << "// Generated by tools/bake_tiles.cpp. QUARTER, WHARF, FRONTAGE.\n"
             "inline constexpr StreetRecord streetRecords[] = {\n";
    for (const auto &page : streets) {
        assert(!page.empty() && page.size() <= 2304);
        uint32_t hash = 2166136261u;
        for (auto byte : page)
            hash = (hash ^ byte) * 16777619u;
        index << "    {" << data.tellp() << ", " << hash << "u, " << page.size() << "},\n";
        data.write(reinterpret_cast<const char *>(page.data()), page.size());
    }
    index << "};\ninline constexpr unsigned streetFileBytes = " << data.tellp() << ";\n";
    if (!data.flush() || !index.flush())
        std::exit(1);
}
void sheet(const char *path, const std::vector<Tile> &tiles, const char *page = nullptr) {
    const int stride = tiles.front().size * 4;
    std::vector<unsigned char> atlas(page ? stride * stride : 0);
    int cell = 0;
    std::vector<unsigned char> day, dusk;
    static const Source local("art/textures/saiwan.png");
    static const Source tram("art/textures/tram.png");
    static const Source surfaces("art/textures/western-surfaces.png");
    static const Source paving("art/textures/western-paving.png");
    static const Source wear("art/textures/western-wear.png");
    // Left to right, top to bottom. Guard the shared source edges before
    // reducing to game resolution. SLABS is also used on restaurant tables.
    static constexpr std::string_view ground[] = {
        "PARQUET", "TERRAZZO", "ASPHALT", "ROAD", "SIDEWALK", "PAVERS", "OILROAD", "QUAYSTONE"};
    static constexpr float groundGain[] = {.99f,.86f,.93f,.80f,.90f,.94f,.98f,.91f};
    static constexpr std::string_view names[] = {
        "BALCONY",  "FAN",   "CAFE",   "SHUTBLUE", "FRUIT", "CRATE", "SODA", "POSTERS",
        "WORKCOAT", "SHIRT", "FLORAL", "SAILOR",   "CLOTH", "DENIM", "ZIP",  "SHOE"};
    static constexpr float gain[] = {1.12f, 1.f,   1.21f, 1.12f, 1.f,   1.12f, 1.f,   1.06f,
                                     1.35f, 1.01f, 1.11f, 1.3f,  1.08f, 1.32f, 1.23f, 1.27f};
    int complexion[4][3]{};
    const Source original(path);
    for (auto t : tiles) {
        auto it = std::find(std::begin(names), std::end(names), t.material);
        // ZIP and JACKET are opposite panels of the same canvas coat.
        // Keep both on the courier sheet so the reflective welt meets at the side.
        // The four tram quadrants fit the old static window reflection cell.
        const bool tramSheet = std::string_view(t.material) == "TRAM";
        auto surf = std::find(std::begin(ground),std::end(ground),t.material);
        int section = int(surf-std::begin(ground));
        const Source &src = section < 4 ? surfaces : section < 8 ? paving : tramSheet ? tram :
                            it == std::end(names) || std::string_view(t.material) == "ZIP" ? original : local;
        if (tramSheet) {
            t.x = t.y = 0;
            t.w = src.image.width;
            t.h = src.image.height;
            t.exposure = 1.32f;
        }
        const auto &image = src.image;
        if (section < 8) {
            t.x = section % 2 * image.width/2 + 5;
            t.y = (section/2 % 2) * image.height/2 + 5;
            t.w = image.width/2 - 10;
            t.h = image.height/2 - 10;
            t.exposure = groundGain[section];
        }
        if (&src == &local) {
            int slot = int(it - names);
            t.x = slot % 4 * image.width / 4 + 4;
            t.y = slot / 4 * image.height / 4 + 4;
            t.w = image.width / 4 - 8;
            t.h = image.height / 4 - 8;
            t.exposure = gain[slot];
        }
        assert(t.x + t.w <= int(image.width) && t.y + t.h <= int(image.height));
        bool sky = std::string_view(t.material) == "DAY" || std::string_view(t.material) == "DUSK";
        if (!page && !sky)
            printf("static const unsigned char tile_%s[]={\n", t.material);
        int height = t.height ? t.height : t.size;
        Bytes raw = std::string_view(t.material)=="HEAD" ? unwrapPortraits(src) : extract(src, t), indexed;
        // The four skin islands take their albedo from the actual unwrapped
        // portraits. Lighting and joint occlusion are applied separately.
        if (std::string_view(t.material) == "SKIN") {
            assert(complexion[0][0]);
            for (int y = 0; y < 64; ++y)
                for (int x = 0; x < 64; ++x)
                    for (int c = 0; c < 3; ++c)
                        raw[3*(y*64+x)+c] = complexion[2*(y/32)+x/32][c];
        }
        // Match opposite borders before palette quantisation, keeping the centre intact.
        // Structural decals (text, painted lines, posters) never wrap across an atlas.
        std::string_view name(t.material);
        // At street resolution retain the worn mat binding and the metal
        // frame of the grate, not just the centre of a highly minified scan.
        if (name == "DOORMAT" || name == "GULLY" || name == "KERBSTONE") {
            for (int y=0; y<height; ++y)
                for (int x=0; x<t.size; ++x) {
                    const int rim = std::min({x,y,t.size-1-x,height-1-y});
                    // U increases towards the road on both sides of the street.
                    int gain = name == "KERBSTONE" ? (x >= 20 ? 68 : x >= 17 ? 115 : 100)
                             : name == "GULLY" ? (rim <= 2 ? 65 : 116)
                             : rim <= 2 ? 55 : rim == 3 ? 135 : 106;
                    for (int k=0; k<3; ++k) {
                        auto &c = raw[3*(y*t.size+x)+k];
                        c = std::min(255,(int(c)*gain+50)/100);
                    }
                }
        }
        // Keep the broad tungsten window groups after filtering a facade
        // down from the photographic sheet. Never add single-pixel noise.
        if (name=="ESTATE" || name=="GALLERY" || name=="GODOWN" || name=="RIBBON") {
            for (size_t i=0; i<raw.size(); i+=3) {
                const int warm = std::clamp((int(raw[i])-raw[i+2]-14)*2,0,95);
                if (raw[i] > 98) {
                    raw[i] = std::min(255,raw[i]+warm);
                    raw[i+1] = std::min(255,raw[i+1]+warm/2);
                }
            }
        }
        // A box filter over a 600px scan erases nearly all the aggregate
        // once indexed. Restore local detail, never a per-tile exposure ramp.
        if (section < 8) {
            const auto original = raw;
            float strength = section == 0 ? .42f : section == 1 ? .38f :
                             section == 2 || section == 3 || section == 6 ? 1.12f : .56f;
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < t.size; ++x) {
                    auto luma = [&](int a, int b) {
                        int i = ((b+height)%height*t.size + (a+t.size)%t.size)*3;
                        return (original[i] + 2*original[i+1] + original[i+2]) / 4;
                    };
                    int delta = luma(x,y)-(luma(x-1,y)+luma(x+1,y)+luma(x,y-1)+luma(x,y+1))/4;
                    for (int k=0;k<3;++k) {
                        auto &c = raw[(y*t.size+x)*3+k];
                        c = std::clamp(int(c + std::round(strength*delta)),0,255);
                    }
                }
        }
        if (section == 2 || section == 3 || section == 6) {
            // A global 3.125 m asphalt repeat carries two worn tyre paths.
            // The cross street and the general road use quieter repair marks.
            bool tracks = section == 2;
            int w = wear.image.width/2, h = wear.image.height/2;
            Tile patch{"WEAR", (tracks ? 0 : w)+5, h+5, w-10, h-10, t.size, 1.f};
            auto mask = extract(wear, patch);
            int sum = 0;
            for (size_t i=0; i<mask.size(); i+=3)
                sum += mask[i+1];
            int base = sum / (t.size*t.size);
            for (size_t i=0; i<mask.size(); i+=3) {
                int shift = std::clamp((mask[i+1]-base)* (tracks ? 6 : 5) / 8, -14, 10);
                for (int k=0; k<3; ++k)
                    raw[i+k] = std::clamp(raw[i+k]+shift,0,255);
            }
        }
        bool seamless = section < 8;
        for (auto id :
             {"HAIR", "ROAD",  "WAKE",     "STONE",   "SIDEWALK", "BRICK",  "WALL",    "WINDOWS", "IRON",
              "SHUT",  "CEM",      "STORE",   "HULL",     "DAY",    "DUSK",    "WIND",    "DECK",
              "JADE",  "TERRAZZO", "PARQUET", "GRASS",    "GRAVEL", "GRANITE", "LEAVES",  "OFFICE",
              "TREADPLATE","PIERSTONE","TEACHIPS","RAINROAD","BEDCOVER","COUNTERTOP",
              "RIDGE", "HARBOURWATER",
              "STEPS", "CARPET",   "PLASTER", "BLINDS",   "RUST",   "CANOPY",  "BOOTH"})
            if (name == id)
                seamless = true;
        auto join = [&](int a, int b, int n, int feather) {
            for (int k = 0; k < 3; k++) {
                int x = raw[a + k], y = raw[b + k];
                int midpoint = (x + y + 1) / 2;
                raw[a + k] = (x * n + midpoint * (feather - n)) / feather;
                raw[b + k] = (y * n + midpoint * (feather - n)) / feather;
            }
        };
        // Preserve brows, eyelids and lip contours in the indexed pixel grid.
        // Blur taps are clamped to the same face, never the next UV island.
        if (name == "HEAD") {
            auto source = raw;
            for (int y = 0; y < 128; ++y)
                for (int x = 0; x < 128; ++x) {
                    auto lum = [&](int a, int b) {
                        return source[3 * (128 * std::clamp(b, y & 64, (y & 64) + 63) +
                                           std::clamp(a, x & 64, (x & 64) + 63)) +
                                      1];
                    };
                    int band =
                        lum(x, y) - (lum(x + 2, y) + lum(x - 2, y) + lum(x, y + 2) + lum(x, y - 2)) / 4;
                    for (int c = 0; c < 3; ++c) {
                        auto &v = raw[3 * (y * 128 + x) + c];
                        v = std::clamp(int(v) + band / 2 + std::min(0, lum(x, y) - 115) / 6, 0, 255);
                    }
                }
            for (int face = 0; face < 4; ++face) {
                int *tone = complexion[face];
                auto pixel = [&](int x, int y) {
                    return &raw[3*((64*(face/2)+y)*128+64*(face%2)+x)];
                };
                for (int y = 29; y < 40; ++y)
                    for (int x = 8; x < 16; ++x)
                        for (int c = 0; c < 3; ++c)
                            tone[c] += pixel(x,y)[c] + pixel(63-x,y)[c];
                for (int c = 0; c < 3; ++c)
                    tone[c] = (tone[c]+88)/176;
                // A tapered jaw widens the UV margin at the chin. Fade the
                // painted highlights out before the side and underside seams.
                for (int y=0; y<64; ++y)
                    for (int x=0; x<64; ++x) {
                        float inset = std::max({0.f, (y-51)*.56f, (10-y)*.36f});
                        float u = std::clamp(std::min({(std::min(x,63-x)-inset-5)/9.f,
                                                       (62-y)/8.f, (y-1)/6.f}), 0.f, 1.f);
                        float f = u*u*(3-2*u);
                        auto px = pixel(x,y);
                        for (int c=0; c<3; ++c)
                            px[c] = int(tone[c] + f*(px[c]-tone[c]) + .5f);
                    }
            }
        }
        if (seamless) {
            // The port islands are packed at upload time. The first and
            // last sampled texel centres are 1.5 and 28.5, not 0.5 and 29.5.
            bool inset = page || t.size == 30 || t.size == 24;
            int feather = name == "DAY" || name == "DUSK" ? 10 : name == "ROAD" || name == "ASPHALT" || name == "WAKE" ? 5 : 3;
            for (int y = 0; y < height; y++)
                for (int i = 0; i < feather; i++)
                    join((t.size * y + i) * 3, (t.size * y + t.size - 1 - i) * 3,
                         inset ? std::max(0, i - 1) : i, feather);
            if (name != "HAIR" && name != "DAY" && name != "DUSK" && name != "WIND" && name != "STORE" && name != "HULL" &&
                name != "CEM")
                for (int x = 0; x < t.size; x++)
                    for (int i = 0; i < feather; i++)
                        join((t.size * i + x) * 3, (t.size * (height - 1 - i) + x) * 3,
                             inset ? std::max(0, i - 1) : i, feather);
        }
        // These cells depict complete wall bays. Keep the pier and
        // lintel on their UV island at every level of detail.
        if (name == "ROLLER" || name == "TAILOR" || name == "HERBS" ||
            name == "ROAST" || name == "SHUTBLUE" || name == "CAFE" || name == "STORE") {
            Laminate tile(t.size);
            tile.rgb.swap(raw);
            tile.jamb();
            tile.rgb.swap(raw);
        }
        // Paint, brightwork and rubber have different highlight widths.
        // Bake only the shallow panel curvature and road dirt here. The
        // view-dependent highlight stays on the model in the renderer.
        const bool panel = name=="PAINT" || name=="GOLD" || name=="IVORY" || name=="TEAL" ||
            name=="TAXIDOOR" || name=="VANDOOR" || name=="CITYDOOR" || name=="WAGONDOOR" ||
            name=="BUSSIDE" || name=="LORRYSIDE" || name=="BED";
        const bool hub = name=="RIM" || name=="STEELHUB";
        const bool trim = name=="NOSE" || name=="REAR" || name=="CITYNOSE" || name=="WAGONNOSE" ||
            name=="BUSNOSE" || name=="LORRYNOSE" || name=="TRUCKFRONT" || name=="VANBACK" ||
            name=="CITYBACK" || name=="WAGONBACK" || name=="BUSBACK" || name=="LORRYBACK" || name=="TAILGATE";
        if (panel || hub || trim) {
            auto ridge = [](float x) { return std::max(0.f, 1.f - std::abs(x)); };
            for (int y=0; y<height; ++y)
                for (int x=0; x<t.size; ++x) {
                    float v = (y+.5f)/height;
                    if (name=="PAINT") v = (y%64+.5f)/64;
                    float gain=1.f, light=0.f, dust=0.f;
                    if (panel) {
                        float crown = ridge((v-.19f)/.175f);
                        dust = std::max(0.f,(v-.69f)*3.1f);
                        gain += .105f*crown - .09f*ridge((v-.73f)/.22f) - .16f*dust;
                        light = 9*crown*crown + 4*ridge((v-.58f)/.15f);
                    } else if (hub) {
                        float radius = std::hypot((x+.5f)/t.size-.5f,v-.5f);
                        light = 22*ridge((radius-.32f)/.029f) + 9*ridge((radius-.17f)/.048f);
                        gain -= .21f*ridge((radius-.365f)/.035f) + .09f*ridge((radius-.465f)/.04f);
                    } else {
                        gain += .10f*ridge((v-.18f)/.18f) - .12f*ridge((v-.89f)/.16f);
                        light = 6*ridge((v-.6f)/.12f);
                    }
                    for (int c=0;c<3;++c) {
                        auto &k = raw[3*(y*t.size+x)+c];
                        k = std::clamp(int(k*gain + light + dust*(10.f-2.f*c) + .5f),0,255);
                    }
                }
        }
        if (sky)
            (name == "DAY" ? day : dusk) = raw;
        for (int y = 0; !sky && y < height; ++y) {
            for (int x = 0; x < t.size; ++x) {
                const auto *rgb = raw.data() + 3 * (y * t.size + x);
                int index = name=="HEAD" ? portraitInk(rgb) : name=="SKIN" ? skinInk(rgb) : nearestInk(rgb);
                if (page) {
                    int x0 = cell % 4 * t.size, y0 = cell / 4 * t.size;
                    atlas[(y0 + y) * stride + x0 + x] = index;
                } else
                    indexed.push_back(index);
            }
        }
        if (!page && !sky) {
            // Mip inputs and composited UI layers stay randomly addressable.
            bool direct = name == "DASH" || name == "STEREO" || name == "NEON" || name == "HAIR" || name == "RACER" || name == "HARBOURCOAT" || name == "KITBAG" || name == "HATCHPLATE" || name == "RIM" || name == "NOSE" || name == "REAR" || name == "SKIN" || name == "GLASS" || name == "NUM" || name == "NOTICE" || name == "PANEL" ||
                          name.find("_FACE") != name.npos || name.find("_FRAME") != name.npos;
            assert(indexed.size() % 2 == 0);
            emit(indexed, !direct);
            if (name=="HEAD") portraitMip(raw);
        }
        png_image tile{};
        tile.version = PNG_IMAGE_VERSION;
        tile.format = PNG_FORMAT_RGB;
        tile.width = t.size;
        tile.height = height;
        std::string file = std::string("art/baked/") + t.material + ".png";
        if (!png_image_write_to_file(&tile, file.c_str(), 0, raw.data(), 0, nullptr))
            std::exit(1);
        ++cell;
    }
    if (!day.empty()) {
        // A pixel keeps the same index throughout the day. Cluster the two
        // exposures together, so neither end of the blend inherits the
        // coarse material ramps or needs a runtime texture upload.
        constexpr int width = 512, height = 64, count = width * height;
        assert(day.size() == 3 * count && dusk.size() == day.size());
        using Pair = std::array<int, 6>;
        std::vector<Pair> pixels(count);
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                for (int c = 0; c < 6; ++c) {
                    const auto &src = c < 3 ? day : dusk;
                    // Binomial filter across the page boundary, with clamped
                    // poles. Preserve the matching outermost seam texels.
                    int sum = 0;
                    constexpr int taps[] = {1, 4, 6, 4, 1};
                    for (int j = -1; j <= 1; ++j)
                        for (int i = -2; i <= 2; ++i) {
                            int row = std::clamp(y + j, 0, height - 1);
                            int col = (x + i + width) % width;
                            sum += src[3 * (row * width + col) + c % 3] * taps[2+i] * (j ? 1 : 2);
                        }
                    pixels[y * width + x][c] = (sum + 32) / 64;
                }
        for (int row = 0; row < count; row += width)
            pixels[row + width - 1] = pixels[row];

        // Deterministic farthest-point seeds, then Lloyd refinement.
        std::array<Pair, 256> colors{};
        std::vector<int> error(count, INT_MAX), ids(count);
        auto assign = [&](int k) {
            for (int i = 0; i < count; ++i) {
                int d = 0;
                for (int c = 0; c < 6; ++c) {
                    int diff = pixels[i][c] - colors[k][c];
                    d += diff * diff * (c % 3 == 1 ? 2 : 1);
                }
                if (d < error[i]) {
                    error[i] = d;
                    ids[i] = k;
                }
            }
        };
        for (int k = 0; k < 256; ++k) {
            colors[k] = pixels[std::max_element(error.begin(), error.end()) - error.begin()];
            assign(k);
        }
        for (int pass = 0; pass < 5; ++pass) {
            std::array<Pair, 256> sums{};
            int n[256] = {};
            for (int i = 0; i < count; ++i) {
                ++n[ids[i]];
                for (int c = 0; c < 6; ++c)
                    sums[ids[i]][c] += pixels[i][c];
            }
            std::fill(error.begin(), error.end(), INT_MAX);
            for (int k = 0; k < 256; ++k) {
                if (n[k])
                    for (int c = 0; c < 6; ++c)
                        colors[k][c] = (sums[k][c] + n[k] / 2) / n[k];
                assign(k);
            }
        }
        puts("static const uint8_t skyPixels[]={");
        for (int n = 0; n < count; ++n) {
            int i = ((n / 256) % 64) * width + (n / 16384) * 256 + n % 256;
            printf("%d,", ids[i]);
            if (n % 128 == 127)
                puts("");
        }
        puts("};\nstatic const uint8_t skyColors[][6]={");
        for (auto &pair : colors) {
            printf("{");
            for (int channel : pair)
                printf("%d,", channel);
            puts("},");
        }
        puts("};");
    }
    if (page) {
        assert(cell == 16);
        Bytes padded;
        for (int y = 0; y < stride; y++) {
            for (int x = 0; x < stride; x++) {
                // Duplicate the first and last texels into the one-pixel gutter.
                const int w = stride / 4;
                int X = x / w * w + std::clamp(x % w, 1, w - 2);
                int Y = y / w * w + std::clamp(y % w, 1, w - 2);
                padded.push_back(atlas[Y * stride + X]);
            }
        }
        std::string_view key(page);
        int first = key == "QUARTER" ? 0 : key == "WHARF" ? 16 : key == "FRONTAGE" ? 32 : -1;
        if (first >= 0) {
            assert(stride == 192);
            bakeStreet(page, padded, first);
        } else {
            printf("static const unsigned char tile_%s[]={\n", page);
            emit(padded, false);
        }
    }
}
#include "bake_actor.hpp"
#include "bake_coach.hpp"
int main(int argc, char **argv) {
    std::filesystem::create_directories("art/baked");
    puts("// Generated by tools/bake_tiles.cpp");
    if (argc == 2 && std::string_view(argv[1]) == "--coach") { bakeCoach(); return 0; }
    if (argc > 1 && std::string_view(argv[1]) == "--actor") {
        if (argc != 4) { std::fputs("--actor needs a model and detail.png\n", stderr); return 2; }
        bakeActor(argv[2], argv[3]);
        return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--shore") {
        const char *path = "art/textures/kowloon.png";
        const Source source(path);
        const char *names[] = {"ESTATE", "RIBBON", "CURTAINWALL", "GALLERY",
                               "GODOWN", "SEAWALL", "RIDGE", "HARBOURWATER"};
        const int w = source.image.width / 4, h = source.image.height / 2;
        std::vector<Tile> pieces;
        for (int i = 0; i < 8; ++i)
            pieces.push_back({names[i], (i % 4) * w + 6, (i / 4) * h + 6, w - 12, h - 12, 24,
                              i == 6 ? .92f : i == 7 ? 1.1f : 1.26f});
        sheet(path, pieces);
        return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--port") {
        const char *names[] = {"TREADPLATE", "PIERSTONE", "TEACHIPS", "RAINROAD", "IRONGATE", "WALKUP", "FERRYCAB", "AWNINGSTRIPE", "TAPEDECK", "DAMPFORM", "MEDBAG", "BEDCOVER", "FUSEBOARD", "TUNER", "COUNTERTOP", "WHEELDOOR"};
        const char *path="art/textures/port_detail.png";
        const Source source(path);
        std::vector<Tile> pieces;
        for(int i=0;i<16;i++)
            pieces.push_back(portCell(names[i],i,source));
        sheet(path,pieces);
        return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--sets") {
        const char *names[] = {"RIVETS",    "STRIPE",  "GRATE",   "SWITCHBOARD", "GLAZE",   "CROCKERY",
                               "REEDGLASS", "FORMICA", "CURTAIN", "FIRSTAID",    "BINDERS", "TOOLS",
                               "LOUVRES",   "DOCKETS", "PRODUCE", "TENEMENT"};
        std::vector<Tile> pieces;
        for (int i = 0; i < 16; ++i)
            pieces.push_back(setCell(names[i], i));
        sheet("art/textures/story_sets.png", pieces);
        return 0;
    }
    if (argc>1 && std::string_view(argv[1])=="--night") {
        sheet("art/textures/nightcast.png",{{"HARBOURCOAT",4,4,619,619,48,1.27f},
            {"RACER",631,4,619,619,48,1.18f},{"KITBAG",4,631,619,619,48,1.08f},
            {"HATCHPLATE",631,631,619,619,48,1.18f}});
        return 0;
    }
    sheet("art/textures/brushed-hair.png", {{"HAIR", 0, 0, 1254, 1254, 64, 1.36f}});
    sheet("art/textures/frontage.png", {{"ASPHALT", 6, 633, 300, 300, 64, 1.02f}});
    sheet("art/textures/harbor.png", {{"ROAD", 1, 1, 624, 624, 64, 1.15f},
                                      {"WALL", 628, 1, 625, 625, 128, 1.12f},
                                      {"CEM", 1, 629, 625, 624, 64, 1.06f},
                                      {"SHUT", 629, 628, 624, 625, 64, 1.18f}});
    sheet("art/textures/courier.png", {{"JACKET", 1, 1, 624, 624, 64, 1.32f},
                                       {"ZIP", 629, 1, 624, 624, 64, 1.32f},
                                       {"DENIM", 1, 630, 624, 623, 64, 1.27f}});
    sheet("art/textures/portrait-sources.png",
          {{"HEAD", 0, 0, 1254, 1254, 128, 1.02f}, {"SKIN", 0, 0, 1254, 1254, 64, 1.02f}});
    sheet("art/textures/coupe.png", {{"REAR", 1, 1, 1252, 310, 64, 1.16f},
                                     {"NOSE", 1, 315, 1252, 310, 64, 1.20f},
                                     {"RIM", 1, 628, 624, 625, 64, 1.30f}});
    sheet("art/textures/bodywork.png", {{"PAINT", 0, 0, 1254, 1254, 128, 1.16f}});
    sheet("art/textures/lacquer.png", {{"GLASS", 630, 3, 620, 620, 64, 1.56f},
                                       {"WAKE", 3, 631, 620, 620, 64, 1.29f},
                                       {"CAB", 630, 631, 620, 620, 64, 1.16f}});
    sheet("art/textures/port.png", {
                                       {"TAPE", 3, 3, 307, 307, 64, 0.990f},
                                       {"IRON", 316, 3, 307, 307, 64, 1.060f},
                                       {"HULL", 630, 3, 307, 307, 64, 1.060f},
                                       {"WIND", 3, 316, 307, 307, 64, 1.060f},
                                       {"LAMP", 943, 316, 307, 307, 64, 1.060f},
                                       {"NUM", 3, 630, 307, 307, 64, 1.060f},
                                       {"NOTICE", 316, 630, 307, 307, 64, 1.060f},
                                       {"TRIM", 630, 630, 307, 307, 64, 1.060f},
                                       {"DECK", 943, 630, 307, 307, 64, 1.060f},
                                       {"CRANE", 3, 943, 307, 307, 64, 1.060f},
                                       {"BLACK", 630, 943, 307, 307, 64, 1.060f},
                                       {"CLOTH", 943, 943, 307, 307, 64, 1.060f},
                                   });
    sheet("art/textures/district.png", {
                                           {"BRICK", 316, 3, 307, 307, 64, 1.060f},
                                           {"STORE", 630, 3, 307, 307, 128, 1.320f},
                                           {"CURB", 962, 29, 269, 47, 64, 1.060f},
                                           {"WINDOWS", 3, 316, 307, 307, 128, 1.060f},
                                           {"TYRE", 316, 316, 307, 307, 64, 1.060f},
                                           {"SHOE", 630, 316, 307, 307, 64, 1.060f},

                                           {"WOOD", 316, 630, 307, 307, 64, 1.060f},
                                           {"STONE", 630, 630, 307, 307, 64, 1.060f},
                                           {"SIDEWALK", 943, 630, 307, 307, 64, 1.060f},
                                       });
    // Independent UV islands. These fit in the unused margins of the two
    // room charts, so they need neither streaming requests nor another slot.
    {
        const char *path = "art/textures/western-shops.png";
        const Source source(path);
        const int w = source.image.width/3, h = source.image.height/3;
        const char *names[] = {"KERBSTONE","GULLY","DOORMAT","SILL","JADETOP",
                               "CALENDAR","CHOPSTICKS","RICEDISH","TEACUP"};
        const float exposure[] = {.91f,1.16f,1.03f,.96f,.92f,.97f,1.14f,1.04f,1.04f};
        std::vector<Tile> pieces;
        for (int i=0; i<9; ++i)
            pieces.push_back({names[i], i%3*w+4, i/3*h+4, w-8,h-8,24,exposure[i]});
        sheet(path, pieces);
    }
    // The street composite recipes read the base tiles baked above.
    std::ifstream layout("tools/atlases.txt");
    assert(layout);
    std::string page, name;
    int side;
    while (layout >> page >> name >> side) {
        std::array<std::string, 16> names;
        std::vector<Tile> cells;
        for (int i = 0; i < 16; i++) {
            layout >> names[i];
            assert(!names[i].empty());
            int x = i % 4, y = i / 4;
            cells.push_back({names[i].c_str(), x * 1254 / 4 + 4, y * 1254 / 4 + 4, 305, 305, side,
                             page == "FLEET" ? 1.22f : 1.14f});
        }
        sheet(("art/textures/" + name + ".png").c_str(), cells, page.c_str());
    }
    saveStreets();
    sheet("art/textures/signs.png", {{"NEON", 0, 0, 1254, 1254, 128, 1.10f}});
    sheet("art/textures/plates.png", {{"PAUSE_FRAME", 0, 0, 627, 627, 104, 1.34f, 72},
                                      {"MAP_FRAME", 627, 0, 627, 627, 92, 1.35f, 48},
                                      {"RADIO_FRAME", 0, 627, 627, 627, 160, 1.34f, 48},
                                      {"SHOP_FRAME", 627, 627, 627, 627, 104, 1.25f, 72}});
    sheet("art/textures/portraits.png", {{"CAFE_FACE", 3, 3, 620, 620, 48, 1.29f},
                                         {"DOCK_FACE", 630, 3, 620, 620, 48, 1.23f},
                                         {"SHOP_FACE", 3, 630, 620, 620, 48, 1.25f},
                                         {"HERO_FACE", 630, 630, 620, 620, 48, 1.23f}});
    sheet("art/textures/cockpit.png", {{"DASH", 14, 70, 1226, 540, 56, 1.65f, 22},
                                        {"STEREO", 2, 660, 1250, 590, 56, 1.55f, 22}});
    sheet("art/textures/hud.png", {{"PANEL", 0, 314, 1254, 627, 192, 1.04f, 96}});
    sheet("art/textures/horizon.png",
          {{"DAY", 0, 0, 1536, 511, 512, 1.f, 64}, {"DUSK", 0, 513, 1536, 511, 512, 1.05f, 64}});
}
