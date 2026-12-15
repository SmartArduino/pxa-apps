// SPDX-License-Identifier: MIT
#include "../scene.hpp"
#include "../weather_fx.hpp"
#include <array>
#include <cassert>
#include <cstdio>
#include <set>
#include <vector>

using Frame=std::array<uint16_t,48*48>;
static Frame character(int person,int dir,int frame,int tick) {
  Frame p{};
  art::Raster r{p.data(),48,48};
  art::gait::AppearanceGuard appearance(person==1);
  auto* rig=person<2?nullptr:&art::villager_rig(person-2,dir);
  art::gait::draw(r,24,36,dir,frame,false,rig,tick);
  return p;
}
static void attached(const Frame& p) {
  // All clothing must connect to the head. All transparent pixels must
  // connect to the outside, even for a one-pixel hole inside a sleeve.
  constexpr int head=24+16*48;
  assert(p[head] && !p[0]);
  std::array<bool,48*48> visited{};
  std::vector<int> pending{head,0};
  while(!pending.empty()) {
    int at=pending.back();
    pending.pop_back();
    if(visited[at])continue;
    visited[at]=true;
    int x=at%48,y=at/48;
    if(p[at])assert(x>0 && x<47 && y>0 && y<47);
    auto visit=[&](int next) {
      if(!visited[next] && bool(p[next])==bool(p[at]))pending.push_back(next);
    };
    if(x>0)visit(at-1);
    if(x<47)visit(at+1);
    if(y>0)visit(at-48);
    if(y<47)visit(at+48);
  }
  for(bool seen:visited)assert(seen);
}
// Connectivity alone misses a bite taken out of the side of a trouser leg.
// Measure the opaque run across the centre, not the full bounding box: an
// outstretched hand or a tool must not count as the missing hip.
static void waist(const Frame& p,int dir,int lean_x=0,int lean_y=0) {
  // Anchor (24,36), shirt begins at sprite row 16. Follow the shoulder
  // and hip through a crouch, stopping before the fixed boot tops.
  for(int y=22+lean_y;y<=std::min(30+lean_y,32);++y) {
    int center=24+(y<29+lean_y?lean_x:0);
    int left=center,right=center;
    while(left && p[y*48+left-1])--left;
    while(right<48 && p[y*48+right])++right;
    assert(p[y*48+center] && right-left>=(dir&1?7:8));
  }
}
static void working_poses() {
  for(bool female:{false,true})for(int dir=0;dir<4;++dir) {
    art::gait::AppearanceGuard appearance(female);
    Frame pixels{};
    art::Raster r{pixels.data(),48,48};
    for(int frame=0;frame<=8;++frame) {
      for(int tick:{0,12}) {
        pixels.fill(0);
        art::gait::draw(r,24,36,dir,frame,true,nullptr,tick);
        waist(pixels,dir);
        for(int tool=0;tool<8;++tool) {
          pixels.fill(0);
          art::tool_anim::use(r,24,36,dir,frame,tool,0,0,false,{},tick);
          waist(pixels,dir);
        }
      }
    }
    for(int tool=0;tool<8;++tool) {
      for(int remaining=art::tool_anim::duration(tool);remaining>0;--remaining) {
        auto m=art::tool_anim::motion(dir,tool,remaining);
        // Inspect the clothing before the arm and held object cover it.
        pixels.fill(0);
        m.two_hands=true;
        art::tool_anim::body(r,24,36,dir,0,m,{});
        waist(pixels,dir,m.lean_x,m.lean_y);
        attached(pixels);
      }
    }
  }
}
static void cast() {
  for(unsigned t=0;t<29;++t) {
    int blinking=art::gait::sample(0,2,t).blink;
    for(int id=0;id<4;++id)
      blinking+=art::gait::sample(0,2,art::gait::villager_tick(t,id)).blink;
    assert(blinking<=1);
  }
  for(int person=0;person<6;++person)for(int dir=0;dir<4;++dir) {
    auto open=character(person,dir,0,0);
    auto blink=character(person,dir,0,7);
    auto breath=character(person,dir,0,12);
    assert((blink==open)==(dir==0));
    assert(open!=breath);
    for(int i=0;i<48*48;++i) {
      if(open[i]!=blink[i])assert(i/48==17 || i/48==18);
      if(i/48>=34)assert(open[i]==breath[i]);
    }
    for(auto* img:{&open,&blink,&breath}) {
      attached(*img);
      waist(*img,dir);
    }
    // Both the far and near legs reuse this profile. Verify the hidden
    // layer on its own even when the arm would conceal the missing rows.
    art::gait::AppearanceGuard appearance(person==1);
    const auto& rig=person<2?art::gait::rig(dir):art::villager_rig(person-2,dir);
    Frame clothing{};
    art::Raster r{clothing.data(),48,48};
    art::gait::body(r,rig,12,6,dir,false);
    for(int leg=0;leg<(rig.side?1:2);++leg)
      art::gait::leg(r,rig,{},dir,leg,12,6);
    waist(clothing,dir);
    std::set<Frame> cycle;
    for(int frame=1;frame<=8;++frame) {
      auto image=character(person,dir,frame,0);
      attached(image);
      waist(image,dir);
      assert(image==character(person,dir,frame,7));
      cycle.insert(image);
    }
    assert(cycle.size()==8);
  }
}
static void weather() {
  farm::State s;
  farm::fresh(s);
  s.minute=720;
  for(int season=0;season<4;++season)for(int w=0;w<int(farm::Weather::Count);++w) {
    s.day=season*28+1;
    s.weather=w;
    s.rain=farm::wet_weather(farm::Weather(w));
    s.region=unsigned(farm::Region::Farm);
    constexpr int W=320,H=240;
    std::vector<uint16_t> whole(W*H),part(113*97);
    art::Raster a{whole.data(),W,H},b{part.data(),113,97,84,62};
    for(bool front:{false,true}) {
      farm_fx::weather(a,s,17,front);
      farm_fx::weather(b,s,17,front);
    }
    for(int y=0;y<b.h;++y)for(int x=0;x<b.w;++x)
      assert(b.p[y*b.w+x]==a.p[(y+b.oy)*W+x+b.ox]);
    if(w || season==0 || season==2)
      assert(std::any_of(whole.begin(),whole.end(),[](auto p){return p!=0;}));
    s.region=unsigned(farm::Region::Home);
    std::fill(part.begin(),part.end(),0);
    for(bool front:{false,true})farm_fx::weather(b,s,17,front);
    for(auto px:part)assert(!px);
  }
}
static void water_and_wood() {
  using namespace art::tool_anim;
  for(int d=0;d<4;++d) {
    int dx=(d==1)-(d==3),dy=(d==2)-(d==0);
    for(int reach=9;reach<=24;++reach) {
      int u=0,v=0;
      for(int ms=duration(2);ms>0;--ms) {
        auto m=motion(d,2,ms,0,dx*reach,dy*reach,true);
        if(m.progress<FirstDrop || m.progress>LastDrop+Fall)continue;
        auto& pose=held_frame(2,0,m.angle,m.mirrored);
        assert(art::hit(*pose.sprite,22+pose.tip_x,22+pose.tip_y));
        int x=m.x+pose.tip_x,y=m.y+pose.tip_y;
        if(!v){u=x;v=y;}
        assert(u==x && v==y);
        if(dx)assert(dx*x<reach+6 && y<0);
      }
    }
  }
  for(int len=1;len<=26;++len) {
    int last=0;
    for(int t=0;t<=Fall;++t) {
      int y=drop_offset(len,t,std::min(len,11));
      assert(y>=last && y<=len);
      assert(drop_offset(-len,t)==-drop_offset(len,t));
      last=y;
    }
    assert(last==len);
  }
  Frame stream{};
  art::Raster water{stream.data(),48,48};
  sprinkle(water,12,17,21,36,FirstDrop-1);
  assert(stream==Frame{});
  sprinkle(water,12,17,21,36,FirstDrop);
  assert(stream[17*48+12] && !stream[36*48+21]);
  sprinkle(water,12,17,21,36,Impact);
  assert(stream[36*48+21]);
  constexpr int W=120,H=96;
  std::array<uint16_t,W*H> neutral{},full{};
  art::Raster scene{neutral.data(),W,H};
  art::tree(scene,58,85,0,0,8,false,2,0);
  for(bool felled:{false,true})for(int side:{-1,1})for(int ms=0;ms<500;ms+=17) {
    full.fill(0);scene.p=full.data();
    art::fx::Chop hit{side,felled};
    hit.draw(scene,58,85,0,0,felled?3:2,8,500-ms);
    if(!felled) {
      // Chips can land beside the trunk. Only the root itself is fixed.
      for(int x=0;x<W;++x)if(neutral[84*W+x])assert(full[84*W+x]==neutral[84*W+x]);
      if(ms==51)assert(full!=neutral);
    }
    Frame piece{};
    art::Raster clipped{piece.data(),48,48,33,31};
    hit.draw(clipped,58,85,0,0,felled?3:2,8,500-ms);
    for(int y=0;y<48;++y)for(int x=0;x<48;++x)
      assert(piece[y*48+x]==full[(y+31)*W+33+x]);
  }
}
static void lights() {
  constexpr auto background=art::rgb(50,48,68);
  Frame full;
  full.fill(background);
  art::Raster r{full.data(),48,48};
  art::fx::glow(r,24,24,13,art::Gold,14);
  assert(r.p[24*48+24]>r.p[24*48+30] && r.p[24*48+30]>background);
  Frame hearth;
  for(int t=0;t<8;++t) {
    hearth.fill(0);
    art::Raster stove{hearth.data(),48,48};
    art::world_fireplace(stove,24,42,t);
    for(int i=42*48;i<48*48;++i)assert(!hearth[i]);
  }
  for(int i=0;i<48*48;++i) {
    int dx=i%48-24,dy=i/48-24;
    if(dx*dx+dy*dy>=169)assert(full[i]==background);
  }
  for(int ox:{3,17,24,38})for(int oy:{6,21,27,38}) {
    std::array<uint16_t,9*7+2> part;
    part.fill(background);
    art::Raster b{part.data()+1,9,7,ox,oy};
    art::fx::glow(b,24,24,13,art::Gold,14);
    for(int i=0;i<9*7;++i)assert(b.p[i]==full[(oy+i/9)*48+ox+i%9]);
    for(int t=0;t<10;++t) {
      art::fx::flame(b,24,24,t,17);
      art::fx::harvest(b,24,24,t*70);
      art::fx::ring(b,24,24,t,art::Water);
    }
    assert(part.front()==background && part.back()==background);
  }
}
int main() {
  cast();
  working_poses();
  water_and_wood();
  weather();
  lights();
  puts("PASS: 192 connected gait poses, continuous clothing through carrying and all tool cycles, expressions, weather and bounded lighting");
}
