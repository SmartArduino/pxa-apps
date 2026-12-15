// SPDX-License-Identifier: MIT
// Included in art. Integer pixels and existing RGB565 spans only.
#pragma once
inline void mine_floor_art(Raster&r,int depth) {
 // Cached once on entry: shared strata and exposed faces, never a wall grid.
 constexpr uint16_t floor[]={rgb(134,112,78),rgb(101,119,111),rgb(104,98,122)};
 constexpr uint16_t stone[]={rgb(106,94,73),rgb(78,98,94),rgb(78,74,101)};
 constexpr uint16_t face[]={rgb(81,72,59),rgb(60,79,79),rgb(58,54,80)};
 constexpr uint16_t dark[]={rgb(56,53,46),rgb(44,61,62),rgb(44,41,65)};
 constexpr uint16_t lip[]={rgb(165,143,98),rgb(138,157,139),rgb(143,132,161)};
 int theme=std::clamp((depth-1)/10,0,2);
 r.rect(0,0,512,384,stone[theme]);
 for(int ty=0;ty<24;++ty)for(int tx=0;tx<32;++tx) {
  int x=tx*16,y=ty*16;auto h=hash(tx+depth*7,ty);
  bool open=farm::mine_floor(depth,tx,ty);
  bool n=farm::mine_floor(depth,tx,ty-1),s=farm::mine_floor(depth,tx,ty+1);
  bool w=farm::mine_floor(depth,tx-1,ty),e=farm::mine_floor(depth,tx+1,ty);
  if(open) {
   r.rect(x,y,16,16,floor[theme]);
   // Small disconnected pebbles, with no repeated tile border or long planks.
   for(int i=0;i<3;++i) {
    int xx=(h>>(i*7))%13+1,yy=(h>>(i*6+3))%12+2;
    r.rect(x+xx,y+yy,2+(i&1),1,i==1?lip[theme]:stone[theme]);
    if(i==1)r.rect(x+xx+1,y+yy+1,2,1,stone[theme]);
   }
   if(!n){
    for(int i=0;i<16;i+=4)r.rect(x+i,y,4,5+((h>>i)&3),stone[theme]);
    r.rect(x,y,16,2,dark[theme]);r.rect(x,y+2,16,1,face[theme]);
   }
   if((!w||!e||!s) && h%3!=0) {
    int seam=!w?x+2:!e?x+9:x+4;
    int base=!s?y+14:y+9;
    for(int j=0;j<3;++j) {
     int xx=seam+2*j, yy=base-int((h>>(j*3))%4);
     r.rect(xx,yy,4,3,face[theme]);
     r.rect(xx,yy-1,3,2,stone[theme]);
     r.rect(xx,yy-1,2,1,lip[theme]);
    }
   }
   if(!w)r.rect(x,y,2,16,face[theme]);
   if(!e)r.rect(x+15,y,1,16,stone[theme]);
   // Stair-step inner corners visually soften the cave's collision tiles.
   if(!n&&!w){r.rect(x,y,4,3,dark[theme]);r.rect(x,y+3,3,2,face[theme]);}
   if(!n&&!e){r.rect(x+12,y,4,3,dark[theme]);r.rect(x+13,y+3,3,2,face[theme]);}
  } else {
   // Broad clustered shelves cross tiles; only exposed edges have a rim.
   if(h%5==0){int xx=x+3+(h%5),yy=y+2+(h>>8)%6;
    r.line(xx,yy,xx+5,yy-1,lip[theme]);r.line(xx+5,yy-1,xx+8,yy+2,face[theme]);}
   if((h>>5)%4==0){r.rect(x+3,y+10,7,2,face[theme]);r.rect(x+8,y+9,4,1,face[theme]);}
   if(s) {
    int left=w?3:0,right=e?3:0;
    r.rect(x+left,y+8,16-left-right,8,face[theme]);
    r.rect(x+left,y+7,16-left-right,2,lip[theme]);
    r.rect(x+left+1,y+9,14-left-right,1,stone[theme]);
    r.rect(x+left,y+15,16-left-right,1,dark[theme]);
    int seam=3+(h%9);r.line(x+seam,y+10,x+seam+1,y+13,dark[theme]);
    if(w){r.rect(x,y+11,3,5,face[theme]);r.rect(x,y+10,3,1,lip[theme]);}
    if(e){r.rect(x+13,y+11,3,5,face[theme]);r.rect(x+13,y+10,3,1,lip[theme]);}
   }
   if(w){r.rect(x,y,2,s?8:16,lip[theme]);r.rect(x+2,y+2,1,s?5:14,face[theme]);}
   if(e){r.rect(x+14,y,2,s?8:16,dark[theme]);r.rect(x+13,y+2,1,s?5:14,face[theme]);}
   if(n)r.rect(x,y,16,2,lip[theme]);
   if(!n&&!s&&!w&&!e&&h%5==0) {
    constexpr uint16_t veins[]={rgb(205,137,77),rgb(94,166,173),rgb(158,119,176)};
    int start=x+3+int(h%4);
    r.line(start,y+9,start+4,y+6,dark[theme]);
    r.line(start+4,y+6,start+7,y+8,dark[theme]);
    r.rect(start+1,y+7,3,2,veins[theme]);
    r.rect(start+3,y+6,2,1,lip[theme]);
    r.rect(start+7,y+8,2,2,veins[theme]);
    if((h>>7)&1) {
     int height=6+(h%4);
     r.rect(start+1,y+8-height,5,height,dark[theme]);
     r.rect(start+2,y+7-height,3,height,veins[theme]);
     r.rect(start+2,y+8-height,1,height-2,Cream);
     r.rect(start+3,y+6-height,1,2,lip[theme]);
    }
   }
  }
 }
 for (int center_x : {4*16+8,28*16+8}) {
   for (int center_y : {10*16-1,19*16-1}) {
     for (int row=-33;row<=33;++row) for (int column=-33;column<=33;++column) {
       int radius=row*row+column*column;
       if (radius>1089) continue;
       int left=center_x+column-r.ox, top=center_y+row-r.oy;
       if (left<0 || left>=r.w || top<0 || top>=r.h) continue;
       auto &color=r.p[top*r.w+left];
       int light=4-(radius*4+int(hash(column/2,row/2)%249))/1089;
       if(light>0) color=blend(color,rgb(255,173,67),light);
     }
   }
 }
}
inline void mine_entrance(Raster &ground, int x, int y) {
  ground.rect(x-25,y-1,51,1,rgb(98,82,61));
  ground.rect(x-12,y-2,24,2,rgb(159,135,98));
  sprite(ground,sprites::cave_gate,x-25,y-44);
}
inline const sprites::Sprite &ore_sprite(int item) {
  constexpr const sprites::Sprite *nodes[] = {&sprites::vein_coal, &sprites::vein_copper,
      &sprites::vein_iron, &sprites::vein_gold, &sprites::vein_amethyst};
  return *nodes[std::clamp(item-38,0,4)];
}
inline void mine_ore(Raster &ground, int x, int y, int item, int damage=0, int phase=0) {
  grounded(ground,ore_sprite(item),x,y);
  if (damage) {
    ground.line(x-1,y-12,x+1,y-9,Ink);
    ground.line(x+1,y-9,x-2,y-6,Ink);
    if (damage>=3) ground.line(x+1,y-9,x+5,y-9,Ink);
  }
  int glint=(phase+x/16+y/16*3)%29;
  if (item!=38 && glint<3) {
    ground.rect(x-4,y-13,3,1,Cream);
    ground.rect(x-3,y-14,1,3,Cream);
    if (glint==1) ground.rect(x-3,y-15,1,5,0xffff);
  }
}
template<class Canvas> inline void mine_ladder(Canvas &canvas,int x,int y,bool down,bool found=true) {
  if(!found) {
    canvas.rect(x-7,y-5,15,4,rgb(75,70,57));
    canvas.line(x-5,y-4,x+4,y-4,rgb(155,139,99));
    return;
  }
  const auto &image=down?sprites::descend:sprites::ascend;
  stamp(canvas,image,x-image.w/2,y-image.h);
}
inline void mine_torch(Raster &canvas,int x,int y,int frame) {
  int offset=(frame+x/16)%4;
  fx::flame(canvas,x,y-15,frame,17);
  sprite(canvas,sprites::brazier,x-6,y-21);
  canvas.rect(x-1+(offset&1),y-14-offset/2,2,4,Cream);
  canvas.rect(x-2+offset,y-19-offset,1,2,Gold);
}
inline void mine_monster_shadow(Raster &canvas,int x,int y,int type) {
  int radius=type==3?12:type==2?9:6;
  shadow_strip(canvas,x-radius,y,2*radius+1,type==1?1:2);
  shadow_strip(canvas,x-radius+2,y+1,2*radius-3,1);
}
struct MonsterPose {
  const sprites::Sprite *image;
  int lift;
};
inline MonsterPose monster_pose(int type,unsigned tick,unsigned windup,unsigned cooldown) {
  using namespace sprites;
  static constexpr const Sprite *poses[][4] = {
      {&slime0,&slime1,&slime2,&slime3}, {&bat0,&bat1,&bat2,&bat3},
      {&crab0,&crab1,&crab2,&crab3}, {&warden0,&warden1,&warden2,&warden3}};
  static constexpr uint8_t cycle[][8] = {
      {0,0,1,2,0,0,1,0}, {0,1,2,1,0,1,2,1},
      {0,1,1,0,0,2,2,0}, {0,0,0,0,1,1,1,1}};
  static constexpr int8_t heights[][8] = {
      {0,0,0,1,6,4,0,0}, {6,8,10,8,6,8,10,8},
      {0,1,1,0,0,1,1,0}, {0,1,1,0,0,1,1,0}};
  unsigned phase=tick%8;
  if (windup) {
    constexpr unsigned ready[]={1,0,3,2};
    return {poses[type][ready[type]],type==1?10:0};
  }
  if (cooldown>1010)
    return {poses[type][type==2?0:3],type==1?3:0};
  return {poses[type][cycle[type][phase]],heights[type][phase]};
}
template<class Canvas> inline void mine_monster(Canvas &canvas,int x,int y,int type,
    unsigned tick,int dir,unsigned windup,unsigned cooldown=0) {
  auto pose=monster_pose(type,tick,windup,cooldown);
  bool impact=cooldown>1010;
  int shift=impact?(cooldown>1110?4:2):windup>0 && windup<160?-1:0;
  int center=x+shift*((dir==1)-(dir==3));
  int feet=y+shift*((dir==2)-(dir==0))-pose.lift;
  stamp(canvas,*pose.image,center-pose.image->w/2,feet-pose.image->h);
  if (windup) {
    auto warning=windup>170?Gold:rgb(255,101,62);
    int high=feet-pose.image->h-8;
    canvas.rect(x-2,high,5,8,Ink);
    canvas.rect(x-1,high+1,3,4,warning);
    canvas.rect(x-1,high+6,3,1,Cream);
  }
  if (impact && type==3) {
    for (int side : {-1,1}) {
      int dust=center+side*(cooldown>1110?14:17);
      canvas.rect(dust-2,feet-2,5,2,rgb(204,167,119));
      canvas.rect(dust+side*2,feet-5,2,2,Cream);
    }
  }
}
