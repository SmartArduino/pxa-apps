// SPDX-License-Identifier: MIT
#include "../player_animation.hpp"
#include <cassert>
#include <cstdio>
using namespace relic;
using namespace relic::motion;
struct Bounds {float low=10,high=-10;};
static Bounds check(const State& s){
 auto play=animation::playback(s,0);Bounds out;
 for(unsigned i=0;i<explorer::vertex_count;i++){
  const V3 p=animation::local_point(play,i);
  assert(std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z));
  out.low=std::min(out.low,p.y);out.high=std::max(out.high,p.y);
 }
 assert(out.high-out.low>.35f&&out.high<2.2f);
 return out;
}
static float separation(const animation::Playback& a,const animation::Playback& b){
 float peak=0;
 for(unsigned i=0;i<explorer::vertex_count;i++)
  peak=std::max(peak,length(sub(animation::local_point(a,i),animation::local_point(b,i))));
 return peak;
}
// Use the material regions so the checks also work after retopologizing the arms.
static V3 material_center(animation::Sample pose,unsigned tile,int side){
 V3 center{};unsigned count=0;
 for(const auto& face:explorer::faces)if(face.tile==tile){
  for(auto index:face.ids){
   V3 point=animation::position(pose,index);
   if(side*point.x<=0)continue;
   center=add(center,point);++count;
  }
 }
 assert(count>0);
 return mul(center,1.f/(count*explorer::units));
}
int main(){
 State s;start(s,42);s.next_turn=s.next_spawn=1000000;
 auto roster=s;roster.mode=Mode::Roster;
 for(unsigned id=0;id<runner_count;++id){
  auto stand=animation::playback(roster,0,id);
  assert(separation(stand,animation::playback(roster,12,id))==0);
  for(unsigned other=0;other<id;++other)
   assert(separation(stand,animation::playback(roster,0,other))>.22f);
 }
 // Compare the same instant across roles, including half-cycle landing contacts.
 for(unsigned role=0;role<runner_count;++role){
  for(unsigned other=0;other<role;++other)
   assert(separation(animation::playback(s,0,role),animation::playback(s,0,other))>.09f);
  const explorer::Clip runs[]={explorer::Run,explorer::RangerRun,explorer::DiverRun};
  // The pouch flap is attached to the belt. It follows weight transfer between
  // contacts and stays within a few centimetres of its resting line.
  const auto run=runs[role];
  float left=10.f,right=-10.f;
  for(unsigned frame=0;frame<run.count;++frame){
   const auto pose=animation::sample(run,float(frame)/run.count,true);
   const float hip_x=material_center(pose,11,-1).x;
   left=std::min(left,hip_x);
   right=std::max(right,hip_x);
  }
  assert(right-left>.015f&&right-left<.065f);
  for(int step=0;step<2;++step){
   // Track each sole from its own strike through push-off and heel recovery.
   float peak=0;
   for(unsigned frame=0;frame<run.count;++frame){
    auto pose=animation::sample(run,step*.5f+float(frame)/run.count,true);
    float ground=10;
    for(const auto& face:explorer::faces)if(face.tile==8)for(auto id:face.ids){
     auto v=animation::position(pose,id);
     if((step?v.x:-v.x)>0)ground=std::min(ground,v.y/explorer::units);
    }
    assert(ground<10);
    if(frame==0)assert(ground>-.005f&&ground<.025f);
    peak=std::max(peak,ground);
   }
   assert(peak>.40f);
  }
 }
 unsigned frames=0;
 auto simultaneous=s;action(simultaneous,Action::Jump);action(simultaneous,Action::Slide);
 assert(simultaneous.slide>0&&!simultaneous.slide_queued&&simultaneous.jump==0);
 auto last=animation::playback(s,0);
 for(int i=0;i<1200;i++){
  update(s,1.f/120);auto bounds=check(s);
  assert(bounds.low>-.01f&&bounds.low<.25f&&bounds.high>1.70f);
  auto now=animation::playback(s,0);assert(separation(last,now)<.16f);last=now;frames++;
 }
 auto paused=s;paused.mode=Mode::Paused;
 assert(separation(animation::playback(paused,1),animation::playback(paused,500))==0);
 // Each shoe takes a turn supporting the body at the two half-cycle contacts.
 for(int step=0;step<2;step++){
  auto contact=animation::sample(explorer::Run,step*.5f,true);
  // On contact the trailing hand passes behind its sleeve while the
  // opposite hand rises in front of the chest and nearer the midline.
  int rear_side=step?1:-1;
  V3 rear_hand=material_center(contact,1,rear_side);
  V3 lead_hand=material_center(contact,1,-rear_side);
  V3 rear_sleeve=material_center(contact,0,rear_side);
  assert(rear_hand.z<rear_sleeve.z-.015f);
  assert(lead_hand.y>rear_hand.y+.20f);
  assert(std::abs(rear_hand.x)>std::abs(lead_hand.x)+.075f);
  float lowest=10;
  for(const auto& face:explorer::faces)if(face.tile==8){
   for(auto i:face.ids){
    auto sole=animation::position(contact,i);
    if((step?sole.x:-sole.x)>0)lowest=std::min(lowest,sole.y/explorer::units);
   }
  }
  assert(lowest>-.005f&&lowest<.025f);
 }
 // At toe-off the trailing shoe lifts clear while the swinging shoe is still airborne.
 for(float phase:{.375f,.875f}){
  auto swing=animation::sample(explorer::Run,phase,true);
  float floor=10;
  for(const auto& face:explorer::faces)if(face.tile==8)
   for(auto id:face.ids)floor=std::min(floor,animation::position(swing,id).y/explorer::units);
  assert(floor>.055f);
 }
 for(float elapsed: {.16f,.44f,.72f}){
  start(s,42);s.next_turn=s.next_spawn=1000000;action(s,Action::Jump);
  for(int i=0;i<int(elapsed*120);i++)update(s,1.f/120);
  float height=s.jump;auto before=animation::playback(s,0);action(s,Action::Slide);
  assert(s.jump==height&&s.slide_queued&&separation(before,animation::playback(s,0))<.001f);
  for(int i=0;i<180;i++){update(s,1.f/120);check(s);frames++;}
 }
 start(s,42);s.next_turn=s.next_spawn=1000000;action(s,Action::Slide);
 for(int i=0;i<25;i++)update(s,1.f/120);
 auto slide=check(s);assert(slide.high<1.04f&&slide.low>-.05f);
 float crouch=s.pose_slide;action(s,Action::Jump);assert(s.pose_slide==crouch);
 // The last low pose is also the first recovery pose. Controls stay alive
 // as the trailing hand lifts and the next support stride blends in.
 start(s,42);s.next_turn=s.next_spawn=1000000;action(s,Action::Slide);
 bool saw_start=false,saw_release=false;
 for(int i=0;i<150;i++){
  auto before=animation::playback(s,0);float remaining=s.slide_recovery;
  update(s,1.f/120);auto now=animation::playback(s,0);
  if(remaining==0&&s.slide_recovery>0){
   saw_start=true;assert(now.recovery_weight==1&&separation(before,now)<.002f);
  }
  if(remaining>0){
   assert(separation(before,now)<.17f);
   if(s.slide==0&&!saw_release){
    saw_release=true;
    auto held=s;held.mode=Mode::Paused;update(held,.05f);
    assert(held.slide_recovery==s.slide_recovery);
    auto leap=s;action(leap,Action::Jump);
    assert(leap.jump_t>0&&separation(now,animation::playback(leap,0))<.002f);
   }
  }
  frames++;
 }
 assert(saw_start&&saw_release&&s.slide_recovery==0&&animation::playback(s,0).recovery_weight==0);
 start(s,42);s.next_turn=s.next_spawn=1000000;action(s,Action::Jump);
 for(int i=0;i<56;i++)update(s,1.f/120);
 assert(s.jump>1.f&&animation::playback(s,0).weight>.99f);
 // Both corner directions build a lean, bank the body, then return smoothly.
 for(int direction: {-1,1}){
  start(s,42);s.distance=168;s.next_spawn=1000000;s.turn_direction=direction;
  action(s,direction<0?Action::Left:Action::Right);float peak=0,previous=0,angle=0;
  for(int i=0;i<420;i++){
   update(s,1.f/120);assert(s.mode==Mode::Running);check(s);
   float view=s.heading*pi*.5f+s.road_yaw;
   assert(std::abs(std::remainder(view-angle,2*pi))<.06f);
   angle=view;
   assert(std::abs(s.turn_lean-previous)<.09f);previous=s.turn_lean;
   peak=std::max(peak,s.turn_lean*direction);frames++;
   if(i==150){auto hold=s;hold.mode=Mode::Paused;float lean=hold.turn_lean,fx=hold.turn_fx;
    update(hold,.05f);assert(hold.turn_lean==lean&&hold.turn_fx==fx);}
  }
  assert(s.heading==(direction+4)%4&&std::abs(s.road_yaw)<.002f);
  assert(s.turns==1&&peak>.65f&&std::abs(s.turn_lean)<.02f);
 }
 // A low gate uses the body height, including both transitions.
 for(int ticks: {0,23,101}){
  start(s,42);s.next_turn=s.next_spawn=1000000;action(s,Action::Slide);
  for(int i=0;i<ticks;++i)update(s,1.f/120);
  float remaining=s.slide;action(s,Action::Slide);assert(s.slide==remaining);
  s.count=1;s.objects[0]={s.distance+.5f,2,Kind::Gate,false};
  update(s,1.f/120);assert((s.mode==Mode::Running)==(ticks==23));
 }
 printf("Player motion passed: %u frames, baked vertex animation, ground clearance, slide height, pause freeze, corner and transition coverage\n",frames);
}
