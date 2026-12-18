// SPDX-License-Identifier: MIT
// App members for the controller's battlefield cursor and HUD focus.
 pxa::input::Controller pad;
 bool pad_active=false,pad_hud=false;
 float pad_scroll_x=0,pad_scroll_y=0;
 Vec pad_box_origin{};
 Screen button_screen=Screen::home;

 void hide_pad(){
  if(pad_active&&selection.armed)selection.cancel();
  pad_active=pad_hud=false;pad_scroll_x=pad_scroll_y=0;
 }

 bool pad_navigates()const{return screen!=Screen::battle||pad_hud;}
 int button_index()const{
  for(int i=0;i<button_count;++i)if(buttons[i].action==focus_action)return i;
  return 0;
 }
 void move_button_focus(int dx,int dy){
  if(button_count<2||(!dx&&!dy))return;
  if(dx)dy=0;
  int current=button_index(),next=current,best=1<<30;
  auto origin=buttons[current].r;
  for(int i=0;i<button_count;++i){
   auto area=buttons[i].r;
   int x=2*(area.x-origin.x)+area.w-origin.w;
   int y=2*(area.y-origin.y)+area.h-origin.h;
   int along=x*dx+y*dy;
   if(along<=0)continue;
   int score=along+3*std::abs(dx?y:x);
   if(score<best){best=score;next=i;}
  }
  if(next==current)next=(current+button_count+(dx+dy>0?1:-1))%button_count;
  focus_action=buttons[next].action;
 }
 void focus_battle_buttons(){
  switch(dock.panel){
   case DockPanel::units:case DockPanel::buildings:{
    int kind=production_card(dock.panel==DockPanel::buildings,0);
    focus_action=kind>=0?produce0+kind:units;
   }break;
   case DockPanel::tactics:focus_action=box_select;break;
   case DockPanel::squads:focus_action=squad_assign0;break;
   case DockPanel::closed:focus_action=guest()?select_army:tab?buildings:units;break;
  }
 }

 std::array<int,2> pad_cursor()const{
  auto area=battlefield();
  return {area.x+area.w/2,area.y+area.h/2};
 }
 void update_pad_cursor(){
  if(!pad_active||screen!=Screen::battle||pad_hud)return;
  auto [x,y]=pad_cursor();
  pointer_world=field.unproject(x,y);
  if(selection.tracking){
   auto origin=field.project(pad_box_origin);
   selection.viewport=battlefield();
   selection.x0=std::lround(origin.x);selection.y0=std::lround(origin.y);
   selection.move(x,y);
  }
 }
 void update_pad_camera(float dt){
  if(!pad_active||screen!=Screen::battle||pad_hud||pressing)return;
  int x=pad.horizontal(),y=pad.vertical();
  if(!x&&!y){pad_scroll_x=pad_scroll_y=0;return;}
  float speed=210.f*viewport_scale*(x&&y?.707107f:1.f);
  pad_scroll_x=x?pad_scroll_x+x*speed*dt:0;
  pad_scroll_y=y?pad_scroll_y+y*speed*dt:0;
  int dx=int(pad_scroll_x),dy=int(pad_scroll_y);
  pad_scroll_x-=dx;pad_scroll_y-=dy;
  field.camx+=dx;field.camy+=dy;clamp_camera();
 }
 void pad_confirm_target(){
  auto [x,y]=pad_cursor();
  update_pad_cursor();
  if(selection.armed){
   if(selection.tracking)commit_box_selection();
   else if(selection.begin(x,y,battlefield(),minimap_visible()?minimap():Rect{},
                            selection_visible()?selection_button():Rect{},false,false))
    pad_box_origin=pointer_world;
   return;
  }
  battle_click(x,y);
  if(dock.open()){
   pad_hud=true;
   focus_battle_buttons();
  }
 }

 void on_controller(pxa::Context&,const pxa::input::ControllerState& state){
  using namespace pxa::input;
  if(!pad.update(state))return;
  if(!state.connected){
   bool redraw=pad_active;hide_pad();
   if(redraw)render();
   return;
  }
  if(!ready||!ctx->foreground()||pressing||!pad.pressed(controller_button_mask))return;
  pad_active=true;
  constexpr auto directions=controller_up|controller_down|controller_left|controller_right;
  if(pad.pressed(controller_b)){
   if(screen==Screen::battle&&pad_hud){dock.close();pad_hud=false;}
   else (void)on_back();
  }else if(pad.pressed(controller_start)&&(screen==Screen::battle||screen==Screen::pause)){
   bool battle=screen==Screen::battle;
   pad_hud=false;
   action(battle?pausing:resume);
   if(battle)focus_action=resume;
  }else if(screen==Screen::battle&&pad.pressed(controller_r)){
   if(pad_hud)dock.close();
   else{selection.cancel();focus_battle_buttons();}
   pad_hud=!pad_hud;pad_scroll_x=pad_scroll_y=0;
  }else if(pad_navigates()){
   if(button_screen==screen&&button_count){
    if(pad.pressed(directions))move_button_focus(pad.horizontal(),pad.vertical());
    if(pad.pressed(controller_a)){
     auto before=dock.panel;
     int before_tab=tab;
     action(buttons[button_index()].action);
     if(screen==Screen::battle&&pad_hud){
      if(placing>=0||tactical!=TacticalMode::none||selection.armed)pad_hud=false;
      else if(before!=dock.panel||before_tab!=tab)focus_battle_buttons();
     }
    }
   }
  }else if(pad.pressed(controller_y))action(select_army);
  else if(pad.pressed(controller_x))action(stop_army);
  else if(pad.pressed(controller_l))action(base);
  else if(pad.pressed(controller_a))pad_confirm_target();
  else if(pad.pressed(directions)){
   field.camx+=pad.horizontal()*7;field.camy+=pad.vertical()*7;
   clamp_camera();
  }
  if(screen!=Screen::battle)pad_hud=false;
  // Camera motion is drawn by the battle tick. Rendering here as well
  // would submit two complete battle views for a single direction press.
  if(screen!=Screen::battle||pad_hud||pad.pressed(controller_button_mask&~directions))render();
 }

 std::string_view pad_button_key(int a)const{
  if(!pad_active)return {};
  if(pad_navigates()&&focus_action==a)return "A";
  if(screen==Screen::pause&&a==resume)return "START";
  if(screen!=Screen::battle)return {};
  if(a==pausing)return "START";
  if(!pad_hud){
   if(a==select_army)return "Y";
   if(a==stop_army)return "X";
   if(a==base)return "L";
  }
  return {};
 }
 static void draw_pad_key(Raster& r,Rect area,std::string_view key){
  r.box(area,navy,cyan);
  r.label(area,key,cream,12);
 }
 void draw_pad_overlay(Raster& r){
  button_screen=screen;
  if(screen!=Screen::battle)pad_hud=false;
  if(!pad_active)return;
  r.clip={0,0,w,h};r.native_text=&native_text;
  if(pad_navigates()){
   if(!button_count)return;
   const auto& button=buttons[button_index()];
   focus_action=button.action;
   auto a=button.r;
   r.rect(a.x,a.y,a.w,1,cyan);r.rect(a.x,a.y+a.h-1,a.w,1,cyan);
   r.rect(a.x,a.y,1,a.h,cyan);r.rect(a.x+a.w-1,a.y,1,a.h,cyan);
   if(button.card){
    int height=r.text_height("A",12)+2,width=r.ink_width("A",12)+8;
    if(width+8<=a.w&&height+8<=a.h)draw_pad_key(r,{a.x+4,a.y+4,width,height},"A");
   }
   return;
  }
  auto [x,y]=pad_cursor();
  r.clip=battlefield();
  r.rect(x-10,y-1,7,3,navy);r.rect(x+4,y-1,7,3,navy);
  r.rect(x-1,y-10,3,7,navy);r.rect(x-1,y+4,3,7,navy);
  r.rect(x-9,y,5,1,cream);r.rect(x+5,y,5,1,cream);
  r.rect(x,y-9,1,5,cream);r.rect(x,y+5,1,5,cream);
  auto label=selection.armed?(selection.tracking?"A 完成框选":"A 选起点"):
             placing>=0?"A 确认  B 取消":"A 指令  R 菜单";
  int width=r.ink_width(label,12)+12,height=r.text_height(label,12)+6;
  Rect hint{x-width/2,y+13,width,height};
  r.box(hint,navy,edge);r.label(hint,label,cream,12);
  r.clip={0,0,w,h};
 }
