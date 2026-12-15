// SPDX-License-Identifier: MIT
#include "../mines.hpp"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
using namespace farm;
int main() {
  State s;fresh(s);s.story=3;s.minute=600;
  for (int column = PierStart; column <= PierEnd; ++column) {
    assert(walkable(s, column, PierRow));
    assert(road_tile(s.region, column, PierRow));
    if (column > PierStart) {
      assert(ground(s, column, PierRow - 1) == Ground::Water);
      assert(ground(s, column, PierRow + 1) == Ground::Water);
    }
  }
  assert(!walkable(s, PierEnd + 1, PierRow));
  for (const auto &obstacle : Obstacles)
    assert(ground(s, obstacle.x, obstacle.y) != Ground::Water);
  static_assert(scenery_variant(26,20) == scenery_variant(Obstacles[18].x,Obstacles[18].y));
  State shore = s;
  shore.px = 27 * Tile + Tile / 2;
  shore.py = 13 * Tile + Tile / 2;
  shore.damage[18] = 1;
  uint8_t raw[SaveBytes];
  assert(encode(shore,raw,sizeof raw) && decode(shore,raw,sizeof raw));
  assert(walkable(shore,shore.px/Tile,shore.py/Tile) && near(shore,27,13));
  assert(shore.damage[18] == 1 && shore.tree_age[18] == s.tree_age[18]);
  State dock = s;
  dock.px = PierEnd * Tile + Tile / 2;
  dock.py = PierRow * Tile + Tile / 2;
  select_slot(dock,6);
  assert(act(dock,PierEnd+1,PierRow)==Result::Fish);
  select_slot(dock,2);
  dock.water=0;
  assert(act(dock,PierEnd+1,PierRow)==Result::Refilled && dock.water==dock.capacity);
  for(const auto&p:Portals) {
    s.region=uint8_t(p.from);if(p.from==Region::Mine)enter_mine(s);auto a=portal_approach(p);
    assert(walkable(s,p.x,p.y) && walkable(s,a.x,a.y));
    int x=p.x*16+8,y=p.y*16+8,d=portal_heading(p);
    int fx=x-(d==1?16:d==3?-16:0),fy=y-(d==2?16:d==0?-16:0);
    assert(crossed_portal(p,fx,fy,x,y,d));
    for(int wrong=0;wrong<4;++wrong)if(wrong!=d)assert(!crossed_portal(p,fx,fy,x,y,wrong));
    assert(!crossed_portal(p,fx,fy,(fx+x)/2,(fy+y)/2,d));
    for(const auto&q:Portals)if(q.from==p.to && q.to==p.from) {
      if(!indoors(unsigned(p.from))&&!indoors(unsigned(p.to))) {
        auto from=WorldMapPositions[unsigned(p.from)],to=WorldMapPositions[unsigned(p.to)];int dx=to.x-from.x,dy=to.y-from.y;
        assert(std::abs(dx)+std::abs(dy)==1);
        int heading=dx?dx>0?1:3:dy>0?2:0;
        assert(portal_heading(p)==heading&&portal_heading(q)==(heading+2)%4&&arrival_heading(p)==heading);
        assert(dx?p.y==q.y:p.x==q.x);
        auto spawn=portal_approach(q);assert(p.spawn_x==spawn.x&&p.spawn_y==spawn.y);
      }
      State dest=s;dest.region=uint8_t(p.to);if(p.to==Region::Mine)enter_mine(dest);assert(walkable(dest,p.spawn_x,p.spawn_y));
    }
  }
  // Every road that actually reaches the drawing's edge has a corresponding
  // regional exit; interior branches end at real facilities or loop back.
  for(int region=0;region<RegionCount;++region)if(!indoors(region))
    for(int y=0;y<MapH;++y)for(int x=0;x<MapW;++x) {
      if(x!=0&&x!=MapW-1&&y!=0&&y!=MapH-1)continue;
      if(!road_tile(region,x,y))continue;
      bool found=false;
      for(const auto&p:Portals)if(int(p.from)==region&&!indoors(uint8_t(p.to))) {
        int d=portal_heading(p);
        found|=(x==0&&d==3&&std::abs(y-p.y)<=1)||(x==MapW-1&&d==1&&std::abs(y-p.y)<=1)||
               (y==0&&d==0&&std::abs(x-p.x)<=1)||(y==MapH-1&&d==2&&std::abs(x-p.x)<=1);
      }
      assert(found);
    }
  State dialogue;fresh(dialogue);dialogue.visited|=1u<<unsigned(Region::Orchard);dialogue.day=2;
  assert(std::strstr(npc_line(dialogue,1,false),"东边")&&std::strstr(npc_line(dialogue,1,false,true),"east"));
  puts("PASS: every regional road has a destination, directional thresholds, reachable approach tiles, safe reciprocal spawns and the repaired forest bridge");
}
