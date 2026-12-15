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
