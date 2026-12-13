// SPDX-License-Identifier: MIT
// Shared layout also supplies pointer hit targets in main.cpp.
if(death_sequence(s))return;
running_ui=s.mode==Mode::Running;
const bool surface_hud=direct_hud&&running_ui&&!hd_running;
const bool surface_ui=surface_hud||(direct_hud&&display&&display->shape==2&&!native_menu);
drawing_ui=!surface_ui&&overlay&&display;
if(!drawing_ui&&!surface_ui)return;
const float ui=ui_scale(),cx=width*.5f;
const auto layout=this->layout();
auto card=[&](UiRect b,uint32_t fill=INK){
 panel(f,b.x,b.y,b.w,b.h,fill,0x9f885b);
 if(pressed==UiTarget::None||b.h>60*ui||layout.target(s.mode,b.cx(),b.cy(),s.rescues)!=pressed)return;
 const auto inner=b.inset(b.h*.23f,b.h*.14f);
 if(drawing_ui){
  const auto box=canvas_box(inner);
  overlay->rect(box.x,box.y,box.width,box.height,0xffcc672e);
 }
 rect(f,inner.cx()-inner.w*.3f,inner.y+inner.h-ui,inner.w*.6f,ui,GOLD);
};
auto button=[&](UiRect b,const char* label,bool primary=false){
 card(b,primary?0xdab66e:INK);
 const bool plain=primary&&(drawing_ui?!button_slices[1]:!(rich_art||prop_textures||(paged&&hud_skin_loaded)));
 const float inset=primary&&!plain?std::min(b.h*.72f,b.w*.27f):10*ui;
 if(primary&&drawing_ui&&!plain&&action_lettering){
  const float rx=float(display->width)/width,ry=float(display->height)/height;
  const float font_scale=std::clamp(display->font_scale_q16/65536.f,.75f,2.f);
  const float h=std::min(b.h-6*ui,19*ui*font_scale);
  auto cap=b.inset(inset,0);
  auto box=pxa::ui::surface_to_canvas_region({int(cap.x*rx),int((b.cy()-h*.5f)*ry),int(cap.w*rx),int(h*ry)},*display);
  overlay->image(box,*action_lettering,pxa::ui::ImageFit::contain);
  return;
 }
 text_box(f,label,b.inset(inset,3*ui),primary?20:14,plain?INK:(primary?GOLD:IVORY),1,primary);
};
auto has_icons=[&]{return drawing_ui?controls!=nullptr:rich_art||hud_icons_loaded;};
auto symbol_text=[&](UiRect b,UiIcon glyph,const char* label,float size,uint32_t color=IVORY,int align=0,float icon_size=14){
 const float side=std::min(icon_size*ui,b.h);
 icon(f,glyph,{b.x,b.cy()-side*.5f,side,side});
 const float lead=side+3*ui;
 text_box(f,label,{b.x+lead,b.y,b.w-lead,b.h},size,color,align);
};
auto menu_button=[&](UiRect b,UiIcon glyph,const char* label){
 if(!has_icons()){button(b,label);return;}
 card(b);
 const float font_scale=display?std::clamp(display->font_scale_q16/65536.f,.75f,2.f):1.f;
 const float size=compact_dialog(s.mode)?20:b.w<100*ui?12:14;
 const float span=std::min(b.w-10*ui,(18.f+label_advance(label)*font_scale*size/14)*ui);
 symbol_text({b.cx()-span*.5f,b.y+3*ui,span,b.h-6*ui},glyph,label,size,IVORY,1);
};
auto chevron=[&](UiRect box,UiIcon glyph){
 const auto plate=box.square().inset(3*ui,3*ui);
 card(plate);
 icon(f,glyph,plate.inset(plate.w*.21f,plate.h*.21f));
};
auto divider=[&](UiRect box,float top){
 const float span=box.w*.35f;
 rect(f,box.cx()-span-4*ui,top,span,ui,0x796438);
 rect(f,box.cx()+4*ui,top,span,ui,0x796438);
 rect(f,box.cx()-1.5f*ui,top-ui,3*ui,3*ui,GOLD);
};
auto veil=[&]{if(drawing_ui){auto b=pxa::ui::surface_to_canvas_region({0,0,int(display->width),int(display->height)},*display);overlay->rect(b.x,b.y,b.width,b.height,0x061d1870);}};
char num[96];
if(s.mode==Mode::Title){
 if(title_background&&drawing_ui){auto b=pxa::ui::surface_to_canvas_region({0,0,int(display->width),int(display->height)},*display);overlay->image(b,*title_background,pxa::ui::ImageFit::cover);}
 const auto logo=layout.title_logo;
 if(title_logo&&drawing_ui){
  const float rx=float(display->width)/width,ry=float(display->height)/height;
  auto b=pxa::ui::surface_to_canvas_region({int(logo.x*rx),int(logo.y*ry),int(logo.w*rx),int(logo.h*ry)},*display);overlay->image(b,*title_logo,pxa::ui::ImageFit::contain);
 }else if(layout.wide_title||!sanctum_loaded||title_background){
  text_box(f,"遗迹疾奔",{logo.x,logo.y,logo.w,logo.h*.66f},28,GOLD,1,true);
  text_box(f,"R E L I C   R U N",{logo.x,logo.y+logo.h*.66f,logo.w,logo.h*.25f},12,IVORY);
 }
 const auto record=layout.record;
 const UiRect totals={record.x,record.y,record.w*2,record.h};
 if(drawing_ui){
  const auto strip=canvas_box(totals);
  overlay->rect(strip.x,strip.y,strip.width,strip.height,0x031b19c0);
 }else rect(f,totals.x,totals.y,totals.w,totals.h,INK);
 for(float edge:{totals.y,totals.y+totals.h-ui})rect(f,totals.x+4*ui,edge,totals.w-8*ui,ui,0x937449);
 rect(f,totals.cx()-.5f*ui,totals.y+5*ui,ui,totals.h-10*ui,0xbfa368);
 const auto stat=[&](UiRect box,UiIcon glyph,unsigned value){
  snprintf(num,sizeof(num),"%u",value);
  const float span=std::min(box.w-8*ui,(22.f+std::max(16.f,label_advance(num)*16/14))*ui);
  symbol_text({box.cx()-span*.5f,box.y,span,box.h},glyph,num,16,GOLD,1,16);
 };
 stat(record,UiIcon::Trophy,save.best);
 stat(layout.wallet,UiIcon::Coin,save.coins);
 menu_button(layout.journal,UiIcon::Journal,"成就图鉴");
 menu_button(layout.wardrobe,UiIcon::Explorer,"选择角色");
 button(layout.start,"开始探险",true);
 menu_button(layout.help,UiIcon::Help,"操作指南");
 menu_button(layout.quality,UiIcon::Quality,quality?"流畅画质":"精美画质");
}else if(s.mode==Mode::Journal){
 veil();const UiRect page=layout.guide;card(page);
 unsigned total=0;for(unsigned i=0;i<medal_count;++i)total+=(medal_bits>>i)&1u;
 snprintf(num,sizeof(num),"成就图鉴  %u/%u",total,medal_count);
 text_box(f,num,layout.guide_heading,18,GOLD,1,true);
 divider(page,page.y+43*ui);
 for(unsigned row=0;row<3;++row){
  unsigned id=journal_page*3+row;bool done=medal_bits&(1u<<id);
  const float x=page.x+16*ui,y=page.y+(48+40*row)*ui,w=page.w-32*ui;
  if(done)icon(f,UiIcon::Trophy,{x,y+7*ui,18*ui,18*ui});
  else{char index[8];snprintf(index,sizeof(index),"%02u",id+1);text_box(f,index,{x,y+6*ui,18*ui,20*ui},12,0xbfa368);}
  text_box(f,medals[id].name,{x+23*ui,y,w-23*ui,20*ui},15,done?GOLD:IVORY,0);
  text_box(f,medals[id].goal,{x+23*ui,y+19*ui,w-23*ui,16*ui},12,done?JADE:0xc7c7b8,0);
 }
 for(unsigned page_id=0;page_id<medal_count/3;++page_id)
  rect(f,cx+(page_id*12.f-22)*ui,page.y+171*ui,8*ui,2*ui,journal_page==page_id?GOLD:0x436356);
 chevron(layout.journal_prev,UiIcon::Left);
 chevron(layout.journal_next,UiIcon::Right);
 menu_button(layout.journal_back,UiIcon::Back,"返回");
}else if(s.mode==Mode::Roster){
 const unsigned id=runner_skin;const auto& who=runners[id];
 const float name_y=height*.046f;
 const bool owned=save.unlocked&(1u<<id),available=owned||save.coins>=who.price;
 const auto back=layout.roster_back;
 chevron(layout.prev_runner.inset(6*ui,6*ui),UiIcon::Left);
 chevron(layout.next_runner.inset(6*ui,6*ui),UiIcon::Right);
 menu_button(back,UiIcon::Back,"返回");
 text_box(f,who.name,{cx-84*ui,name_y,168*ui,27*ui},24,GOLD,1,true);
 for(unsigned index=0;index<runner_count;++index)
  rect(f,cx+(index*13.f-17)*ui,name_y+29*ui,8*ui,2*ui,index==id?GOLD:0x668d7d);
 snprintf(num,sizeof(num),"%u",save.coins);
 const UiRect wallet={cx+43*ui,name_y+34*ui,55*ui,18*ui};
 symbol_text(wallet,UiIcon::Coin,num,14,GOLD,0,14);
 text_box(f,"拖动旋转",{cx-98*ui,wallet.y,55*ui,wallet.h},12,IVORY,1,true);
 if(!owned)snprintf(num,sizeof(num),"%s %u 金币",available?(confirm_unlock?"确认花费":"解锁"):"还差",available?who.price:who.price-save.coins);
 const bool selected=owned&&save.selected==id;
 const char* label=owned?(selected?"已选用":"选用角色"):num;
 if(selected)menu_button(layout.equip,UiIcon::Check,label);
 else if(!available)menu_button(layout.equip,UiIcon::Coin,label);
 else{
  card(layout.equip,0xdab66e);
  const bool plain=drawing_ui?!button_slices[1]:!(rich_art||prop_textures);
  text_box(f,label,layout.equip.inset(22*ui,3*ui),owned?17:14,plain?INK:GOLD,1,true);
 }
}else if(s.mode==Mode::Running){
 const bool round=display&&display->shape==2;
 const auto stats=layout.hud_stats,quest=layout.hud_quest;
 const auto quest_icon=s.quests%3==0?UiIcon::Coin:s.quests%3==1?UiIcon::Jump:UiIcon::Bend;
 hud_plate(f,stats,HudPlate::Stats);
 const auto counters=stats.inset(9*ui,0);
 snprintf(num,sizeof(num),round?"%u":"%06u",s.score);
 text_box(f,num,{counters.x,stats.y+2*ui,counters.w,22*ui},round?(s.score>=100000?15:20):24,GOLD,1);
 const float line_height=(round?14:12)*ui;
 snprintf(num,sizeof(num),"%um",unsigned(s.distance));
 symbol_text({counters.x,stats.y+24*ui,counters.w,line_height},UiIcon::Trail,num,14,IVORY,2,12);
 snprintf(num,sizeof(num),"%u",s.coins);
 symbol_text({counters.x,stats.y+37*ui,counters.w,line_height},UiIcon::Coin,num,14,IVORY,2,12);
 hud_meter(f,{counters.x,stats.y+51*ui,counters.w,4*ui},
           s.rush>0?s.rush/7:s.energy/60);

 const auto pause=layout.pause.inset(2*ui,2*ui);
 hud_plate(f,pause,HudPlate::Pause);
 icon(f,UiIcon::Pause,pause.inset(4*ui,4*ui));
 hud_plate(f,quest);
 const auto progress=quest_progress(s),goal=quest_goal(s);
 snprintf(num,sizeof(num),"%u/%u",progress,goal);
 symbol_text({quest.x+6*ui,quest.y+3*ui,quest.w-12*ui,17*ui},quest_icon,num,round?15:18,IVORY,2,12);
 hud_meter(f,{quest.x+6*ui,quest.y+20*ui,quest.w-12*ui,4*ui},float(progress)/goal);

 const bool threat=hud_threat(s);
 if(!round||s.rush>0||s.shield>0||s.magnet>0){
  const auto status=layout.hud_status;
  const char* region=theme==0?"丛林石桥":theme==1?"落日神庙":"幽蓝古墓";
  UiIcon badge=UiIcon::Temple;uint32_t color=IVORY;
  if(s.rush>0){
   snprintf(num,sizeof(num),"x4  %ds",int(std::ceil(s.rush)));
   region=num;badge=UiIcon::Rush;color=GOLD;
  }else if(s.shield>0||s.magnet>0){
   snprintf(num,sizeof(num),"%ds",int(std::ceil(s.shield>0?s.shield:s.magnet)));
   region=num;badge=s.shield>0?UiIcon::Shield:UiIcon::Magnet;color=JADE;
  }
  hud_plate(f,status,HudPlate::Status);
  if(s.rush<=0&&s.shield>0&&s.magnet>0){
   const auto timer=[&](float offset,UiIcon power,float seconds,uint32_t tint){
    snprintf(num,sizeof(num),"%d",int(std::ceil(seconds)));
    symbol_text({status.x+offset*ui,status.y+2*ui,31*ui,16*ui},power,num,14,tint,0,12);
   };
   timer(6,UiIcon::Shield,s.shield,JADE);
   timer(41,UiIcon::Magnet,s.magnet,GOLD);
  }else symbol_text(status.inset(9*ui,2*ui),badge,region,16,color,0,13);
 }

 const auto notice=layout.hud_notice;
 const float to_turn=s.next_turn-s.distance;
 const char* label=nullptr;UiIcon badge=UiIcon::Check;uint32_t color=JADE;
 if(threat){label=round?"快躲开":"变道或滑铲";badge=UiIcon::Panther;color=GOLD;}
 else if(hud_turn(s)){
  const bool queued=s.queued_turn==s.turn_direction;
  badge=s.turn_direction<0?UiIcon::Left:UiIcon::Right;
  if(queued)label="已准备";
  else{
   snprintf(num,sizeof(num),"%um",unsigned(std::ceil(std::max(0.f,to_turn))));
   label=num;color=GOLD;
  }
 }else if(s.medal_time>0&&s.medal>=0){label=medals[s.medal].name;badge=UiIcon::Trophy;color=GOLD;}
 else if(s.feedback_t>0){
  switch(s.feedback){
   case Feedback::SealSet:label="+300";badge=UiIcon::Shield;break;
   case Feedback::Seal:label="+50";badge=UiIcon::Temple;break;
   case Feedback::Jump:label="漂亮跳跃";badge=UiIcon::Jump;break;
   case Feedback::Slide:label="完美滑铲";badge=UiIcon::Slide;break;
   case Feedback::Dodge:label="惊险闪避";break;
   case Feedback::Turn:label=s.precise_turn?"完美转弯":"漂亮转弯";badge=UiIcon::Bend;break;
   case Feedback::Quest:label="+500";color=GOLD;break;
   case Feedback::Rescue:label="救援护盾";badge=UiIcon::Shield;break;
   case Feedback::Shield:label="护盾破碎";badge=UiIcon::Shield;color=GOLD;break;
   default:break;
  }
 }
 if(!label&&s.distance<20&&save.runs<=1){
  label=s.distance<8?"轻点跳跃":"跳取玉印";badge=UiIcon::Jump;color=GOLD;
 }
 if(!label){
  for(int slot=0;slot<seals_per_section;++slot){
   const float left=s.next_turn-section_length+seal_offset(slot)-s.distance;
   if(left<=0||left>14)continue;
   snprintf(num,sizeof(num),"玉印 %d/3",int(s.seals));
   label=num;badge=UiIcon::Jump;break;
  }
 }
 if(label){
  hud_plate(f,notice,threat?HudPlate::Warning:HudPlate::Notice);
  const float row=round?std::min(notice.w-8*ui,21*ui+label_advance(label)):
                        std::min(notice.w-16*ui,(23.f+label_advance(label))*ui);
  symbol_text({notice.cx()-row*.5f,notice.y+2*ui,row,notice.h-4*ui},badge,label,round?20:15,color,1,14);
 }
}else{
 veil();const UiRect frame=s.mode==Mode::Help?layout.guide:s.mode==Mode::Paused?layout.paused:layout.result;card(frame);
 if(s.mode==Mode::Help){
  heading(f,"操作指南",layout.guide_heading);
  divider(frame,frame.y+46*ui);
  const char* lines[]={"左右滑动或按方向键变道","轻点、上滑或按 A 跳跃","下滑或按 B 滑铲","弯口顺箭头滑动转向","点暂停图标或按 START","跳起集齐三枚玉印得护盾"};
  const char* touch_lines[]={"左右滑动变道","轻点或上滑跳跃","向下滑动滑铲","弯口顺箭头滑动","轻点暂停图标","集齐三枚玉印得盾"};
  constexpr UiIcon icons[]={UiIcon::Bend,UiIcon::Jump,UiIcon::Slide,UiIcon::Right,UiIcon::Pause,UiIcon::Shield};
  for(unsigned i=0;i<6;i++){
   const float span=std::min(frame.w-34*ui,176*ui);
   const UiRect row={frame.cx()-span*.5f,frame.y+(51+i*22)*ui,span,21*ui};
   symbol_text(row,icons[i],display&&display->shape==2?touch_lines[i]:lines[i],12,i<5?IVORY:JADE);
  }
  menu_button({cx-53*ui,frame.y+186*ui,106*ui,24*ui},UiIcon::Back,"轻触返回");
 }else if(s.mode==Mode::Paused){
  heading(f,"暂停旅程",layout.paused_heading);
  snprintf(num,sizeof(num),"%um",unsigned(s.distance));
  symbol_text({frame.cx()-66*ui,frame.y+47*ui,58*ui,16*ui},UiIcon::Trail,num,12);
  const unsigned kind=s.quests%3;
  const char* formats[]={"%u/%u","闪避 %u/%u","转弯 %u/%u"};
  const UiIcon goals[]={UiIcon::Coin,UiIcon::Jump,UiIcon::Bend};
  snprintf(num,sizeof(num),formats[compact_dialog(s.mode)?0:kind],quest_progress(s),quest_goal(s));
  symbol_text({frame.cx()+5*ui,frame.y+47*ui,83*ui,16*ui},goals[kind],num,12);
  button(layout.resume,"继续探险",true);
  menu_button(layout.sound,save.sound?UiIcon::Sound:UiIcon::Mute,save.sound?"音效已开":"音效已关");
  menu_button(layout.home,UiIcon::Home,"返回主菜单");
 }else{
  heading(f,s.record?"新纪录":"旅程结束",layout.result_heading);
  if(!s.rescues)icon(f,UiIcon::Home,layout.result_home.inset(4*ui,4*ui));
  divider(frame,frame.y+49*ui);
  snprintf(num,sizeof(num),"%06u",s.score);text_box(f,num,layout.score,28,GOLD,1,true);
  snprintf(num,sizeof(num),"%um",unsigned(s.distance));
  symbol_text({cx-68*ui,layout.stats.y,62*ui,layout.stats.h},UiIcon::Trail,num,14);
  snprintf(num,sizeof(num),"%u",s.coins);
  symbol_text({cx+6*ui,layout.stats.y,62*ui,layout.stats.h},UiIcon::Coin,num,14,GOLD);
  const float detail=compact_dialog(s.mode)?20:12;
  text_box(f,s.failure==Failure::Caught?"被守陵豹抓住":!strcmp(s.reason,"gap")?"坠入深渊":!strcmp(s.reason,"turn")?"错过弯口":s.failure==Failure::Trip?"失足绊倒":"碰到障碍",layout.reason,detail,IVORY);
  snprintf(num,sizeof(num),"连击 %u  挑战 %u",s.best_combo,s.quests);text_box(f,num,layout.achievements,detail,JADE);
  menu_button(layout.rescue,s.rescues?UiIcon::Back:UiIcon::Shield,s.rescues?"返回":compact_dialog(s.mode)?"救援":"救援继续");
  button(layout.retry,"重来",true);
 }
}
