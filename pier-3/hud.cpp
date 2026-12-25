#include "scene.hpp"
#include "journal.hpp"
#include "navigation.hpp"
#include <pxa/input.hpp>
#include <pxa/game_upload.hpp>
#include <string_view>
#include <cassert>
namespace tide {
namespace {
using pxa::game::Frame;
using pxa::game::Sprite;
using Text = std::u32string_view;
// Enamel navy, brass numerals, sea glass and ivory type.
constexpr uint16_t ink = 0x08e4, enamel = 0x1127, gold = 0xfe48, paper = 0xffdb, mint = 0x8f17,
                   rust = 0xeaa4, line = 0x534c;
// Use half-cells to match the sprite advance. Keep short final pairs together
// at a natural pause without taking a third row away from the picture.
constexpr size_t captionEnd(Text s, bool english) {
    constexpr int capacity = 150 / (cell / 2);
    int width = 0;
    size_t fit = 0;
    for (char32_t c : s) {
        width += c < 128 ? 1 : 2;
        if (width <= capacity)
            ++fit;
        if (width > 2 * capacity + 1)
            break;
    }
    if (fit == s.size())
        return fit;
    constexpr Text stops = U"。？！…；.!?";
    constexpr Text commas = U"，、：,";
    int left = 0, best = 1000;
    size_t last = 0, split = 0;
    for (size_t i = 1; i <= fit; ++i) {
        char32_t prev = s[i - 1], next = s[i];
        left += prev < 128 ? 1 : 2;
        if (english ? next != U' ' : (stops.find(next) != Text::npos ||
                                      commas.find(next) != Text::npos || next == U'」' ||
                                      prev == U'「' || (prev < 128 && next < 128 && next != U' ')))
            continue;
        last = i;
        int right = width - left - (next == U' ');
        if (right > capacity)
            continue;
        int score = left > right ? left - right : right - left;
        if (stops.find(prev) != Text::npos)
            score -= 12;
        else if (commas.find(prev) != Text::npos)
            score -= 6;
        if (score < best) {
            best = score;
            split = i;
        }
    }
    return split ? split : last ? last : fit;
}
#ifndef __wasm__
static_assert(captionEnd(U"見唔見嗰兩支樁？以前條浮橋喺嗰度。", false) == 8);
static_assert(captionEnd(U"頭先你肯等我。而家到我帶你入去。", false) == 7);
static_assert(captionEnd(U"真车一按两响，假车只响一下。两辆车的车架号已交查。", false) == 14);
static_assert(captionEnd(U"See those two piles? That's where the pontoon was.", true) == 20);
#endif
struct Overlay {
    int scale;
    HudSpace space;
    float ox, oy;
    pxa::game::Renderer *renderer;
    Overlay(const View &v, pxa::game::Renderer *r)
        : scale(v.scale), space(v.viewport.ui(v.scale)), ox(space.x), oy(space.y), renderer(r), english(v.english) {}
    void dock(int x, int y) {
        ox = space.x + x * space.slackX;
        oy = space.y + y * space.slackY;
    }
    int sx(int x) const { return int(ox + x * space.unit + .5f); }
    int sy(int y) const { return int(oy + y * space.unit + .5f); }
    uint16_t len(int d) const { return std::max(1, int(d * space.unit + .5f)); }
    void panel(Frame &f, int x, int y, int w, int h, uint16_t c) {
        if (w <= 0 || h <= 0)
            return;
        int l = sx(x), t = sy(y);
        auto a = int16_t(l * 16), b = int16_t(t * 16), d = int16_t(std::max(l + 1, sx(x + w)) * 16),
             e = int16_t(std::max(t + 1, sy(y + h)) * 16);
        f.quad({a, b, d, b, d, e, a, e}, {c});
    }
    bool english;
    bool floating = false;
    Text tr(Text cn, Text en) const { return english ? en : cn; }
    static int measure(Text str) {
        int pixels = 0;
        for (char32_t c : str)
            pixels += c < 128 ? cell / 2 : cell;
        return pixels;
    }
    enum Align { Left, Center, Right };
    void text(Frame &f, int x, int y, int width, Text str, Align align = Left, uint16_t tint = paper) {
        // Budgets are in design pixels. English uses half-width glyphs. Fit the
        // whole run, never accumulating rounding errors one letter at a time.
        int length = measure(str);
        if (!length || width <= 0)
            return;
#ifndef __wasm__
        assert(length <= width && "Localised text exceeds its native width");
        assert(x >= 0 && x + width <= int(320 / scale) && y >= 0 && y + cell <= int(240 / scale));
#endif
        int span = len(std::min(length, width));
        int padding = len(width) - span;
        int left = sx(x) + (align == Left ? 0 : align == Center ? padding / 2 : padding);
        Sprite run[32];
        size_t used = 0;
        int pen = 0;
        const auto layout = fontLayout(scale);
        const int gw = layout.width, gh = layout.height;
        const int glyphHeight = std::max(1, int(gh * space.unit / scale + .5f));
        uint8_t page = FONT;
        auto flush = [&]() {
            if (used && floating) {
                // Bake the stroke at the native mask resolution. Sample its
                // transparent gutter so adjacent glyphs never share an edge.
                Sprite outline[32];
                for (size_t i = 0; i < used; ++i) {
                    auto &g = outline[i];
                    g = run[i];
                    --g.x;
                    --g.y;
                    g.width += 2;
                    g.height += 2;
                    g.source_x += gw;
                    g.source_width += 2;
                    g.source_height += 2;
                }
                f.sprites({page}, {outline, used},
                          {.solid_color = true, .texel_alpha = true, .color = {0x0001}});
            }
            if (used)
                f.sprites({page}, {run, used},
                          {.solid_color = true, .texel_alpha = true, .color = {tint}});
            used = 0;
        };
        for (char32_t c : str) {
            int id = fontSlot(glyphIndex(c));
            uint16_t w = c < 128 ? cell / 2 : cell;
            int a = left + pen * span / length;
            pen += w;
            int b = left + pen * span / length;
            if (!id || a >= b)
                continue;
            uint8_t target = id >= glyphsPerPage ? FONT2 : FONT;
            if (target != page) {
                flush();
                page = target;
            }
            id %= glyphsPerPage;
            const int sw = c < 128 ? gw / 2 : gw;
            const int dw = std::min(b - a, std::max(1, int(sw * space.unit / scale + .5f)));
            run[used++] = {int16_t(a + (b - a - dw) / 2),
                           int16_t(sy(y) + (len(cell) - glyphHeight) / 2),
                           uint16_t(dw),
                           uint16_t(glyphHeight),
                           uint16_t(id % cols * layout.pitch()),
                           uint16_t(id / cols * layout.rows()),
                           uint16_t(sw),
                           uint16_t(gh)};
            if (used == std::size(run))
                flush();
        }
        flush();
    }
    void number(Frame &f, int x, int y, int width, int n, char32_t suffix = 0, uint16_t tint = gold) {
        n = std::clamp(n, 0, 99999);
        char32_t b[7] = {};
        int i = 6;
        if (suffix)
            b[--i] = suffix;
        do {
            b[--i] = U'0' + n % 10;
            n /= 10;
        } while (n);
        text(f, x, y, width, b + i, Right, tint);
    }
    void clock(Frame &f, int x, int y, const World &w) {
        int m = int(w.minutes), h = m / 60;
        char32_t time[] = {U'0' + h / 10, U'0' + h % 10, U':', U'0' + (m % 60) / 10, U'0' + m % 10, 0};
        text(f, x, y, 25, time, Left, mint);
    }
    void chip(Frame &f, int x, int y, bool pause) {
        const uint16_t source = hudPixels(12, space.unit, chipSide);
        Sprite s{int16_t(sx(x)), int16_t(sy(y)), len(12), len(12),
                 chipU, chipV, source, source};
        f.sprites({MAP}, {&s, 1}, {.solid_color=true, .texel_alpha=true, .color={ink}});
        if (pause) {
            panel(f,x+3,y+3,2,6,paper);
            panel(f,x+7,y+3,2,6,paper);
        } else {
            s.source_x += chipSide;
            f.sprites({MAP}, {&s, 1}, {.solid_color=true, .texel_alpha=true, .color={gold}});
        }
    }
    enum Plate { Pause, Shop, Radio };
    void plate(Frame &f, Plate design, int x, int y, int width, int height) {
        Sprite pieces[9];
        unsigned used=0;
        bezel(space.unit).draw(len(width),len(height),[&](int a,int b,int w,int h,int u,int v,int sw,int sh) {
            pieces[used++]={int16_t(sx(x)+a),int16_t(sy(y)+b),uint16_t(w),uint16_t(h),
                            uint16_t(design*plateSide+u),uint16_t(chartHeight+v),uint16_t(sw),uint16_t(sh)};
        });
        f.sprites({MAP},{pieces,used},{.transparent_index0=true});
    }
    void icon(Frame &f, Icon symbol, int x, int y, int diameter, uint16_t tint) {
        const bool prompt=diameter==10;
        const auto c=prompt ? HudCell::prompt(int(symbol)) : HudCell::button(int(symbol));
        const uint16_t src=hudPixels(prompt ? 10 : 12, space.unit,c.size);
        Sprite stamp{int16_t(sx(x)),
                     int16_t(sy(y)),
                     len(diameter),
                     len(diameter),
                     uint16_t(c.x),uint16_t(c.y),src,src};
        f.sprites({uint8_t(prompt ? SHADOW : NOTICE)}, {&stamp, 1},
                  {.solid_color = true, .texel_alpha = true, .color = {tint}});
    }
    Icon actionIcon(const World &w) const {
        if (w.roofLookoutHere()) return Icon::Flag;
        if (w.roofLadderHint()>=0) return Icon::Ladder;
        if (w.bike.riding)
            return Icon::Exit;
        if (w.trailHere())
            return w.trail.phase == World::Idle || w.trail.phase == World::Return ? Icon::Talk
                                                                                  : Icon::Box;
        if (w.bikeHere())
            return Icon::Bike;
        if (w.helm()) return Icon::Ferry;
        if (w.nightNear() && w.driving && !w.coachTrip()) return Icon::Exit;
        if (w.nightNear() || w.streetScene() >= 0 || w.nearbyExtra()>=0)
            return Icon::Talk;
        if (w.driving) {
            if (w.canInspect() || w.atShopBay())
                return Icon::Wrench;
            if (w.atStart())
                return Icon::Flag;
            if (w.job == Minibus && w.inBay())
                return Icon::Brake;
            if (w.stopHere() == Medic)
                return Icon::Medic;
            if (w.stopHere())
                return Icon::Truck;
            return Icon::Exit;
        }
        if (w.move == Move::Swim)
            return w.hasBuoy() ? Icon::Box : Icon::Ladder;
        if (w.towable())
            return Icon::Wrench;
        if (w.canCollect())
            return Icon::Record;
        if (w.canRead() || w.canUseTarget())
            return Icon::Box;
        if (w.atSeat())
            return Icon::Seat;
        if (w.at(poolEntry, 1.44f))
            return Icon::Swim;
        if (w.nearCast() >= 0)
            return Icon::Talk;
        if (w.bonusHere() >= 0 || w.canUsePierSwitch())
            return Icon::Bolt;
        if (w.atSoda() || w.atMarket() || w.foodCounter() >= 0)
            return Icon::Drink;
        if (w.canBoard())
            return Icon::Enter;
        return Icon::Hand;
    }
    void touchControls(Frame &f, const World &w, const View &v) {
        using namespace pxa::input;
        const uint32_t mask[] = {controller_a, controller_b, controller_x, controller_y};
        const uint16_t xTint = w.driving ? (w.lightsOn() ? mint : 0xad55) : 0x75de;
        const uint16_t edge[] = {gold, mint, xTint, 0xfae7};
        const Icon labels[] = {actionIcon(w),
                               w.driving || w.bike.riding ? Icon::Brake
                               : w.move == Move::Swim     ? Icon::Swim
                                                          : Icon::Run,
                               w.bike.riding && !w.bike.canHop() ? Icon::Bolt
                               : w.driving   ? Icon::Headlamp
                                             : Icon::Jump,
                               w.driving || w.bike.riding ? Icon::Horn : Icon::Fist};
        auto disc = [&](int x, int y, int r, uint16_t tint, int mask) {
            const bool stick = r >= 15;
            const uint16_t src = stick ? hudPixels(32,space.unit,64)
                                       : hudPixels(mask == 2 ? 14 : 20,space.unit,40);
            const uint16_t d = len(2*r);
            Sprite circle{int16_t(std::round(ox + x*space.unit - d*.5f)),
                          int16_t(std::round(oy + y*space.unit - d*.5f)),d,d,
                          uint16_t(stick ? 64 : 40*mask),uint16_t(stick ? 64 : 144),src,src};
            f.sprites({uint8_t(stick ? NOTICE : PANEL)}, {&circle, 1},
                      {.solid_color = true, .texel_alpha = true, .color = {tint}});
        };
        dock(1, 1);
        for (int i = 0; i < 4; i++) {
            int x = buttonX[i], y = buttonY[i];
            bool down = v.touchHeld & mask[i];
            disc(x, y, 10, ink, 0);
            disc(x, y, 10, edge[i], down ? 3 : 1);
            icon(f, labels[i], x - 6, y - 6, 12, down ? ink : edge[i]);
        }
        if (!v.stickVisible)
            return;
        dock(-1, 1);
        int x = int(v.stickBaseX), y = int(v.stickBaseY);
        const int sx = int(v.stickX * 12), sy = -int(v.stickY * 12);
        disc(x, y, 16, ink, 2);
        disc(x, y, 15, mint, 2);
        disc(x + sx, y + sy, 7, ink, 2);
        disc(x + sx, y + sy, 6, mint, 2);
    }
#include "chart.inc"
#include "guide.inc"
    void portrait(Frame &f, int index, int x, int y, int size) {
        Sprite s{int16_t(sx(x)), int16_t(sy(y)), len(size), len(size), uint16_t(index * 48), 96, 48, 48};
        f.sprites({PANEL}, {&s, 1}, {.transparent_index0 = false});
    }
    void conversation(Frame &f, const World &w, const View &v) {
        using C = Conversation;
        if (w.talk == C::Shop) {
            plate(f, Shop, 0, 0, 160, 120);
            portrait(f, 2, 17, 12, 29);
            text(f, 53, 14, 90, tr(U"南街旧铺", U"South St. Supply"), Left, gold);
            text(f, 53, 28, 34, tr(U"港币", U"HK$"));
            number(f, 83, 28, 25, w.cash);
            const Text labels[] = {tr(U"灯用保险丝", U"Lamp fuse"),
                                   tr(U"冰咖啡  补血加速", U"Coffee / HP + speed"),
                                   tr(U"换装  消警", U"Coat / clear alert"),
                                   tr(U"防护背心  护甲", U"Vest / armor +50")};
            for (int i = 0; i < 4; i++) {
                int y = 41 + i * 11;
                if (i == w.choice) {
                    panel(f, 15, y - 1, 130, 11, 0x71e3);
                    panel(f, 15, y - 1, 2, 11, gold);
                }
                text(f, 20, y, 100, labels[i]);
                number(f, 122, y, 16, World::shopPrices[i]);
            }
            Text message = w.receipt == Purchase::Poor
                               ? tr(U"钱不够 送货赚取", U"Earn cash on deliveries")
                           : w.receipt == Purchase::Bought
                               ? (w.chapter == 4 && w.choice == 0
                                      ? tr(U"上楼调到 93 频道", U"Upstairs / tune to 93")
                                      : tr(U"交易完成", U"Purchase complete"))
                           : w.receipt == Purchase::Owned ? tr(U"已经有了", U"Already owned")
                           : w.receipt == Purchase::Wait  ? tr(U"现在用不上", U"No need for that yet")
                           : w.chapter == 3 ? tr(U"买保险丝到楼上调台", U"Buy fuse / tune upstairs")
                                            : tr(U"上下选择", U"Up / Down to select");
            text(f, 18, 84, 124, message);
            text(f, 20, 95, 120,
                 v.touch ? tr(U"购买       离开", U"Buy        Leave")
                         : tr(U"A 购买   B 离开", U"A Buy    B Leave"),
                 Center);
            return;
        }
        floating = true;
        if (w.talk == C::Decision) {
            text(f, 45, 15, 98, tr(U"阿棠  冰室", U"Tong / Cafe"), Left, gold);
            text(f, 45, 26, 98, tr(U"一笔改线款，两条路", U"One grant. Two bids"), Left, mint);
            for (int i = 0; i < 2; i++) {
                int y = 42 + i * 24;
                if (i == w.choice)
                    text(f, 11, y, 9, U">", Left, gold);
                text(f, 22, y, 117,
                     i ? tr(U"鱼市买下机组", U"Co-op buys generator")
                       : tr(U"码头另建专线", U"Separate pier supply"),
                     Left, i == w.choice ? gold : paper);
                text(f, 22, y + 10, 117,
                     i ? tr(U"每次载客加十八", U"Extra 18 per fare")
                       : tr(U"修车与抢修免费", U"Free car repairs"),
                     Left, mint);
            }
            text(f, 17, 96, 126,
                 v.touch ? tr(U"签单        返回", U"Sign         Back")
                         : tr(U"A 签单   B 返回", U"A Sign   B Back"),
                 Center);
            return;
        }
        const bool cafe = w.talk == C::Cafe, dock = w.talk == C::Foreman;

        Text name = cafe   ? tr(U"阿棠  冰室", U"Tong / Cafe")
                    : dock ? tr(U"海叔  仓库", U"Hai / Warehouse")
                           : tr(U"阿远  快递员", U"Yuan / Courier");
        Text one, two;
        auto note = caseNote(w.chapter, w.ending, english);
        if (cafe && !w.chapter) {
            one = tr(U"末班船的引航灯又跳闸了。", U"The pier breaker blew.");
            two = tr(U"阿远，去仓库问值班的海叔。", U"Ask Hai at the warehouse.");
        } else if (dock && w.chapter == 1) {
            one = tr(U"保险丝烧了。楼上有录音。", U"Fuse blew. Tape upstairs.");
            two = tr(U"拿走录音旁的二十元买件。", U"Take the 20 beside it.");
        } else if (w.talk == C::Tape) {
            name = tr(U"值班录音", U"Watch tape");
            one = tr(U"七号线过载。联络九三台。", U"Line 7 overload. Call 93.");
            two = tr(U"拿好二十元，去南街买件。", U"Take 20. Buy a lamp fuse.");
        } else if (w.talk == C::Frequency) {
            name = tr(U"旧铺  电台", U"Shop radio");
            one = w.radio == 3 ? tr(U"九三台有信号，按下接听。", U"CH 93. Press to listen.")
                  : w.receipt == Purchase::Wait
                      ? tr(U"只有杂音。录音说九三台。", U"Static. The tape said 93.")
                  : v.touch ? tr(U"点下方左右调到九三台", U"Tap left/right for CH 93")
                            : tr(U"上下调到九三台", U"Up/down for channel 93");
            two = tr(U"< 频道           >", U"< Channel          >");
        } else if (w.talk == C::DispatchCall) {
            name = tr(U"调度  九三台", U"Dispatch / CH 93");
            one = tr(U"先断临时线，再换保险丝。", U"Isolate, then fit fuse.");
            two = tr(U"电箱在三号门架东边。", U"Box east of Pier 03.");
        } else if (dock && (w.chapter == 7 || w.chapter == 8)) {
            one = tr(U"海叔勾了自提，一直在等车。", U"Hai ticked self-pickup.");
            two = note.next;
        } else if (w.talk == C::Restored) {
            name = tr(U"三号码头  复电", U"Pier 03 / Online");
            one = tr(U"已断临时线换丝。酬金一百二。", U"Power restored. Paid 120.");
            two = tr(U"线头有七号封，去西港查单。", U"Seal 7. Check the west log.");
        } else if (w.talk == C::Ledger) {
            name = tr(U"西港  七号单", U"West / Order 7");
            one = tr(U"冷库借电，签名的是海叔。", U"Hai signed the loan.");
            two = tr(U"车牌栏空着。去核对电表。", U"No plate. Check meter.");
        } else if (w.talk == C::Meter) {
            name = tr(U"东区  冷库", U"East / Cold store");
            one = tr(U"断线后电表停了，鱼要化冻。", U"No backup. Ice is melting.");
            two = tr(U"开车去西港北场取备用机。", U"Get a unit from west yard.");
        } else if (w.talk == C::Handover) {
            name = tr(U"改线款  签收", U"Grant / Receipt");
            one = w.ending == 1 ? tr(U"专线明早开工，今晚海叔守。", U"Hai on watch till dawn.")
                                : tr(U"白联投箱，粉红联自己留着。", U"File white. Keep pink.");
            two = tr(U"确认交件，领取六十五元。", U"File the form for 65.");
        } else if (w.talk == C::Epilogue || w.completed()) {
            name = tr(U"末班渡轮  尾声", U"Last ferry / Coda");
            one = note.lead;
            two = note.next;
        } else {
            one = note.clue;
            two = note.next;
        }
        text(f, 5, 5, 142, name, Left, gold);
        Text confirm = w.talk == C::Frequency
                           ? (w.radio == 3 ? tr(U"接听", U"Listen") : tr(U"调台", U"Tune"))
                       : cafe && !w.chapter ? tr(U"接下", U"Accept")
                                            : tr(U"继续", U"Next");
        if (v.touch) {
            text(f, 48, 70, 39, confirm, Center, mint);
            text(f, 100, 70, 44, tr(U"返回", U"Back"), Center);
        } else
            text(f, 48, 70, 96,
                 w.talk == C::Frequency ? tr(U"A 确认  B 返回", U"A Tune   B Back")
                 : cafe && !w.chapter   ? tr(U"A 接下  B 离开", U"A Accept  B Leave")
                                        : tr(U"A 继续  B 返回", U"A Next   B Back"));
        text(f, 10, 87, 140, one, Center);
        text(f, 10, 99, 140, two, Center);
        if (w.talk == C::Frequency)
            number(f, 68, 99, 15, 90 + w.radio);
    }
    void title(Frame &f, int x, int y) {
        if (!english) {
            icon(f, Icon::Ferry, x + 1, y, 14, gold);
            text(f, x + 18, y + 2, 20, U"三号", Left, paper);
            text(f, x + 39, y + 2, 20, U"码头", Left, gold);
        } else
            text(f, x + 2, y + 2, 66, U"PIER 03", Left, gold);
    }
    Text navLabel(int id) const {
        switch (id) {
        case 1: return tr(U"载客点", U"Taxi");
        case 2: return tr(U"西港货运", U"Freight");
        case 3: return tr(U"找唱片", U"Records");
        case 4: return tr(U"南港竞速", U"Race");
        case Workshop: return tr(U"修车厂", U"Garage");
        case Parcel: return tr(U"送件", U"Courier");
        case Medic: return tr(U"急救", U"Rescue");
        case Salvage: return tr(U"打捞", U"Salvage");
        case Inspection: return tr(U"验车", U"Check");
        case Bicycle:
            return tr(U"街口单车", U"Roadster");
        case PaperTrail:
            return tr(U"西港失印", U"Seal");
        case Minibus: return tr(U"专线小巴", U"Minibus");
        case Generator: return tr(U"送电机", U"Power");
        default: return tr(U"主线", U"Story");
        }
    }
    Text currentTask(const World &w) const {
        Text task = w.radioQuest() ? caseNote(w.chapter, w.ending, english).task
                    : w.stage == 0 ? tr(U"仓库取件", U"Pick up")
                    : w.stage == 1 ? tr(U"送至旧铺", U"Deliver")
                                   : tr(U"再接单", U"New job");
        if (w.radioQuest() && !w.chapter && detail::shopAt(w.player.pos) == 0)
            task = tr(U"找阿棠", U"Find Tong");
        if (w.navigation && w.navigation != Parcel)
            task = navLabel(w.navigation);
        if (w.gate >= 0)
            task = tr(U"南港竞速", U"Time trial");
        else if (w.resultTime > 0)
            task = w.victory ? tr(U"奖金+90", U"Won +90") : tr(U"挑战失败", U"Try again");
        if (w.navigation == Minibus) {
            static constexpr Text zh[] = {U"街市", U"坡口", U"冰室", U"码头", U"西堤"};
            static constexpr Text en[] = {U"Market", U"Hill", U"Cafe", U"Pier", U"West quay"};
            task = !w.driving || w.model != CarType::Shuttle ? tr(U"找小巴", U"Find bus")
                                                             : (english ? en : zh)[w.stopIndex()];
        }
        if (w.navigation == Bicycle)
            task = w.bike.riding ? tr(U"去西港", U"West Pier") : tr(U"找单车", U"Find bike");
        if (w.navigation == PaperTrail) {
            switch (w.trail.phase) {
            case World::Idle:
                task = tr(U"找工头", U"Foreman");
                break;
            case World::Search:
                task = tr(U"查拖船", U"Tug log");
                break;
            case World::Sneak:
                task = tr(U"潜入西仓", U"Sneak in");
                break;
            case World::Chase:
                task = tr(U"追偷印人", U"Chase");
                break;
            case World::Fight:
                task = tr(U"夺回货印", U"Fight");
                break;
            case World::Return:
                task = tr(U"交还货印", U"Take back");
                break;
            }
        }
        if (w.job == TaxiRun)
            task = w.leg ? tr(U"送乘客", U"Drop off") : tr(U"乘客上车", U"Boarding");
        if (w.job == Freight)
            task = w.leg < 2 ? tr(U"货运过站", U"Checkpoint") : tr(U"送交货物", U"Unload");
        if (w.job == Generator)
            task = w.leg ? tr(U"送到冷库", U"Cold store") : tr(U"经过坡口", U"Hill gate");
        if (w.job == Medic)
            task = w.leg ? tr(U"回诊所", U"Clinic") : tr(U"接伤员", U"Patient");
        if (w.navigation == Salvage)
            task = w.move != Move::Swim ? tr(U"去黄梯", U"Ladder")
                   : w.buoy < 3         ? tr(U"打捞邮件", U"Mail buoy")
                                        : tr(U"回黄梯", U"Climb out");
        if (w.navigation == Inspection)
            task = w.driving && !(w.checks & (1 << int(w.model))) ? tr(U"开回车棚", U"To garage")
                                                                  : tr(U"找待验车", U"Find car");
        if (w.nightRoute())
            task = english ? w.story.beat().en : w.story.beat().zh;
        if (w.nightRoute() && w.coachTrip() && !w.ridingCoach())
            return tr(U"找小巴",U"Find bus");
        if (w.sailing)
            return w.sailing>0 ? tr(U"出海",U"At sea") : tr(U"返航",U"Returning");
        if (w.crossingNeeded())
            return w.atSea() ? tr(U"返岸",U"To pier") : tr(U"上船",U"Board");
        return task;
    }
    // Wrap by rendered glyph width. Avoid opening an English line mid-word
    // or leaving Chinese punctuation alone at the beginning of a row.
    void subtitles(Frame &f, Text who, Text phrase, int bottom) {
        Text rows[6];
        int count = 0;
        while (!phrase.empty() && count < 6) {
            size_t end = captionEnd(phrase, english);
            rows[count++] = phrase.substr(0, end);
            phrase.remove_prefix(end);
            while (!phrase.empty() && phrase.front() == U' ')
                phrase.remove_prefix(1);
        }
        int y = bottom - 12 * count;
        text(f, 5, y - 13, 150, who, Center, gold);
        for (int i = 0; i < count; ++i)
            text(f, 5, y + i * 12, 150, rows[i], Center, 0xffff);
    }
    // These lines play over the free camera. Walking away ends the exchange;
    // the contact then resumes the route that was interrupted.
    shift::Words streetLine(const World &w, shift::Role &speaker) const {
        using namespace shift;
        speaker=rYuan;
        if (w.chat>0 && w.contactExtra>=0) {
            auto &e=w.castAway[w.contactExtra];
            if (w.chat>2.72f)
                return {U"等陣，去邊？",U"哎，等一下。去哪儿？",U"Hang on. Where are you headed?"};
            speaker=e.role;
            if (e.source==Shift || e.source==Last)
                return {U"返更房交簿。你試咗個喇叭未？",U"回值班室交本子。喇叭试了吗？",U"Taking the log in. Tried the horn yet?"};
            if (e.source==Fare)
                return {U"前面街口就到。聽日見。",U"过了路口就到家。明天见。",U"Home's just past the corner. See you."};
            if (e.role==rTong && detail::shopAt(e.actor.pos)==0)
                return {U"睇火。你杯茶擺咗喺度。",U"去看看炉子。茶给你放这儿了。",U"Checking the stove. Your tea's here."};
            if (e.source==Escort)
                return {U"行多兩步就到。唔使送喇。",U"再走两步就到。别送了。",U"Just up here. I'll be fine."};
            if (e.source==Phone && e.role==rWai)
                return {U"去搵阿樂。我應承咗阿媽。",U"去找阿乐。我答应我妈了。",U"To find Lok. I promised Mum."};
            if (e.source==Brothers || e.source==Slippers || e.source==Stretcher)
                return {U"跟架車去醫院。你慢慢嚟。",U"跟车去医院。你慢点儿来。",U"Going with them to hospital. Take your time."};
            if (e.source==Below || e.source==Return)
                return {U"去船邊等你。小心跣。",U"去船边等你。小心脚下。",U"I'll wait by the boat. Watch your step."};
            if (e.source==Twin || e.source==Umbrella)
                return {U"入去飲啖茶先。",U"进去喝口茶。",U"Inside for a cup of tea."};
            if (e.source==Daughter || e.source==Visit)
                return {U"去問吓醫生。",U"去问问医生。",U"Going to ask the doctor."};
            if (beats[e.source].set==Office)
                return {U"去收好盒帶。",U"把磁带收好。",U"Putting the tape somewhere safe."};
            if (beats[e.source].set==Quay)
                return {U"去碼頭等船。",U"去码头等船。",U"Down to the pier. Waiting for a boat."};
            return {U"有嘢做。轉頭再傾。",U"手头还有点事，回头聊。",U"Got an errand. Catch you later."};
        }
        if (w.thought>4.66f || w.thought<1.2f)
            return {};
        switch(w.lastScene) {
        case Key: return {U"又漏咗鎖匙。",U"又忘带钥匙了。",U"Forgot those keys again."};
        case Shift: return {U"兩格啫，記住先。",U"往前两格，得记住。",U"Two clicks. Better remember."};
        case shift::Horn: return {U"撳一下，響兩聲。",U"按一下，响两声。",U"One press. Two beeps."};
        case Twin: return {U"同一個車牌？",U"怎么会是同一个车牌？",U"How can we have the same plate?"};
        case Table: return {U"六份飯，點會冇人上車？",U"六份饭，怎么会没人上车？",U"Six meals. Nobody boarded?"};
        case Phone: return {U"要快啲搵到阿樂。",U"得赶紧找到阿乐。",U"Got to find Lok."};
        case HaiRun: case CheungRun: case KamRun:
            return {U"行過塊跳板，先上甲板。",U"走跳板上甲板。",U"Across the gangway. Up on deck."};
        case Upper: return w.story.node==Ashore
            ? Words{U"帶佢哋四個返岸先。",U"先把这四个人送上岸。",U"Get these four ashore first."}
            : Words{U"下面仲有人。",U"下面还有人。",U"Someone's still down there."};
        case Below: case Return:
            return {U"齊人。返去開船。",U"人齐了。回船上去。",U"That's everyone. Back to the launch."};
        case Slippers: return {U"坐低飲杯茶先。",U"找个地方坐下喝口茶。",U"I could do with a tea."};
        case shift::Fare: return {U"原來佢一直記得。",U"原来她一直记得。",U"She remembered all this time."};
        default: return {};
        }
    }
    void nightFilm(Frame &f, const World &w, const View &v) {
        const auto &n = w.story;
        floating = true;
        if (v.touch)
            chip(f, 2, 3, true);
        text(f, v.touch ? 16 : 5, 4, 60, n.underway() ? tr(U"驶向浮仓", U"To the barge") :
             english ? n.beat().en : n.beat().zh, Left, mint);
        if (n.picking) {
            const int y = 110 - 16 * n.choices();
            if (n.node == shift::Order) {
                auto note = n.orderNote();
                subtitles(f, {}, tr(note.zh, note.en), y - 1);
            }
            if (n.node == shift::Read || n.node == shift::Meeting || n.node == shift::Upper) {
                auto c = n.insert();
                subtitles(f, {}, tr(c.zh, c.en), y - 2);
            }
            for (int i = 0; i < n.choices(); ++i) {
                auto label = n.option(i);
                text(f, 5, y + 2 + 16 * i, 150, tr(label.zh, label.en), Center,
                     n.cursor == i ? gold : paper);
                if (i == n.cursor)
                    text(f, 4, y + 2 + 16 * i, 9, U">", Left, gold);
            }
            text(f, 8, 4, 146,
                 v.touch ? tr(U"点选", U"Tap choice") : tr(U"上下选 A 确认", U"Up/Dn  A OK"), Right,
                 paper);
        } else {
            if (n.node != shift::Read)
                text(f, 112, 4, 43, v.touch ? tr(U"跳过 >>", U"Skip >>") : tr(U"B 跳过", U"B Skip"),
                     Right, paper);
            if (n.node == shift::Shift && n.line == shift::q01_01)
                text(f, 5, 17, 150, tr(U"一周后  剧情纯属虚构", U"One week on. Fictional story."),
                     Center, gold);
            auto caption = n.insert();
            if (!n.line && !n.lead().zh.empty())
                caption = n.lead();
            if (n.time < n.voiceDelay())
                subtitles(f, {},
                          tr(U"来迟一步，假车的喇叭线剪断了。", U"Too late. The horn wire was cut."),
                          115);
            else if (n.line)
                subtitles(f,
                          n.node == shift::Twin && n.cue().who == shift::rLing
                              ? tr(U"阿玲（调度台）", U"Ling over the radio")
                              : shift::roles[n.cue().who].get(english, w.mandarin),
                          n.cue().text.get(english, w.mandarin), 115);
            else
                subtitles(f, {}, tr(caption.zh, caption.en), 114);
        }
    }
    void draw(Frame &f, const World &w, const View &v) {
        if (w.story.showing && !v.paused) {
            nightFilm(f, w, v);
            return;
        }
        if (v.film.playing() && !v.paused) {
            const auto &film = v.film;
            const auto skip = v.touch ? tr(film.mandarin ? U"跳过 >>" : U"跳過 >>", U"Skip >>")
                                      : tr(film.mandarin ? U"B 跳过" : U"B 跳過", U"B Skip");
            floating = true;
            chip(f, 3, 3, true);
            if (film.prologue() && film.time < -2.15f) {
                floating = true;
                title(f, 8, 68);
                text(f, 10, 103, 141, tr(U"本作剧情纯属虚构", U"This story is fictional."), Left, paper);
                text(f, 10, 86, 141, tr(U"一九九五年  香港西环", U"West Point, Hong Kong  1995"), Left,
                     0xffff);
                // Keep the establishing shot clear of the shop lettering.
                // Skip input remains live while the title is on screen.
                return;
            }
            if (film.time < 0) {
                floating = true;
                text(f, 112, 4, 43, skip, Right, paper);
                return;
            }
            const auto &shot = film.current();
            Text who = shot.speaker == Tong   ? tr(U"阿棠", U"Tong")
                       : shot.speaker == Yuan ? tr(film.mandarin ? U"阿远" : U"阿遠", U"Yuan")
                       : shot.speaker == Hai  ? tr(U"海叔", U"Hai")
                       : shot.speaker == Lin  ? tr(U"林伯", U"Lin")
                                              : tr(film.mandarin ? U"调度" : U"調度", U"Dispatch");
            floating = true;
            text(f, 5, 89, 150, who, Center, gold);
            text(f, 4, 102, 152, film.subtitle(english), Center, 0xffff);
            text(f, 112, 4, 43, skip, Right, paper);
            return;
        }
        if (w.talk != Conversation::None && !v.paused) {
            conversation(f, w, v);
            return;
        }
        if (v.confirmReset) {
            plate(f, Radio, 0, 38, 160, 59);
            text(f, 10, 50, 140, tr(U"重置自动档并重新开始？", U"Reset autosave and restart?"), Center,
                 gold);
            text(f, 10, 71, 140,
                 v.touch ? tr(U"重新开始      取消", U"Restart      Cancel")
                         : tr(U"A 重开   B 取消", U"A Restart   B Cancel"),
                 Center);
            return;
        }
        if (v.paused) {
            plate(f, Pause, 4, 0, 152, 120);
            if (v.graphicsMenu.open()) {
                using Menu = GraphicsMenu;
                const auto &g = v.graphics;
                text(f,17,8,65,tr(U"画面设置",U"Graphics"),Left,gold);
                // Show the actual surface dimensions, including a fallback.
                const int digits = v.height() >= 1000 ? 4 : v.height() >= 100 ? 3 : 2;
                number(f,83,8,57-5*digits,v.width(),U'x',mint);
                number(f,140-5*digits,8,5*digits,v.height(),0,mint);
                panel(f,17,20,126,1,line);
                auto toggle = [&](bool on) { return on ? tr(U"开",U"On") : tr(U"关",U"Off"); };
                auto option = [&](Menu::Row row, Text name, Text value) {
                    const int y = Menu::top + int(row) * Menu::step;
                    const bool active = v.graphicsMenu.row == row;
                    if (active) panel(f,17,y,126,Menu::step,gold);
                    text(f,20,y+1,64,name,Left,active ? ink : paper);
                    const auto tint = active ? ink : mint;
                    text(f,87,y+1,7,U"<",Center,tint);
                    text(f,95,y+1,37,value,Center,tint);
                    text(f,133,y+1,7,U">",Center,tint);
                };
                option(Menu::Resolution,tr(U"分辨率",U"Resolution"),g.native ? tr(U"原生",U"Native") :
                       v.scale == 2 ? tr(U"清晰",U"High") : tr(U"流畅",U"Fast"));
                option(Menu::Lighting,tr(U"动态光照",U"Lighting"),toggle(g.lighting));
                option(Menu::Shadows,tr(U"阴影",U"Shadows"),g.shadows == ShadowMode::Full ? tr(U"完整",U"Full") :
                       g.shadows == ShadowMode::Simple ? tr(U"简化",U"Simple") : tr(U"关闭",U"Off"));
                option(Menu::EdgeAA,tr(U"抗锯齿",U"Edge AA"),toggle(g.edgeAA));
                option(Menu::Reflections,tr(U"环境反光",U"Reflections"),toggle(g.reflections));
                option(Menu::Particles,tr(U"环境粒子",U"Particles"),toggle(g.particles));
                panel(f,17,95,126,1,line);
                text(f,17,99,63,v.touch ? tr(U"恢复默认",U"Defaults") : tr(U"Y 默认",U"Y Defaults"),Center,gold);
                text(f,80,99,63,v.touch ? tr(U"返回",U"Back") : tr(U"B 返回",U"B Back"),Center,mint);
                return;
            }
            if (v.clip>=0) {
                const int page=v.clip/rehearsal::rows;
                const auto &group=rehearsal::pages[page];
                text(f,17,9,79,english?group.en:group.zh,Left,gold);
                char32_t index[]={U'0'+(page+1)/10,U'0'+(page+1)%10,U'/',
                    U'0'+rehearsal::pageCount/10,U'0'+rehearsal::pageCount%10,0};
                text(f,99,9,43,index,Right,mint);
                panel(f,17,21,125,1,line);
                for (int k=0;k<rehearsal::rows;++k) {
                    const int i=page*rehearsal::rows+k, y=clipTop+k*clipStep;
                    bool selected=v.clip==i;
                    if (selected) panel(f,17,y,126,clipStep,gold);
                    number(f,19,y+1,12,k+1,0,selected?ink:mint);
                    text(f,40,y+1,100,rehearsal::title(group.items[k],english),Left,selected?ink:paper);
                }
                panel(f,17,96,125,1,line);
                text(f,17,99,38,tr(U"< 前页",U"< Prev"),Left,gold);
                text(f,55,99,49,v.touch?tr(U"返回",U"Back"):tr(U"B 返回",U"B Back"),Center,mint);
                text(f,105,99,38,tr(U"后页 >",U"Next >"),Right,gold);
                return;
            }
            if (v.saves.open()) {
                const auto &menu=v.saves;
                if (menu.state==SaveMenu::Confirm) {
                    bool full=menu.slots[menu.selected].chapter!=-1;
                    text(f,16,23,128,menu.load?tr(U"读取并替换当前进度？",U"Replace current progress?"):
                         full?tr(U"覆盖原来的存档？",U"Overwrite this save?"):
                              tr(U"保存当前进度？",U"Save this checkpoint?"),Center,gold);
                    text(f,15,43,130,tr(U"按任务节点恢复",U"Restarts at checkpoint"),Center,paper);
                    text(f,15,54,130,tr(U"临时订单不保留",U"Timed jobs reset"),Center,mint);
                    panel(f,19,73,57,14,gold);
                    text(f,19,75,57,v.touch?tr(U"确认",U"Confirm"):tr(U"A 确认",U"A Confirm"),Center,ink);
                    text(f,85,75,56,v.touch?tr(U"取消",U"Cancel"):tr(U"B 取消",U"B Cancel"),Center);
                    return;
                }
                panel(f,menu.load?81:18,11,61,15,gold);
                text(f,18,13,61,tr(U"< 存档",U"< Save"),Center,menu.load?paper:ink);
                text(f,81,13,61,tr(U"读档 >",U"Load >"),Center,menu.load?ink:paper);
                for (int i=0;i<SaveMenu::count;++i) {
                    int y=33+i*17;
                    auto &slot=menu.slots[i];
                    bool active=i==menu.selected;
                    if (active) panel(f,17,y-2,126,15,enamel);
                    number(f,18,y,14,i+1,0,active?gold:mint);
                    Text name=slot.chapter==-1?tr(U"空位",U"Empty"):
                              slot.chapter<0?tr(U"无法读取",U"Unavailable"):
                              slot.chapter<lastChapter?caseNote(slot.chapter,slot.ending,english).task:
                              slot.node==shift::Free?tr(U"自由探索",U"Free roam"):
                              rehearsal::title(slot.node,english);
                    text(f,39,y,102,name,Left,active?gold:paper);
                }
                Text hint=menu.state==SaveMenu::Written?tr(U"存档成功",U"Saved"):
                          menu.state==SaveMenu::Failed?tr(U"未能保存或读取",U"Save or load failed"):
                          menu.state==SaveMenu::Writing?tr(U"正在保存",U"Saving..."):
                          v.touch?tr(U"点按选择存档位",U"Tap a slot"):tr(U"上下选择  A 确认",U"Up/Dn select  A OK");
                text(f,17,83,126,hint,Center,mint);
                panel(f,17,96,125,1,line);
                text(f,17,99,126,v.touch?tr(U"返回",U"Back"):tr(U"B 返回",U"B Back"),Center,gold);
                return;
            }
            title(f, 18, 10);
            text(f, 94, 12, 45, v.preview?tr(U"试玩",U"PREVIEW"):tr(U"暂停", U"PAUSED"), Right, gold);
            panel(f, 18, 25, 123, 1, line);
            auto row = [&](int y, Text key, Text info, uint16_t tint = paper) {
                text(f, 20, y, 31, key, Center, gold);
                text(f, 56, y, 85, info, Left, tint);
            };
            row(28, v.touch ? U">" : U"SELECT",tr(U"选剧情 不存档",U"Scenes / no save"),gold);
            row(38, v.touch ? U">" : U"B",v.preview?tr(U"退出试玩",U"Exit preview"):
                tr(U"存档 / 读档",U"Save / Load"),mint);
            // Give the translated setting its own right-aligned column.
            // Keep the original row positions in sync with the touch zones.
            auto setting = [&](int y, Text key, Text label, Text value) {
                text(f, 20, y, 31, v.touch ? U"<   >" : key, Center, gold);
                text(f, 56, y, 37, label);
                text(f, 94, y, 47, value, Right, mint);
            };
            setting(49, tr(U"左右", U"< / >"), tr(U"语言", U"Voice"),
                    w.mandarin ? tr(U"普通话", U"Mandarin") : tr(U"粤语", U"Cantonese"));
            setting(60, U"L / R", tr(U"字幕", U"Text"), tr(U"中文", U"English"));
            row(71, v.touch ? U">" : U"X", tr(U"画面设置", U"Graphics"), mint);
            text(f, 20, 82, 31, tr(U"上下", U"Up/Dn"), Center, gold);
            text(f, 56, 82, 54, tr(U"调整时间", U"Set time"));
            clock(f, 116, 82, w);
            panel(f, 18, 94, 123, 1, line);
            panel(f, 19, 97, 62, 13, gold);
            text(f, 19, 98, 62, v.touch ? tr(U"继续", U"Resume") : tr(U"A 继续", U"A Resume"), Center,
                 ink);
            if (v.preview)
                text(f, 84, 98, 56, v.touch ? tr(U"暴雨救援", U"Rescue") : tr(U"Y 救援", U"Y Rescue"),
                     Center, mint);
            else
                text(f, 86, 98, 54, v.touch ? tr(U"重置", U"Reset") : tr(U"Y 重置", U"Y Reset"), Center);
            return;
        }
        if (v.largeMap) {
            dispatch(f, w, v);
            return;
        }
        floating = true;
        dock(-1, -1);
        radar(f, w, v);
        if (v.touch && !w.sailing)
            touchControls(f, w, v);
        dock(-1, -1);
        constexpr int width = 160, height = 120, margin = 3;
        auto right = width - margin;
        Text task = currentTask(w);
        stamp(f, chart::Target, 8, 10, 9);
        text(f, 14, margin + 2, 50, task, Left, 0xffff);
        int distanceX = 19 + measure(task);
        int range = int(std::sqrt(detail::distanceSq(w.player.pos, w.guidedGoal())) + .5f);
        if (w.gate >= 0)
            number(f, distanceX, margin + 2, 25, int(std::ceil(w.raceTime)), U'S');
        else if (w.stage == 2 && !w.radioQuest() && !w.navigation && !w.nightRoute())
            number(f, distanceX, margin + 2, 25, w.deliveries);
        else
            number(f, distanceX, margin + 2, range >= 100 ? 20 : range >= 10 ? 15 : 10, range, U'M');
        dock(1, -1);
        chip(f, right - 40, margin + 1, true);
        clock(f, right - 27, margin + 2, w);
        // Right aligned cash counter and a compact stereo readout, always
        // clear of the action icons and the left-hand mission text.
        int digits = 1;
        for (int v = std::min(w.cash, 99999); v > 9; v /= 10)
            ++digits;
        text(f, right - 8 - digits * 5, 16, 5, U"$", Right, 0x9ff0);
        number(f, right - 2 - digits * 5, 16, digits * 5, w.cash, 0, 0x9ff0);
        // Keep both gauges clear of the clock, money, camera button and radar.
        const auto &life=w.life;
        const uint16_t red=life.health<=25 ? 0xfb26 : 0xf248;
        const bool vest=life.armor || life.absorbed();
        panel(f, right-46,25,45,vest ? 7 : 4,ink);
        auto gauge=[&](int y,int value,int before,int maximum,uint16_t color) {
            auto width=[&](int n){ return n>0 ? std::max(1,(43*n+maximum/2)/maximum) : 0; };
            int fill=width(value);
            if (life.feedback>0 && before>value) {
                int end=width(life.trail(before,value));
                panel(f,right-45+fill,y,end-fill,2,life.feedback>.4f ? paper : gold);
            }
            panel(f,right-45,y,fill,2,color);
        };
        gauge(26,life.health,life.previousHealth,100,red);
        if (vest) gauge(29,life.armor,life.previousArmor,50,0x657f);
        const auto cross=life.wounded() && life.feedback>.4f ? paper : red;
        panel(f,right-52,26,5,2,cross);
        panel(f,right-50,24,1,6,cross);
        if (w.driving) {
            if (v.touch) {
                // Camera silhouette and lens, docked with the radio hit target.
                const auto tint = v.cockpit ? mint : paper;
                panel(f, 140, 32, 16, 11, ink);
                panel(f, 141, 33, 14, 9, tint);
                panel(f, 144, 31, 6, 2, tint);
                panel(f, 145, 34, 6, 7, ink);
                panel(f, 146, 35, 4, 5, tint);
                panel(f, 147, 36, 2, 3, ink);
            } else if (w.lightsOn()) {
                icon(f, Icon::Headlamp, 141, 33, 10, mint);
            }
            constexpr Text cn[] = {U"晚渡", U"霓虹道", U"铜锣湾", U"雨巷", U"零时舞池", U"关闭"};
            constexpr Text en[] = {U"Last Boat", U"Neon Rd", U"Bay Funk", U"Rain", U"Midnight", U"Off"};
            static_assert(std::size(cn) == World::stereoOff + 1 && std::size(en) == std::size(cn));
            // Four green deck LEDs follow the tempo of the selected tape.
            if (w.station < World::stereoOff && f.bytes_used() < 46100) {
                constexpr float bpm[] = {82, 114, 103, 73, 123};
                int beat = int(v.elapsed * bpm[w.station] / 30.f);
                constexpr int led[] = {1, 2, 3, 4, 3, 2, 2, 1};
                for (int i = 0; i < 4; ++i) {
                    int h = led[(beat + i * 3) & 7];
                    panel(f, 119 + 3 * i, 54 - h, 2, h, mint);
                }
            }
            text(f, 95, 55, 5, U"<", Left, mint);
            text(f, 102, 55, 46, english ? en[w.station] : cn[w.station], Center,
                 w.station == World::stereoOff ? paper : gold);
            text(f, 151, 55, 5, U">", Left, mint);
        }
        int y = w.driving && v.touch ? 43 : 31;
        dock(-1, -1);
        if (w.job || w.bulletin > 0 || w.getaway > 0) {

            Text label = w.getaway > 0      ? tr(U"驶离现场", U"Escape")
                         : w.bulletin > 0   ? (w.payout > 0   ? tr(U"收入", U"Earned")
                                               : w.payout < 0 ? tr(U"罚金", U"Fine")
                                                              : tr(U"任务失败", U"Job failed"))
                         : w.job == Minibus ? (w.leg == 0   ? tr(U"首站", U"Stop 1/5")
                                               : w.leg == 1 ? tr(U"第2站", U"Stop 2/5")
                                               : w.leg == 2 ? tr(U"第3站", U"Stop 3/5")
                                               : w.leg == 3 ? tr(U"第4站", U"Stop 4/5")
                                                            : tr(U"终点站", U"Stop 5/5"))
                         : w.job != Freight ? tr(U"剩余时间", U"Time left")
                                            : tr(U"货运限时", U"Time left");
            if (w.getaway <= 0 && w.bulletin > 0 && w.smoothTrip)
                label = tr(U"平稳到站", U"Smooth");
            if (w.getaway <= 0 && w.bulletin > 0 && w.newTrack)
                label = tr(U"新曲解锁", U"New song");
            if (w.getaway <= 0 && w.bulletin > 0 && w.failure != Failure::None)
                label = w.failure == Failure::Lost        ? tr(U"回西港重试", U"Retry pier")
                        : w.failure == Failure::Time      ? tr(U"超时重试", U"Time out")
                        : w.failure == Failure::Abandoned ? tr(U"中途下车", U"Walked out")
                        : w.failure == Failure::Burning   ? tr(U"车辆起火", U"Car fire")
                                                          : tr(U"碰撞失败", U"Damaged");
            text(f, margin + 6, margin + 22, 52, label);
            if (w.getaway > 0 || w.bulletin <= 0)
                number(f, margin + 58, margin + 22, 22,
                       int(std::ceil(w.getaway > 0 ? w.getaway : w.jobClock)), U'S');
            else if (w.payout)
                number(f, margin + 58, margin + 22, 22, std::abs(w.payout));
            if (w.cargoJob()) {
                panel(f, margin + 4, margin + 35, 79, 3, ink);
                panel(f, margin + 4, margin + 35, std::max(1, int(w.cargoHealth * 79)), 3,
                      w.job == Minibus && w.cargoHealth < .9f ? gold : 0x7736);
                if (w.job == Minibus) {
                    panel(f, margin + 75, margin + 35, 1, 3, ink);
                    if (w.dwell > 0) {
                        panel(f, margin + 4, margin + 39, 79, 2, ink);
                        panel(f, margin + 4, margin + 39, int(w.dwell / dwellTime * 79), 2, gold);
                    }
                }
            }
        }
        dock(1, -1);
        int insideShop = detail::shopAt(w.player.pos);
        if (w.alarm > 0 || w.rush > 0 || indoors(w.player.pos) >= 0 || insideShop >= 0) {
            bool timed = w.alarm > 0 || w.rush > 0;

            text(f, right - 45, y + 2, timed ? 27 : 40,
                 w.alarm > 0                        ? tr(U"警戒", U"Alert")
                 : w.rush > 0                       ? tr(U"加速", U"Boost")
                 : insideShop == 0                  ? tr(U"海景冰室", U"Cafe")
                 : insideShop == 1                  ? tr(U"金记烧味", U"Roast")
                 : floorHeight(w.player.pos) > 2.6f ? tr(U"二楼", U"Floor 2")
                                                    : tr(U"一楼", U"Floor 1"));
            if (timed)
                number(f, right - 16, y + 2, 12, int(std::ceil(w.alarm > 0 ? w.alarm : w.rush)));
            y += 12;
        }
        if (w.car.fire > 0 && w.at(w.car.pos, 10)) {

            text(f, right - 46, y + 2, 30, w.driving ? tr(U"快下车", U"EXIT") : tr(U"快离开", U"RUN"));
            number(f, right - 14, y + 2, 11, int(std::ceil(w.car.fire)), U'S');
            y += 16;
        }
        if (w.discharge > 0) {
            dock(0,0);
            text(f,40,55,80,tr(U"医院救治",U"Treated"),Center,paper);
            text(f,61,66,19,U"-$",Right,gold);
            number(f,82,66,18,w.treatmentFee,0,gold);
        } else if (w.hitFlash > 0 || (life.feedback>.32f && (life.wounded() || life.absorbed()))) {
            dock(0, 0);
            const bool blocked=w.hitFlash<=0 && !life.wounded();
            text(f, 58, 67, 44, w.hitFlash>0 ? tr(U"击中",U"HIT") :
                 blocked ? tr(U"护甲",U"VEST") : tr(U"受伤",U"HURT"), Center, blocked ? mint : rust);
        }
        if (w.driving && w.car.damage() > .02f) {
            dock(1, 1);
            int hp = int(40 * (1 - w.car.damage()));
            panel(f, right - 43, 67, 42, 4, ink);
            if (hp > 0)
                panel(f, right - 42, 68, hp, 2, hp < 13 ? 0xe103 : gold);
        }
        if (v.transit > 0)
            return;
        Text prompt;
        int npc = w.nearCast();
        if (w.move == Move::Sit)
            prompt = tr(U"A 起身", U"A Stand");
        else if (w.move == Move::Swim)
            prompt = w.hasBuoy()                             ? tr(U"A 打捞", U"A Grab")
                     : w.at(waterLadder, 1.8f)               ? tr(U"A 爬梯", U"A Climb")
                     : w.navigation == Salvage && w.buoy < 3 ? tr(U"游向浮标", U"To buoy")
                                                             : tr(U"游回黄梯", U"To ladder");
        else if (w.move != Move::Walk)
            return;
        else if (w.roofLookoutHere())
            prompt = tr(U"A 记录景点", U"A Log lookout");
        else if (w.roofLadderHint()>=0)
            prompt=w.roofSupport()>=0 ? tr(U"A 下梯",U"A Descend") : tr(U"A 上楼顶",U"A Climb");
        else if (w.roofSupport()>=0) {
            if (w.roofLookouts & (1u << w.roofSupport()))
                return;
            prompt = tr(U"去楼顶标记", U"Find roof marker");
        }
        else if (w.towable())
            prompt = tr(U"A 抢修", U"A Refit");
        else if (w.canRead())
            prompt = w.chapter == 10 ? tr(U"A 交单", U"A File") : tr(U"A 查看", U"A Read");
        else if (w.canInspect())
            prompt = tr(U"A 验车", U"A Check");
        else if (w.canCollect())
            prompt = tr(U"A 唱片", U"A Record");
        else if (w.dwell > 0 || (w.job == Minibus && w.inBay()))
            prompt = w.dwell <= 0      ? tr(U"请停稳", U"Brake")
                     : w.droppingOff() ? tr(U"乘客下车", U"Alighting")
                                       : tr(U"乘客上车", U"Boarding");
        else if (w.approachingStop())
            prompt = w.leg == lastStop ? tr(U"前面总站", U"Last stop") : tr(U"前面有落", U"Stop ahead");
        else if (w.stopHere())
            prompt = std::abs(w.speed) >= 1.65f  ? tr(U"停车接单", U"Stop here")
                     : w.stopHere() == Minibus   ? tr(U"A 开班", U"A Start")
                     : w.stopHere() == Medic     ? tr(U"A 急救", U"A Rescue")
                     : w.stopHere() == Generator ? tr(U"A 装车", U"A Load")
                     : w.stopHere() == 1         ? tr(U"A 载客", U"A Taxi")
                                                 : tr(U"A 货运", U"A Haul");
        else if (w.job && w.needsStop() && w.at(w.objective(), 5.f))
            prompt = tr(U"停车交付", U"Stop here");
        else if (!w.driving && w.atSeat())
            prompt = tr(U"A 坐下", U"A Sit");
        else if (!w.driving && w.at(poolEntry, 1.44f))
            prompt = tr(U"A 下水", U"A Swim");
        else if (w.canVault())
            prompt = tr(U"X 翻墙", U"X Vault");
        else if (w.atStart())
            prompt = tr(U"A 竞速", U"A Race");
        else if (w.atShopBay() && w.cash >= w.repairPrice())
            prompt = w.repairPrice() ? tr(U"A 修车12", U"A Fix 12") : tr(U"A 免费修", U"A Free");
        else if (npc >= 0 && (!w.canUseTarget() || w.radioQuest()))
            prompt = npc == 2 ? tr(U"A 商店", U"A Shop") : tr(U"A 交谈", U"A Talk");
        else if (w.bonusHere() >= 0)
            prompt = w.bonusHere() ? tr(U"A 调台", U"A Tune") : tr(U"A 录音", U"A Tape");
        else if (int shop = w.foodCounter(); shop >= 0)
            prompt = w.rush > 0                 ? tr(U"已补给", U"Boosted")
                     : w.cash < w.mealPrice(shop) ? tr(U"钱不够", U"No cash")
                     : shop == 0                  ? tr(U"A 奶茶 6", U"A Tea 6")
                                                  : tr(U"A 叉烧饭9", U"A Rice 9");
        else if (w.atMarket())
            prompt = w.rush > 0   ? tr(U"已补给", U"Boosted")
                     : w.cash < 5 ? tr(U"钱不够", U"No cash")
                                  : tr(U"A 鲜果 5", U"A Fruit 5");
        else if (w.atSoda())
            prompt = w.rush > 0   ? tr(U"已饮用", U"Boosted")
                     : w.cash < 3 ? tr(U"钱不够", U"No cash")
                                  : tr(U"A 水 3", U"A Drink 3");
        else if (w.canUseTarget())
            prompt = w.stage == 0   ? tr(U"A 取件", U"A Collect")
                     : w.stage == 1 ? tr(U"A 交货", U"A Deliver")
                                    : tr(U"A 再接单", U"A New job");
        else if (w.canUsePierSwitch())
            prompt = w.chapter == 5 ? tr(U"A 送电", U"A Power")
                     : w.pierLights ? tr(U"A 关灯", U"A Off")
                                    : tr(U"A 开灯", U"A On");
        else if (!w.driving && w.canBoard())
            prompt = w.moving(w.nearestDoor()) ? tr(U"A 拦车", U"A Hail")
                     : w.canSteal()            ? tr(U"A 抢车", U"A Steal")
                                               : tr(U"A 上车", U"A Enter");
        else if (w.driving && w.canExit())
            prompt = tr(U"A 下车", U"A Exit");
        else if (!w.driving && !w.chapter && detail::shopAt(w.player.pos) < 0 &&
                 detail::distanceSq(w.player.pos, cast[0].pos) < 40)
            prompt = tr(U"冰室交谈", U"See Tong");
        if (w.nightNear())
            prompt = std::abs(w.speed) > 1.5f                     ? tr(U"先停车", U"Stop first")
                     : w.driving && !w.coachTrip() ? tr(U"A 下车", U"A Exit")
                     : w.waiting()                                ? tr(U"等阿健", U"Wait Kin")
                     : w.story.node == shift::Horn                ? tr(U"A 鸣笛", U"A Horn")
                                                                  : tr(U"A 继续", U"A Next");
        else if (w.streetScene() >= 0)
            prompt = tr(U"A 街坊", U"A Meet");
        if (w.caseThanks > 0 || (w.inCase() && w.trail.line > 0)) {
            dock(0, 1);
            Text line = w.caseThanks > 0
                            ? tr(U"工头  好在有你，赶得切开船。", U"Foreman  Just in time!")
                        : w.trail.phase == World::Search
                            ? tr(U"工头  货印丢了，查查拖船簿。", U"Foreman  Seal gone. Read log.")
                        : w.trail.phase == World::Sneak
                            ? tr(U"阿远  西仓收过货，绕后门去。", U"Yuan  Behind the west shed.")
                        : w.trail.phase == World::Chase
                            ? (w.trail.quiet
                                   ? tr(U"阿远  这签名是假货，站住！", U"Yuan  Forged signature! Stop!")
                                   : tr(U"阿远  他看见我了，快追！", U"Yuan  He saw me! After him!"))
                        : w.trail.phase == World::Return
                            ? tr(U"阿远  拿回来了，送还工头。", U"Yuan  Back to the foreman.")
                            : Text{};
            if (!line.empty())
                text(f, 7, 63, 146, line, Center, paper);
        }
        if (w.bikeHere())
            prompt = tr(U"A 骑车", U"A Ride");
        if (w.bike.riding)
            prompt = std::abs(w.bike.speed) <= .86f ? tr(U"A 下车", U"A Get off") : Text{};
        if (w.trailHere()) {
            switch (w.trail.phase) {
            case World::Idle:
                prompt = tr(U"A 问工头", U"A Ask");
                break;
            case World::Search:
                prompt = tr(U"A 查记录", U"A Read");
                break;
            case World::Sneak:
                prompt = tr(U"A 查货箱", U"A Search");
                break;
            default:
                prompt = tr(U"A 交印", U"A Return");
                break;
            }
        }
        if (w.inCase()) {
            dock(0, -1);
            if (w.trail.phase == World::Sneak || w.trail.phase == World::Fight) {
                const bool watch = w.trail.phase == World::Sneak;
                int amount = watch ? int(50 * w.trail.seen) : (3 - w.trail.blows) * 16;
                panel(f, 54, 18, 52, 4, ink);
                if (amount)
                    panel(f, 55, 19, amount, 2, amount > 31 ? 0xf225 : gold);
                if (!watch)
                    panel(f, 55, 24, (3 - w.trail.wounds) * 16, 2, mint);
            }
            if (w.trail.phase == World::Chase)
                number(f, 70, 16, 20, int(std::ceil(w.trail.limit)), U'S');
            if (prompt.empty() && !w.bike.riding && !w.driving)
                prompt =
                    w.trail.phase == World::Sneak ? tr(U"慢走避人", U"Stay quiet")
                    : w.trail.phase == World::Fight
                        ? (w.trail.windup > .30f ? tr(U"快躲开", U"Dodge") : tr(U"迎面出拳", U"Punch"))
                    : w.trail.phase == World::Chase ? tr(U"追上他", U"Catch him")
                                                    : Text{};
        }
        if (w.helm())
            prompt=w.atSea() ? tr(U"A 返航", U"A Return") : tr(U"A 出海",U"A Sail");
        else if (w.nearbyExtra()>=0 && !w.nightNear() && w.streetScene()<0)
            prompt=tr(U"A 交谈",U"A Talk");
        if (w.sailing) {
            prompt={};
            dock(1,1);
            text(f, 105, 104, 50, v.touch ? tr(U"跳过 >>",U"Skip >>") : tr(U"B 跳过",U"B Skip"),
                 Right,paper);
        }
        if ((w.thought>0 || w.chat>0) && !w.sailing && f.bytes_used()<45000) {
            shift::Role who;
            const auto words=streetLine(w,who);
            if (words.zh) {
                floating=true;
                dock(0,1);
                subtitles(f,shift::roles[who].get(english,w.mandarin),
                          words.get(english,w.mandarin),v.touch ? 72 : 99);
            }
        }
        if (!prompt.empty() || (w.driving && !v.driverView(w)) || w.bike.riding) {
            dock(v.touch ? 0 : 1, 1);
            int x = v.touch ? 57 : right - 56, y = height - margin - 16;

            if (prompt.size() > 2 && prompt[1] == U' ' && (prompt[0] == U'A' || prompt[0] == U'X')) {
                if (v.touch) {
                    auto action = prompt.substr(2);
                    int pos = 80 - (measure(action) + 13) / 2;
                    Icon glyph = prompt[0] == U'X' ? Icon::Jump : actionIcon(w);
                    uint16_t tint = prompt[0] == U'X' ? 0x75de : gold;
                    icon(f, glyph, pos + 1, y + 4, 10, ink);
                    icon(f, glyph, pos, y + 3, 10, tint);
                    text(f, pos + 13, y + 3, measure(action), action, Left, tint);
                } else {
                    auto action = prompt.substr(2);
                    int start = right - 17 - measure(action);
                    chip(f, start, y + 2, false);
                    text(f, start, y + 3, 12, prompt.substr(0, 1), Center, gold);
                    text(f, start + 15, y + 3, measure(action), action);
                }
            } else if (!prompt.empty())
                text(f, x + 3, y + 3, 51, prompt, Center);
            else {
                number(f, x + 4, y + 3, 17,
                       int(std::abs(w.bike.riding ? w.bike.speed : w.speed) * 3.6f));
                text(f, x + 26, y + 3, 24, U"KM/H", Left, w.bike.riding && w.bike.fast ? gold : mint);
            }
        }
    }
};
} // namespace
void hud(Frame &f, const World &w, const View &v, pxa::game::Renderer *renderer) {
    beginText();
    Overlay{v,renderer}.draw(f, w, v);
}
} // namespace tide
