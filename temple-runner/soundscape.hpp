// SPDX-License-Identifier: MIT
#pragma once
#include "core.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
namespace relic {
enum class Cue:uint8_t {Coin,Jump,Slide,Land,Turn,Hit,Confirm,Reward,Monster,Magnet,Shield,Seal,Rush,Coin2,Coin3,Coin4,Coin5,Coin6,ScoutStart,ScoutFind,RangerStart,RangerFind,DiverStart,DiverFind,Plunge,Trip,Step,Grab,None};
struct CueInfo {const char* path;uint8_t track,priority;int16_t gain;uint32_t gap_us;};
inline constexpr CueInfo cue_info[]={
 {"assets/sfx/coin.pcm",0,1,-12*256,50000},
 {"assets/sfx/jump.pcm",1,2,-12*256,70000},
 {"assets/sfx/slide.pcm",1,3,-12*256,70000},
 {"assets/sfx/land.pcm",1,1,-15*256,100000},
 {"assets/sfx/turn.pcm",1,4,-13*256,100000},
 {"assets/sfx/hit.pcm",2,5,-10*256,350000},
 {"assets/sfx/confirm.pcm",2,1,-14*256,120000},
 {"assets/sfx/reward.pcm",2,4,-11*256,550000},
 {"assets/sfx/monster.pcm",2,7,-14*256,480000},
 {"assets/sfx/magnet.pcm",3,3,-10*256,0},
 {"assets/sfx/shield.pcm",3,3,-10*256,0},
 {"assets/sfx/seal.pcm",3,2,-12*256,0},
 {"assets/sfx/rush.pcm",2,5,-11*256,350000},
 {"assets/sfx/coin2.pcm",0,1,-12*256,50000},
 {"assets/sfx/coin3.pcm",0,1,-12*256,50000},
 {"assets/sfx/coin4.pcm",0,1,-13*256,50000},
 {"assets/sfx/coin5.pcm",0,1,-13*256,50000},
 {"assets/sfx/coin6.pcm",0,1,-14*256,50000},
 {"assets/sfx/scout-start.pcm",2,3,-8*256,650000},
 {"assets/sfx/scout-find.pcm",2,3,-8*256,650000},
 {"assets/sfx/ranger-start.pcm",2,3,-8*256,650000},
 {"assets/sfx/ranger-find.pcm",2,3,-8*256,650000},
 {"assets/sfx/diver-start.pcm",2,3,-8*256,650000},
 {"assets/sfx/diver-find.pcm",2,3,-8*256,650000},
 {"assets/sfx/plunge.pcm",2,6,-7*256,400000},
 {"assets/sfx/trip.pcm",2,6,-9*256,250000},
 {"assets/sfx/sidestep.pcm",1,2,-14*256,85000},
 {"assets/sfx/grab.pcm",2,6,-8*256,400000}
};
static_assert(std::size(cue_info)==unsigned(Cue::None));
inline Cue coin_note(int combo){
 constexpr Cue notes[]={Cue::Coin,Cue::Coin2,Cue::Coin3,Cue::Coin4,Cue::Coin5,Cue::Coin6};
 return notes[std::clamp(combo,1,int(std::size(notes)))-1];
}
inline Cue runner_voice(unsigned runner,bool discovery){
 constexpr Cue lines[][2]={{Cue::ScoutStart,Cue::ScoutFind},{Cue::RangerStart,Cue::RangerFind},{Cue::DiverStart,Cue::DiverFind}};
 static_assert(std::size(lines)==runner_count && unsigned(Cue::None)<=32);
 return lines[runner<runner_count?runner:0][discovery];
}
struct SoundSnapshot {
 Mode mode;Hunt hunt;int lane,queued,turns,combo;uint32_t coins,quests,pickups;bool airborne,slide_queued,rush;float stumble;
 explicit SoundSnapshot(const State& s):mode(s.mode),hunt(s.hunt),lane(s.lane),queued(s.queued_turn),turns(s.turns),combo(s.combo),coins(s.coins),quests(s.quests),pickups(s.pickups),airborne(s.jump_t>0),slide_queued(s.slide_queued),rush(s.rush>0),stumble(s.stumble){}
};
// Four fixed categories, latest relevant events only. Nothing is synthesized
// or allocated during play, and cold asset loading never stalls a game frame.
struct Soundscape {
 struct Pending {Cue cue=Cue::None;uint64_t at=0;int16_t gain=0;};
 Pending following_coin{};
 std::array<Pending,4> pending{};std::array<uint64_t,4> next{};
 std::array<uint8_t,4> last_priority{};
 unsigned runner=0;uint64_t next_discovery=0;
 bool enabled=true;uint32_t played=0,dropped=0,played_mask=0;
 void clear(){following_coin={};pending={};next={};last_priority={};}
 void enable(bool value){enabled=value;if(!value)clear();}
 void request(Cue cue,uint64_t now,int16_t gain=0){
  if(!enabled||cue==Cue::None)return;
  auto info=cue_info[unsigned(cue)];auto& p=pending[info.track];
  if(now<next[info.track]&&info.priority<=last_priority[info.track]){dropped++;return;}
  if(p.cue!=Cue::None&&cue_info[unsigned(p.cue)].priority>=info.priority)return;
  p={cue,now,gain?gain:info.gain};
 }
 void queue_coin(Cue note,uint64_t now){
  if(!enabled)return;
  Pending hit{note,now,cue_info[unsigned(note)].gain};
  if(pending[0].cue==Cue::None)pending[0]=hit;
  else following_coin=hit;
 }
 const Pending* ready(unsigned track,uint64_t now){
  auto& p=pending[track];if(p.cue==Cue::None)return nullptr;
  if(track==0&&now<next[0])return nullptr;
  if(!enabled||now-p.at>(p.cue>=Cue::ScoutStart?650000u:200000u)){
   p={};dropped++;
   if(track==0&&following_coin.cue!=Cue::None){p=following_coin;following_coin={};return ready(0,now);}
   return nullptr;
  }
  return &p;
 }
 void accepted(unsigned track,uint64_t now){
  auto cue=pending[track].cue;next[track]=now+cue_info[unsigned(cue)].gap_us;
  last_priority[track]=cue_info[unsigned(cue)].priority;
  played_mask|=1u<<unsigned(cue);played++;pending[track]={};
  if(track==0){pending[0]=following_coin;following_coin={};}
 }
 void action(Action action,const SoundSnapshot& before,const State& after,uint64_t now){
  if(before.mode!=after.mode){
   clear();
   if(after.mode==Mode::Running){
    if(action==Action::Confirm&&(before.mode==Mode::Title||before.mode==Mode::Dead)){
     next_discovery=now+1500000;request(runner_voice(runner,false),now);
    }else request(action==Action::Rescue?Cue::Reward:Cue::Confirm,now);
   }
   return;
  }
  if(after.mode!=Mode::Running)return;
  if(action==Action::Jump&&!before.airborne&&after.jump_t>0)request(Cue::Jump,now);
  else if(action==Action::Slide&&(!before.airborne||(!before.slide_queued&&after.slide_queued)))request(Cue::Slide,now);
  else if(before.lane!=after.lane)request(Cue::Step,now);
 }
 void frame(const SoundSnapshot& before,const State& after,uint64_t now){
  if(before.mode==Mode::Running&&after.mode==Mode::Dead){clear();request(after.failure==Failure::Caught?Cue::Grab:falling(after)?Cue::Plunge:after.failure==Failure::Trip?Cue::Trip:Cue::Hit,now);return;}
  if(after.mode!=Mode::Running)return;
  if(before.hunt==Hunt::Away&&after.hunt==Hunt::Approach)request(Cue::Monster,now);
  if(after.stumble>before.stumble)request(Cue::Trip,now);
  if(after.coins>before.coins){
   const auto collected=after.coins-before.coins;
   if(after.combo>before.combo+1&&collected>=2)
    queue_coin(coin_note(after.combo-1),now);
   queue_coin(coin_note(std::max(1,after.combo)),now);
  }
  if(after.pickups>before.pickups){
   if(now>=next_discovery&&after.last_pickup!=Pickup::SealSet&&enabled){
    next_discovery=now+10000000;request(runner_voice(runner,true),now);
   }
   switch(after.last_pickup){
    case Pickup::Magnet:request(Cue::Magnet,now);break;
    case Pickup::Shield:request(Cue::Shield,now);break;
    case Pickup::Seal:request(Cue::Seal,now);break;
    case Pickup::SealSet:request(Cue::Seal,now);request(Cue::Reward,now);break;
   }
  }
  if(!before.rush&&after.rush>0)request(Cue::Rush,now);
  else if(after.quests>before.quests)request(Cue::Reward,now);
  if(after.turns>before.turns)request(Cue::Turn,now);
  else if(before.airborne&&after.jump_t<=0)request(after.slide>0?Cue::Slide:Cue::Land,now);
 }
};
}
