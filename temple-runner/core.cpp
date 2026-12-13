// SPDX-License-Identifier: MIT
#include "track_geometry.hpp"
#include <algorithm>
#include <cmath>
namespace relic {
const Runner runners[runner_count]={{"寻迹者",0},{"巡林人",120},{"探洞师",360}};
const Medal medals[medal_count]={
 {"初入遗迹","单局跑过 100 米"},{"长桥行者","单局跑过 500 米"},{"远征者","单局跑过 1500 米"},
 {"第一袋金","单局收集 25 金币"},{"满载而归","单局收集 100 金币"},{"金线不断","连续拾取 12 枚金币"},
 {"初识弯道","成功通过一个弯口"},{"回廊高手","单局完成五次转弯"},{"身手敏捷","单局避开八次障碍"},
 {"完成委托","完成一次赛道挑战"},{"三印合一","在一段路集齐三枚玉印"},{"远征小队","解锁全部三名角色"}
};
uint32_t earned_medals(const State& s,const Save& save){
 const bool reached[]={s.distance>=100,s.distance>=500,s.distance>=1500,s.coins>=25,s.coins>=100,
  s.best_combo>=12,s.turns>=1,s.turns>=5,s.avoided>=8,s.quests>=1,s.seals>=3,(save.unlocked&7)==7};
 static_assert(sizeof(reached)/sizeof(reached[0])==medal_count);
 uint32_t mask=0;for(unsigned i=0;i<medal_count;++i)if(reached[i])mask|=1u<<i;
 return mask;
}
void restore_roster(Save& save,uint8_t mask,uint8_t selected){
 save.unlocked=uint8_t((mask&((1u<<runner_count)-1u))|1u);
 save.selected=selected<runner_count&&(save.unlocked&(1u<<selected))?selected:0;
}
bool select_runner(Save& save,unsigned id){
 if(id>=runner_count)return false;
 const unsigned bit=1u<<id;
 if(!(save.unlocked&bit)){
  if(save.coins<runners[id].price)return false;
  save.coins-=runners[id].price;save.unlocked|=uint8_t(bit);
 }
 save.selected=uint8_t(id);return true;
}
uint32_t random(State& s) {auto x=s.seed; x^=x<<13;x^=x>>17;x^=x<<5;return s.seed=x;}
void start(State& s,uint32_t seed){s=State{};s.seed=seed?seed:1;s.mode=Mode::Running;}
// Three bits describe the stone under each lane. Align both collision and
// rendering to the center of the same paving row, including its half-tile lip.
unsigned road_lanes(float distance){
 const int row=int(std::floor((distance-paving_origin)/paving_length+.5f));
 const float center=paving_origin+row*paving_length;
 if(center<180)return 7;
 const int stretch=int(center/180);
 const float along=center-stretch*180;
 if(along<70||along>=89)return 7;
 constexpr unsigned layouts[]={3,4,6,1,3,2};
 return layouts[(stretch-1)%6];
}
static int nearest_lane(unsigned mask,int preferred){
 int best=preferred,delta=4;
 for(int lane=-1;lane<=1;lane++)if((mask&(1u<<(lane+1)))&&std::abs(lane-preferred)<delta){
  best=lane;delta=std::abs(lane-preferred);
 }
 return best;
}
int route_lane(float distance,int preferred){
 unsigned lanes=road_lanes(distance-6)&road_lanes(distance)&road_lanes(distance+8)&road_lanes(distance+16);
 return nearest_lane(lanes,preferred);
}
int coin_lane(int i){return route_lane(coin_distance(i),(((i/18)+1)%3)-1);}
static void recover_lane(State& s){
 s.lane=nearest_lane(road_lanes(s.distance),s.lane);
 s.lane_x=1.65f*s.lane;
}
float coin_height(int i){return .65f+((i%9>=3&&i%9<=5)?.18f:0.f);}
bool coin_taken(const State& s,int i){
 int age=coin_index(s.next_coin)-1-i;
 return age>=0&&(age>=8||(s.recent_coins&(1u<<age)));
}
int multiplier(const State& s){return s.rush>0?4:s.combo>=24?4:s.combo>=12?3:s.combo>=6?2:1;}
uint32_t quest_goal(const State& s){return s.quests%3==0?25+10*(s.quests/3):s.quests%3==1?4+s.quests/3:1+s.quests/3;}
static uint32_t quest_counter(const State& s){return s.quests%3==0?s.coins:s.quests%3==1?s.avoided:uint32_t(s.turns);}
uint32_t quest_progress(const State& s){return std::min(quest_goal(s),quest_counter(s)-std::min(quest_counter(s),s.quest_base));}
static void feedback(State& s,Feedback type,float seconds=1.15f){s.feedback=type;s.feedback_t=seconds;}
static void charge(State& s,float amount){if(s.rush>0)return;s.energy=std::min(60.f,s.energy+amount);if(s.energy>=60){s.energy=0;s.rush=7;feedback(s,Feedback::Rush,1.7f);}}
static void die(State& s,const char* why,Failure cause){s.failure=cause;s.mode=Mode::Dead;s.reason=why;s.death_t=0;s.flash=.45f;s.combo=0;s.energy*=.5f;}
static void score(State& s){s.score=uint32_t(s.distance*5)+s.gold_score+s.turns*250+s.bonus;}
void action(State& s,Action a){
 if(a==Action::Pause){if(s.mode==Mode::Running)s.mode=Mode::Paused;else if(s.mode==Mode::Paused)s.mode=Mode::Running;return;}
 if(s.mode==Mode::Dead&&a==Action::Rescue&&s.rescues==0){
  s.hunt=Hunt::Away;s.hunt_time=0;s.failure=Failure::Impact;s.reason="";
  s.unsupported=s.stumble=s.step_lean=s.jump=s.jump_t=s.slide=s.pose_slide=s.slide_recovery=s.jump_buffer=s.landing=0;
  s.slide_queued=s.jump_reversed=s.precise_turn=false;
  for(unsigned i=0;i<s.count;++i)if(s.objects[i].kind==Kind::Gap){
   float joint=track::gap_joint(s.objects[i].distance);
   if(s.distance>=joint-paving_length&&s.distance<=joint+paving_length)s.distance=joint+paving_length+.20f;
  }
  s.rescues=1;s.mode=Mode::Running;s.death_t=0;s.saved=false;s.shield=3;s.rush=0;s.chase=0;s.flash=.25f;
  if(road_lanes(s.distance)!=7)recover_lane(s);
  if(s.next_turn<=s.distance+2){s.previous_turn=s.turn_direction;s.seals=0;s.heading=(s.heading+s.turn_direction+4)%4;s.road_yaw-=s.turn_direction*1.57079633f;s.next_turn+=section_length;s.queued_turn=0;}
  for(int i=0;i<s.count;i++)if(s.objects[i].distance<s.distance+12)s.objects[i].passed=true;
  feedback(s,Feedback::Rescue,1.6f);return;
 }
 if(s.mode==Mode::Title||s.mode==Mode::Dead){if(a==Action::Confirm)start(s,s.seed+0x9e3779b9);return;}
 if(s.mode==Mode::Paused){if(a==Action::Confirm)s.mode=Mode::Running;return;}
 if(s.mode!=Mode::Running)return;
 if(a==Action::Left||a==Action::Right){int d=a==Action::Left?-1:1;
   // Lane control remains available through a bend. A correct turn is latched
   // separately so a subsequent dodge cannot accidentally cancel it.
   if(s.next_turn-s.distance<30&&s.next_turn-s.distance>0&&s.queued_turn!=s.turn_direction){
    s.queued_turn=d;
    float remaining=(s.next_turn-s.distance)/s.speed;
    s.precise_turn=d==s.turn_direction&&remaining>=.28f&&remaining<=.8f;
   }
   s.lane=std::clamp(s.lane+d,-1,1);
 }
 if(a==Action::Jump){
  if(s.jump_t<=0){s.jump_t=.94f;s.slide=0;s.slide_queued=false;s.jump_reversed=false;}
  else if(s.jump_t<=.14f){s.jump_buffer=.15f;s.slide_queued=false;}
 }
 if(a==Action::Slide){
  s.jump_buffer=0;
  if(s.jump_t>0){
   if(s.jump_t>.47f){s.jump_t=.94f-s.jump_t;s.jump_reversed=true;}
   s.slide_queued=true;
   if(s.jump_t<=.0001f){s.jump_t=s.jump=0;s.slide_age=0;s.slide=.88f;s.slide_queued=false;}
  }
  else if(s.slide<=0){s.slide_age=0;s.slide=.88f;}
 }
}
// Lock the target at the growl. The player has the same warning at every speed.
static bool clear_runway(const State& s){
 const float end=s.distance+s.speed*(hunt_warning+hunt_contact+.35f);
 if(s.next_turn-end<20||road_lanes(s.distance)!=7||road_lanes((s.distance+end)*.5f)!=7||road_lanes(end)!=7)return false;
 for(unsigned i=0;i<s.count;++i){
  const auto& o=s.objects[i];
  if(o.passed||o.kind==Kind::Magnet||o.kind==Kind::Shield)continue;
  if(o.distance>=s.distance-1&&o.distance<=end+4)return false;
 }
 return true;
}
static void update_hunt(State& s,float dt,bool trigger){
 if(s.hunt==Hunt::Away){
  if(trigger&&clear_runway(s)){
   s.hunt=Hunt::Approach;s.hunt_time=0;s.hunt_x=s.lane_x;
  }
  return;
 }
 s.hunt_time+=dt;
 if(s.hunt==Hunt::Approach&&s.hunt_time>=hunt_warning){
  s.hunt_time-=hunt_warning;s.hunt=Hunt::Leap;
 }
 if(s.hunt==Hunt::Leap&&s.hunt_time>=hunt_contact){
  bool contact=std::abs(s.hunt_x-s.lane_x)<.65f&&s.jump<.83f&&s.pose_slide<.7f;
  if(contact&&s.rush<=0){
   if(s.shield<=0){die(s,"guardian",Failure::Caught);return;}
   s.shield=0;s.flash=.32f;feedback(s,Feedback::Shield);
  }
  s.hunt=Hunt::Retreat;s.hunt_time=0;
 }else if(s.hunt==Hunt::Retreat&&s.hunt_time>=hunt_retreat){
  s.hunt=Hunt::Away;s.hunt_time=0;
 }
}
void update(State& s,float dt){
 dt=std::clamp(dt,0.f,.05f);s.flash=std::max(0.f,s.flash-dt);
 if(s.mode==Mode::Dead){s.death_t+=dt;return;}
 if(s.mode!=Mode::Running)return;
 s.turn_fx=std::copysign(std::max(0.f,std::abs(s.turn_fx)-dt/.70f),s.turn_fx);
 s.elapsed+=dt;s.steps++;float before=s.distance;
 s.speed=std::min(16.f,8.8f+s.distance*.0035f);s.distance+=s.speed*dt;
 const float previous_x=s.lane_x,previous_jump=s.jump;
 float lane_error=s.lane*1.65f-s.lane_x;
 s.step_lean+=(std::clamp(lane_error*1.8f,-1.f,1.f)-s.step_lean)*std::min(1.f,dt*17.f);
 s.lane_x+=lane_error*std::min(1.f,dt*15.f);
 s.stumble=std::max(0.f,s.stumble-dt);
 s.camera_lane+=(s.lane_x-s.camera_lane)*std::min(1.f,dt*6.f);
 s.medal_time=std::max(0.f,s.medal_time-dt);
 s.jump_buffer=std::max(0.f,s.jump_buffer-dt);
 if(s.jump_buffer>0&&s.jump_t<=0){s.jump_buffer=0;action(s,Action::Jump);}
 bool airborne=s.jump_t>0;
 if(airborne){s.jump_t=std::max(0.f,s.jump_t-dt*(s.slide_queued?1.45f:1.f));float t=1-s.jump_t/.94f;s.jump=6.6f*t*(1-t);}else s.jump=0;
 s.landing=std::max(0.f,s.landing-dt);if(airborne&&s.jump_t<=0){s.landing=.18f;if(s.slide_queued){s.slide=.88f;s.slide_age=0;s.slide_queued=false;}}
 bool grazed=false;
 float previous_slide=s.slide;
 if(s.slide>0)s.slide_age+=dt;
 s.slide=std::max(0.f,s.slide-dt);s.shield=std::max(0.f,s.shield-dt);s.magnet=std::max(0.f,s.magnet-dt);s.combo_t=std::max(0.f,s.combo_t-dt);
 float slide_goal=s.slide>.12f?1.f:0.f;s.pose_slide+=std::clamp(slide_goal-s.pose_slide,-dt*8,dt*8);
 s.slide_recovery=std::max(0.f,s.slide_recovery-dt);
 if(previous_slide>.12f&&s.slide<=.12f)s.slide_recovery=slide_recovery_seconds;
 s.rush=std::max(0.f,s.rush-dt);s.feedback_t=std::max(0.f,s.feedback_t-dt);s.chase=std::max(0.f,s.chase-dt);
 while(s.distance>=s.next_coin){int index=coin_index(s.next_coin);
  bool collected=s.magnet>0||s.rush>0||std::abs(s.lane_x-coin_lane(index)*1.65f)<.8f;
  s.recent_coins=uint8_t((s.recent_coins<<1)|collected);
  if(collected){
   s.combo++;s.best_combo=std::max(s.best_combo,uint32_t(s.combo));s.combo_t=.6f;
   uint32_t units=s.rush>0?2:1;s.coins+=units;s.gold_score+=25*multiplier(s)*units;charge(s,2);
  }else s.combo=0;
  s.next_coin+=coin_spacing;
 }
 const float section_start=s.next_turn-section_length;
 for(int slot=0;slot<seals_per_section;++slot){
  const float at=section_start+seal_offset(slot);
  if(before>=at||s.distance<at)continue;
  const int lane=coin_lane(coin_index(at+.5f*coin_spacing));
  if(s.jump<.65f||std::abs(s.lane_x-lane*1.65f)>=.85f)continue;
  ++s.seals;++s.pickups;s.bonus+=50;
  s.last_pickup=s.seals==seals_per_section?Pickup::SealSet:Pickup::Seal;
  if(s.seals==seals_per_section){
   s.shield=std::max(s.shield,6.f);s.bonus+=300;feedback(s,Feedback::SealSet,2.f);
  }else feedback(s,Feedback::Seal);
 }
 // Crossing in the air is allowed. On landing, check the physical lane
 // position so a last-moment input cannot teleport across the missing deck.
 unsigned lanes=road_lanes(s.distance);
 // Either foot can still carry the runner along the edge of a narrow section.
 auto supported=[&](float x){
  int lane=x<-.9f?-1:x>.9f?1:0;
  return (lanes&(1u<<(lane+1)))!=0;
 };
 if(!supported(s.lane_x-.13f)&&!supported(s.lane_x+.13f)&&s.jump<.045f){
  if(s.rush>0)recover_lane(s);
  else if(s.shield>0){s.shield=0;s.flash=.35f;recover_lane(s);feedback(s,Feedback::Shield);}
  else{die(s,"gap",Failure::Drop);score(s);return;}
 }
 if(s.distance>=s.next_spawn){
  if(s.count<20&&std::abs(s.next_spawn+53-s.next_turn)>30){auto r=random(s);Kind k=Kind(r%4);int lane=int((r>>7)%3)-1;
   if((r>>16)%9==0)k=(r&16)?Kind::Shield:Kind::Magnet;
   if(s.distance<100&&k==Kind::Gap)k=Kind::Root;
   const float at=s.next_spawn+53;
   bool narrow=road_lanes(at-10)!=7||road_lanes(at)!=7||road_lanes(at+12)!=7;
   bool pickup=k==Kind::Magnet||k==Kind::Shield;
   if(pickup)lane=route_lane(at,lane);
   const float local=std::fmod(at,section_length);
   bool seal_near=false;
   for(int slot=0;slot<seals_per_section;++slot)seal_near|=std::abs(local-seal_offset(slot))<7.f;
   if((!narrow&&!seal_near)||pickup)s.objects[s.count++]={k==Kind::Gap?track::gap_joint(at):at,int8_t((k==Kind::Root||k==Kind::Gate||k==Kind::Gap)?2:lane),k,false};}
  s.next_spawn+=std::max(17.f,s.speed*1.4f);
 }
 for(int i=0;i<s.count;i++){
  auto& o=s.objects[i];
  if(o.passed||o.distance>s.distance+5.f)continue;
  const float separation=std::abs(s.lane_x-o.lane*1.65f);
  const bool wide=o.lane==2;
  if(o.kind==Kind::Magnet||o.kind==Kind::Shield){
   if(std::abs(s.distance-o.distance)<.55f&&(wide||separation<.85f)){
    o.passed=o.collected=true;++s.pickups;s.flash=.2f;
    if(o.kind==Kind::Shield){s.shield=12;s.last_pickup=Pickup::Shield;}
    else{s.magnet=12;s.last_pickup=Pickup::Magnet;}
   }else if(s.distance>o.distance+.55f)o.passed=true;
   continue;
  }
  const auto trunk=track::trunk_at(s.lane_x);
  float center=o.distance,half=track::rock_half_depth+.10f;
  if(o.kind==Kind::Root){center+=trunk.z;half=trunk.radius+.10f;}
  if(o.kind==Kind::Gate)half=track::gate_half_depth+.10f;
  float entry=center-half,exit=center+half;
  if(o.kind==Kind::Gap){
   const float joint=track::gap_joint(center);
   entry=track::gap_edge(joint,s.lane_x,-1)+.12f;
   exit=track::gap_edge(joint,s.lane_x,1)-.12f;
  }
  if(s.distance<entry)continue;
  // Sample the part of this step inside the volume, including its two ends.
  const float travel=std::max(.00001f,s.distance-before);
  const float t0=std::clamp((entry-before)/travel,0.f,1.f),t1=std::clamp((exit-before)/travel,0.f,1.f);
  float side0=previous_x+(s.lane_x-previous_x)*t0-o.lane*1.65f;
  float side1=previous_x+(s.lane_x-previous_x)*t1-o.lane*1.65f;
  float clearance=side0*side1<=0?0.f:std::min(std::abs(side0),std::abs(side1));
  float feet=previous_jump+(s.jump-previous_jump)*(s.jump>previous_jump?t0:t1);
  bool aligned=wide||clearance<track::rock_half_width+.20f;
  if(before<=exit&&aligned){
   bool hit=false;
   switch(o.kind){
   case Kind::Gate:hit=s.jump_t>0||s.pose_slide<.70f;break;
   case Kind::Gap:
    // Allow a last push off the ragged lip, but test the entire opening.
    if(s.jump<=.045f)s.unsupported+=dt*(t1-t0);else s.unsupported=0;
    hit=s.unsupported>=.085f;break;
   case Kind::Root:hit=feet<trunk.y+trunk.radius-.035f;break;
   case Kind::Rock:hit=feet<track::rock_height-.065f;break;
   default:break;
   }
   if(hit){
    o.passed=true;s.unsupported=0;
    if(s.rush>0){++s.avoided;s.bonus+=50;continue;}
    if(s.shield>0){s.shield=0;s.flash=.35f;s.chase=2;feedback(s,Feedback::Shield);continue;}
    if(o.kind==Kind::Rock&&!wide&&clearance>track::rock_half_width-.12f&&s.stumble<=0){
     s.stumble=.66f;grazed=true;s.combo=0;s.chase=2;s.flash=.12f;continue;
    }
    Failure failure=o.kind==Kind::Gap?Failure::Drop:o.kind==Kind::Root||s.stumble>0?Failure::Trip:Failure::Impact;
    die(s,o.kind==Kind::Gap?"gap":o.kind==Kind::Gate?"gate":o.kind==Kind::Root?"root":"rock",failure);
    break;
   }
  }
  if(s.distance<exit)continue;
  o.passed=true;
  if(o.kind==Kind::Gap)s.unsupported=0;
  if(aligned||(o.kind==Kind::Rock&&separation<2.f)){
   ++s.avoided;s.bonus+=(aligned?75:50)*multiplier(s);charge(s,aligned?8:4);
   if(s.feedback!=Feedback::Rush||s.feedback_t<=0)feedback(s,!aligned?Feedback::Dodge:o.kind==Kind::Gate?Feedback::Slide:Feedback::Jump);
  }
 }
 for(int i=0;i<s.count;){if(s.objects[i].distance<s.distance-8){s.objects[i]=s.objects[--s.count];}else i++;}
 if(s.mode==Mode::Running&&before<s.next_turn&&s.distance>=s.next_turn){
  if(s.queued_turn!=s.turn_direction)die(s,"turn",Failure::MissedTurn);
  else{s.turn_fx=float(s.turn_direction);s.turns++;s.previous_turn=s.turn_direction;s.seals=0;s.heading=(s.heading+s.turn_direction+4)%4;s.road_yaw-=s.turn_direction*1.57079633f;s.bonus+=(s.precise_turn?175:100)*multiplier(s);feedback(s,Feedback::Turn);charge(s,8);s.next_turn+=section_length;s.turn_direction=(random(s)&1)?1:-1;s.queued_turn=0;}
 }
 if(s.mode==Mode::Running){
  const float patrol=section_start+(s.turns==0?28.f:108.f);
  update_hunt(s,dt,grazed||(before<patrol&&s.distance>=patrol));
 }
 if(s.mode==Mode::Running&&quest_progress(s)>=quest_goal(s)){
  s.bonus+=500;s.quests++;s.quest_base=quest_counter(s);feedback(s,Feedback::Quest,1.5f);charge(s,10);
 }
 // One eased quarter turn spans the two road coordinate systems. Anticipation
 // uses time to the corner so faster runs retain the same reading time.
 float phase=0.f,aim=0.f;
 constexpr float quarter_turn=1.57079633f;
 if(std::abs(s.turn_fx)>0){
  phase=1.f-.5f*std::abs(s.turn_fx);
  aim=std::copysign(quarter_turn,s.turn_fx)*(phase*phase*(3.f-2.f*phase)-1.f);
 }else if(s.queued_turn==s.turn_direction){
  phase=.5f*std::clamp(1.f-(s.next_turn-s.distance)/(.86f*s.speed),0.f,1.f);
  aim=s.turn_direction*quarter_turn*phase*phase*(3.f-2.f*phase);
 }
 // A last-moment swipe can arrive after the anticipation window has begun.
 const float delta=(aim-s.road_yaw)*std::min(1.f,dt*10.f);
 s.road_yaw+=std::clamp(delta,-3.3f*dt,3.3f*dt);
 float lean=0;
 if(std::abs(s.turn_fx)>.0001f){float t=1-std::abs(s.turn_fx);lean=std::copysign(.16f+.84f*std::sin(3.14159265f*t),s.turn_fx);}
 else if(s.queued_turn==s.turn_direction&&s.next_turn>s.distance){float t=std::clamp((14-(s.next_turn-s.distance))/12.f,0.f,1.f);lean=s.turn_direction*.16f*t*t*(3-2*t);}
 s.turn_lean+=(lean-s.turn_lean)*std::min(1.f,dt*12);
 score(s);
}
}
