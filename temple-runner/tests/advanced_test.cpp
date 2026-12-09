// SPDX-License-Identifier: MIT
#include "../track_geometry.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
using namespace relic;
static void tick(State& s,float t){for(int i=0;i<int(t*120);i++)update(s,1.f/120);}
static State clean(){State s;start(s,42);s.next_spawn=s.next_turn=1000000;return s;}
static void coin(State& s,bool take=true){int i=coin_index(s.next_coin);s.lane=take?coin_lane(i):(coin_lane(i)==1?-1:1);s.lane_x=s.lane*1.65f;s.distance=s.next_coin-.01f;update(s,.016f);}
static State hit(Kind kind){State s=clean();s.count=1;s.objects[0]={2,2,kind,false};return s;}
int main(){
 {
  Save save; State s=clean();
  assert(!earned_medals(s,save));s.distance=1500;s.coins=100;s.best_combo=12;s.turns=5;s.avoided=8;s.seals=3;s.quests=1;save.unlocked=7;
  auto all=earned_medals(s,save);assert(all==(1u<<medal_count)-1);
  assert((all|earned_medals(s,save))==all);
  s=clean();action(s,Action::Jump);s.jump_t=.09f;action(s,Action::Jump);tick(s,.14f);
  assert(s.jump_t>.8f&&s.jump_buffer==0);
  s.jump_t=.09f;action(s,Action::Jump);action(s,Action::Slide);tick(s,.14f);
  assert(s.slide>0&&s.jump_t==0&&s.jump_buffer==0);
 }
 Save wallet;wallet.coins=119;wallet.best=331;
 restore_roster(wallet,0,0);assert(wallet.unlocked==1&&wallet.selected==0);
 assert(!select_runner(wallet,1)&&wallet.coins==119);
 wallet.coins++;assert(select_runner(wallet,1)&&wallet.coins==0);
 assert(select_runner(wallet,1)&&wallet.coins==0&&wallet.selected==1);
 auto reload=wallet;restore_roster(reload,wallet.unlocked,wallet.selected);
 assert(reload.selected==1&&reload.unlocked==3&&reload.best==331);
 assert(select_runner(reload,0)&&select_runner(reload,1)&&!select_runner(reload,2));
 restore_roster(reload,0xfe,9);assert(reload.unlocked==7&&reload.selected==0);

 // Seals need both height and lane alignment. A full set rewards exactly once.
 for(int miss=-1;miss<3;++miss){
  State run;start(run,42);run.next_spawn=run.next_coin=10000;
  for(int slot=0;slot<3;++slot){
   const float at=seal_offset(slot);
   run.distance=at-.01f;run.lane=coin_lane(coin_index(at+.5f*coin_spacing));run.lane_x=1.65f*run.lane;
   run.jump_t=slot==miss?0.f:.48f;
   update(run,.02f);const auto bonus=run.bonus;update(run,.02f);assert(run.bonus==bonus);
  }
  assert(run.seals==(miss<0?3:2)&&run.bonus==(miss<0?450u:100u));
  assert((run.shield>5.f)==(miss<0));
  run.distance=run.next_turn-.01f;run.queued_turn=run.turn_direction;update(run,.02f);
  assert(run.turns==1&&run.seals==0&&run.previous_turn==1);
 }
 static_assert(sizeof(Save)==20,"Do not invalidate the installed 1.0 save record");
 State s=clean();for(int i=0;i<6;i++)coin(s);assert(multiplier(s)==2&&s.best_combo==6&&s.gold_score==175);
 for(int i=0;i<6;i++){coin(s);}
 assert(multiplier(s)==3&&s.gold_score>400);coin(s,false);assert(s.combo==0&&multiplier(s)==1);
 s=clean();for(int i=0;i<30;i++)coin(s);assert(s.rush>6&&s.feedback==Feedback::Rush&&multiplier(s)==4&&s.quests==1);
 auto gold=s.coins;auto points=s.gold_score;coin(s,false);assert(s.coins==gold+2&&s.gold_score==points+200);
 float rush=s.rush;action(s,Action::Pause);tick(s,2);assert(s.rush==rush);action(s,Action::Confirm);
 for(Kind k:{Kind::Root,Kind::Gate,Kind::Gap}){s=hit(k);s.rush=3;tick(s,.3f);assert(s.mode==Mode::Running);}
 s=clean();s.next_turn=2;s.rush=3;tick(s,.3f);assert(s.mode==Mode::Dead);action(s,Action::Rescue);assert(s.mode==Mode::Running&&s.next_turn>s.distance&&s.rescues==1&&s.shield>0);
 s=hit(Kind::Root);tick(s,.3f);assert(s.mode==Mode::Dead);float distance=s.distance;action(s,Action::Rescue);assert(s.mode==Mode::Running&&s.distance==distance&&s.objects[0].passed&&s.rescues==1);
 s.shield=s.rush=0;s.objects[0]={s.distance+2,2,Kind::Root,false};tick(s,.3f);assert(s.mode==Mode::Dead);action(s,Action::Rescue);assert(s.mode==Mode::Dead);action(s,Action::Confirm);assert(s.rescues==0&&s.mode==Mode::Running);
 s=hit(Kind::Rock);s.objects[0].lane=1;tick(s,.34f);assert(s.avoided==1&&s.feedback==Feedback::Dodge&&s.bonus==50);
 s=clean();s.next_turn=28;action(s,Action::Right);assert(s.queued_turn==1); // prompt accepts an early, deliberate turn
 // Before either bend, lane dodges still work and do not disarm a correct turn.
 for(int direction:{-1,1})for(float left:{29.f,15.f,2.f}){
  s=clean();s.next_turn=left;s.turn_direction=direction;
  auto correct=direction<0?Action::Left:Action::Right;
  auto opposite=direction<0?Action::Right:Action::Left;
  action(s,opposite);assert(s.lane==-direction&&s.queued_turn==-direction);
  action(s,correct);assert(s.lane==0&&s.queued_turn==direction);
  action(s,correct);assert(s.lane==direction);
  action(s,opposite);action(s,opposite);assert(s.lane==-direction&&s.queued_turn==direction);
  tick(s,left/8.8f+.1f);assert(s.mode==Mode::Running&&s.turns==1&&s.lane==-direction&&s.queued_turn==0);
 }
 s=clean();s.quests=1;s.quest_base=0;s.avoided=4;update(s,.01f);assert(s.quests==2&&s.bonus==500&&quest_progress(s)==0);
 s.turns=1;update(s,.01f);assert(s.quests==3&&s.bonus==1000&&quest_goal(s)==35&&quest_progress(s)==0);
 for(float at:{255.f,435.f,615.f,795.f,975.f,1155.f}){
  unsigned lanes=road_lanes(at);assert(lanes&&lanes!=7);
  for(int lane=-1;lane<=1;++lane){
   s=clean();s.distance=at;s.next_coin=at+30;s.lane=lane;s.lane_x=lane*1.65f;
   update(s,1.f/60);assert((s.mode==Mode::Running)==bool(lanes&(1u<<(lane+1))));
   if(s.mode==Mode::Dead){action(s,Action::Rescue);update(s,1.f/60);assert(s.mode==Mode::Running);}
  }
  for(int i=coin_index(at-20);i<=coin_index(at+20);++i)assert(road_lanes(coin_distance(i))&(1u<<(coin_lane(i)+1)));
 }
 // Walk into the far half of a real break while descending. The attempt
 // fails after touchdown even though the character already crossed the middle.
 for(float dt:{1.f/120,1.f/60,.05f}){
  s=clean();float joint=track::gap_joint(80);
  s.objects[0]={joint,2,Kind::Gap,false};s.count=1;s.distance=joint+.15f;s.next_coin=120;
  s.jump_t=.025f;s.jump=.17f;
  for(int i=0;i<20&&s.mode==Mode::Running;++i)update(s,dt);
  assert(s.failure==Failure::Drop&&falling(s)&&death_sequence(s));
  action(s,Action::Rescue);assert(s.distance>track::gap_edge(joint,s.lane_x,1));
  update(s,dt);assert(s.mode==Mode::Running&&s.rescues==1);
 }
 // Enter the side of a rock after passing its front face. A glancing
 // collision interrupts the streak; running into a second rock ends the run.
 s=clean();s.objects[0]={40,0,Kind::Rock,false};s.count=1;s.distance=39.5f;
 s.lane_x=1.05f;s.lane=0;s.combo=7;tick(s,.08f);
 assert(s.mode==Mode::Running&&s.stumble>0&&s.combo==0);
 s.objects[1]={s.distance+.25f,0,Kind::Rock,false};s.count=2;update(s,.016f);
 assert(s.mode==Mode::Dead&&s.failure==Failure::Trip&&!falling(s));
 s=clean();s.distance=175;s.next_turn=180;s.next_coin=200;
 action(s,Action::Right);assert(s.precise_turn);tick(s,.65f);
 assert(s.turns==1&&s.bonus==175&&s.mode==Mode::Running);
 // Same marked lane, several input rates. Check both sides of the strike
 // and make sure the timer cannot advance or relock its target while paused.
 for(float dt:{1.f/120,1.f/60,.05f})for(int response=0;response<7;++response){
  start(s,320);s.distance=27.9f;s.next_coin=80;s.next_spawn=300;
  while(s.hunt==Hunt::Away)update(s,dt);
  const float target=s.hunt_x;
  action(s,Action::Pause);update(s,.05f);assert(s.hunt_time==0);
  action(s,Action::Pause);
  while(s.hunt_time<.89f)update(s,dt);
  if(response==1)action(s,Action::Right);
  if(response==2)action(s,Action::Jump);
  if(response==3)action(s,Action::Slide);
  if(response==4||response==6)s.shield=3;
  if(response==5)s.rush=4;
  if(response==6)action(s,Action::Left);
  while(s.hunt!=Hunt::Retreat&&s.mode==Mode::Running)update(s,dt);
  assert(s.hunt_x==target);
  if(response==0){
   assert(s.mode==Mode::Dead&&s.failure==Failure::Caught&&death_sequence(s));action(s,Action::Rescue);
   assert(s.mode==Mode::Running&&s.hunt==Hunt::Away&&s.rescues==1);
  }else{
   assert(s.mode==Mode::Running);
   if(response==4)assert(s.shield==0&&s.feedback==Feedback::Shield);
   if(response==6)assert(s.shield>0);
   tick(s,.8f);assert(s.hunt==Hunt::Away);
  }
 }
 start(s,320);s.distance=27.95f;s.next_coin=80;s.next_spawn=500;
 s.count=1;s.objects[0]={34,2,Kind::Gate,false};update(s,.02f);assert(s.hunt==Hunt::Away);
 // Spacing remains traversable even when the energy reward is disabled.
 unsigned jumps=0,slides=0,turns=0;
 for(unsigned seed=1;seed<=20;seed++){
  start(s,seed);
  for(int frame=0;frame<12000;frame++){
   int safe=route_lane(s.distance,s.lane);if(s.lane!=safe)action(s,safe<s.lane?Action::Left:Action::Right);
   if(s.hunt==Hunt::Approach&&s.hunt_time>.93f&&s.slide<=0)action(s,Action::Slide);
   if(s.next_turn-s.distance<12&&s.queued_turn!=s.turn_direction)action(s,s.turn_direction<0?Action::Left:Action::Right);
   for(int i=0;i<s.count;i++){auto&o=s.objects[i];float left=o.distance-s.distance;if(o.passed||left<0||left>s.speed*.3f)continue;
    if(o.kind==Kind::Gate&&s.slide<=0){action(s,Action::Slide);slides++;}
    if((o.kind==Kind::Rock||o.kind==Kind::Root||o.kind==Kind::Gap)&&s.jump_t<=0){action(s,Action::Jump);jumps++;}
   }
   s.energy=-10000;s.rush=0;update(s,1.f/60);assert(s.mode==Mode::Running);
  }
  turns+=s.turns;assert(s.count<=20);
 }
 printf("Advanced rules passed: streaks, rush, quests, rescue, save schema, early turns; no-rush replay %u jumps / %u slides / %u turns\n",jumps,slides,turns);
}
