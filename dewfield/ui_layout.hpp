// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include "world.hpp"
namespace farm_ui {
// Window insets already use the window's coordinates; density must not be
// applied again when mapping them onto the integer-scaled game canvas.
inline int canvas_inset(uint32_t inset, int window_extent, int canvas_extent) {
  if (window_extent <= 0 || canvas_extent <= 0) return 0;
  const auto value = std::min<uint64_t>(inset, uint32_t(window_extent));
  return int((value * uint32_t(canvas_extent) + uint32_t(window_extent) - 1) /
             uint32_t(window_extent));
}
struct Rect {
  int x, y, w, h;
  bool contains(int px, int py) const {
    return px >= x && py >= y && px < x + w && py < y + h;
  }
  int center_x() const { return x + w / 2; }
  int center_y() const { return y + h / 2; }
};
struct Layout {
  int width, height;
  int navigation_left = 0, navigation_right = 0, navigation_bottom = 0;
  bool north_field = false;
  bool circular = false;
  // The scene still fills the panel. Fit HUD rows to chords of the circle,
  // keeping the same rectangles for drawing, hit testing and touch capture.
  bool round_hud() const { return circular && std::min(width,height) >= 320; }
  int left_margin() const { return std::max(round_hud()?36:20, navigation_left + 6); }
  int right_margin() const { return std::max(round_hud()?36:20, navigation_right + 6); }
  int footer_margin() const { return std::max(round_hud()?50:14, navigation_bottom + 4); }
  int tool_width() const {
    return std::min(32, (width - left_margin() - right_margin() - 4) / 7);
  }
  Rect title_logo() const { return {(width - 174) / 2, round_hud()?34:18, 174, 62}; }
  int title_lift() const { return std::max(0,footer_margin()-24); }
  Rect title_enter() const {
    return {(width - 164) / 2, height - 54 - title_lift(), 164, 30};
  }
  int title_caption_y() const { return height - 18 - title_lift(); }
  Rect calendar() const {
    if(round_hud())return {width/2-104,42,north_field?88:110,north_field?25:34};
    return north_field ? Rect{6, 5, std::min(88, width - 152), 25} : Rect{6, 5, 110, 34};
  }
  Rect header_button(int index) const {
    if(round_hud())return {width/2+24+index*27,42,24,25};
    return {width - 84 + index * 27, 5, 24, 25};
  }
  Rect vitals() const {
    if(round_hud())return {width/2+24,72,north_field?54:78,north_field?25:30};
    return north_field ? Rect{width - 142, 5, 54, 25} : Rect{width - 84, 35, 78, 30};
  }
  Rect region_label() const {
    return round_hud()?Rect{width/2-104,80,112,18}:Rect{6,41,112,18};
  }
  Rect belt() const {
    int w = tool_width() * 7 + 4;
    int left = left_margin(), usable = width - left - right_margin();
    return {left + (usable - w) / 2, height - footer_margin() - 34, w, 34};
  }
  Rect tool(int index) const {
    auto r = belt();
    return {r.x + 2 + index * tool_width(), r.y + 2, tool_width(), 30};
  }
  Rect caption(int w) const { return {belt().x + 2, belt().y - 19, w, 18}; }
  Rect joystick() const { return {left_margin(), belt().y - 83, 48, 50}; }
  Rect action() const {
    return {width - right_margin() - 42, belt().y - 72, 42, 32};
  }
  Rect modal() const {
    return {(width - 228) / 2, (height - 210) / 2, 228, 210};
  }
  Rect close() const {
    auto r = modal();
    return {r.x + 199, r.y + 7, 20, 20};
  }
  Rect shop_buy(int index) const {
    auto r = modal();
    return {r.x + 164, r.y + 39 + index * 23, 51, 21};
  }
  Rect upgrade() const {
    auto r = modal();
    return {r.x + 12, r.y + 174, 202, 24};
  }
  Rect bag_action(int index) const {
    auto r = modal();
    return {r.x + (index ? 115 : 12), r.y + 174, index ? 100 : 98, 24};
  }
  Rect bag_slot(int index) const {
    auto r = modal();
    return {r.x + 12 + (index % 7) * 29, r.y + 36 + ((index % 28) / 7) * 28, 27, 27};
  }
  Rect bag_upgrade() const {
    auto r = modal(); return {r.x + 160, r.y + 151, 55, 20};
  }
  Rect setting(int index) const {
    auto r = modal(); return {r.x + 12, r.y + 37 + index * 23, 202, 21};
  }
  Rect destination(int index) const {
    auto r = modal();
    return {r.x + 12 + (index % 2) * 105, r.y + 40 + (index / 2) * 29, 100, 25};
  }
  Rect world_destination(int index) const {
    auto r=modal();
    if(!farm::indoors(index)){auto p=farm::WorldMapPositions[index];return {r.x+9+(p.x+1)*71,r.y+38+p.y*42,63,28};}
    int slot=index==4?0:index==6?1:index==7?2:index==8?3:index-5;
    return {r.x+12+(slot%4)*52,r.y+126+(slot/4)*24,49,21};
  }
  int world_neighbor(int index,int dx,int dy) const {
    auto from=world_destination(index);int best=index,score=100000;
    for(int i=0;i<farm::RegionCount;++i)if(i!=index) {
      auto to=world_destination(i);int x=to.center_x()-from.center_x(),y=to.center_y()-from.center_y();
      int forward=x*dx+y*dy,cross=std::abs(x*dy-y*dx);
      if(forward>0&&forward+3*cross<score){best=i;score=forward+3*cross;}
    }return best;
  }
  Rect confirm(int top = 169, int h = 28) const {
    auto r = modal();
    return {r.x + 24, r.y + top, 180, h};
  }
  Rect journal_tab(int index) const {
    auto r=modal();return {r.x+12+index*52,r.y+162,49,24};
  }
  Rect collection_tab(int index) const {
    auto r=modal();return {r.x+12+index*52,r.y+37,49,23};
  }
  Rect collection_cell(int category,int index) const {
    auto r=modal();return {r.x+12+(index%2)*105,r.y+65+(index/2)*(category==3?33:26),100,category==3?30:24};
  }
};
} // namespace farm_ui
