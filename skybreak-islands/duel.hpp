#pragma once
#include "game.hpp"

namespace sky {

inline constexpr unsigned duel_health=3;
inline constexpr unsigned duel_goal=3;
inline constexpr unsigned duel_seconds=180;

struct DuelControls {
    Input flight{};
    std::uint8_t missile=0;
    bool paused=false, waiting=false;
    std::uint8_t loop=0;
};

// The low bit holds the direction. The upper bits distinguish successive
// commands so repeated UDP input packets execute each press just once.
inline std::uint8_t next_loop_command(std::uint8_t previous,Loop direction) {
    return std::uint8_t(((previous&0xfeu)+2u)|unsigned(direction==Loop::down));
}

struct DuelPlane {
    Craft craft;
    float speed=0,energy=1,heat=0,flight_path=0;
    std::uint8_t hull=duel_health,missiles=2,score=0,spawn=0;
};

struct DuelTracer {
    Vec pos,velocity;
    bool owner=false,missile=false;
};

struct DuelState {
    std::array<DuelPlane,2> planes{};
    std::array<DuelTracer,26> tracers{};
    unsigned tracer_count=0,seconds=duel_seconds,result=0;
    bool paused=false,waiting=false;
};

class DuelMatch {
public:
    explicit DuelMatch(const World& world): fighters{Game(world),Game(world)} {}
    void start(Airframe first,Airframe second,std::uint8_t missile);
    void step(const DuelControls& local,const DuelControls& remote,float dt);
    DuelState snapshot() const;

private:
    std::array<Game,2> fighters;
    std::array<float,2> respawn{};
    std::array<std::uint8_t,2> spawn_count{},used_missile{},used_loop{};
    float elapsed=0;
    unsigned result=0;

    void spawn(unsigned index,bool first);
    void knock_out(unsigned target);
};

// Interpolate poses while applying authoritative health, ammunition and scores.
void show_duel(Game& view,const DuelState& state,unsigned local,float dt,bool snap);

} // namespace sky
