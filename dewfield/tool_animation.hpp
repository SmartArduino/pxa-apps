// SPDX-License-Identifier: MIT
#pragma once
// Included inside art. All rotations and mirror pixels are compiled offline.
namespace tool_anim {
inline int duration(int tool,int grade=0) {
  constexpr int ms[]={560,420,640,360,560,540,680,380};
  return ms[tool%8]-((tool==4||tool==5)?std::clamp(grade,0,2)*45:0);
}
inline constexpr int Impact=144;
inline int surface_offset(int tool){return tool==4?14:tool==5?8:tool==7?10:tool==0?6:0;}
inline int impact_remaining(int tool,int grade=0) {return duration(tool,grade)*(256-Impact)/256;}
inline const sprites::HeldFrame &held_frame(int tool,int grade,int angle,bool mirror=false) {
  const sprites::HeldFrame *p=nullptr;
  if(tool==7)return (mirror?sprites::sword_mirrors:sprites::sword_frames)[angle&15];
  if(tool==4) {
    const sprites::HeldFrame *normal[]={sprites::held_axe0_frames,sprites::held_axe1_frames,sprites::held_axe2_frames};
    const sprites::HeldFrame *flipped[]={sprites::held_axe0_mirrors,sprites::held_axe1_mirrors,sprites::held_axe2_mirrors};
    p=(mirror?flipped:normal)[std::clamp(grade,0,2)];
  } else if(tool==5) {
    const sprites::HeldFrame *normal[]={sprites::held_pick0_frames,sprites::held_pick1_frames,sprites::held_pick2_frames};
    const sprites::HeldFrame *flipped[]={sprites::held_pick0_mirrors,sprites::held_pick1_mirrors,sprites::held_pick2_mirrors};
    p=(mirror?flipped:normal)[std::clamp(grade,0,2)];
  } else if(tool==2)p=mirror?sprites::held_can0_mirrors:sprites::held_can0_frames;
  else if(tool==6)p=mirror?sprites::held_rod0_mirrors:sprites::held_rod0_frames;
  else p=mirror?sprites::held_hoe0_mirrors:sprites::held_hoe0_frames;
  return p[angle&15];
}
inline const sprites::Sprite &frame(int tool,int grade,int angle,bool mirror=false) {return *held_frame(tool,grade,angle,mirror).sprite;}
struct Target {int x=0,y=0;bool valid=false;};
struct Motion {int x,y,angle,lean_x,lean_y,progress;bool two_hands,mirrored;};
inline int mix(int a,int b,int t){return a+(b-a)*std::clamp(t,0,256)/256;}
inline int turn(int start,int end,int fraction) {
  int delta = ((end - start + 24) & 15) - 8;
  int offset = (std::abs(delta) * std::clamp(fraction,0,256) + 128) / 256;
  return (start + (delta < 0 ? -offset : offset)) & 15;
}
inline int ease(int phase, int start, int end) {
  int fraction = std::clamp((phase - start) * 256 / (end - start), 0, 256);
  return (fraction * fraction * (768 - 2 * fraction) + 32768) >> 16;
}
inline int arc_height(int fraction, int height) {
  return (fraction * (256 - fraction) * height + 8192) >> 14;
}
inline Motion motion(int dir,int tool,int remaining,int grade=0,int target_x=0,int target_y=0,bool targeted=false) {
  int dx=(dir==1)-(dir==3),dy=(dir==2)-(dir==0),side=dir==3?-1:1;
  int total=duration(tool,grade),p=remaining?std::clamp((total-remaining)*256/total,0,255):0;
  constexpr int idle[]={15,2,6,14};
  constexpr int axe_idle[]={13,15,5,1};
  constexpr int can_idle[]={15,2,7,14};
  constexpr int sword_idle[]={15,2,6,14};
  int resting=tool==4?axe_idle[dir&3]:tool==2?can_idle[dir&3]:tool==7?sword_idle[dir&3]:idle[dir&3];
  Motion m{dir==0?-5:side*5,dir==2?-12:-14,resting,0,0,p,false,dir==3};
  if (tool == 2) {
    m.x = side * (dx?8:7);
    m.y = -13;
  }
  if(tool==5 && dx) { m.x=side*8;m.y=-10; }
  if(!remaining)return m;
  if(tool==7) {
    int strike=dir*4,arc=dir==3?-3:3;
    const auto &head=held_frame(tool,grade,strike,m.mirrored);
    int hx=(targeted?target_x:dx*16)-head.tip_x,hy=(targeted?target_y:dy*16-10)-head.tip_y;
    if(p<100){int t=p*256/100;m.y=mix(m.y,-22,t);m.angle=turn(resting,strike-arc,t);}
    else if(p<Impact){int t=(p-100)*256/(Impact-100);m.x=mix(m.x,hx,t);m.y=mix(-22,hy,t);m.angle=turn(strike-arc,strike,t);}
    else if(p<190){int t=(p-Impact)*256/(190-Impact);m.x=hx;m.y=hy;m.angle=turn(strike,strike+arc,t);}
    else {int t=(p-190)*256/66;m.x=mix(hx,m.x,t);m.y=mix(hy,m.y,t);m.angle=turn(strike+arc,resting,t);}
  } else if(tool==0||tool==4||tool==5) {
    constexpr int axe_strike[]={12,0,4,0};
    m.two_hands=true;
    // The working point of a curved pick leads the shaft by one step.
    int strike=tool==4?axe_strike[dir&3]:(dir*4-(tool==5?side:0))&15;
    const auto &head=held_frame(tool,grade,strike,m.mirrored);
    int tx=targeted?target_x:dx*16,ty=targeted?target_y:dy*16-surface_offset(tool);
    int hitx=tx-head.tip_x,hity=ty-head.tip_y;
    int peak = tool == 4 ? 74 : tool == 5 ? 88 : 80;
    int lift = tool == 4 ? -23 : tool == 5 ? -24 : -21;
    int back = dir == 0 ? -7 : dir == 2 ? 8 : side * (tool == 4 ? -5 : -3);
    int raised = tool == 4 ? strike + (dir == 0 ? 2 : -2 * side)
                           : dir == 0 ? 14 : dir == 2 ? 2 : -side;
    int approach = tool == 4 ? 6 : 7;
    if (p < peak) {
      int amount = ease(p, 0, peak);
      m.x = mix(m.x, back, amount);
      m.y = mix(m.y, lift, amount);
      m.angle = turn(resting, raised, amount);
      m.lean_x = -dx * (amount > 112);
      m.lean_y = -(amount > 180);
    } else if (p < 124) {
      int amount = (p - peak) * 256 / (124 - peak);
      amount = amount * amount / 256;
      m.x = mix(back, hitx - dx * approach, amount);
      m.y = mix(lift, hity - dy * approach, amount);
      m.angle = turn(raised, strike, amount);
      m.lean_x = -dx * (amount < 94);
      m.lean_y = -(amount < 90);
    } else if (p < Impact) {
      int distance = (approach * (Impact - p) + 19) / 20;
      m.x = hitx - dx * distance;
      m.y = hity - dy * distance;
      m.angle = strike;
      m.lean_x = dx * (p > 128);
      m.lean_y = p > 136;
    } else {
      int recovery = ease(p, tool == 0 ? 202 : 176, 252);
      int recoil = tool == 0 ? mix(0, 5, ease(p, 156, 200))
                             : arc_height(ease(p, 150, 201), tool == 5 ? 4 : 2);
      m.x = mix(hitx - dx * recoil, m.x, recovery);
      m.y = mix(hity - dy * recoil, m.y, recovery) - arc_height(recovery, 2);
      m.angle = turn(strike, resting, recovery);
      m.lean_x = dx * (p < 182);
      m.lean_y = (p < 213) + (p < 163);
    }
  } else if (tool == 2) {
    int tilt = ease(p, 8, 90) - ease(p, 222, 255);
    m.angle = turn(resting, dir * 4, tilt);
    // Leave room for the stream, including midway through a step.
    int reach=targeted?dx*target_x:16;
    int hand=dx?side*std::clamp(reach-11,3,8):dir==0?12:2;
    m.x = mix(m.x,hand,tilt);
    m.y = mix(m.y,dir==2?-13:-16,tilt)-arc_height(tilt,2);
    m.lean_x = dx * (tilt > 168);
    m.lean_y = tilt > 200;
  } else if (tool == 6) {
    int cast = dir * 4;
    int cocked = dir == 0 ? 14 : dir == 2 ? 2 : -side * 2;
    int settle = dir == 0 ? 0 : dir == 2 ? 7 : cast - side * 2;
    int load = ease(p, 0, 84), flick = ease(p, 84, Impact), relax = ease(p, Impact, 211);
    m.x = mix(mix(m.x, -dx * 3, load), dx * 7 + side * 3, flick);
    m.y = mix(mix(m.y, -21, load), -17 + dy * 2, flick) + mix(0, 2, relax);
    m.angle = turn(turn(turn(resting, cocked, load), cast, flick), settle, relax);
    m.two_hands = true;
    m.lean_x = dx * ((p > 116 && p < 172) - (p > 56 && p < 102));
  } else {
    bool gathering = tool == 3;
    int reach = gathering ? ease(p, 0, 116) - ease(p, 126, 211)
                          : ease(p, 32, 102) - ease(p, 146, 244);
    int reach_x = targeted ? target_x : dx * 16;
    int reach_y = targeted ? target_y : dy * 16;
    if (!dx && std::abs(reach_x) < 6) reach_x = dir == 0 ? -8 : 6;
    int extension=gathering?10:12;
    m.x = mix(m.x, std::clamp(reach_x, -extension, extension), reach);
    m.y = mix(m.y, gathering ? std::clamp(reach_y - 4, -20, -5) : -16 + dy * 4, reach);
    if (gathering) m.y -= arc_height(ease(p, 148, 252), 2);
    m.lean_x = dx * (gathering?mix(0,3,reach):int(reach>96));
    m.lean_y = gathering ? mix(0, 3, reach) : int(reach > 160);
  }
  return m;
}
inline void arm(Raster &canvas, int shoulder_x, int shoulder_y, int hand_x, int hand_y, uint16_t sleeve) {
  int elbow_x = (shoulder_x + hand_x) / 2;
  int elbow_y = (shoulder_y + hand_y) / 2 + (hand_y >= shoulder_y ? 2 : 1);
  auto segment = [&](int start_x, int start_y, int end_x, int end_y, uint16_t color) {
    bool horizontal = std::abs(end_x - start_x) > std::abs(end_y - start_y);
    int step_x = horizontal ? 0 : 1, step_y = horizontal ? 1 : 0;
    canvas.line(start_x - step_x, start_y - step_y, end_x - step_x, end_y - step_y, Ink);
    canvas.line(start_x + step_x, start_y + step_y, end_x + step_x, end_y + step_y, Ink);
    canvas.line(start_x, start_y, end_x, end_y, color);
  };
  segment(shoulder_x, shoulder_y, elbow_x, elbow_y, sleeve);
  segment(elbow_x, elbow_y, hand_x, hand_y, rgb(238, 175, 113));
  canvas.rect(shoulder_x - 1, shoulder_y - 1, 3, 3, sleeve);
  canvas.rect(shoulder_x-1,shoulder_y-1,2,1,blend(sleeve,Cream,4));
  canvas.rect(elbow_x-1,elbow_y-1,2,2,blend(sleeve,Ink,2));
  canvas.rect(elbow_x-1,elbow_y-1,2,1,sleeve);
  canvas.rect(hand_x - 1, hand_y - 1, 3, 3, Ink);
  canvas.rect(hand_x - 1, hand_y - 1, 2, 2, rgb(251, 201, 139));
}
inline void body(Raster&r,int x,int y,int dir,int walk,const Motion&m,const gait::Pose &p) {
  const auto&s=gait::rig(dir);
  if(!m.two_hands)gait::arm(r,s,p,dir,(dir&1)?1:0,x-12+m.lean_x,y-30+m.lean_y-p.bob);
  // The waistband follows the torso through wind-up and crouch. Keep
  // moving legs on their gait clock, and the boot anchor fixed in both.
  auto hips=p;
  hips.bob=walk?std::min(p.bob,m.lean_y):m.lean_y;
  if(!s.side||walk)gait::leg(r,s,hips,dir,1,x-12,y-30);
  gait::leg(r,s,hips,dir,0,x-12,y-30,walk?0:std::clamp(m.lean_x,-2,2));
  gait::body(r,s,x-12+m.lean_x,y-30+m.lean_y,dir,p.blink);
}
inline void cast_line(Raster &canvas, int tip_x, int tip_y, int end_x, int end_y, int phase) {
  int flight = ease(phase, 117, 199);
  int float_x = mix(tip_x, end_x, flight);
  int float_y = mix(tip_y, end_y, flight) - arc_height(flight, 9);
  int middle_x = (tip_x + float_x) / 2;
  int middle_y = (tip_y + float_y) / 2 + (flight > 128 ? 2 : 0);
  canvas.line(tip_x, tip_y, middle_x, middle_y, farm_palette::Soft);
  canvas.line(middle_x, middle_y, float_x, float_y, farm_palette::Soft);
  if (phase >= 199 && phase < 238) {
    int radius = 2 + (phase - 199) / 8;
    canvas.rect(float_x - radius, float_y + 2, 2, 1, Cream);
    canvas.rect(float_x + radius - 1, float_y + 2, 2, 1, Cream);
  }
  canvas.rect(float_x - 1, float_y - 2, 3, 4, Ink);
  canvas.rect(float_x - 1, float_y - 1, 3, 1, rgb(231, 71, 42));
  canvas.rect(float_x - 1, float_y, 3, 1, Cream);
}
constexpr int Fall=48, FirstDrop=Impact-Fall, LastDrop=FirstDrop+76;
// Constant lateral velocity, accelerating descent. Round offsets symmetrically
// so the same arc works for both hands and for clipped, scrolling viewports.
inline int drop_offset(int distance,int age,int gravity=0) {
  int n=age*(distance*Fall-gravity*(Fall-age));
  return (n+(n<0?-1:1)*(Fall*Fall/2))/(Fall*Fall);
}
inline void sprinkle(Raster &r,int x,int y,int tx,int ty,int phase) {
  constexpr auto water=rgb(88,180,215),glint=rgb(204,249,243);
  int elapsed=phase-Impact;
  // The can holds its pouring pose until the last drop lands. Short, offset
  // side jets fan out from the same nozzle, never from the moving hand.
  for(int jet:{0,-1,1}) {
    int start=FirstDrop+(jet==0?0:jet<0?5:10);
    if(phase<start)continue;
    int interval=jet?16:8;
    int dx=tx-x+jet*std::min(3,std::abs(tx-x)/2+1);
    int dy=ty-y+(jet!=0);
    int gravity=std::clamp(dy,0,11);
    for(int age=(phase-start)%interval;age<=Fall && age<=phase-start;age+=interval) {
      if(phase-age>LastDrop)continue;
      int tail=std::max(0,age-(jet?3:6));
      int xx=x+drop_offset(dx,age),yy=y+drop_offset(dy,age,gravity);
      r.line(x+drop_offset(dx,tail),y+drop_offset(dy,tail,gravity),xx,yy,water);
      if(jet || ((phase-age)/8)%2)r.rect(xx,yy,1,1,glint);
    }
  }
  if(elapsed<0)return;
  fx::ring(r,tx,ty,(elapsed%45)/9,water);
  for(int side:{-1,1}) {
    int t=elapsed-(side>0?7:0);
    if(t<0 || t>=92)continue;
    int u=t%31*256/31;
    r.rect(tx+side*(1+u/48),ty-arc_height(u,side<0?3:2),1,1,glint);
  }
}
inline void scatter(Raster &canvas, int tool, int column, int row, int elapsed) {
  bool mineral = tool == 5;
  uint16_t shade = mineral ? rgb(98, 97, 103) : tool == 3 ? Green : tool == 4 ? Earth : rgb(112, 68, 39);
  uint16_t light = mineral ? rgb(192, 204, 210) : tool == 3 ? rgb(202, 221, 85) : tool == 4 ? rgb(252, 205, 124) : Gold;
  if(mineral) {
    if(elapsed<25)fx::glow(canvas,column,row,9,rgb(254,190,72),18-elapsed/2);
    fx::sparkle(canvas,column,row,elapsed/7,Cream);
    for(int side:{-1,1}) {
      int t=elapsed+side*4;
      if(t>=0 && t<40)
        canvas.line(column+side*(t/3+1),row-2-t/4,column+side*(t/3+3),row-4-t/4,Gold);
    }
  }
  for (int index = 0; index < 6; ++index) {
    int age = elapsed - index * 3;
    int lifetime = 52 + index * 5;
    if (age < 0 || age >= lifetime) continue;
    int fraction = age * 256 / lifetime;
    int side = (index & 1) ? 1 : -1;
    int left = column + side * mix(1, 7 + (index % 3) * 3, fraction);
    int top = row - arc_height(fraction, 4 + (index % 3) * 3) + fraction / 96;
    if((tool==3 || tool==4) && index%3==1) {
      fx::leaf(canvas,left,top,age/8,Green,rgb(200,216,84));
      continue;
    }
    bool thin = mineral || fraction > 192;
    if(tool==0 && !thin)canvas.rect(left-1,top,3,2,rgb(109,65,42));
    if(tool==4 && !thin)canvas.rect(left+side,top-1,2,1,rgb(128,66,36));
    canvas.rect(left, top, thin ? 1 : 2, 1, shade);
    canvas.rect(left + (thin ? 0 : side), top - 1, tool == 4 ? 2 : 1, 1, light);
    if (mineral && age < 22 && index % 3 == 0) {
      canvas.rect(left - 1, top - 1, 3, 1, Cream);
      canvas.rect(left, top - 2, 1, 3, Gold);
    }
  }
}
// Short-lived crescent in the target's local axes. The leading edge travels
// with the sweep, followed by a thinner, cooler rim and a contact glint.
inline void crescent(Raster& r,int x,int y,int dx,int dy,int age) {
  int lead=std::min(11,-11+age/2),tail=std::max(-11,-25+age/2);
  for(int t=tail;t<=lead;++t) {
    int k=3-t*t/17;
    int xx=x+dx*k-dy*t, yy=y+dy*k+dx*t;
    r.rect(xx,yy,1,1,t<tail+3?rgb(117,193,213):Cream);
    if(t>tail+3 && t<lead-1)r.rect(xx-dx,yy-dy,1,1,rgb(149,226,236));
    if(t>tail+7 && t<lead-2)r.rect(xx-3*dx,yy-3*dy,1,1,rgb(96,161,207));
  }
  if(age>=20)fx::sparkle(r,x,y,(age-20)/8,Gold);
}
// Re-sample the actual held tip at three earlier instants. This keeps
// the glint on angled tools and shortens the trail as the swing slows.
inline void streak(Raster& r,int x,int y,int dir,int tool,int grade,Target target,
                   const Motion& m,const sprites::HeldFrame& pose) {
  int px=x+m.x+pose.tip_x,py=y+m.y+pose.tip_y;
  for(int i=1;i<=3;++i) {
    int phase=m.progress-i*7;
    if(phase<96)break;
    auto previous=motion(dir,tool,duration(tool,grade)*(256-phase)/256,grade,
                         target.x-x,target.y-y,target.valid);
    const auto& tip=held_frame(tool,grade,previous.angle,previous.mirrored);
    int xx=x+previous.x+tip.tip_x,yy=y+previous.y+tip.tip_y;
    auto color=i==1?Cream:i==2?rgb(246,205,113):rgb(224,155,71);
    r.line(px,py,xx,yy,color);
    if(i==1)r.line(px+1,py+1,xx+1,yy+1,Gold);
    px=xx;py=yy;
  }
}
inline void use(Raster&r,int x,int y,int dir,int walk,int tool,int remaining,int grade,bool fishing=false,Target target={},uint32_t tick=0) {
  // A tap on the tile beneath the farmer needs a short downward pour.
  bool underfoot=tool==2 && remaining && target.valid && target.x/16==x/16 && target.y/16==y/16;
  if(underfoot)dir=2;
  Motion m=motion(dir,tool,remaining,grade,target.x-x,target.y-y,target.valid);
  auto stance=gait::sample(walk,dir,tick);
  if (remaining || fishing) {
    stance.bob=0;
    stance.blink=false;
  } else {
    m.y+=stance.bob;
    m.lean_y=stance.bob;
    if (walk && (dir&1)) m.x+=(dir==1?1:-1)*stance.arms[0].swing/2;
  }
  if (fishing && tool == 6 && !remaining)
    m = motion(dir, tool, 1, grade);
  const auto &s=gait::rig(dir);const auto &pose=held_frame(tool,grade,m.angle,m.mirrored);
  bool behind=dir==0||(dir==2&&remaining&&m.progress<100&&m.two_hands);
  int shoulder_offset=(tool==3||tool==2)?1:3;
  int near_shoulder=dir==1?-shoulder_offset:dir==3?shoulder_offset:dir==2&&tool==4?-5:5,far_shoulder=-near_shoulder;
  auto far_arm=[&]{if(m.two_hands)arm(r,x+far_shoulder+m.lean_x,y-15+m.lean_y,x+m.x+pose.second_x,y+m.y+pose.second_y,s.shirt);};
  auto near_arm=[&]{arm(r,x+near_shoulder+m.lean_x,y-14+m.lean_y,x+m.x,y+m.y,s.shirt);};
  auto held=[&]{if(tool==1)sprite(r,sprites::seed_handbag,x+m.x-4,y+m.y-2);else if(tool!=3)grounded(r,*pose.sprite,x+m.x,y+m.y);};
  if((tool==0||tool==4||tool==5) && m.progress>=103 && m.progress<Impact+14)
    streak(r,x,y,dir,tool,grade,target,m,pose);
  far_arm();if(behind){held();near_arm();}
  if (!behind) {
    body(r,x,y,dir,walk,m,stance);
    held();
    near_arm();
  }
  int forward_x = (dir == 1) - (dir == 3), forward_y = (dir == 2) - (dir == 0);
  int end_x = target.valid ? target.x : x + forward_x * 16;
  int end_y = target.valid ? target.y : y + forward_y * 16 - surface_offset(tool);
  int tip_x = x + m.x + pose.tip_x, tip_y = y + m.y + pose.tip_y;
  if (tool == 6 && m.progress >= 117)
    cast_line(r, tip_x, tip_y, x + forward_x * 32, y + forward_y * 32 - 2, m.progress);
  if (tool==7 && m.progress>=Impact-22 && m.progress<Impact+52)
    crescent(r,end_x,end_y,forward_x,forward_y,m.progress-Impact+22);
  if (tool==2 && m.progress>=FirstDrop && m.progress<236) {
    // Aim within the tile. On a short step the rose may already be above
    // the centre, so land a little farther towards the outside edge.
    int offset=std::clamp(3+forward_x*(tip_x-end_x),3,6);
    int landing=underfoot?std::clamp(y+4,end_y-6,end_y+6):end_y;
    sprinkle(r,tip_x,tip_y,end_x+forward_x*offset+(dir==0?4:0),landing,m.progress);
  }
  if (tool == 1 && m.progress >= 84 && m.progress < 206) {
    if(m.progress>=152)fx::sparkle(r,end_x+2,end_y-2,(m.progress-152)/10,rgb(228,232,97));
    for (int seed = -1; seed <= 1; ++seed) {
      int flight = (m.progress - 96 - seed * 12) * 256 / 64;
      if (flight < 0 || flight > 256) continue;
      int column = mix(x + m.x, end_x + seed * 3, flight);
      int row = mix(y + m.y, end_y, flight) - arc_height(flight, 5);
      r.rect(column, row, 2, 2, Earth);
      r.rect(column, row, 1, 1, Cream);
    }
  }
  if ((tool == 0 || tool == 3 || tool == 4 || tool == 5) &&
      m.progress >= Impact && m.progress < 236)
    scatter(r, tool, end_x, end_y, m.progress - Impact);
  if (behind) body(r,x,y,dir,walk,m,stance);
}
} // namespace tool_anim
