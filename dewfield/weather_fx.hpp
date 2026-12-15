// SPDX-License-Identifier: MIT
#pragma once
#include "art.hpp"
#include "living.hpp"

namespace farm_fx {
// A small deterministic field wraps in world space. Camera motion never
// re-rolls a drop or a petal. The two layers have different fall speeds.
inline void weather(art::Raster& r,const farm::State& s,uint32_t tick,bool front) {
  if(farm::indoors(s.region))return;
  const auto kind=farm::Weather(s.weather);
  const int season=farm::season_of(s.day);
  bool snow=kind==farm::Weather::Snow, wind=kind==farm::Weather::Wind;
  if(!s.rain && !snow && !wind && (season==1 || season==3 || s.minute>=1080))return;
  int count=s.rain ? (kind==farm::Weather::Storm?88:58) : snow?70 : wind?31 : season==2?18:12;
  constexpr int8_t sway[]={0,1,2,3,3,3,2,1,0,-1,-2,-3,-3,-3,-2,-1};
  constexpr unsigned width=farm::MapW*16, height=farm::MapH*16;
  for(int i=int(front);i<count;i+=2) {
    auto h=art::hash(i,s.region+41);
    unsigned t=tick+(h&127);
    int x,y;
    if(s.rain) {
      // A streak, a two-frame crown at impact, then another drop.
      int age=t%10;
      unsigned cycle=t/10;
      int fall=std::min(age,7);
      x=int(((h>>8)+cycle*71-fall*(front?3:2))%width);
      y=int(((h>>17)+cycle*113+fall*(front?10:7))%height);
      if(x<r.ox-4||x>=r.ox+r.w+4||y<r.oy-4||y>=r.oy+r.h+8)continue;
      if(front && std::abs(x-s.px)<11 && std::abs(y-s.py+17)<20)continue;
      auto water=front?art::rgb(179,211,216):art::rgb(144,180,187);
      if(age<8) {
        r.line(x+(front?2:1),y-(front?6:4),x,y,water);
        if(front)r.rect(x,y,1,1,art::rgb(221,244,233));
      } else if(!front) {
        for(int side:{-1,1})r.rect(x+side*(age-7),y-(age==8),1,1,water);
        if(age==8)r.rect(x,y,1,1,art::Cream);
      }
      continue;
    }
    const int drift=wind?(front?6:4):snow?1:2;
    x=int(((h>>8)+t*drift+sway[(t/2)&15])%width);
    y=int(((h>>17)+t*(front?2:1)+sway[(t+3)&15])%height);
    if(x<r.ox-4||x>=r.ox+r.w+4||y<r.oy-4||y>=r.oy+r.h+4)continue;
    if(front && std::abs(x-s.px)<11 && std::abs(y-s.py+17)<20)continue;
    if(snow) {
      if(front && i%3==0)art::fx::sparkle(r,x,y,1,art::rgb(193,216,226));
      else r.rect(x,y,1+int(front),1,front?art::Cream:art::rgb(207,222,217));
    } else if(season==0 && !(wind && (i&2))) {
      art::fx::leaf(r,x,y,t&7,art::rgb(239,154,137),art::rgb(255,229,200));
    } else if(season>=2) {
      art::fx::leaf(r,x,y,t&7,art::rgb(182,81,41),art::rgb(255,184,65));
    } else {
      art::fx::leaf(r,x,y,t&7,art::Green,art::Leaf);
    }
  }
}
} // namespace farm_fx
