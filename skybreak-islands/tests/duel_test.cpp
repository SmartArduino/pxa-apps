#include "../duel_wire.hpp"
#include "../lobby.hpp"

#include <cassert>
#include <limits>

using namespace sky;

int main() {
    LocalAddress ip{};
    assert(parse_local_address("192.168.1.100",ip));
    assert((ip==LocalAddress{192,168,1,100}));
    for (const auto address:{"192.168.1","192.168.1.256","192.168.1.1.","0.0.0.0","224.0.0.1"})
        assert(!parse_local_address(address,ip));

    World world;
    DuelMatch match(world);
    match.start(Airframe::patrol,Airframe::dart,0);
    const auto initial=match.snapshot();
    constexpr float dt=1.f/60;
    for (int i=0;i<90;++i) match.step({.paused=true},{},dt);
    assert(match.snapshot().seconds==duel_seconds);
    assert(match.snapshot().planes[0].craft.pos.z==initial.planes[0].craft.pos.z);
    match.step({},{.waiting=true},dt);
    assert(match.snapshot().planes[1].craft.pos.z==initial.planes[1].craft.pos.z);

    DuelControls attack{.flight={.fire=true},.missile=1};
    for (int i=0;i<125 && match.snapshot().planes[1].hull==duel_health;++i)
        match.step(attack,{},dt);
    auto state=match.snapshot();
    assert(state.planes[0].missiles==1 && state.planes[1].hull<duel_health);

    match.start(Airframe::patrol,Airframe::dart,0);
    bool saw_respawn=false;
    for (int i=0;i<1800 && !match.snapshot().result;++i) {
        match.step({},{.flight={.climb=-1}},dt);
        saw_respawn=saw_respawn || match.snapshot().planes[1].spawn>1;
    }
    state=match.snapshot();
    assert(saw_respawn && state.result==1 && state.planes[0].score==duel_goal);
    Game view(world);
    show_duel(view,state,1,dt,true);
    assert(view.player.type==Airframe::dart && view.duel.opponent_score==duel_goal && view.duel.result==2);

    using namespace duel_wire;
    state.tracer_count=1;
    state.tracers[0]={{1800,800,1800},{0,270,0},true,true};
    state.planes[0].craft.pitch=-3.08f;
    state.planes[0].flight_path=3.11f;
    state.planes[0].craft.loop=Loop::up;
    Writer snapshot(Kind::state,83,100);
    duel_wire::state(snapshot,state);
    Reader incoming{snapshot.packet()};
    Header h{};
    DuelState received;
    assert(header(incoming,h) && h.kind==Kind::state && h.token==83 && h.sequence==100);
    assert(duel_wire::state(incoming,received) && received.result==1);
    assert(received.planes[0].craft.pitch==-3.08f && received.planes[0].flight_path==3.11f);
    assert(received.planes[0].craft.loop==Loop::up);
    assert(received.tracers[0].owner && received.tracers[0].pos.y==800);
    for (std::size_t n=0;n<snapshot.count;++n) {
        Reader partial{snapshot.packet().first(n)};
        assert(!header(partial,h) || !duel_wire::state(partial,received));
    }
    state.planes[0].craft.pos.x=std::numeric_limits<float>::quiet_NaN();
    Writer malformed(Kind::state,83,101);
    duel_wire::state(malformed,state);
    Reader invalid{malformed.packet()};
    assert(header(invalid,h) && !duel_wire::state(invalid,received));
    assert(received.result==1);

    Writer input(Kind::input,83,1);
    const DuelControls sent{.flight={-.75f,.25f,true,false,true},.missile=255,.waiting=true,
                            .loop=next_loop_command(0,Loop::down)};
    controls(input,sent);
    Reader input_packet{input.packet()};
    DuelControls decoded;
    assert(header(input_packet,h) && controls(input_packet,decoded));
    assert(std::abs(decoded.flight.turn-sent.flight.turn)<.01f && decoded.flight.fire && decoded.flight.roll);
    assert(!decoded.flight.boost && decoded.missile==255 && decoded.waiting && decoded.loop==3);
    assert(newer(0,0xffffffffu) && !newer(0xffffffffu,0) && !newer(3,3));

    match.start(Airframe::patrol,Airframe::maritime,0);
    const DuelControls up{.loop=next_loop_command(0,Loop::up)};
    const DuelControls down{.loop=decoded.loop};
    bool inverted[2]{};
    for (int i=0;i<360;++i) {
        match.step(up,down,dt);
        state=match.snapshot();
        for (unsigned plane=0;plane<2;++plane)
            inverted[plane]|=std::cos(state.planes[plane].craft.pitch)<-.93f;
    }
    assert(inverted[0] && inverted[1]);
    assert(state.planes[0].craft.loop==Loop::none && state.planes[1].craft.loop==Loop::none);
    state.planes[0].craft.pitch=-3.08f;
    state.planes[0].craft.loop=Loop::up;
    state.planes[1].craft.pitch=3.08f;
    state.planes[1].craft.loop=Loop::down;
    show_duel(view,state,0,dt,true);
    state.planes[0].craft.pitch=3.08f;
    state.planes[1].craft.pitch=-3.08f;
    show_duel(view,state,0,dt,false);
    assert(std::abs(view.player.pitch)>3.f && std::abs(view.enemies[0].craft.pitch)>3.f);
}
