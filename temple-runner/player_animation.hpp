// SPDX-License-Identifier: MIT
#pragma once
#include "player_pose.hpp"
#include "explorer_data.hpp"
#include <iterator>

namespace relic::animation {
inline constexpr float cadence[]={1.f,.94f,1.09f};
inline constexpr float stride_focal=158.f,stride_top=2.f;
inline float stride_phase(const State& state,unsigned skin){
 return (state.elapsed*7.2f+state.distance*.42f)/(2*motion::pi)*cadence[skin];
}
struct Sample {
 const explorer::Point *first,*second;
 float fraction;
};
inline Sample sample(explorer::Clip clip,float t,bool loop=false){
 t=loop?t-std::floor(t):std::clamp(t,0.f,1.f);
 float frame=t*(loop?clip.count:clip.count-1);
 unsigned i=unsigned(frame),j=i+1<clip.count?i+1:loop?0:i;
 return {explorer::poses[clip.first+i],explorer::poses[clip.first+j],frame-i};
}
inline V3 position(const explorer::Point& p){return {float(p.x),float(p.y),float(p.z)};}
inline V3 position(Sample s,unsigned i){
 return motion::mix(position(s.first[i]),position(s.second[i]),s.fraction);
}
struct Playback {
 Sample stride,action,offset,recovery;
 float recovery_weight=0;
 float weight=0,offset_weight=0,yaw=0;
 const explorer::Point* reference=nullptr;
};
inline Playback playback(const State& s,float time,unsigned runner=0){
 if(s.mode==Mode::Roster){
  constexpr explorer::Clip stands[]={explorer::ScoutStand,explorer::RangerStand,explorer::DiverStand};
  static_assert(std::size(stands)==runner_count);
  auto pose=sample(stands[runner<runner_count?runner:0],0);
  return {pose,pose,pose,pose};
 }
 const bool idle=s.mode==Mode::Title||s.mode==Mode::Help;
 constexpr explorer::Clip runs[]={explorer::Run,explorer::RangerRun,explorer::DiverRun};
 static_assert(std::size(runs)==runner_count && std::size(cadence)==runner_count);
 runner=runner<runner_count?runner:0;
 auto base=idle?sample(explorer::Idle,time/motion::pi,true):sample(runs[runner],stride_phase(s,runner),true);
 Playback p{base,base,base,base};
 float steer=std::clamp((s.lane*1.65f-s.lane_x)*.4f+s.turn_lean,-1.f,1.f);
 p.yaw=s.road_yaw+steer*.23f;
 if(s.slide_recovery>0){
  float t=1-s.slide_recovery/slide_recovery_seconds;
  p.recovery=sample(explorer::Recover,t);
  p.recovery_weight=1-motion::smooth(.50f,1.f,t);
 }
 if(s.mode==Mode::Dead){
  if(s.failure==Failure::Caught){
   p.action=sample(explorer::Caught,motion::smooth(0,.89f,s.death_t));
   p.weight=motion::smooth(0,.16f,s.death_t);
  }else if(falling(s)){
   p.action=sample(explorer::Plunge,std::min(1.f,s.death_t/1.0f));
   p.weight=motion::smooth(0,.22f,s.death_t);
  }else if(s.failure==Failure::Trip&&s.death_t<.32f){
   p.action=sample(explorer::Trip,s.death_t/.64f);p.weight=motion::smooth(0,.11f,s.death_t);
  }else if(s.failure==Failure::Trip){
   p.action=sample(explorer::TripDown,std::min(1.f,(s.death_t-.32f)/.43f));
   p.weight=1;
  }else{
   p.action=sample(explorer::Fall,std::min(1.f,s.death_t*2));p.weight=motion::smooth(0,.14f,s.death_t);
  }
 }else if(s.pose_slide>0&&(s.slide_recovery<=0||s.slide>.12f)){
  p.action=sample(explorer::Slide,s.pose_slide);p.weight=motion::smooth(0,.46f,s.pose_slide);
 }else if(s.jump_t>0){
  float t=std::clamp(1-s.jump_t/.94f,0.f,1.f);
  // A downward swipe on ascent brings the current reach back to the ground.
  if(s.jump_reversed)t=1-t;
  p.action=sample(explorer::Jump,t);p.weight=motion::smooth(0,.18f,std::min(t,1-t));
 }
 else if(s.stumble>0){
  const float t=1.f-s.stumble/.66f;
  p.action=sample(explorer::Trip,t);
  p.weight=motion::smooth(0,.18f,t)*(1-motion::smooth(.62f,1.f,t));
 }
 if(s.mode==Mode::Dead)return p;
 if(s.landing>0){
  float t=std::sin(motion::pi*std::clamp(s.landing/.18f,0.f,1.f));
  p.offset=sample(explorer::Land,t);p.reference=explorer::poses[explorer::Land.first];
  p.offset_weight=1-p.weight;
 }else if(std::abs(s.step_lean)>.012f&&std::abs(s.step_lean)>std::abs(s.turn_lean)){
  auto clip=s.step_lean<0?explorer::StepLeft:explorer::StepRight;
  p.offset=sample(clip,std::abs(s.step_lean));p.reference=explorer::poses[clip.first];p.offset_weight=1-p.weight;
 }else if(std::abs(steer)>.001f){
  auto clip=steer<0?explorer::BankLeft:explorer::BankRight;
  p.offset=sample(clip,std::abs(steer));p.reference=explorer::poses[clip.first];p.offset_weight=1-p.weight;
 }
 return p;
}
inline V3 local_point(const Playback& p,unsigned i){
 V3 point=position(p.stride,i);
 if(p.recovery_weight>0)point=motion::mix(point,position(p.recovery,i),p.recovery_weight);
 if(p.weight>0)point=motion::mix(point,position(p.action,i),p.weight);
 if(p.offset_weight>0)point=motion::add(point,motion::mul(motion::sub(position(p.offset,i),position(p.reference[i])),p.offset_weight));
 return motion::mul(point,1.f/explorer::units);
}
}
