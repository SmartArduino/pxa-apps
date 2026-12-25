#pragma once
#include <pxa/game.hpp>
#include <algorithm>
#include "../harbour3d/include/harbour3d/glyph.hpp"
#include "../harbour3d/include/harbour3d/icon.hpp"
#include "../harbour3d/include/harbour3d/panel.hpp"
namespace tide {
// Indexed panorama uses a dedicated light row. The fog ramps start at 40.
inline constexpr int skyLight = 39, brightest = skyLight - 1;
namespace mist {
inline constexpr int steps = 6, shadow = skyLight+1, mid = shadow+steps,
                     sun = mid+steps, road = sun+steps;
static_assert(road + steps == 64);
// Between unlit asphalt (8) and the mean of shaded and sunlit pavement (20).
constexpr int pavement(int skyStep) { return 8 + (12*skyStep + 8)/16; }
} // namespace mist
// The first 160 x 200 texels belong to the continuous floor chart.
// Its two mips end at (240,100) and (200,150). The remaining L-shape
// fits a 3 x 2 grid of contact details, including two independent mips.
struct ShopIsland {
    static constexpr int width = 240, height = 200, size = 24;
    static constexpr int start = 7 * size;
    static constexpr int x(int i, int level) {
        return (level ? 200 : 160) + (i % 3) * (size >> level);
    }
    static constexpr int y(int i, int level) {
        return (level == 0 ? 150 : level == 1 ? 100 : 124) + i / 3 * (size >> level);
    }
};
enum Material : uint8_t {
    CEM,
    SHUT,
    ROAD,
    TAPE,
    IRON,
    PAINT,
    HULL,
    PANEL,
    WAKE,
    WIND,
    MOTOR,
    CAB,
    GLASS,
    LAMP,
    NUM,
    NOTICE,
    TRIM,
    DECK,
    CRANE,
    FLEET,
    BLACK,
    CLOTH,
    WHARF,
    WALL,
    BRICK,
    STORE,
    CURB,
    WINDOWS,
    HEAD,
    TYRE,
    JACKET,
    SHOE,
    NEON,
    DETAIL,
    WOOD,
    STONE,
    SIDEWALK,
    ZIP,
    FRONTAGE,
    DENIM,
    ASPHALT,
    QUARTER,
    COUNT,
    FONT = COUNT,
    MAP,
    SKYLINE,
    DISTANT,
    SHADOW,
    FONT2,
    NOSE,
    REAR, // The two original fascia tiles share the bottom of DISTANT.
    RIM,  // Below the original glass tile.
    HARBOURCOAT,
    RACER,
    KITBAG,
    HATCHPLATE,
    HAIR, // One 64x64 island below the vehicle glass and rim.
    RIVETS,
    STRIPE,
    GRATE,
    SWITCHBOARD,
    GLAZE,
    CROCKERY,
    REEDGLASS,
    FORMICA,
    CURTAIN,
    FIRSTAID,
    BINDERS,
    TOOLS,
    LOUVRES,
    DOCKETS,
    PRODUCE,
    TENEMENT,
    TREADPLATE,
    PIERSTONE,
    TEACHIPS,
    RAINROAD,
    IRONGATE,
    WALKUP,
    FERRYCAB,
    AWNINGSTRIPE,
    TAPEDECK,
    DAMPFORM,
    MEDBAG,
    BEDCOVER,
    FUSEBOARD,
    TUNER,
    COUNTERTOP,
    WHEELDOOR,
    ESTATE,
    RIBBON,
    CURTAINWALL,
    GALLERY,
    GODOWN,
    SEAWALL,
    RIDGE,
    HARBOURWATER,
    DASH, STEREO,
    SKIN, // Mesh-only alias. Skin samples occupy the lower band of SHADOW.
    COACH0, COACH1, COACH2, COACH3, COACH4, COACH5, COACH6, COACH7,
    ALLOYDISC, STEELDISC, INNERDISC, GRIPCOVER
};
inline constexpr int coachSide = 72, coachWidth = 3*coachSide;
inline constexpr int wheelSide = 60, motorHeight = 192+wheelSide;
static_assert(FONT2 < 48);
inline constexpr int panelHeight = 232 + 22;
// The face page keeps its original 128-square region. Two columns next
// to the portraits and two rows underneath carry the physical set pieces.
inline constexpr int castPageSize = 208;
constexpr int setU(int i) {
    return i < 6 ? 128 + 40 * (i % 2) : 40 * ((i - 6) % 5);
}
constexpr int setV(int i) {
    return i < 6 ? 40 * (i / 2) : 128 + 40 * ((i - 6) / 5);
}
// The shadow page also holds skin (left 64x64), then two rows of
// light sprites (right) and one row of depth-tested surface masks.
// Two columns of 30px islands alongside the shadow masks. The 1.5px
// UV inset keeps precision loss at grazing angles inside each island.
inline constexpr int portSize = 30, shadowWidth = 128 + 2 * portSize, shadowHeight = 244;
constexpr int portU(int cell) {
    return 128 + (cell % 2) * portSize;
}
constexpr int portV(int cell) {
    return (cell / 2) * portSize;
}
enum Effect { NeonRed, Sodium, IceBlue, Sunset, WetRed, WetGold, WetBlue, Vapour };
constexpr int effectX(Effect id) {
    return id < WetRed ? 64 + (id % 2) * 32 : (id - WetRed) * 32;
}
constexpr int effectY(Effect id) {
    return id < WetRed ? 148 + id / 2 * 32 : 212;
}
inline constexpr int tileSize(Material t) {
    return t == QUARTER || t == WHARF || t == MOTOR || t == FRONTAGE            ? 192
           : t == HEAD || t == FLEET || t == DETAIL                             ? 128
           : t == WALL || t == PAINT || t == NEON || t == WINDOWS || t == STORE ? 128
           : t == PANEL                                                         ? 192
                                                                                : 64;
}
// Half-resolution pages for single-tile facades, posters and signs.
struct FilterPage {
    Material source;
    int x, y;
    Material atlas = DISTANT;
};
inline constexpr FilterPage filtered[] = {{QUARTER, 0, 0}, {DETAIL, 96, 0}, {NOTICE, 96, 64},
                                          {NUM, 128, 64},  {HULL, 64, 96},  {WIND, 96, 96},
                                          {TRIM, 128, 96}};
inline constexpr int filterWidth = 224, filterHeight = 192;
// The three right-hand rectangles share an upload with the glass, rim
// and hair islands. Only the top 96 rows of PANEL contain street signs.
// The harbour shares the right margin of the sign/vehicle page. Whole
// and half size islands are disjoint, including their own edge texels.
inline constexpr int shoreSize = 24, shoreStart = 160,
                     detailWidth = shoreStart + shoreSize + shoreSize / 2, detailHeight = 208;
// Four separate 32px faces, hair and wheel. Keep the harbour UVs above
// this strip independent of the physical upload height.
inline constexpr int detailRows = detailHeight + 32;
// Static contact oval in the gap below the hair chart on GLASS.
inline constexpr int contactU=16, contactV=192, contactW=32, contactH=16;
static_assert(contactU+contactW<=64 && contactV+contactH<=detailHeight);
// The original tyre remains in the top left 64x64. Two coalesced
// 128x124 garment strips sit beside it, with two 64px hair charts below.
inline constexpr int actorWidth = 192, actorHeight = 248;
inline constexpr int wardrobeWidth = 224, wardrobeHeight = 216;
// Between the 64px NEON mip and the harbour plates.
inline constexpr int vinylX = 128, vinylY = 96, vinylSide = 32;
inline constexpr int haloSide = 16;
constexpr int haloU(Effect color) { return vinylX + (color % 2) * haloSide; }
constexpr int haloV(Effect color) { return vinylY + vinylSide + (color / 2) * haloSide; }
// Tail lens in the unused fourth halo cell.
inline constexpr int lensU=haloU(Sunset), lensV=haloV(Sunset);
static_assert(vinylX+vinylSide<=shoreStart && lensV+16<=160 && lensU>=haloU(IceBlue)+haloSide);
constexpr int shoreU(bool half) {
    return shoreStart + (half ? shoreSize : 0);
}
constexpr int shoreV(int cell, bool half) {
    int span = half ? shoreSize / 2 : shoreSize;
    return cell < 4 ? cell * span : detailHeight - (8 - cell) * span;
}
// Reuse the gap between the upper and lower rows of harbour mips.
inline constexpr int streakU=shoreU(true), streakV=shoreV(3,true)+shoreSize/2,
                     streakWidth=12,streakHeight=56;
static_assert(streakU+streakWidth<=detailWidth && streakV+streakHeight<=shoreV(4,true));
inline constexpr FilterPage signMips[] = {
    {FRONTAGE, 64, 0, GLASS}, {NEON, 64, 96, GLASS}, {PANEL, 64, 160, GLASS}};
constexpr const FilterPage *filterPage(Material t) {
    switch (t) {
    case FRONTAGE: return signMips;
    case NEON: return signMips + 1;
    case PANEL: return signMips + 2;
    default:
        for (const auto &page : filtered)
            if (page.source == t)
                return &page;
        return nullptr;
    }
}
// Keep the 48-slot device limit. These nine non-tiling originals share
// one page. BLACK stays at (0,0) for the phone cord and tail-light gaskets.
inline constexpr Material packedTiles[] = {BLACK, CLOTH, SHOE, JACKET, DENIM, ZIP, HULL, WIND, CURB};
inline constexpr int packedSize = 192;
constexpr int packedIndex(Material m) {
    switch (m) {
    case BLACK: return 0;
    case CLOTH: return 1;
    case SHOE: return 2;
    case JACKET: return 3;
    case DENIM: return 4;
    case ZIP: return 5;
    case HULL: return 6;
    case WIND: return 7;
    case CURB: return 8;
    default: return -1;
    }
}
// A repeating image needs its own wrap period, including across negative UVs.
// Slot names in this table refer to the physical bindings freed above.
struct RepeatFilter {
    Material source, slot;
    int shift;
};
inline constexpr RepeatFilter repeats[] = {
    {ROAD, CLOTH, 1}, {ASPHALT, SHOE, 1}, {CEM, JACKET, 1}, {WALL, DENIM, 2},
    {IRON, ZIP, 2}, {TAPE, HULL, 2}, {DECK, WIND, 2}};
inline constexpr Material farPage = CURB;
// Keep the smallest ferry tiles next to the wrap seam. Their signed
// perspective coordinates must stay small even when the atlas grows.
inline constexpr int farWidth = 192, farSignY = 96, farSignRows = 72;
inline constexpr int farDetailY = farSignY + farSignRows, farRows = farDetailY + 64, farHeight = farRows + 16;
inline constexpr int packedHeight=packedSize+56, neonWidth=224, neonHeight=216;
struct Fascia {
    Material page;
    int x, y, width, height;
    static constexpr int iceHouse = 4;
    static constexpr Fascia street(bool small) {
        return small ? Fascia{NOTICE,112,210,56,14} : Fascia{NOTICE,0,210,112,26};
    }
    static constexpr Fascia close(int id) {
        if (id==iceHouse) return {BLACK,0,packedSize,192,56};
        if (id>=8) return {farPage,(id%2)*96,farSignY+(id-8)/2*36,96,36};
        const int cell=id-(id>4);
        return cell<5 ? Fascia{NEON,128,cell*40,96,40} : Fascia{NEON,0,128+(cell-5)*40,96,40};
    }
};
inline constexpr int dialWidth=200, dialHeight=236;
// Match alpha stamps to the surface, including non-integral safe areas.
inline uint16_t hudPixels(int d, float unit, int cap) {
    return uint16_t(std::clamp(int(d * unit + .5f), 1, cap));
}
// Shared page. The chart occupies its own rectangle, including at the
// shoreline. All auxiliary masks are outside the chart's bilinear footprint.
inline constexpr int chartWidth=196, chartHeight=152, mapStride=244, mapRows=200;
inline constexpr int chipU=chartWidth, chipV=0, chipSide=24;
inline constexpr int beamU = chipU, beamV = chipV + chipSide, beamWidth = 48, beamRows = 24;
inline constexpr int bearingY=beamV+beamRows, plateSide=48;
inline int bearingCache[2]={-1,-1};
inline harbour3d::NineSlice bezel(float unit) {
    int side=hudPixels(24,unit,plateSide);
    return {side, std::min((side-1)/2,int(side*.46f))};
}
// Every source cell is an exact multiple of the filter width, so averaging
// never mixes adjacent shop fronts or text from two different signs.
struct SmallPage {
    Material source;
    int x, y, shift;
    constexpr SmallPage(Material m, int u, int v, int level)
        : source(m), x(u), y(v < farSignY ? v : v + farSignRows), shift(level) {}
    constexpr int buildRow() const { return y < farSignY ? y : y - farSignRows; }
};
inline constexpr SmallPage smallPages[] = {
    {WHARF, 0, 0, 1}, {FRONTAGE, 96, 0, 2}, {QUARTER, 144, 0, 2},
    {WHARF, 96, 48, 2}, {MOTOR, 144, 48, 2}, {DETAIL, 0, 96, 2}, {NEON, 32, 96, 2},
    {CURB, 64, 96, 2}, {CRANE, 80, 96, 2}, {LAMP, 64, 112, 2}, {STONE, 80, 112, 2},
    {FLEET, 96, 96, 1}, {WOOD, 160, 96, 1}, {TRIM, 160, 128, 2}, {WIND, 176, 128, 2},
    {HULL, 160, 144, 2}, {SHUT, 176, 144, 2}, {STORE, 0, 128, 2}, {PAINT, 32, 128, 2}, {FLEET, 64, 128, 2}};
static_assert([] {
    for (unsigned i = 0; i < std::size(packedTiles); ++i)
        if (packedIndex(packedTiles[i]) != int(i) || tileSize(packedTiles[i]) != 64)
            return false;
    for (unsigned i = 0; i < std::size(smallPages); ++i) {
        auto p = smallPages[i];
        int n = tileSize(p.source) >> p.shift;
        if (p.x + n > farWidth || p.y + n > farRows || (p.y < farDetailY && p.y+n > farSignY))
            return false;
        for (unsigned j = 0; j < i; ++j) {
            auto q = smallPages[j];
            int m = tileSize(q.source) >> q.shift;
            if (p.x < q.x + m && p.x + n > q.x && p.y < q.y + m && p.y + n > q.y)
                return false;
        }
    }
    return true;
}());
struct Glyph {
    char32_t id;
    uint8_t coverage[102];
};
#include "font.inc"
#include "generated/controls.inc"
// NOTICE top-left stays reserved for notice boards and the three dial
// stencils. The rest holds exact-size coverage for controls and chart marks.
struct HudCell {
    int x, y, size;
    static constexpr int backing=16;
    static constexpr HudCell badge(int id, int design) {
        if (design==4) id = id==backing ? 18 : 17;
        return design==7 ? HudCell{id%9*14,182+id/9*14,14}
                         : HudCell{id%7*18,128+id/7*18,18};
    }
    static constexpr HudCell button(int id) {
        return {128+id%3*24,id/3*24,24};
    }
    static constexpr HudCell prompt(int id) {
        return {id%6*20,68+id/6*20,20};
    }
};
static_assert(std::size(chartMask)==HudCell::backing && std::size(controlMask)==24);
static_assert(HudCell::button(23).x+24<=dialWidth && HudCell::button(23).y+24<=dialHeight);
static_assert(HudCell::badge(HudCell::backing,7).y+14<=Fascia::street(false).y);
static_assert(Fascia::street(false).y+Fascia::street(false).height <= dialHeight &&
              Fascia::street(true).x+Fascia::street(true).width <= dialWidth);
inline constexpr int cell = 10, cols = 6, atlasRows = 11, glyphsPerPage = cols * atlasRows;
constexpr harbour3d::GlyphPair fontLayout(int scale) {
    return scale == 1 ? harbour3d::GlyphPair{10,10} : harbour3d::GlyphPair{18,17};
}
void beginText();
int fontSlot(int index);
bool fontChanged();
pxa::Result<void> flushFont(pxa::game::Renderer &, std::span<std::byte>, int scale);
inline constexpr int glyphIndex(char32_t ch) {
    int lo = 0, hi = std::size(glyphs);
    while (lo < hi) {
        int i = (lo + hi) / 2;
        if (glyphs[i].id < ch)
            lo = i + 1;
        else
            hi = i;
    }
    return lo < int(std::size(glyphs)) && glyphs[lo].id == ch ? lo : 0;
}
// Sky fringe, distant silhouettes and the clear colour share this ramp.
inline uint16_t mistColor(int step, int rain = 0) {
    int r = 28 + (step * 117 + 8) / 16, g = 39 + (step * 120 + 8) / 16, b = 67 + (step * 111 + 8) / 16;
    // A colder, lighter horizon at night and dark overcast in daytime.
    r += (4 - step) * rain;
    g += (5 - step) * rain;
    b += (2 - step) * rain;
    return uint16_t(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}
void syncSky(pxa::game::Renderer &, std::span<std::byte>, float daylight, int &previous, int rain);
pxa::Result<void> upload(pxa::game::Renderer &, std::span<std::byte>, int scale = 2, float unit = 0);
} // namespace tide
