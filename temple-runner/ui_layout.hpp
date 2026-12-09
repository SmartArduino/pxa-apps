// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cmath>
namespace relic {
struct UiRect {
 float x=0,y=0,w=0,h=0;
 UiRect inset(float dx,float dy)const{
  dx=std::min(dx,w*.5f);dy=std::min(dy,h*.5f);
  return {x+dx,y+dy,w-2*dx,h-2*dy};
 }
 bool contains(float px,float py)const{return px>=x&&py>=y&&px<x+w&&py<y+h;}
 float cx()const{return x+w*.5f;}float cy()const{return y+h*.5f;}
};
inline float ui_pixel_scale(float width,float height){return std::max(.25f,std::min(width/296.f,height/240.f));}
inline float ui_hud_top(float width,float safe_x,float safe_y){return std::max(safe_y,safe_x>width*.18f?safe_x*.35f:0.f);}
// All geometry is in the same viewport units as pointer input. Only the final
// Canvas conversion applies density; borders and fonts share this scale.
enum class RosterButton {None,Previous,Next,Equip,Back};
struct UiLayout {
 float width,height,u;UiRect record,start,help,quality,pause;
 float hud_left,hud_top;
 UiRect journal,journal_prev,journal_back,journal_next,wardrobe,prev_runner,next_runner,equip,roster_back;
 UiRect paused,paused_heading,resume,sound,home;
 UiRect result,result_heading,score,stats,reason,achievements,rescue,retry;
 UiRect guide,guide_heading;
 UiLayout(float w,float h,float unit,float sx=0,float sy=0,bool round=false):width(w),height(h),u(unit){
  const float cx=w*.5f;
  // Circular displays need the bottom row above the narrowing screen edge.
  auto inset_at=[&](float y){
   float r=std::min(w,h)*.5f-2*u,dy=y-h*.5f;
   return cx-std::sqrt(std::max(0.f,r*r-dy*dy));
  };
  const float lift=round?std::max(h*.06f,sy-10*u):(sx>w*.18f?sx*.55f:0);
  hud_top=round?h*.175f:8*u+sy;
  hud_left=round?inset_at(hud_top):std::max(8*u,sx);
  record={cx-98*u,h-132*u-lift,196*u,34*u};
  journal={cx-46*u,record.y-28*u,92*u,24*u};
  wardrobe={record.cx()+3*u,record.y,record.w*.5f-3*u,record.h};
  record.w=record.w*.5f-3*u;
  const float arrow=60*u,spread=std::min(w*.33f,106*u);
  prev_runner={cx-spread-arrow*.5f,h*.46f-arrow*.5f,arrow,arrow};
  next_runner={cx+spread-arrow*.5f,prev_runner.y,arrow,arrow};
  const float back_bottom=round?h*.945f:h-6*u;
  roster_back={cx-52*u,back_bottom-36*u,104*u,36*u};
  equip={cx-65*u,std::min(h*.76f,roster_back.y-34*u),130*u,30*u};
  start={cx-110*u,h-90*u-lift,220*u,40*u};
  const float footer=round?w-2*inset_at(h-10*u-lift):std::min(268*u,w-2*std::max(10*u,sx)),bw=(footer-12*u)*.5f;
  help={cx-footer*.5f,h-42*u-lift,bw,32*u};quality={help.x+bw+12*u,help.y,bw,32*u};
  pause={round?w-hud_left-34*u:w-42*u-sx,(!round&&h>w)?h-42*u-sy:hud_top,34*u,34*u};
  const float pw=round?w-2*inset_at((h-220*u)*.5f):std::min(264*u,w-2*std::max(10*u,sx));
  const float x=cx-pw*.5f;
  paused={x,(h-200*u)*.5f,pw,200*u};
  paused_heading={x+20*u,paused.y+12*u,pw-40*u,36*u};
  resume={x+22*u,paused.y+66*u,pw-44*u,36*u};
  sound={x+22*u,paused.y+110*u,pw-44*u,30*u};
  home={x+22*u,paused.y+150*u,pw-44*u,32*u};
  result={x,(h-212*u)*.5f,pw,212*u};
  result_heading={x+20*u,result.y+10*u,pw-40*u,36*u};
  score={x+20*u,result.y+52*u,pw-40*u,40*u};
  stats={x+22*u,result.y+98*u,pw-44*u,20*u};
  reason={x+22*u,result.y+122*u,pw-44*u,18*u};
  achievements={x+22*u,result.y+144*u,pw-44*u,16*u};
  const float action_width=(pw-48*u)*.5f;
  rescue={x+18*u,result.y+164*u,action_width,32*u};retry={rescue.x+action_width+12*u,rescue.y,action_width,32*u};
  guide={x,(h-220*u)*.5f,pw,220*u};guide_heading={x+20*u,guide.y+10*u,pw-40*u,36*u};
  const float nav=guide.y+guide.h-37*u;
  journal_prev={cx-68*u,nav,32*u,26*u};journal_back={cx-30*u,nav,60*u,26*u};journal_next={cx+36*u,nav,32*u,26*u};
 }
 RosterButton roster_button(float x,float y)const{
  if(prev_runner.contains(x,y))return RosterButton::Previous;
  if(next_runner.contains(x,y))return RosterButton::Next;
  if(equip.contains(x,y))return RosterButton::Equip;
  if(roster_back.contains(x,y))return RosterButton::Back;
  return RosterButton::None;
 }
};
}
