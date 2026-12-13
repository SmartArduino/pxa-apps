// SPDX-License-Identifier: MIT
#pragma once
#include "core.hpp"
#include <algorithm>
#include <array>
#include <cmath>
namespace relic {
inline bool hud_threat(const State& state){return state.hunt==Hunt::Approach||state.hunt==Hunt::Leap;}
inline bool hud_turn(const State& state){return state.next_turn-state.distance<30;}
using HudPriority=std::array<int,4>;
inline HudPriority hud_priority(const State& state){
 const int powers=state.rush>0?4:(state.shield>0?1:0)|(state.magnet>0?2:0);
 if(hud_threat(state))return {powers,1,0,0};
 if(hud_turn(state))return {powers,2,state.turn_direction,state.queued_turn==state.turn_direction};
 if(state.medal_time>0&&state.medal>=0)return {powers,3,state.medal,0};
 return {powers,0,state.feedback_t>0?int(state.feedback):0,0};
}
struct UiRect {
 float x=0,y=0,w=0,h=0;
 UiRect inset(float dx,float dy)const{
  dx=std::min(dx,w*.5f);dy=std::min(dy,h*.5f);
  return {x+dx,y+dy,w-2*dx,h-2*dy};
 }
 bool contains(float px,float py)const{return px>=x&&py>=y&&px<x+w&&py<y+h;}
 float cx()const{return x+w*.5f;}float cy()const{return y+h*.5f;}
 UiRect square()const{
  const float side=std::min(w,h);
  return {cx()-side*.5f,cy()-side*.5f,side,side};
 }
};
inline UiRect gallery_crop(float width,float height){
 const float across=192*std::min(1.f,width/height),down=160*std::min(1.f,height/width);
 return {(192-across)*.5f,(160-down)*.71f,across,down};
}
inline float ui_pixel_scale(float width,float height){return std::max(.25f,std::min(width/296.f,height/240.f));}
inline float ui_hud_top(float width,float safe_x,float safe_y){return std::max(safe_y,safe_x>width*.18f?safe_x*.35f:0.f);}
inline bool ui_wide_title(float width,float height,bool round){return !round&&width>=height*1.5f;}
inline int ui_scene_divisor(int w,int h){
 int divisor=1;
 while(divisor<4&&(std::min(w,h)>320*divisor||std::max(w,h)>544*divisor))divisor*=2;
 return divisor;
}
// The presenter centers the render surface at the largest fitting 1x, 2x or 4x scale.
inline UiRect ui_game_surface(int w,int h,int render_w,int render_h){
 const int fit=std::min(w/render_w,h/render_h);
 const int scale=fit>=4?4:fit>=2?2:1;
 const int sw=render_w*scale,sh=render_h*scale;
 return {float((w-sw)/2),float((h-sh)/2),float(sw),float(sh)};
}
// All geometry is in the same viewport units as pointer input. Only the final
// Canvas conversion applies density; borders and fonts share this scale.
enum class UiTarget {None,Start,Journal,Wardrobe,Help,Quality,Previous,Next,Equip,Back,Pause,Jump,Resume,Sound,Home,Rescue,Retry};
struct UiPress {
 Mode mode=Mode::Title;
 UiTarget button=UiTarget::None;
 int start_x=0,start_y=0;
 bool dragged=false;
 void track(int dx,int dy,int threshold){
  dragged|=std::max(std::abs(dx),std::abs(dy))>=threshold;
 }
 UiTarget release(Mode current,UiTarget end,int dx,int dy,float unit)const{
  if(mode!=current)return UiTarget::None;
  const int across=std::abs(dx),down=std::abs(dy);
  if(dragged){
   if(mode==Mode::Journal&&across>=28*unit&&across>down*1.5f)return dx<0?UiTarget::Next:UiTarget::Previous;
   return UiTarget::None;
  }
  if(button==end)return button;
  const bool navigation=button==UiTarget::Previous||button==UiTarget::Next||button==UiTarget::Back;
  return navigation&&end==UiTarget::None&&std::max(across,down)<=8*unit?button:UiTarget::None;
 }
};
struct UiLayout {
 float width,height,u;UiRect record,start,help,quality,pause;
 bool wide_title;
 UiRect title_logo,wallet;
 float hud_left,hud_top;
 UiRect hud_stats,hud_quest,hud_status,hud_notice;
 UiRect journal,journal_prev,journal_back,journal_next,wardrobe,prev_runner,next_runner,equip,roster_back;
 UiRect paused,paused_heading,resume,sound,home;
 UiRect result,result_heading,score,stats,reason,achievements,rescue,retry,result_home;
 UiRect guide,guide_heading;
 UiLayout(float w,float h,float unit,float sx=0,float sy=0,bool round=false,float hud_margin=0):width(w),height(h),u(unit),wide_title(ui_wide_title(w,h,round)){
  const float cx=w*.5f;
  // Circular displays need the bottom row above the narrowing screen edge.
  auto inset_at=[&](float y){
   float r=std::min(w,h)*.5f-2*u,dy=y-h*.5f;
   return cx-std::sqrt(std::max(0.f,r*r-dy*dy));
  };
  const float lift=round?std::max(h*.06f,sy-10*u):(sx>w*.18f?sx*.55f:0);
  hud_top=round?h*.175f:8*u+sy;
  hud_left=round?inset_at(hud_top):std::max(8*u,sx);
  hud_left=std::max(hud_left,std::min(hud_margin,(w-158*u)*.5f));
  const float bottom=round?h*.904f:h-10*u-lift;
  const float footer=round?std::min(168*u,w-2*inset_at(bottom)):std::min(210*u,w-2*std::max(10*u,sx));
  const float gap=6*u,tile_height=(round?29:27)*u;
  help={cx-footer*.5f,bottom-tile_height,(footer-gap)*.5f,tile_height};
  quality={cx+gap*.5f,help.y,help.w,tile_height};
  const float grid=round?196*u:footer;
  journal={cx-grid*.5f,help.y-gap-tile_height,(grid-gap)*.5f,tile_height};
  wardrobe={cx+gap*.5f,journal.y,journal.w,tile_height};
  start={cx-grid*.5f,journal.y-46*u,grid,39*u};
  title_logo={cx-121*u,round?h*.043f:std::min(h*.06f,28*u),242*u,std::min(86*u,h*.215f)};
  record={cx-76*u,title_logo.y+title_logo.h+3*u,76*u,22*u};
  wallet={cx,record.y,record.w,record.h};
  const float arrow=60*u,spread=std::min(w*.33f,106*u);
  prev_runner={cx-spread-arrow*.5f,h*.46f-arrow*.5f,arrow,arrow};
  next_runner={cx+spread-arrow*.5f,prev_runner.y,arrow,arrow};
  const float back_bottom=round?h*.945f:h-6*u;
  roster_back={cx-39*u,back_bottom-27*u,78*u,27*u};
  equip={cx-70*u,std::min(h*.765f,roster_back.y-37*u),140*u,31*u};
  if(wide_title){
   const float left=std::max(16*u,sx+4*u),span=std::min(164*u,cx-left);
   const float col=(span-gap)*.5f;
   title_logo={left,bottom-211*u,span,64*u};
   record={left,bottom-143*u,span*.5f,24*u};
   wallet={left+record.w,record.y,record.w,record.h};
   start={left,bottom-107*u,span,39*u};
   journal={left,bottom-60*u,col,27*u};
   wardrobe={left+col+gap,journal.y,col,journal.h};
   help={left,bottom-27*u,col,27*u};
   quality={left+col+gap,help.y,col,help.h};
  }
  const float hud_right=w-hud_left;
  hud_stats={hud_left,hud_top,(round?74:69)*u,58*u};
  pause={hud_right-28*u,hud_top,28*u,28*u};
  const float quest_width=(round?64:55)*u;
  hud_quest={hud_right-31*u-quest_width,hud_top,quest_width,27*u};
  hud_status={hud_right-76*u,hud_top+31*u,76*u,20*u};
  hud_notice=round?UiRect{hud_right-96*u,hud_top+55*u,112*u,30*u}:
                   UiRect{hud_right-79*u,hud_top+54*u,79*u,24*u};
  const float pw=round?w-2*inset_at((h-220*u)*.5f):std::min(264*u,w-2*std::max(10*u,sx));
  const float x=cx-pw*.5f;
  paused={x,(h-200*u)*.5f,pw,200*u};
  paused_heading={x+20*u,paused.y+12*u,pw-40*u,36*u};
  resume={x+22*u,paused.y+66*u,pw-44*u,36*u};
  sound={x+22*u,paused.y+110*u,pw-44*u,30*u};
  home={x+22*u,paused.y+150*u,pw-44*u,32*u};
  result={x,(h-212*u)*.5f,pw,212*u};
  result_heading={x+36*u,result.y+10*u,pw-72*u,36*u};
  result_home={x+pw-38*u,result.y+14*u,27*u,27*u};
  score={x+20*u,result.y+52*u,pw-40*u,40*u};
  stats={x+22*u,result.y+(round?94:98)*u,pw-44*u,20*u};
  reason={x+22*u,result.y+(round?114:122)*u,pw-44*u,(round?25:18)*u};
  achievements={x+22*u,result.y+(round?139:144)*u,pw-44*u,(round?23:16)*u};
  const float action_width=(pw-48*u)*.5f;
  rescue={x+18*u,result.y+164*u,action_width,32*u};retry={rescue.x+action_width+12*u,rescue.y,action_width,32*u};
  guide={x,(h-220*u)*.5f,pw,220*u};guide_heading={x+20*u,guide.y+10*u,pw-40*u,36*u};
  const float nav=guide.y+guide.h-37*u;
  journal_prev={cx-76*u,nav-3*u,36*u,30*u};journal_back={cx-34*u,nav-3*u,68*u,30*u};journal_next={cx+40*u,nav-3*u,36*u,30*u};
 }
 float hud_bottom()const{return std::max(hud_notice.y+hud_notice.h,hud_status.y+hud_status.h);}
 UiTarget target(Mode mode,float px,float py,bool rescued=false)const{
  const auto hit=[&](UiRect box){return box.contains(px,py);};
  switch(mode){
   case Mode::Title:
    if(hit(start))return UiTarget::Start;
    if(hit(journal))return UiTarget::Journal;
    if(hit(wardrobe))return UiTarget::Wardrobe;
    if(hit(help))return UiTarget::Help;
    if(hit(quality))return UiTarget::Quality;
    break;
   case Mode::Running:return hit(pause)?UiTarget::Pause:UiTarget::Jump;
   case Mode::Paused:
    if(hit(resume))return UiTarget::Resume;
    if(hit(sound))return UiTarget::Sound;
    if(hit(home))return UiTarget::Home;
    break;
   case Mode::Dead:
    if(hit(retry))return UiTarget::Retry;
    if(hit(rescue))return rescued?UiTarget::Home:UiTarget::Rescue;
    if(!rescued&&hit(result_home))return UiTarget::Home;
    break;
   case Mode::Roster:
    if(hit(prev_runner))return UiTarget::Previous;
    if(hit(next_runner))return UiTarget::Next;
    if(hit(equip))return UiTarget::Equip;
    if(hit(roster_back))return UiTarget::Back;
    break;
   case Mode::Journal:
    if(hit(journal_prev))return UiTarget::Previous;
    if(hit(journal_next))return UiTarget::Next;
    if(hit(journal_back))return UiTarget::Back;
    break;
   case Mode::Help:return UiTarget::Back;
  }
  return UiTarget::None;
 }
};
}
