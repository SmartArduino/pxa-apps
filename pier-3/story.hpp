#pragma once
#include "simulation.hpp"
#include <string_view>
namespace tide {
enum Speaker { Yuan, Tong, Hai, Lin, Dispatch };
enum Shot { Pair, Close, Reverse, Detail, Harbour };
struct Line {
    Speaker speaker;
    Shot shot;
    std::u32string_view zh, en;
};
// In dialogue shots the positive side of the actor axis is always camera left.
// Voice take numbers are stable indices in this table, in story order.
inline constexpr Line script[] = {
    {Tong, Pair, U"阿远，再不喝，奶茶真凉了。", U"Yuan, your tea's gone cold."},
    {Yuan, Reverse, U"打包吧，我得赶最后一班船！", U"To go. I'm on the last ferry."},
    {Tong, Close, U"别赶了，三号码头停航了。", U"Save your legs. Pier 03 shut."},
    {Yuan, Reverse, U"啊？我妈还等我吃饭呢。", U"Mum's waiting up with dinner."},
    {Tong, Pair, U"引航灯又灭了。你问问海叔。", U"Light's out again. Ask Hai."},
    {Tong, Close, U"票先留着。我给你妈打个电话。", U"Keep the ticket. I'll ring Ma."},
    {Hai, Pair, U"脚底下滑！刚卸了一车冰。", U"Mind the ice we just unloaded."},
    {Yuan, Reverse, U"海叔，保险丝怎么又断了？", U"Another fuse, Uncle Hai?"},
    {Hai, Close, U"这星期都烧三根了。你闻闻。", U"Third this week. Smell that?"},
    {Yuan, Reverse, U"有股焦味。上回你说是受潮。", U"Burnt. You said it was damp."},
    {Hai, Pair, U"昨晚那通电话，我给录下来了。", U"I taped the call last night."},
    {Hai, Close, U"带子在楼上，旁边有二十块。", U"Tape upstairs. Twenty by it."},
    {Hai, Pair, U"去林伯那儿买根原装的。", U"Get the right fuse from Lin."},
    {Dispatch, Detail, U"七号临时线，只借到天亮。", U"Feed seven. Till dawn only."},
    {Dispatch, Detail, U"西港车队，听到请回九三台。", U"West depot, reply on 93."},
    {Yuan, Close, U"海叔，你倒是说借给谁了？", U"Who borrowed it, Uncle Hai?"},
    {Lin, Pair, U"海叔又让你来买保险丝？", U"Hai sent you for another fuse?"},
    {Yuan, Reverse, U"嗯。楼上那台收音机还好使吗？", U"Does that old set still work?"},
    {Lin, Close, U"比我耳朵好使！你找哪个台？", U"Better than my ears. Which?"},
    {Yuan, Reverse, U"九三，西港车队。", U"West depot. Ninety-three."},
    {Lin, Pair, U"慢点拧，多一格就全是杂音。", U"Easy. One click too far, hiss."},
    {Yuan, Detail, U"九三台，这旋钮也太松了。", U"93... This knob's falling off."},
    {Yuan, Detail, U"亮了！那根临时线总算拆了。", U"Lamp's on. The feed's off."},
    {Yuan, Close, U"七号铅封……西港的章？", U"Seal seven. West depot stamp."},
    {Yuan, Detail, U"借电的是北角冷库？", U"North Point cold store."},
    {Yuan, Detail, U"海叔签的。说好就借一晚上。", U"Hai signed. One night only."},
    {Yuan, Detail, U"怎么没填车牌号？", U"Why's the truck plate blank?"},
    {Yuan, Close, U"不行，我得去冷库看看。", U"I'd better check the store."},
    {Yuan, Detail, U"电表不转了。门缝还在滴水。", U"Meter's dead. Door's dripping."},
    {Yuan, Close, U"送发电机的车就没来过。", U"No truck ever came."},
    {Yuan, Detail, U"喂，西港吗？我去拉发电机。", U"West depot? I'll collect it."},
    {Dispatch, Detail, U"到北场报七号。别走海边那条。", U"North yard. Job 7. Avoid quay."},
    {Yuan, Close, U"知道了，我走坡口。", U"Right. Over the hill."},
    {Tong, Pair, U"幸亏你来得快，鱼没给退回来。", U"You made it. No more returns."},
    {Yuan, Reverse, U"可车队说，昨晚就备好货了。", U"It was ready last night."},
    {Tong, Close, U"海叔跟我说了，他勾的是自提。", U"Hai ticked pickup. He told me."},
    {Yuan, Reverse, U"怪不得没写车牌号。", U"That's why there was no plate."},
    {Tong, Pair, U"租金只够付到明早。钱没了。", U"The hire runs out at dawn."},
    {Yuan, Reverse, U"钱拿去拉专线，冷库怎么办？", U"New pier line. Then the fish?"},
    {Tong, Close, U"借隔壁的冰柜，少进点货。", U"Share a freezer. Order less."},
    {Tong, Pair, U"要不买下发电机，码头轮班守。", U"Or buy it. Staff the old line."},
    {Yuan, Reverse, U"来，两张报价单摆一块儿看看。", U"Let's see both quotes."},
    {Yuan, Reverse, U"海叔，下回看清了再签。", U"Read the next one, Uncle Hai."},
    {Hai, Close, U"那会儿我抱着冰，满手都是水。", U"Wet hands from all that ice."},
    {Hai, Pair, U"是我勾错了。来，单子给我。", U"My mistake. Hand it over."},
    {Yuan, Detail, U"编号没错。单子放收件箱里？", U"Serial matches. In the slot?"},
    {Dispatch, Detail, U"对，自己那份可收好了。", U"Yes. Keep the carbon copy."},
    {Hai, Close, U"明早拉线。今晚我守到末班船。", U"I stand watch till last ferry."},
    {Hai, Pair, U"车坏了就来，修车算我的。", U"Bring it here. Repairs on me."},
    {Tong, Harbour, U"阿远，靠窗的票给你留着呢！", U"I kept your window seat."},
    {Yuan, Detail, U"粉红色那张，我收好了。", U"I've kept the pink copy."},
    {Dispatch, Detail, U"鱼市包你的车，每趟多给十八。", U"Fish market adds 18 per fare."},
    {Tong, Harbour, U"快上船！你妈给你留了汤。", U"Hop on! Mum saved you soup."},
    {Dispatch, Detail, U"九三收到。先别送电！", U"Channel 93. Hold the switch."},
    {Yuan, Close, U"我在林伯店里。七号怎么了？", U"At Lin's. What about seven?"},
    {Dispatch, Detail, U"冷机一开就跳闸，先把线断了。", U"Compressor trips it. Isolate."},
    {Yuan, Detail, U"好，先断临时线，再换保险丝。", U"Feed off, then the new fuse."},
    {Yuan, Reverse, U"单子是你签的。车呢？", U"Your name. Where's the van?"},
    {Hai, Close, U"你看最底下……我勾的哪一格？", U"Look at the very last box."},
    {Yuan, Reverse, U"自提？你以为人家给送过来？", U"Pickup. You thought delivery?"},
    {Hai, Pair, U"可不是嘛。我等车，车队等我。", U"We both waited for each other."},
};
#include "cantonese.inc"
#include "generated/takes.inc"
#include "generated/yue.inc"
static_assert(sizeof(yueMs) == sizeof(takeMs) && sizeof(yueJaw) == sizeof(jaw));
static_assert(sizeof(takeMs) / sizeof(*takeMs) == sizeof(script) / sizeof(*script));
namespace sceneId {
inline constexpr int Cafe = 0, CafeCount = 6;
inline constexpr int HaiIntro = 6, HaiIntroCount = 7;
inline constexpr int Tape = 13, TapeCount = 3;
inline constexpr int Shop = 16, ShopCount = 5;
inline constexpr int Tune = 21, TuneCount = 1;
inline constexpr int Relit = 22, RelitCount = 2;
inline constexpr int Waybill = 24, WaybillCount = 4;
inline constexpr int ColdStore = 28, ColdStoreCount = 5;
inline constexpr int Funding = 33, FundingCount = 9;
inline constexpr int PierFile = 42, PierFileCount = 3;
inline constexpr int MarketFile = 45, MarketFileCount = 2;
inline constexpr int PierEnd = 47, PierEndCount = 3;
inline constexpr int MarketEnd = 50, MarketEndCount = 3;
inline constexpr int DispatchCall = 53, DispatchCallCount = 4;
inline constexpr int Confession = 57, ConfessionCount = 4;
} // namespace sceneId
struct Film {
    static constexpr float cafeLead = 4.35f;
    bool cafe() const { return line >= 0 && line < sceneId::CafeCount; }
    int line = -1, end = 0, contact = -1;
    float time = 0;
    bool mandarin = false;
    bool playing() const { return line >= 0; }
    bool prologue() const { return line == 0 && time < 0; }
    bool arriving() const { return line == sceneId::HaiIntro && time < 0; }
    bool restoring() const { return line == sceneId::Relit && time < 0; }
    int take() const { return time < 0 ? -1 : line; }
    static_assert(std::size(replyMs) == std::size(script));
    float duration() const { return ((mandarin ? takeMs : yueMs)[line] + replyMs[line]) * .001f; }
    float fraction() const {
        float length = arriving() ? 2.95f : restoring() ? 1.92f : cafeLead;
        return time < 0 ? std::clamp(1.f + time / length, 0.f, 1.f) : std::min(1.f, time / duration());
    }
    float flick() const {
        return detail::easeRange(.44f, .67f, fraction()) * (1 - detail::easeRange(.73f, .97f, fraction()));
    }
    bool exchange() const { return line == 5 || line == sceneId::PierFile + 2; }
    float reach() const {
        float t = fraction();
        return detail::easeRange(.04f, .43f, t) * (1 - detail::easeRange(.59f, .97f, t));
    }
    static Actor step(Actor a, float depth, float distance, float stride) {
        a.pos = detail::offset(a.pos, a.yaw, depth);
        a.stride = stride;
        a.gait = detail::wrapAngle(distance * 4.62f);
        return a;
    }
    Actor partner() const {
        Actor a = cast[contact];
        if (prologue()) {
            // Follow the door centreline, then round the outside of the fruit stall.
            // Use arc length for both position and foot phase through the bend.
            constexpr auto start = detail::tongInside;
            constexpr float r = .61f, cx = cast[0].pos.x - r, cz = start.pos.z + r;
            constexpr float straight = cx - start.pos.x, arc = r * detail::pi * .5f;
            constexpr float length = straight + arc + cast[0].pos.z - cz;
            float t = std::clamp((time + 3.61f) / 3.44f, 0.f, 1.f);
            float u = std::min(t, 1 - t);
            float ramp = u < .1f ? 5 * u * u : u - .05f;
            float d = length * (t < .5f ? ramp : .9f - ramp) / .9f;
            if (d < straight)
                a = {{start.pos.x + d, start.pos.z}, start.yaw, 0};
            else if (d < straight + arc) {
                float b = (d - straight) / r;
                a = {{cx + r * std::sin(b), cz - r * std::cos(b)}, start.yaw - b, 0};
            } else {
                a.pos.z = cz + (d - straight - arc);
                a.yaw *= detail::easeRange(-.76f, -.04f, time);
            }
            a.gait = detail::wrapAngle(d * 4.62f);
            a.stride = std::min(1.f, u * 10);
            return a;
        }
        if (exchange())
            return step(a, .185f * reach(), .185f * reach(), 0);
        return a;
    }
    const Line &current() const { return script[line]; }
    std::u32string_view subtitle(bool english) const {
        if (english)
            return current().en;
        return mandarin ? current().zh : cantonese[line].text;
    }
    Actor actor(const World &w) const {
        if (arriving() || restoring()) {
            // Start on the actual interaction spot. The player has already left the
            // car. Do not insert a second exit or a vault at the distant roadblock.
            Actor endMark = restoring() ? Actor{{-9.55f, 41.76f}, 1.42f, 0}
                : Actor{detail::offset(cast[1].pos, cast[1].yaw, 1.56f), cast[1].yaw + detail::pi, 0};
            const Vec from = w.player.pos;
            float dx = endMark.pos.x - from.x, dz = endMark.pos.z - from.z;
            float distance = std::sqrt(dx * dx + dz * dz);
            if (distance < .03f || distance > 4.f)
                return endMark;
            float t = fraction(), finish = restoring() ? .49f : .83f;
            float u = detail::easeRange(0, finish, t);
            float turn = detail::easeRange(finish * .68f, finish + .08f, t);
            float yaw = std::atan2(dx, dz);
            return {{from.x + dx * u, from.z + dz * u},
                    yaw + detail::wrapAngle(endMark.yaw - yaw) * turn,
                    detail::wrapAngle(distance * u * 4.62f),
                    std::min(1.f, distance / finish) * std::sin(detail::pi * u)};
        }
        if (contact >= 0) {
            auto a = cast[contact];
            Actor hero{detail::offset(a.pos, a.yaw, 1.56f), a.yaw + detail::pi, 0};
            if (prologue()) {
                const auto &start = w.player;
                float dx = hero.pos.x - start.pos.x, dz = hero.pos.z - start.pos.z;
                float distance = std::sqrt(dx * dx + dz * dz);
                if (distance > 5.f) return hero;
                // Clear the doorway first, so the two actors never trade places.
                float t = detail::easeRange(-cafeLead, -1.03f, time);
                float x = dx > .8f ? detail::easeRange(-cafeLead, -1.98f, time) : t;
                float z = dx > .8f ? detail::easeRange(-3.55f, -1.03f, time) : t;
                float yaw = distance < .32f ? hero.yaw : std::atan2(dx, dz);
                yaw += detail::wrapAngle(start.yaw - yaw) * (1 - detail::easeRange(-cafeLead, -3.68f, time));
                yaw += detail::wrapAngle(hero.yaw - yaw) * detail::easeRange(-1.74f, -.87f, time);
                float traveled = std::sqrt(dx * dx * x * x + dz * dz * z * z);
                return {{start.pos.x + dx * x, start.pos.z + dz * z}, yaw,
                        detail::wrapAngle(traveled * 4.62f), std::min(1.f, distance * 1.65f) * 4 * t * (1 - t)};
            }
            if (exchange())
                return step(hero, .185f * reach(), .185f * reach(), 0);
            return hero;
        }
        switch (w.talk) {
        case Conversation::Tape:
            return {{-40.2f, 43.55f}, 3.28f, 0};
        case Conversation::DispatchCall:
        case Conversation::Frequency:
            return {{7.45f, -36.96f}, -.35f, 0};
        case Conversation::Restored:
            return {{-9.55f, 41.76f}, 1.42f, 0};
        case Conversation::Ledger:
            return {{-106.07f, -84.3f}, 1.57f, 0};
        default:
            return {{116.18f, -18.02f}, 1.57f, 0};
        }
    }
    void start(const World &w) {
        using C = Conversation;
        *this = {};
        mandarin = w.mandarin;
        auto scene = [&](int first, int count, int actor = -1) {
            line = first;
            end = first + count;
            contact = actor;
        };
        switch (w.talk) {
        case C::Cafe:
            if (w.chapter == 0) {
                scene(sceneId::Cafe, sceneId::CafeCount, 0);
                time = -cafeLead;
            }
            break;
        case C::Foreman:
            if (w.chapter == 1) {
                scene(sceneId::HaiIntro, sceneId::HaiIntroCount, 1);
                time = -2.95f;
            } else if (w.chapter == 7 || w.chapter == 8)
                scene(sceneId::Confession, sceneId::ConfessionCount, 1);
            break;
        case C::DispatchCall:
            scene(sceneId::DispatchCall, sceneId::DispatchCallCount);
            break;
        case C::Tape:
            scene(sceneId::Tape, sceneId::TapeCount);
            break;
        case C::Shop:
            if (w.chapter == 3)
                scene(sceneId::Shop, sceneId::ShopCount, 2);
            break;
        case C::Frequency:
            scene(sceneId::Tune, sceneId::TuneCount);
            break;
        case C::Restored:
            scene(sceneId::Relit, sceneId::RelitCount);
            time = -1.92f;
            break;
        case C::Ledger:
            scene(sceneId::Waybill, sceneId::WaybillCount);
            break;
        case C::Meter:
            scene(sceneId::ColdStore, sceneId::ColdStoreCount);
            break;
        case C::Decision:
            scene(sceneId::Funding, sceneId::FundingCount, 0);
            break;
        case C::Handover:
            if (w.ending == 1)
                scene(sceneId::PierFile, sceneId::PierFileCount, 1);
            else
                scene(sceneId::MarketFile, sceneId::MarketFileCount);
            break;
        case C::Epilogue:
            if (w.ending == 1)
                scene(sceneId::PierEnd, sceneId::PierEndCount, 1);
            else
                scene(sceneId::MarketEnd, sceneId::MarketEndCount);
            break;
        default:
            break;
        }
    }
    void tick(float dt, bool next, bool skip) {
        if (!playing())
            return;
        if (skip) {
            line = -1;
            return;
        }
        if (time < 0 && next) {
            time = 0;
            return;
        }
        time += dt;
        if (next || time >= duration()) {
            if (++line >= end)
                line = -1;
            time = 0;
        }
    }
};
} // namespace tide
