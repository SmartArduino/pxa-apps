// SPDX-License-Identifier: MIT
#include "../soundscape.hpp"
#include <cassert>
#include <cstdio>
using namespace relic;
int main(){
 Soundscape audio;State s;start(s,42);
 auto chase=s;chase.elapsed=.54f;SoundSnapshot approach(chase);chase.elapsed=.56f;
 audio.frame(approach,chase,900000);assert(!audio.ready(2,900000));
 approach=SoundSnapshot(chase);chase.chase=2;audio.frame(approach,chase,1500000);
 assert(!audio.ready(2,1500000));
 for(unsigned role=0;role<runner_count;++role){
  Soundscape voices;voices.runner=role;State title;State run;start(run,42);
  voices.action(Action::Confirm,SoundSnapshot(title),run,1000000);
  assert(voices.ready(2,1000100)->cue==runner_voice(role,false));voices.accepted(2,1000100);
  auto previous=SoundSnapshot(run);++run.pickups;run.last_pickup=Pickup::Magnet;
  voices.frame(previous,run,3500000);assert(voices.ready(2,3500000)->cue==runner_voice(role,true));
  voices.accepted(2,3500000);voices.frame(previous,run,4600000);assert(!voices.ready(2,4600000));
 }
 unsigned coins=0;
 for(uint64_t t=0;t<1000000;t+=1000){audio.request(Cue::Coin,t);if(audio.ready(0,t)){audio.accepted(0,t);coins++;}}
 assert(coins==20); // Rate-limit synthetic duplicates while allowing short physical rows.
 audio.clear();audio.request(Cue::Jump,1000000);audio.enable(false);
 assert(!audio.ready(1,1001000));audio.request(Cue::Reward,1002000);audio.enable(true);assert(!audio.ready(2,1003000));
 audio.request(Cue::Coin,1004000);assert(!audio.ready(0,1204001)); // Never replay a cold-load event late.
 audio.clear();audio.request(Cue::Reward,2000000);audio.request(Cue::Confirm,2000100);
 assert(audio.ready(2,2000200)->cue==Cue::Reward);
 audio.clear();s.lane=-1;SoundSnapshot before(s);action(s,Action::Left);audio.action(Action::Left,before,s,3000000);assert(!audio.ready(1,3000000));
 before=SoundSnapshot(s);action(s,Action::Jump);audio.action(Action::Jump,before,s,3000000);assert(audio.ready(1,3000000)->cue==Cue::Jump);
 audio.clear();s.jump_t=.01f;before=SoundSnapshot(s);s.jump_t=0;audio.frame(before,s,4000000);assert(audio.ready(1,4000000)->cue==Cue::Land);
 audio.clear();before=SoundSnapshot(s);s.coins++;s.quests++;audio.frame(before,s,5000000);assert(audio.ready(0,5000000)->cue==Cue::Coin&&audio.ready(2,5000000)->cue==Cue::Reward);
 before=SoundSnapshot(s);s.mode=Mode::Dead;audio.frame(before,s,5000100);assert(!audio.ready(0,5000100)&&!audio.ready(1,5000100)&&audio.ready(2,5000100)->cue==Cue::Hit);
 audio.clear();s.mode=Mode::Running;before=SoundSnapshot(s);action(s,Action::Pause);audio.action(Action::Pause,before,s,6000000);assert(!audio.ready(2,6000000));
 for(int combo=1;combo<=8;combo++){
  audio.clear();start(s,42);SoundSnapshot prev(s);
  s.coins+=1;s.combo=combo;audio.frame(prev,s,7000000);
  const Cue expected[]={Cue::Coin,Cue::Coin2,Cue::Coin3,Cue::Coin4,Cue::Coin5,Cue::Coin6,Cue::Coin6,Cue::Coin6};
  assert(audio.ready(0,7000000)->cue==expected[combo-1]);
 }
 audio.clear();start(s,42);before=SoundSnapshot(s);s.coins=2;s.combo=2;
 audio.frame(before,s,7600000);assert(audio.ready(0,7600000)->cue==Cue::Coin);
 audio.accepted(0,7600000);assert(!audio.ready(0,7649999)&&audio.ready(0,7650000)->cue==Cue::Coin2);
 for(auto pickup:{Pickup::Shield,Pickup::Magnet,Pickup::Seal,Pickup::SealSet}){
  audio.clear();start(s,42);SoundSnapshot prev(s);s.pickups++;s.last_pickup=pickup;s.coins++;s.combo=1;
  audio.frame(prev,s,8000000);
  auto cue=pickup==Pickup::Shield?Cue::Shield:pickup==Pickup::Magnet?Cue::Magnet:Cue::Seal;
  assert(audio.ready(3,8000000)->cue==cue&&audio.ready(0,8000000)->cue==Cue::Coin);
  if(pickup==Pickup::SealSet)assert(audio.ready(2,8000000)->cue==Cue::Reward);
 }
 for(auto failure:{Failure::Drop,Failure::MissedTurn,Failure::Trip}){
  audio.clear();start(s,42);before=SoundSnapshot(s);s.mode=Mode::Dead;s.failure=failure;
  audio.frame(before,s,8200000);
  assert(audio.ready(2,8200000)->cue==(failure==Failure::Trip?Cue::Trip:Cue::Plunge));
  audio.accepted(2,8200000);audio.frame(SoundSnapshot(s),s,8300000);assert(!audio.ready(2,8300000));
 }
 audio.clear();start(s,42);before=SoundSnapshot(s);action(s,Action::Left);
 audio.action(Action::Left,before,s,8400000);assert(audio.ready(1,8400000)->cue==Cue::Step);
 audio.clear();start(s,42);before=SoundSnapshot(s);s.hunt=Hunt::Approach;
 audio.frame(before,s,8450000);assert(audio.ready(2,8450000)->cue==Cue::Monster);
 before=SoundSnapshot(s);s.mode=Mode::Dead;s.failure=Failure::Caught;
 audio.frame(before,s,8470000);assert(audio.ready(2,8470000)->cue==Cue::Grab);
 // Drive the same game updates as the device, including a miss between rows.
 audio.clear();start(s,42);s.next_turn=s.next_spawn=1000000;
 for(auto kind:{Kind::Magnet,Kind::Shield}){
  s.count=1;s.objects[0]={s.distance,0,kind,false};
  before=SoundSnapshot(s);update(s,1.f/60);audio.frame(before,s,8500000);
  auto power=audio.ready(3,8500000);
  assert(power&&power->cue==(kind==Kind::Magnet?Cue::Magnet:Cue::Shield));
  audio.accepted(3,8500000);
 }
 audio.clear();start(s,42);s.next_turn=s.next_spawn=1000000;
 for(int i=0;i<4;i++){
  int lane=coin_lane(coin_index(s.next_coin));s.lane=i==2?(lane==1?0:1):lane;
  s.distance=s.next_coin-.01f;s.lane_x=s.lane*1.65f;
  before=SoundSnapshot(s);update(s,1.f/60);uint64_t at=9000000+300000*i;
  audio.frame(before,s,at);auto note=audio.ready(0,at);
  if(i==2){assert(!note&&s.combo==0);continue;}
  assert(note&&note->cue==(i==1?Cue::Coin2:Cue::Coin));audio.accepted(0,at);
 }
 audio.clear();start(s,42);before=SoundSnapshot(s);s.rush=7;
 audio.frame(before,s,9000000);assert(audio.ready(2,9000000)->cue==Cue::Rush);
 puts("Soundscape passed: pickup limiting, mute, stale-event expiry, priorities, accepted actions, landing and collision");
}
