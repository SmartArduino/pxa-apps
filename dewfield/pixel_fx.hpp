// SPDX-License-Identifier: MIT
// Included inside art. All coordinates are world pixels, even while panning.
#pragma once
namespace fx {
// Light is composited into the already shaded colour. Visit only the small
// footprint of the source, with a quadratic falloff and no light buffer.
inline void glow(Raster& r,int x,int y,int radius,uint16_t color,int strength) {
  x-=r.ox; y-=r.oy;
  int rr=radius*radius;
  int scale=strength*256/rr;
  for(int j=std::max(0,y-radius+1);j<std::min(r.h,y+radius);++j) {
    int chord=rr-(j-y)*(j-y);
    for(int i=std::max(0,x-radius+1);i<std::min(r.w,x+radius);++i) {
      int light=chord-(i-x)*(i-x);
      if(light<=0)continue;
      unsigned a=(light*scale+128)>>8;
      auto& c=r.p[j*r.w+i];
      unsigned rb=((c&0xf81f)*(32-a)+(color&0xf81f)*a)>>5;
      unsigned g=((c&0x07e0)*(32-a)+(color&0x07e0)*a)>>5;
      c=uint16_t((rb&0xf81f)|(g&0x07e0));
    }
  }
}
inline void sparkle(Raster& r,int x,int y,unsigned age,uint16_t color) {
  if(age>=5)return;
  int n=age<3?age:4-age;
  r.rect(x-n,y,2*n+1,1,color);
  r.rect(x,y-n,1,2*n+1,color);
  if(n)r.rect(x,y,1,1,rgb(255,255,235));
}
inline void flame(Raster& r,int x,int y,uint32_t tick,int radius) {
  constexpr int8_t flicker[]={0,1,0,2,1,0,1,-1};
  int t=int((tick+unsigned(x/4))&7);
  glow(r,x,y,radius+flicker[t],rgb(255,151,45),12+flicker[t]);
  for(int i=0;i<2;++i) {
    int age=(t+i*4)&7;
    if(age>=6)continue;
    int xx=x+(i?1:-1)*(1+age/2)+(t&1);
    r.rect(xx,y-4-age*2,1,1+(age<2),age<3?rgb(255,226,107):rgb(233,115,50));
  }
}
// Broken ellipses grow from a single droplet. Leave the centre transparent.
inline void ring(Raster& r,int x,int y,int age,uint16_t color) {
  if(age<0 || age>4)return;
  if(!age) {
    r.rect(x-1,y,3,1,color);
    r.rect(x,y-2,1,2,Cream);
    return;
  }
  int radius=age+1;
  for(int sign : {-1,1}) {
    r.rect(x+sign*radius,y,1,1,color);
    if(age<4)r.rect(x+(sign>0?radius-2:-radius),y+1,2,1,color);
  }
  if(age<3)r.rect(x-1,y-1,3,1,color);
}
inline void leaf(Raster& r,int x,int y,int phase,uint16_t shade,uint16_t sun) {
  int turn=(phase&4)?-1:1;
  r.rect(x,y,2,1,shade);
  if((phase&3)==0)return;
  r.rect(x+(turn>0?1:0),y-1,1,1,sun);
  if((phase&3)==2) {
    r.rect(x+turn,y-1,2,1,sun);
    r.rect(x+(turn>0?-1:2),y+1,1,1,shade);
  }
}
// One short-lived reaction tied to the successful contact, independent of
// the current tool, facing, camera and speed of the recovery animation.
struct Chop {
  static constexpr int Lifetime=500;
  int side=0;
  bool felled=false;
  void draw(Raster& r,int x,int y,int season,int kind,int stage,int alpha,int remaining)const {
    int ms=std::clamp(Lifetime-remaining,0,Lifetime);
    constexpr int8_t spring[]={2,5,4,1,-2,-3,-2,0,2,2,1,0};
    int sway=ms<360?side*spring[ms/30]:0;
    if(felled && ms<290) {
      // The old crown sinks to the cut before the last leaves settle.
      const auto& s=tree_sprite(x,y,season,2,kind);
      int t=ms*256/290,drop=t*t*(s.h/2)/65536;
      int lean=side*(3+t*t*26/65536);
      sprite(r,s,x-s.anchor_x,y-s.anchor_y+drop,std::min(alpha,8-t/32),
             0,s.h-3-drop,lean);
    }
    tree(r,x,y,0,season,alpha,false,stage,kind,stage==3?0:sway);
    if(ms<115) {
      int contact=x-side*3;
      glow(r,contact,y-18,7,rgb(255,181,72),12-ms/10);
      sparkle(r,contact,y-18,ms/23,rgb(255,218,133));
    }
    for(int i=0;i<(felled?9:4);++i) {
      int t=ms-12*i;
      if(t<0 || t>=300)continue;
      int speed=8+((i*11)%14),lift=7+(i*5)%9;
      int xx=x+side*(i%3?1:-1)*(2+speed*t/300);
      int yy=y-18+18*t/300-lift*t*(300-t)/22500;
      r.rect(xx,yy,2,1,rgb(152,79,32));
      r.rect(xx+((t/42+i)&1),yy-1,1,2,rgb(255,193,95));
    }
    if(stage==0 || (stage==3 && !felled))return;
    const auto& crown=tree_sprite(x,y,season,felled?2:stage,kind);
    auto shade=season==2?rgb(204,92,36):season==3?rgb(156,191,203):Green;
    auto light=season==2?Gold:season==3?Cream:rgb(189,222,81);
    for(int i=0;i<(felled?10:5);++i) {
      int t=ms-i*14,life=280+i%4*25;
      if(t<0 || t>=life)continue;
      int h=crown.h*(5+i%3)/10;
      int dx=((i&1)?-1:1)*(5+i*7%13);
      int flutter=std::abs((t/11+i*3)%16-8)-4;
      int xx=x+dx+side*t*(felled?18:7)/life+flutter;
      int yy=y-h+(h-3)*t*t/(life*life);
      leaf(r,xx,yy,i+t/50,shade,light);
    }
  }
};
// A contact is recorded only at a footfall, not every rendered frame.
struct Footprint {
  enum Kind : uint8_t { Dust,Grass,Wet,Snow };
  int16_t x=0,y=0;
  int8_t side=1;
  Kind kind=Dust;
  uint16_t remaining=0;
  static constexpr int Lifetime=360;
  void draw(Raster& r)const {
    if(!remaining)return;
    int age=(Lifetime-remaining)/60;
    if(kind==Wet) {
      ring(r,x,y,age,rgb(163,209,211));
      if(age<3)for(int sign:{-1,1})r.rect(x+sign*(age+2),y-2-age,1,1,Cream);
    } else if(kind==Grass) {
      if(age<5)leaf(r,x+side*age,y-1-age*(5-age),age+1,Green,rgb(193,212,83));
      if(age<4)r.rect(x-side*2,y-age,1,2,Leaf);
    } else {
      auto shade=kind==Snow?rgb(172,184,194):rgb(184,131,78);
      auto sun=kind==Snow?Cream:rgb(233,194,131);
      for(int i=0;i<3;++i) {
        int t=age-i;
        if(t<0||t>=4)continue;
        int xx=x+(i-1)*(t+2),yy=y-t-(i&1);
        if(t<3)r.rect(xx,yy,2,1,shade);
        r.rect(xx+side,yy-1,1+(t<2),1,sun);
      }
    }
  }
};
inline void harvest(Raster& r,int x,int y,int elapsed) {
  constexpr int8_t dx[]={-10,9,-5,6},dy[]={-3,-8,-14,0};
  for(int i=0;i<4;++i) {
    int t=elapsed-i*65;
    if(t>=0 && t<350)sparkle(r,x+dx[i],y+dy[i]-t/54,t/70,i&1?Cream:rgb(255,210,71));
  }
}
} // namespace fx
