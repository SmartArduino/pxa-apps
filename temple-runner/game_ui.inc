// SPDX-License-Identifier: MIT
// Shared layout also supplies pointer hit targets in main.cpp.
if(death_sequence(s))return;
const bool surface_hud=direct_hud&&s.mode==Mode::Running;
const bool surface_ui=surface_hud||(direct_hud&&display&&display->shape==2&&!native_menu);
drawing_ui=!surface_ui&&overlay&&display;
const bool roster_atlas=s.mode==Mode::Roster&&display&&display->shape==2&&rich_art;
if(!drawing_ui&&!surface_ui&&!roster_atlas)return;
const float ui=ui_scale(),cx=width*.5f;
const UiLayout layout(width,height,ui,safe_x,safe_y,display&&display->shape==2);
auto card=[&](UiRect b,uint32_t fill=INK){panel(f,b.x,b.y,b.w,b.h,fill,0x9f885b);};
auto button=[&](UiRect b,const char* label,bool primary=false){card(b,primary?0xdab66e:INK);text_box(f,label,b.inset(10*ui,3*ui),primary?18:14,primary&&(drawing_ui?!button_slices[1]:!(rich_art||prop_textures))?INK:(primary?GOLD:IVORY),1,primary);};
auto veil=[&]{if(drawing_ui){auto b=pxa::ui::surface_to_canvas_region({0,0,int(display->width),int(display->height)},*display);overlay->rect(b.x,b.y,b.width,b.height,0x061d1870);}};
char num[96];
if(s.mode==Mode::Title){
 if(title_background&&drawing_ui){auto b=pxa::ui::surface_to_canvas_region({0,0,int(display->width),int(display->height)},*display);overlay->image(b,*title_background,pxa::ui::ImageFit::cover);}
 if(title_logo&&drawing_ui){
  const float rx=float(display->width)/width,ry=float(display->height)/height;
  auto b=pxa::ui::surface_to_canvas_region({int((cx-132*ui)*rx),int(height*.09f*ry),int(264*ui*rx),int(88*ui*ry)},*display);overlay->image(b,*title_logo,pxa::ui::ImageFit::contain);
 }else if(!sanctum_loaded||title_background){text_box(f,"遗迹疾奔",{cx-132*ui,height*.08f,264*ui,54*ui},28,GOLD,1,true);text_box(f,"R E L I C   R U N",{cx-100*ui,height*.08f+49*ui,200*ui,22*ui},12,IVORY);}
 button(layout.journal,"成就图鉴");
 card(layout.record);
 const auto record=layout.record.inset(8*ui,4*ui);
 const float badge=std::min(record.h,17*ui);
 icon(f,UiIcon::Trophy,{record.x,record.cy()-badge*.5f,badge,badge});
 snprintf(num,sizeof(num),"%u",save.best);
 text_box(f,num,{record.x+badge+3*ui,record.y,record.w-badge-3*ui,record.h},14,GOLD,1,true);
 button(layout.wardrobe,"选人物");
 button(layout.start,"开始探险",true);button(layout.help,"操作指南");button(layout.quality,quality?"画质 流畅":"画质 精美");
}else if(s.mode==Mode::Journal){
 const UiRect page=layout.guide;card(page);
 unsigned total=0;for(unsigned i=0;i<medal_count;++i)total+=(medal_bits>>i)&1u;
 snprintf(num,sizeof(num),"成就图鉴  %u/%u",total,medal_count);
 text_box(f,num,layout.guide_heading,18,GOLD,1,true);
 for(unsigned row=0;row<3;++row){
  unsigned id=journal_page*3+row;bool done=medal_bits&(1u<<id);
  const float x=page.x+16*ui,y=page.y+(48+43*row)*ui,w=page.w-32*ui;
  if(done)icon(f,UiIcon::Trophy,{x,y+2*ui,17*ui,17*ui});
  else{rect(f,x+5*ui,y+7*ui,6*ui,6*ui,0x827759);}
  text_box(f,medals[id].name,{x+23*ui,y,w-23*ui,20*ui},15,done?GOLD:IVORY,0);
  text_box(f,medals[id].goal,{x+23*ui,y+21*ui,w-23*ui,16*ui},12,done?JADE:0xc7c7b8,0);
 }
 icon(f,UiIcon::Left,layout.journal_prev.inset(6*ui,3*ui));
 icon(f,UiIcon::Right,layout.journal_next.inset(6*ui,3*ui));button(layout.journal_back,"返回");
}else if(s.mode==Mode::Roster){
 const unsigned id=runner_skin;const auto& who=runners[id];
 const float name_y=height*.077f;
 const float wallet_y=name_y+31*ui;
 const bool owned=save.unlocked&(1u<<id),available=owned||save.coins>=who.price;
 const auto back=layout.roster_back;
 // Keep the carved controls with the gallery. The native layer retains the
 // full-resolution labels while the model moves underneath.
 const bool native_labels=drawing_ui;
 if(roster_atlas)drawing_ui=false;
 auto arrow=[&](UiRect b,UiIcon direction){
  auto plate=b.inset(6*ui,6*ui);
  card(plate);
  icon(f,direction,plate.inset(9*ui,9*ui));
 };
 arrow(layout.prev_runner,UiIcon::Left);arrow(layout.next_runner,UiIcon::Right);
 card(layout.equip,available?0xdab66e:INK);
 card(back.inset(2*ui,ui));
 icon(f,UiIcon::Back,{back.cx()-29*ui,back.cy()-10*ui,20*ui,20*ui});
 icon(f,UiIcon::Coin,{cx-54*ui,wallet_y+ui,12*ui,12*ui});
 drawing_ui=native_labels;
 if(!drawing_ui&&!surface_ui)return;
 text_box(f,who.name,{cx-84*ui,name_y,168*ui,27*ui},24,GOLD,1,true);
 snprintf(num,sizeof(num),"%u",save.coins);
 text_box(f,num,{cx-40*ui,wallet_y,34*ui,15*ui},12,IVORY,0);
 text_box(f,"拖动转身",{cx+2*ui,wallet_y,58*ui,15*ui},12,IVORY);
 if(!owned)snprintf(num,sizeof(num),"%s %u 金币",save.coins>=who.price?"解锁":"还差",save.coins>=who.price?who.price:who.price-save.coins);
 const auto label=owned?(save.selected==id?"已选用":"选用"):num;
 const bool pale_button=!roster_atlas&&drawing_ui&&!button_slices[1];
 text_box(f,label,layout.equip.inset(10*ui,3*ui),available?18:14,available?(pale_button?INK:GOLD):IVORY,1,available);
 text_box(f,"返回",{back.cx()-5*ui,back.y+3*ui,37*ui,back.h-6*ui},16,IVORY);
}else if(s.mode==Mode::Running&&display&&display->shape==2){
 const float x=layout.hud_left,y=layout.hud_top;
 // Both HUD pieces sit on the upper shoulders of the circular glass.
 // Small stepped ends repeat the carved stone profiles used on the bridge.
 auto inlay=[&](float left,float top,float w,float h,uint32_t body){
  if((rich_art||prop_textures)&&surface_hud){plaque(f,{left,top,w,h});return;}
  rect(f,left+2*ui,top,w-4*ui,h,0x573f30);
  rect(f,left,top+2*ui,w,h-4*ui,body);
  rect(f,left+3*ui,top,w-6*ui,ui,0xcaad72);
 };
 inlay(x,y,55*ui,17*ui,0x284638);
 snprintf(num,sizeof(num),"%u",s.score);
 text_box(f,num,{x+6*ui,y+2*ui,43*ui,12*ui},15,GOLD,0);
 // The coin count steps outwards along the arc. Its tiny square hole
 // matches the bronze pieces scattered on the course.
 const float coin_x=x-8*ui,coin_y=y+19*ui;
 inlay(coin_x,coin_y,47*ui,15*ui,0x46382a);
 icon(f,UiIcon::Coin,{coin_x+4*ui,coin_y+2*ui,11*ui,11*ui});
 snprintf(num,sizeof(num),"%u",s.coins);text_box(f,num,{coin_x+17*ui,coin_y+2*ui,25*ui,11*ui},12,GOLD,0);
 const float energy=s.rush>0?s.rush/7:s.energy/60;
 if(energy>0)rect(f,x+2*ui,y+16*ui,51*ui*energy,ui,s.rush>0?GOLD:JADE);
 UiRect stamp={layout.pause.cx()-11*ui,layout.pause.cy()-11*ui,22*ui,22*ui};
 inlay(stamp.x,stamp.y,stamp.w,stamp.h,0x224e44);
 icon(f,UiIcon::Pause,stamp.inset(4*ui,4*ui));
 const bool threat=s.hunt==Hunt::Approach||s.hunt==Hunt::Leap;
 const char* hint=nullptr;uint32_t accent=JADE;
 if(threat){hint="守陵豹！快躲开";accent=GOLD;}
 else if(s.next_turn-s.distance<30){
  hint=s.turn_direction<0?"左转":"右转";
  accent=s.queued_turn==s.turn_direction?JADE:GOLD;
 }else if(s.feedback_t>0&&s.feedback==Feedback::Turn&&s.precise_turn){hint="完美转弯";accent=GOLD;
 }else if(s.rush>0||s.shield>0||s.magnet>0){
  const char* power=s.rush>0?"觉醒":s.shield>0?"护盾":"磁铁";
  snprintf(num,sizeof(num),"%s %d",power,int(std::ceil(s.rush>0?s.rush:s.shield>0?s.shield:s.magnet)));
  hint=num;
 }else if(s.medal_time>0&&s.medal>=0){hint=medals[s.medal].name;accent=GOLD;
 }else if(s.feedback_t>0&&(s.feedback==Feedback::Quest||s.feedback==Feedback::SealSet)){
  hint=s.feedback==Feedback::Quest?"挑战达成":"集齐玉印";
 }else if(s.distance<20&&save.runs<=1)hint="上跳跃 下滑铲";
 if(hint){
  UiRect b={cx-39*ui,height*.866f,78*ui,16*ui};
  inlay(b.x,b.y,b.w,b.h,0x263b33);
  if(!threat&&s.next_turn-s.distance<30){
   icon(f,s.turn_direction<0?UiIcon::Left:UiIcon::Right,{b.cx()-22*ui,b.y+2*ui,12*ui,12*ui});
   text_box(f,hint,{b.cx()-7*ui,b.y+2*ui,32*ui,b.h-4*ui},12,accent);
  }else text_box(f,hint,b.inset(5*ui,2*ui),12,accent);
 }
}else if(s.mode==Mode::Running){
 const bool portrait=height>width;
 const float hx=portrait?width-layout.hud_left-106*ui:layout.hud_left,hy=layout.hud_top;
 auto hud_card=[&](UiRect b){
  if((rich_art||prop_textures)&&surface_hud){
   plaque(f,b);return;
  }
  if(!surface_hud){card(b);return;}
  rect(f,b.x,b.y,b.w,b.h,0x17392f);rect(f,b.x,b.y+b.h-ui,b.w,ui,0xaa9361);
 };
 hud_card({hx,hy,106*ui,44*ui});
 snprintf(num,sizeof(num),"%06u",s.score);text_box(f,num,{hx+10*ui,hy+3*ui,86*ui,23*ui},18,portrait||s.combo_t>0?GOLD:IVORY,0,true);
 snprintf(num,sizeof(num),"%um",unsigned(s.distance));text_box(f,num,{hx+10*ui,hy+27*ui,44*ui,14*ui},12,GOLD,0);
 // A small coin token makes this metadata row readable without a long label.
 icon(f,UiIcon::Coin,{hx+54*ui,hy+27*ui,12*ui,12*ui});
 snprintf(num,sizeof(num),"%u",s.coins);text_box(f,num,{hx+67*ui,hy+27*ui,29*ui,14*ui},12,GOLD,2);
 hud_card(layout.pause);icon(f,UiIcon::Pause,layout.pause.inset(7*ui,7*ui));
 rect(f,hx+10*ui,hy+44*ui,86*ui,2*ui,0x304c40);rect(f,hx+10*ui,hy+44*ui,86*ui*(s.rush>0?s.rush/7:s.energy/60),2*ui,s.rush>0?GOLD:JADE);
 const UiRect status=portrait?UiRect{layout.hud_left,hy+ui,hx-layout.hud_left-4*ui,19*ui}:UiRect{hx+115*ui,hy+ui,layout.pause.x-hx-122*ui,19*ui};
 const char* region=theme==0?"丛林石桥":theme==1?"落日神庙":"幽蓝古墓";uint32_t col=IVORY;
 if(s.rush>0){snprintf(num,sizeof(num),"觉醒 x4 %ds",int(s.rush)+1);region=num;col=GOLD;}
 else if(s.shield>0||s.magnet>0){snprintf(num,sizeof(num),"%s %ds",s.shield>0?"护盾":"磁铁",int(s.shield>0?s.shield:s.magnet));region=num;col=JADE;}
 const bool compact=status.w<40*ui;char seal_notice[48];const char* notice=nullptr;uint32_t notice_color=GOLD;
 auto notice_box=[&](const char* msg,UiRect b,uint32_t color){
  const float w=std::min(b.w,106*ui);b.x=b.cx()-w*.5f;b.w=w;
  rect(f,b.x,b.y,b.w,b.h,0x19382f);text_box(f,msg,b.inset(4*ui,2*ui),12,color);
 };
 if(!compact&&(!portrait||s.rush>0||s.shield>0||s.magnet>0))notice_box(region,status,col);
 UiRect message={status.x,hy+23*ui,status.w,19*ui};
 if(s.hunt==Hunt::Approach||s.hunt==Hunt::Leap){notice="守陵豹扑来　变道或滑铲";notice_color=GOLD;}
 else if(s.next_turn-s.distance<30){bool armed=s.queued_turn==s.turn_direction;notice=armed?(s.turn_direction==1?"右转 已准备":"左转 已准备"):(s.turn_direction==1?"向右转":"向左转");notice_color=armed?JADE:GOLD;}
 else if(s.medal_time>0&&s.medal>=0){notice=medals[s.medal].name;}
 else if(s.feedback_t>0&&s.feedback!=Feedback::Rush){
  notice=s.feedback==Feedback::SealSet?"集齐玉印 +300 护盾":s.feedback==Feedback::Seal?"玉印 +50":s.feedback==Feedback::Jump?"漂亮跳跃":s.feedback==Feedback::Slide?"完美滑铲":s.feedback==Feedback::Dodge?"惊险闪避":s.feedback==Feedback::Turn?(s.precise_turn?"完美转弯":"漂亮转弯"):s.feedback==Feedback::Quest?"挑战达成 +500":s.feedback==Feedback::Rescue?"救援护盾":s.feedback==Feedback::Shield?"护盾破碎":"";
 }
 if(!notice){
  for(int slot=0;slot<seals_per_section;++slot){
   const float left=s.next_turn-section_length+seal_offset(slot)-s.distance;
   if(left<=0||left>14)continue;
   snprintf(seal_notice,sizeof(seal_notice),"跳起取玉印  %d/3",int(s.seals));
   notice=seal_notice;notice_color=JADE;break;
  }
 }
 if(!compact&&notice)notice_box(notice,message,notice_color);
 if(s.distance<28&&save.runs<=1)snprintf(num,sizeof(num),"左右变道   上跳跃   下滑铲");
 else snprintf(num,sizeof(num),"%s  %u/%u",s.quests%3==0?"收集金币":s.quests%3==1?"躲避障碍":"通过转弯",quest_progress(s),quest_goal(s));
 if(portrait&&s.distance>=28&&!(compact&&notice))return;
 const UiRect quest=portrait?UiRect{layout.hud_left,height-29*ui-safe_y,width-64*ui-layout.hud_left,17*ui}:UiRect{cx-112*ui,hy+50*ui,224*ui,18*ui};
 if(surface_hud)rect(f,quest.x,quest.y,quest.w,quest.h,0x234337);
 else if(drawing_ui){const float rx=float(display->width)/width,ry=float(display->height)/height;auto b=pxa::ui::surface_to_canvas_region({int(quest.x*rx),int(quest.y*ry),int(quest.w*rx),int(quest.h*ry)},*display);overlay->rect(b.x,b.y,b.width,b.height,0x092a238e);}
 text_box(f,compact&&notice?notice:num,quest.inset(3*ui,ui),12,compact&&notice?notice_color:IVORY);
}else{
 veil();const UiRect frame=s.mode==Mode::Help?layout.guide:s.mode==Mode::Paused?layout.paused:layout.result;card(frame);
 if(s.mode==Mode::Help){
  heading(f,"操作指南",layout.guide_heading);rule(f,{frame.x+30*ui,frame.y+48*ui,frame.w-60*ui,ui},0xa18e61);
  const char* lines[]={"左右滑动 / 方向键：变道","向上滑动 / A：跳跃","向下滑动 / B：滑铲","弯口：按提示向左或右","START 暂停 / 失败 B 救援","跳起集齐三枚玉印得护盾"};
  const char* touch_lines[]={"左右滑动变道","向上滑动跳跃","向下滑动滑铲","弯口顺箭头滑动","轻点右上角暂停","集齐三枚玉印得盾"};
  for(unsigned i=0;i<6;i++)text_box(f,display&&display->shape==2?touch_lines[i]:lines[i],{frame.x+8*ui,frame.y+(55+i*22)*ui,frame.w-16*ui,21*ui},12,i<4?IVORY:JADE);
  text_box(f,"轻触返回",{frame.x+22*ui,frame.y+190*ui,frame.w-44*ui,20*ui},12,GOLD);
 }else if(s.mode==Mode::Paused){
  heading(f,"暂停旅程",layout.paused_heading);if(!display||display->shape!=2)rule(f,{frame.x+30*ui,frame.y+51*ui,frame.w-60*ui,ui},0xa18e61);
  if(display&&display->shape==2){
   snprintf(num,sizeof(num),"%um   %s %u/%u",unsigned(s.distance),s.quests%3==0?"收集金币":s.quests%3==1?"躲避障碍":"通过转弯",quest_progress(s),quest_goal(s));
   text_box(f,num,{frame.x+15*ui,frame.y+47*ui,frame.w-30*ui,16*ui},12,IVORY);
  }
  button(layout.resume,"继续探险",true);button(layout.sound,save.sound?"音效 开":"音效 关");button(layout.home,"返回主菜单");
 }else{
  heading(f,s.record?"新纪录":"旅程结束",layout.result_heading);rule(f,{frame.x+34*ui,frame.y+48*ui,frame.w-68*ui,ui},0xa18e61);
  snprintf(num,sizeof(num),"%06u",s.score);text_box(f,num,layout.score,28,GOLD,1,true);
  snprintf(num,sizeof(num),"距离 %um    金币 %u",unsigned(s.distance),s.coins);text_box(f,num,layout.stats,14,IVORY);
  text_box(f,s.failure==Failure::Caught?"被守陵豹抓住":!strcmp(s.reason,"gap")?"坠入深渊":!strcmp(s.reason,"turn")?"错过弯口":s.failure==Failure::Trip?"失足绊倒":"碰到障碍",layout.reason,12,0xd6bba0);
  snprintf(num,sizeof(num),"连击 %u  挑战 %u",s.best_combo,s.quests);text_box(f,num,layout.achievements,12,JADE);
  button(layout.rescue,s.rescues?"返回":"救援继续");button(layout.retry,"重来",true);
 }
}
