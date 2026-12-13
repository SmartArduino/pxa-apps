// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
namespace relic {
enum class Mode : uint8_t { Title, Running, Paused, Dead, Help, Roster, Journal };
enum class Action : uint8_t { Left, Right, Jump, Slide, Confirm, Pause, Rescue };
enum class Kind : uint8_t { Rock, Root, Gate, Gap, Magnet, Shield };
enum class Failure : uint8_t { Impact, Trip, Drop, MissedTurn, Caught };
enum class Hunt : uint8_t { Away, Approach, Leap, Retreat };
inline constexpr float hunt_warning=1.08f,hunt_contact=.28f,hunt_retreat=.62f;
enum class Pickup : uint8_t { Magnet, Shield, Seal, SealSet };
enum class Feedback : uint8_t { None, Jump, Slide, Dodge, Turn, Quest, Rush, Shield, Rescue, Seal, SealSet };
struct Obstacle { float distance; int8_t lane; Kind kind; bool passed; bool collected=false; };
// Preserve the 1.0 save schema and byte encoding; no migration or lost progress.
struct Save { uint32_t magic=0x524c4331, best=0, coins=0, runs=0; uint8_t quality=1, sound=1; uint8_t unlocked=1, selected=0; };
struct Runner { const char* name; uint32_t price; };
inline constexpr unsigned runner_count=3;
extern const Runner runners[runner_count];
void restore_roster(Save&,uint8_t mask,uint8_t selected);
bool select_runner(Save&,unsigned id);
inline constexpr float coin_spacing=1.25f;
inline constexpr int first_coin_index=10;
inline int coin_index(float distance){return int(distance/coin_spacing);}
inline float coin_distance(int index){return index*coin_spacing;}
struct State {
    Mode mode=Mode::Title;
    float distance=0, speed=8.8f, elapsed=0, lane_x=0, jump=0, jump_t=0, slide=0;
    float shield=0, magnet=0, flash=0, turn_fx=0, death_t=0, combo_t=0;
    float jump_buffer=0,medal_time=0;int medal=-1;
    float next_turn=180, next_spawn=30, next_coin=coin_distance(first_coin_index);
    uint8_t recent_coins=0, seals=0;
    int previous_turn=0;
    float energy=0, rush=0, feedback_t=0, chase=0, landing=0, pose_slide=0;
    float turn_lean=0, slide_age=0, slide_recovery=0;
    // Camera yaw relative to the current straight. Heading counts quarter turns.
    float road_yaw=0, camera_lane=0;
    float step_lean=0, stumble=0, unsupported=0;
    bool precise_turn=false;
    Failure failure=Failure::Impact;
    Hunt hunt=Hunt::Away;
    float hunt_time=0,hunt_x=0;
    int heading=0;
    int lane=0, turn_direction=1, queued_turn=0, turns=0, combo=0;
    uint32_t seed=0x6d2b79f5, coins=0, score=0, steps=0, pickups=0;
    uint32_t gold_score=0, bonus=0, banked_coins=0, avoided=0, best_combo=0, quests=0;
    uint32_t quest_base=0; uint8_t rescues=0;
    Feedback feedback=Feedback::None;
    Pickup last_pickup=Pickup::Seal;
    const char* reason="";
    Obstacle objects[20]{};
    uint8_t count=0;
    bool saved=false,record=false,slide_queued=false,jump_reversed=false;
};
inline bool falling(const State& s){return s.mode==Mode::Dead&&(s.failure==Failure::Drop||s.failure==Failure::MissedTurn);}
inline bool death_sequence(const State& s){return s.mode==Mode::Dead&&s.death_t<(s.failure==Failure::Caught?1.22f:falling(s)?1.08f:.76f);}
struct Medal { const char* name;const char* goal; };
inline constexpr unsigned medal_count=12;
extern const Medal medals[medal_count];
uint32_t earned_medals(const State&,const Save&);
uint32_t random(State& s);
void start(State& s, uint32_t seed);
void action(State& s, Action a);
void update(State& s,float dt);
inline constexpr float section_length=180.f;
inline constexpr float slide_recovery_seconds=.32f;
inline constexpr int seals_per_section=3;
inline constexpr float seal_offset(int slot){return 21.f*(slot+1);}
int multiplier(const State& s);
uint32_t quest_goal(const State& s);
uint32_t quest_progress(const State& s);
inline constexpr float paving_length=3.2f, paving_origin=-4.f;
unsigned road_lanes(float distance);
int route_lane(float distance,int preferred);
int coin_lane(int index);
float coin_height(int index);
bool coin_taken(const State& s, int index);
}
