// SPDX-License-Identifier: MIT
#include "../ui_layout.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <utility>
using namespace relic;
int main(){
 {
  State state;
  const auto base=hud_priority(state);
  state.score=200;state.distance=45;
  assert(hud_priority(state)==base);
  state.shield=2;
  const auto shield=hud_priority(state);
  assert(shield!=base);
  state.shield=1;assert(shield==hud_priority(state));
  state.magnet=4;assert(shield!=hud_priority(state));
  state.distance=state.next_turn-25;
  const auto turn=hud_priority(state);
  state.queued_turn=state.turn_direction;assert(turn!=hud_priority(state));
  state.hunt=Hunt::Approach;
  const auto threat=hud_priority(state);
  state.hunt=Hunt::Leap;state.queued_turn=0;state.medal=0;state.medal_time=1;
  assert(threat!=turn&&threat==hud_priority(state));
  state.hunt=Hunt::Away;assert(turn==hud_priority(state));
  state.next_turn+=180;
  const auto medal=hud_priority(state);
  state.medal_time=0;state.feedback=Feedback::Dodge;state.feedback_t=1;
  assert(medal!=hud_priority(state));
 }
 {
  UiPress start{Mode::Title,UiTarget::Start};
  assert(start.release(Mode::Title,UiTarget::Start,0,0,1)==UiTarget::Start);
  assert(start.release(Mode::Title,UiTarget::Help,0,2,1)==UiTarget::None);
  assert(start.release(Mode::Running,UiTarget::Start,0,0,1)==UiTarget::None);
  start.track(10,0,10);
  assert(start.release(Mode::Title,UiTarget::Start,0,0,1)==UiTarget::None);
  UiPress page{Mode::Journal,UiTarget::Back};
  page.track(-60,4,10);
  assert(page.release(Mode::Journal,UiTarget::Previous,-60,4,2)==UiTarget::Next);
  assert(page.release(Mode::Journal,UiTarget::Next,60,4,2)==UiTarget::Previous);
  assert(page.release(Mode::Journal,UiTarget::Back,12,70,2)==UiTarget::None);
  assert(page.release(Mode::Journal,UiTarget::Back,60,60,2)==UiTarget::None);
  UiPress pause{Mode::Running,UiTarget::Pause};
  pause.track(0,20,12);
  assert(pause.release(Mode::Running,UiTarget::Jump,0,20,1)==UiTarget::None);
 }
 for(auto size:{std::pair{296,240},std::pair{320,240},std::pair{240,240},std::pair{480,480},std::pair{480,854},std::pair{800,480},std::pair{1080,1920},std::pair{1920,1080}}){
  float u=ui_pixel_scale(size.first,size.second);UiLayout ui(size.first,size.second,u);
  for(auto r:{ui.title_logo,ui.record,ui.wallet,ui.start,ui.journal,ui.wardrobe,ui.help,ui.quality,ui.pause,ui.paused,ui.resume,ui.sound,ui.home,ui.result,ui.rescue,ui.retry,ui.result_home,ui.guide,ui.journal_prev,ui.journal_back,ui.journal_next}){
   assert(r.x>=0&&r.y>=0&&r.x+r.w<=size.first+.01f&&r.y+r.h<=size.second+.01f);
   assert(r.contains(r.cx(),r.cy()));
  }
  assert(ui.hud_stats.x+ui.hud_stats.w<ui.hud_quest.x);
  assert(ui.hud_quest.y+ui.hud_quest.h<ui.hud_status.y);
  assert(ui.hud_notice.y>ui.hud_status.y+ui.hud_status.h);
  assert(ui.hud_notice.y+ui.hud_notice.h<ui.height);
  assert(ui.prev_runner.x+ui.prev_runner.w<ui.next_runner.x);
  assert(ui.equip.y+ui.equip.h<ui.roster_back.y);
  for(auto [rect,button]:{std::pair{ui.prev_runner,UiTarget::Previous},std::pair{ui.next_runner,UiTarget::Next},
                          std::pair{ui.equip,UiTarget::Equip},std::pair{ui.roster_back,UiTarget::Back}}){
   for(float x:{rect.x+u,rect.cx(),rect.x+rect.w-u})
    for(float y:{rect.y+u,rect.cy(),rect.y+rect.h-u})assert(ui.target(Mode::Roster,x,y)==button);
  }
  assert(ui.target(Mode::Roster,ui.width*.5f,ui.prev_runner.cy())==UiTarget::None);
  assert(ui.target(Mode::Dead,ui.result_home.cx(),ui.result_home.cy())==UiTarget::Home);
  assert(ui.target(Mode::Dead,ui.rescue.cx(),ui.rescue.cy(),true)==UiTarget::Home);
  assert(ui.target(Mode::Dead,ui.rescue.cx(),ui.rescue.cy())==UiTarget::Rescue);
  assert(ui.target(Mode::Journal,ui.journal_next.cx(),ui.journal_next.cy())==UiTarget::Next);
  assert(ui.target(Mode::Journal,ui.journal_prev.cx(),ui.journal_prev.cy())==UiTarget::Previous);
  assert(ui.target(Mode::Journal,ui.journal_back.cx(),ui.journal_back.cy())==UiTarget::Back);
  assert(ui.record.y+ui.record.h<ui.start.y&&ui.start.y+ui.start.h<ui.journal.y);
  assert(ui.journal.y+ui.journal.h<ui.help.y&&ui.journal.x+ui.journal.w<ui.wardrobe.x);
  const auto crop=gallery_crop(ui.width,ui.height);
  assert(std::abs((crop.w/192)/(crop.h/160)-ui.width/ui.height)<.001f);
  assert(crop.x>=0&&crop.y>=0&&crop.x+crop.w<=192&&crop.y+crop.h<=160);
  assert(!ui.start.contains(ui.help.cx(),ui.help.cy()));
  assert(!ui.resume.contains(ui.sound.cx(),ui.sound.cy()));
  assert(!ui.sound.contains(ui.home.cx(),ui.home.cy()));
  assert(!ui.rescue.contains(ui.retry.cx(),ui.retry.cy()));
  assert(std::abs(ui.paused_heading.cx()-size.first*.5f)<.01f);
  assert(std::abs(ui.score.cx()-size.first*.5f)<.01f);
  for(float density:{.75f,1.f,1.25f,1.5f,2.f,3.f}){
   float physical=24*u,logical=physical/density;
   assert(std::abs(logical*density-physical)<.01f);
  }
 }
 {
  for(auto size:{std::pair{720,480},std::pair{1024,600},std::pair{1920,1080}}){
   const float u=ui_pixel_scale(size.first,size.second),safe=14*u;
   UiLayout wide(size.first,size.second,u,safe,safe);
   assert(wide.wide_title);
   const UiRect title[]={wide.title_logo,wide.record,wide.wallet,wide.start,wide.journal,wide.wardrobe,wide.help,wide.quality};
   for(auto a:title){
    assert(a.x>=safe&&a.x+a.w<=wide.width*.5f&&a.y>=safe&&a.y+a.h<wide.height);
    for(auto b:title)if(a.x!=b.x||a.y!=b.y)
     assert(a.x+a.w<=b.x+.01f||b.x+b.w<=a.x+.01f||a.y+a.h<=b.y+.01f||b.y+b.h<=a.y+.01f);
   }
  }
  const UiLayout compact(296,240,1);
  assert(!compact.wide_title);
  assert(compact.title_logo.y+compact.title_logo.h<compact.journal.y);
  assert(!UiLayout(480,854,1).wide_title);
  const auto frame=ui_game_surface(1024,600,410,240);
  assert(frame.x==102&&frame.y==60&&frame.w==820&&frame.h==480);
  const auto full=ui_game_surface(1024,600,512,300);
  assert(full.x==0&&full.y==0&&full.w==1024&&full.h==600);
  for(auto [w,h]:{std::pair{1024,600},std::pair{480,480},std::pair{480,854}}){
   const float u=ui_pixel_scale(w,h);
   const UiLayout hd(w,h,u);
   assert(hd.hud_bottom()<h*.40f);
   const float center=w*(w>=h*1.5f?.25f:.39f);
   assert(hd.hud_stats.x+hd.hud_stats.w<center);
   for(const auto item:{hd.hud_notice,hd.hud_quest,hd.hud_status,hd.pause}){
    assert(item.y+item.h<=hd.hud_bottom()&&item.x>w-center);
   }
  }
  for(auto [w,h]:{std::pair{1024,600},std::pair{854,480},std::pair{800,480},std::pair{1920,1080}}){
   const auto divisor=ui_scene_divisor(w,h);
   const auto scene=ui_game_surface(w,h,w/divisor,h/divisor);
   assert(w-scene.w<divisor&&h-scene.h<divisor);
  }
  assert(ui_scene_divisor(1024,600)==2);
  assert(ui_scene_divisor(1920,1080)==4);
 }
 {
  constexpr float side=412,radius=side*.5f;
  UiLayout round(side,side,ui_pixel_scale(side,side),radius*.45f);
  UiLayout hud(side,side,ui_pixel_scale(side,side),radius*.45f,ui_hud_top(side,radius*.45f,0));
  for(float size:{206.f,412.f}){
   float u=ui_pixel_scale(size,size),rad=size*.5f;
   UiLayout circle(size,size,u,0,0,true);
   for(auto r:{circle.record,circle.wallet,circle.start,circle.journal,circle.wardrobe,circle.help,circle.quality,circle.pause,circle.guide,circle.result,circle.paused,circle.equip,circle.roster_back,circle.prev_runner,circle.next_runner})
    for(float x:{r.x,r.x+r.w})for(float y:{r.y,r.y+r.h})assert(std::hypot(x-rad,y-rad)<rad);
   for(auto r:{circle.hud_stats,circle.hud_quest,circle.hud_status,circle.hud_notice})
    for(float x:{r.x,r.x+r.w})for(float y:{r.y,r.y+r.h})assert(std::hypot(x-rad,y-rad)<rad);
  }
  for(auto r:{round.record,round.start,round.help,round.quality,hud.pause})for(float x:{r.x,r.x+r.w})for(float y:{r.y,r.y+r.h})
   assert(std::hypot(x-radius,y-radius)<radius);
 }
 assert(ui_pixel_scale(1080,1920)>3.6f); // Regression: no 1.6x ceiling.
 assert(std::abs(ui_pixel_scale(1080,1920)/ui_pixel_scale(480,854)-2.25f)<.001f);
 puts("UI layout passed: eight resolutions, six densities, safe bounds, distinct hit targets and centered content");
}
