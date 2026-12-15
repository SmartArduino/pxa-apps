// SPDX-License-Identifier: MIT
#pragma once
#include "core.hpp"
#include "settlement.hpp"
#include "room_walls.hpp"
#include "palette.hpp"
#include "soil.hpp"
#include "sprites.hpp"
#include "female_sprites.hpp"
#include "building_sprites.hpp"
#include "paving_sprites.hpp"
#include "furniture_sprites.hpp"
#include "animal_sprites.hpp"
#include "mine_sprites.hpp"
#include "mines.hpp"
#include "livestock.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdlib>
namespace art {
constexpr uint16_t rgb(int r, int g, int b) {
  return ((r & 248) << 8) | ((g & 252) << 3) | (b >> 3);
}
constexpr uint16_t Ink = farm_palette::Ink, Earth = rgb(177, 119, 63),
                   Cream = farm_palette::Highlight, Gold = farm_palette::Brass,
                   Green = farm_palette::GrassDark,
                   Leaf = farm_palette::GrassLight, Dark = rgb(57, 78, 36),
                   Water = farm_palette::Water, Sky = rgb(175, 214, 183);
struct LightPalette {
  uint16_t red_green[2048], blue[32];
  template <class Transform> void build(Transform transform) {
    for (unsigned value=0;value<2048;++value)
      red_green[value]=transform(value<<5)&0xffe0;
    for (unsigned value=0;value<32;++value)
      blue[value]=transform(value)&31;
  }
  uint16_t operator[](uint16_t color) const {
    return red_green[color>>5] | blue[color&31];
  }
};
struct Tint {
  const LightPalette *palette;
  constexpr Tint(const LightPalette *source=nullptr) : palette(source) {}
  explicit operator bool() const {return palette!=nullptr;}
  uint16_t operator[](uint16_t color) const {return (*palette)[color];}
};
struct Raster {
  uint16_t *p;
  int w, h, ox = 0, oy = 0;
  Tint tint;
  // Scene shadows reference the already lit ground cache. Reusing that source
  // makes overlapping shadows a darkest-value union, without a mask buffer.
  const uint16_t *shadow_ground=nullptr;
  const uint8_t *shadow_materials=nullptr;
  int shadow_width=0,shadow_height=0,shadow_limit=3;
  bool shadow_diffuse=false;
  bool shadow_source_unlit=false;
  void rect(int x, int y, int ww, int hh, uint16_t c) {
    x -= ox;
    y -= oy;
    int ex = std::min(x + ww, w), ey = std::min(y + hh, h);
    x = std::max(0, x);
    y = std::max(0, y);
    if (ex <= x || ey <= y)
      return;
    if (tint) c = tint[c];
    for (int row = y; row < ey; ++row)
      std::fill(p + row * w + x, p + row * w + ex, c);
  }
  void outline(int x, int y, int w, int h, uint16_t c) {
    rect(x, y, w, 1, c);
    rect(x, y + h - 1, w, 1, c);
    rect(x, y, 1, h, c);
    rect(x + w - 1, y, 1, h, c);
  }
  void line(int x, int y, int xx, int yy, uint16_t c) {
    x -= ox;
    xx -= ox;
    y -= oy;
    yy -= oy;
    if (tint) c = tint[c];
    int dx = std::abs(xx - x), dy = -std::abs(yy - y), sx = x < xx ? 1 : -1,
        sy = y < yy ? 1 : -1, e = dx + dy;
    for (;;) {
      if (unsigned(x) < unsigned(w) && unsigned(y) < unsigned(h))
        p[y * w + x] = c;
      if (x == xx && y == yy)
        break;
      int v = 2 * e;
      if (v >= dy) {
        e += dy;
        x += sx;
      }
      if (v <= dx) {
        e += dx;
        y += sy;
      }
    }
  }
};
inline uint32_t hash(int x, int y) {
  uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u;
  h = (h ^ (h >> 13)) * 1274126177u;
  return h ^ (h >> 16);
}
template <class Canvas>
inline void flower(Canvas &r, int x, int y, uint16_t c) {
  r.rect(x, y, 1, 5, Green);
  r.rect(x - 2, y, 5, 2, c);
  r.rect(x, y - 2, 1, 5, c);
  r.rect(x, y, 1, 1, Gold);
}
inline void grass(Raster &r, int x, int y, int season) {
  uint16_t base = season == 2   ? rgb(166, 169, 83)
                  : season == 3 ? rgb(181, 204, 182)
                                : rgb(145, 171, 83);
  r.rect(x, y, 16, 16, base);
  auto n = hash(x, y);
  for (int k = 0; k < 5; ++k) {
    int xx = x + int((n >> (k * 3)) % 14),
        yy = y + int((n >> (k * 2 + 4)) % 13);
    r.rect(xx, yy, 2, 1, season == 3 ? rgb(162, 187, 171) : rgb(123, 154, 73));
    r.rect(xx + 1, yy - 1, 1, 1, season == 3 ? Cream : rgb(165, 183, 93));
  }
}
inline uint16_t blend(uint16_t a, uint16_t b, int alpha) {
  int rb = (((a & 0xf81f) * (8 - alpha) + (b & 0xf81f) * alpha) >> 3) & 0xf81f;
  int g = (((a & 0x07e0) * (8 - alpha) + (b & 0x07e0) * alpha) >> 3) & 0x07e0;
  return uint16_t(rb | g);
}
inline void sprite(Raster &r, const sprites::Sprite &s, int x, int y,
                   int alpha = 8, int first_row = 0, int last_row = 255,
                   int sway = 0) {
  x -= r.ox;
  y -= r.oy;
  if (x+std::min(0,sway) >= r.w || y >= r.h || x+s.w+std::max(0,sway) <= 0 || y+s.h <= 0)
    return;
  if (!sway && alpha == 8 && first_row <= 0 && last_row >= s.h &&
      x >= 0 && y >= 0 && x + s.w <= r.w && y + s.h <= r.h) {
    auto *origin = r.p + y * r.w + x;
    for (unsigned index = 0; index < s.count; ++index) {
      const auto &span = s.spans[index];
      auto *dest = origin + span.y * r.w + span.x;
      const auto *source = s.pixels + span.offset;
      if (!r.tint)
        std::copy_n(source, span.count, dest);
      else
        for (int pixel = 0; pixel < span.count; ++pixel)
          dest[pixel] = r.tint[source[pixel]];
    }
    return;
  }
  int slope=sway?sway*256/s.h:0;
  for (unsigned i = 0; i < s.count; ++i) {
    const auto &span = s.spans[i];
    if (span.y < first_row)
      continue;
    if (span.y >= last_row)
      break;
    int yy = y + span.y;
    if (yy < 0)continue;
    if (yy >= r.h)break;
    // Root row stays registered to the ground as the canopy recoils.
    int xx=x+span.x+(slope*(s.h-1-span.y))/256;
    int left = std::max(0, xx), right = std::min(r.w, xx + span.count);
    if (left >= right)
      continue;
    const uint16_t *src = s.pixels + span.offset + (left - xx);
    uint16_t *dst = r.p + yy * r.w + left;
    if(r.tint) {
      for(int j=0;j<right-left;++j) dst[j]=alpha==8?r.tint[src[j]]:blend(dst[j],r.tint[src[j]],alpha);
    } else if (alpha == 8)
      std::copy_n(src, right - left, dst);
    else
      for (int j = 0; j < right - left; ++j)
        dst[j] = blend(dst[j], src[j], alpha);
  }
}
inline constexpr uint16_t ShadowTint = rgb(59, 48, 30);
inline void shadow_strip(Raster &r, int x, int y, int width, int alpha) {
  x -= r.ox;
  y -= r.oy;
  if (y < 0 || y >= r.h)
    return;
  int left = std::max(0, x), right = std::min(r.w, x + width);
  auto *row = r.p + y * r.w;
  if(r.shadow_ground) {
    int gy=y+r.oy;if(gy<0||gy>=r.shadow_height)return;
    left=std::max(left,-r.ox);right=std::min(right,r.shadow_width-r.ox);
    auto color=r.tint?r.tint[ShadowTint]:ShadowTint;
    alpha=std::min(alpha,r.shadow_limit);
    for(int xx=left;xx<right;++xx) {
      unsigned at=gy*r.shadow_width+xx+r.ox;
      // Water keeps its own animated reflections, never dry-land blobs.
      if(r.shadow_materials&&((r.shadow_materials[at/4]>>((at&3)*2))&3)==3)continue;
      auto source=r.shadow_ground[at];
      if(r.shadow_source_unlit && r.tint)source=r.tint[source];
      auto c=blend(source,color,alpha);
      row[xx]=std::min(row[xx],c);
    }
    return;
  }
  for (int xx = left; xx < right; ++xx)
    row[xx] = blend(row[xx], ShadowTint, alpha);
}
// Shallow stepped penumbra, anchored at the soles/foundation. The tiny eastward
// shift follows the existing upper-left sprite lighting; no detached ellipse.
inline void soft_ground_shadow(Raster&r,int x,int y,int width,int rows) {
  for(int yy=0;yy<rows;++yy) {
    int edge=std::min(yy,rows-1-yy),cut=edge==0?width/4:edge==1?width/10:0;
    shadow_strip(r,x-width/2+cut+yy/2,y-1+yy,width-cut*2,1);
    if(!r.shadow_diffuse&&width>=13&&rows>=5&&yy>=2&&yy<rows-2)
      shadow_strip(r,x-width/3+yy/2,y-1+yy,width*2/3,2);
  }
}
inline void foundation_shadow(Raster&r,const sprites::Sprite&s,int x,int y) {
  if(!s.shadow)return;
  for(unsigned i=0;i<s.shadow->count;++i) {
    const auto&p=s.shadow->spans[i];if(p.alpha<2)continue;
    for(int shift=1;shift<=5;++shift)
      shadow_strip(r,x-s.anchor_x+p.x+shift,y-s.anchor_y+p.y+shift/2,p.count,1);
  }
}
inline void shadow_profile(Raster &r, const sprites::Shadow &profile, int x,
                           int y) {
  for (unsigned i = 0; i < profile.count; ++i) {
    const auto &span = profile.spans[i];
    shadow_strip(r, x + span.x, y + span.y, span.count, span.alpha);
  }
}
inline void contact_shadow(Raster &r, const sprites::Sprite &s, int x, int y,
                           bool mirrored = false) {
  if (!s.shadow)
    return;
  if (!mirrored)
    shadow_profile(r, *s.shadow, x - s.anchor_x, y - s.anchor_y);
  else
    for (unsigned i = 0; i < s.shadow->count; ++i) {
      const auto &span = s.shadow->spans[i];
      shadow_strip(r, x + s.anchor_x - span.x - span.count,
                   y - s.anchor_y + span.y, span.count, span.alpha);
    }
}
inline void mirrored_sprite(Raster &r, const sprites::Sprite &s, int x, int y,
                            int first_row) {
  x -= r.ox;
  y -= r.oy;
  for (unsigned i = 0; i < s.count; ++i) {
    const auto &span = s.spans[i];
    int yy = y + span.y;
    if (span.y < first_row || yy < 0 || yy >= r.h)
      continue;
    int left = x + s.w - span.x - span.count;
    for (int j = std::max(0, -left); j < span.count && left + j < r.w; ++j)
      r.p[yy * r.w + left + j] = s.pixels[span.offset + span.count - 1 - j];
  }
}
inline void grounded(Raster &r, const sprites::Sprite &s, int x, int y) {
  sprite(r, s, x - s.anchor_x, y - s.anchor_y);
}
// Three shallow rows for procedural stems and posts, centred at their actual
// floor contact. Wide diamond-shaped blobs are inappropriate for small bases.
inline void contact_patch(Raster &r, int x, int y, int width, int alpha = 2) {
  int left = x - width / 2;
  shadow_strip(r, left - 1, y - 1, width + 2, 1);
  shadow_strip(r, left, y, width, alpha);
  shadow_strip(r, left, y + 1, width, 1);
}
inline const sprites::Sprite &tree_sprite(int x, int y, int season = 0, int stage = 2, int forced_kind = -1) {
  int kind = forced_kind >= 0 ? forced_kind & 3 : farm::scenery_variant(x / 16, y / 16);
  const sprites::Sprite *seeds[] = {&sprites::tree_seed0,&sprites::tree_seed1,&sprites::tree_seed2,&sprites::tree_seed3};
  if(stage==3) return sprites::tree_stump;
  if(stage==0) return *seeds[kind];
  if (stage == 2) {
    auto choice = hash(x,y) % 5;
    if (season == 3 && choice < 3)
      return kind == 2 ? sprites::grove_snow : sprites::grove_bare;
    if (season == 2 && kind != 2 && choice < 3) return sprites::grove_maple;
    if (kind == 2 && choice < 3) return sprites::grove_fir;
    if (season == 0 || season == 1) {
      if (kind == 3 && !season && choice < 3) return sprites::grove_blossom;
      if (kind == 0 && choice < 3) return choice ? sprites::grove_oak : sprites::grove_willow;
      if (kind == 1 && choice < 4) return choice < 2 ? sprites::grove_poplar : sprites::grove_birch;
    }
  }
  const sprites::Sprite *adult[4][4] = {
    {&sprites::oak,&sprites::oak_summer,&sprites::oak_fall,&sprites::oak_winter},
    {&sprites::birch,&sprites::birch_summer,&sprites::birch_fall,&sprites::birch_winter},
    {&sprites::pine,&sprites::pine,&sprites::pine,&sprites::pine},
    {&sprites::orchard,&sprites::orchard_summer,&sprites::orchard_fall,&sprites::orchard_winter}};
  const sprites::Sprite *young[4][4] = {
    {&sprites::oak_young,&sprites::oak_summer_young,&sprites::oak_fall_young,&sprites::oak_winter_young},
    {&sprites::birch_young,&sprites::birch_summer_young,&sprites::birch_fall_young,&sprites::birch_winter_young},
    {&sprites::pine_young,&sprites::pine_young,&sprites::pine_young,&sprites::pine_young},
    {&sprites::orchard_young,&sprites::orchard_summer_young,&sprites::orchard_fall_young,&sprites::orchard_winter_young}};
  return *(stage==1?young[kind][season&3]:adult[kind][season&3]);
}
inline const sprites::Sprite &rock_sprite(int x,int y) {
  const sprites::Sprite *all[]={&sprites::rocks,&sprites::rock_granite,&sprites::rock_slate,&sprites::rock_weathered};
  return *all[farm::scenery_variant(x/16,y/16)];
}
inline const sprites::Sprite &grass_sprite(int x,int y) {
  const sprites::Sprite *all[]={&sprites::grass,&sprites::clover,&sprites::daisies,&sprites::herbs};
  return *all[farm::scenery_variant(x/16,y/16)];
}
inline void tree(Raster &r, int x, int y, int variant = 0, int season = 0,
                 int alpha = 8, bool draw_shadow = true, int stage = 2, int forced_kind = -1,
                 int sway = 0) {
  const auto &s=tree_sprite(x,y,season,stage,forced_kind);
  int trunk=std::max(3,int(s.h)/3);
  if(draw_shadow) contact_shadow(r,s,x,y);
  if(alpha==8 && !sway) {
    grounded(r,s,x,y);
    return;
  }
  sprite(r,s,x-s.anchor_x,y-s.anchor_y,alpha,0,s.h-trunk,sway);
  sprite(r,s,x-s.anchor_x,y-s.anchor_y,8,s.h-trunk,s.h,sway);
  (void)variant;
}
inline bool hit(const sprites::Sprite &s, int x, int y) {
  if (x < 0 || y < 0 || x >= s.w || y >= s.h)
    return false;
  for (unsigned i = 0; i < s.count; ++i) {
    auto &span = s.spans[i];
    if (span.y == y && x >= span.x && x < span.x + span.count)
      return true;
  }
  return false;
}
inline void rock(Raster &r, int x, int y) {
  contact_shadow(r, sprites::rocks, x, y);
  grounded(r, sprites::rocks, x, y);
}
inline void weed(Raster &r, int x, int y) {
  contact_shadow(r, sprites::grass, x, y);
  grounded(r, sprites::grass, x, y);
}
inline void chest(Raster &r) {
  int x = farm::ShippingX * 16 + 8, y = farm::ShippingY * 16 + 12;
  contact_shadow(r, sprites::chest, x, y);
  grounded(r, sprites::chest, x, y);
}
inline void well(Raster &r) {
  int x = farm::WellX * 16 + 8, y = farm::WellY * 16 + 12;
  contact_shadow(r, sprites::well, x, y);
  grounded(r, sprites::well, x, y);
}
inline void board(Raster &r) {
  int x = 21 * 16 + 8, y = 8 * 16 + 12;
  contact_shadow(r, sprites::board, x, y);
  grounded(r, sprites::board, x, y);
}
inline void fence(Raster &r, int x, int y, int length) {
  for (int level : {3,9}) {
    r.rect(x+1,y+level,length,4,rgb(100,60,37));
    r.rect(x+1,y+level,length,1,Gold);
    r.rect(x+1,y+level+1,length,2,rgb(181,116,65));
    for (int knot=6; knot<length-2; knot+=13)
      r.rect(x+knot,y+level+2,3,1,rgb(151,90,46));
  }
  for (int i = 0; i <= length; i += 16) {
    r.rect(x+i-1,y+1,5,14,Ink);
    r.rect(x+i,y,3,14,farm_palette::WoodDark);
    r.rect(x+i,y+2,2,11,Earth);
    r.rect(x+i,y+1,3,2,Gold);
    r.rect(x+i,y+1,2,1,Cream);
    for (int level : {4,10}) r.rect(x+i+1,y+level,1,1,Ink);
  }
}
inline void house(Raster &r, int x, int y, bool shop = false,
                  bool draw_shadow = true) {
  if (draw_shadow)
    contact_shadow(r, sprites::cottage, x + 42, y + 61);
  grounded(r, sprites::cottage, x + 42, y + 61);
  if (shop) {
    r.rect(x + 52, y + 27, 18, 11, Ink);
    r.rect(x + 53, y + 28, 16, 9, rgb(102, 140, 85));
    r.rect(x + 59, y + 30, 4, 5, Cream);
    r.rect(x + 60, y + 31, 2, 3, Gold);
    r.rect(x + 58, y + 29, 6, 2, Leaf);
  }
}
template <class Canvas>
inline void leaf(Canvas &r, int x, int y, int flip = 1) {
  r.rect(x, y, 4, 2, rgb(48, 94, 44));
  r.rect(x + flip, y - 1, 4, 2, rgb(77, 128, 48));
  r.rect(x + flip * 2, y - 2, 3, 2, rgb(116, 160, 59));
  r.rect(x + flip * 2, y - 2, 2, 1, rgb(153, 180, 76));
}


// A leaf grows from (x,y); its stem and stepped blade remain connected.
inline void crop_leaf(Raster &r, int x, int y, int side) {
  constexpr int left[] = {3, 1, 1, 0}, right[] = {4, 5, 4, 2};
  for (int row = 0; row < 4; ++row) {
    int a = left[row], b = right[row];
    r.rect(x + (side > 0 ? a : -b), y - 3 + row, b - a + 1, 1,
           rgb(58, 91, 39));
  }
  r.rect(x + (side > 0 ? 2 : -4), y - 2, 3, 1, rgb(101, 140, 52));
  r.rect(x + (side > 0 ? 3 : -4), y - 3, 2, 1, rgb(148, 169, 72));
  r.line(x, y, x + side * 4, y - 2, rgb(81, 119, 45));
}
inline const sprites::Sprite *crop_sprite(int type, int stage, bool ready) {
  if (!ready && (stage == 0 || (stage == 1 && type != 0)))
    return nullptr;
  static constexpr const sprites::Sprite *plants[][2] = {
      {&sprites::plant_0_0, &sprites::plant_0_1},
      {&sprites::plant_1_0, &sprites::plant_1_1},
      {&sprites::plant_2_0, &sprites::plant_2_1},
      {&sprites::plant_3_0, &sprites::plant_3_1}};
  return plants[type][ready];
}
inline void crop(Raster &r, int x, int y, int type, int stage, bool ready,
                 bool wet = false) {
  if (const auto *plant = crop_sprite(type, stage, ready)) {
    grounded(r, *plant, x, y);
  } else if (stage == 0) {
    r.rect(x - 1, y - 3, 2, 3, rgb(63, 94, 39));
    r.rect(x - 3, y - 4, 3, 2, rgb(96, 137, 48));
    r.rect(x + 1, y - 5, 3, 2, rgb(105, 145, 51));
    r.rect(x - 3, y - 4, 2, 1, rgb(153, 173, 76));
    r.rect(x + 2, y - 5, 2, 1, rgb(153, 173, 76));
  } else {
    r.rect(x - 1, y - 7, 2, 7, rgb(63, 94, 39));
    crop_leaf(r, x, y - 3, -1);
    crop_leaf(r, x, y - 5, 1);
  }
  if (!(ready && (type == 0 || type == 3)))
    r.rect(x - 1, y - 1, 2, 1, soil::colors(wet).clod);
}
inline const sprites::Sprite &person_sprite(int dir, bool feminine=false) {
  static constexpr const sprites::Sprite *standing[][4] = {
      {&sprites::north, &sprites::east, &sprites::south, &sprites::west},
      {&sprites::female_north, &sprites::female_east, &sprites::female_south, &sprites::female_west}};
  return *standing[feminine][dir & 3];
}
// Native furniture spans share the scene's lighting and integer pixel grid.
// The Canvas overload is also used by the TV icon in the forecast dialog.
inline void furniture(Raster&r,const furniture_sprites::Image&image,int x,int y,int style=0) {
  const auto&s=image.shape;int left=x-s.anchor_x-r.ox,top=y-s.anchor_y-r.oy;
  const auto*palette=image.palette+16*std::clamp(style,0,int(image.palettes)-1);
  for(unsigned i=0;i<s.count;++i){const auto&span=s.spans[i];int yy=top+span.y;if(yy<0||yy>=r.h)continue;
    int begin=std::max(0,left+span.x),end=std::min(r.w,left+span.x+span.count);
    unsigned at=span.offset+begin-left-span.x;
    for(int xx=begin;xx<end;++xx,++at){auto c=palette[(image.indices[at/2]>>((at&1)*4))&15];r.p[yy*r.w+xx]=r.tint?r.tint[c]:c;}
  }
}
template<class Canvas>inline void furniture(Canvas&r,const furniture_sprites::Image&image,int x,int y,int style=0) {
  const auto&s=image.shape;const auto*palette=image.palette+16*std::clamp(style,0,int(image.palettes)-1);
  for(unsigned i=0;i<s.count;++i){const auto&span=s.spans[i];unsigned at=span.offset,end=at+span.count;
    for(unsigned start=at;start<end;){unsigned color=(image.indices[start/2]>>((start&1)*4))&15,finish=start+1;
      while(finish<end&&((image.indices[finish/2]>>((finish&1)*4))&15)==color)++finish;
      r.rect(x-s.anchor_x+span.x+int(start-at),y-s.anchor_y+span.y,finish-start,1,palette[color]);start=finish;
    }
  }
}
#include "pixel_fx.hpp"
#include "world_art.hpp"
#include "village_art.hpp"
#include "valley_art.hpp"
#include "gait.hpp"
#include "livestock_art.hpp"
#include "mine_art.hpp"
inline void person_shadow(Raster &r, int x, int y, int dir, int frame,
                          bool npc = false) {
  if(npc)gait::shadow(r,x,y,dir,frame,&villager_rig(3,dir));
  else if (frame||gait::feminine)
    gait::shadow(r, x, y, dir, frame);
  else
    contact_shadow(r, person_sprite(dir), x, y);
}
#include "tool_animation.hpp"
inline void carry_item(Raster&r,int x,int y,int item,int selected) {
  if(item==2 || (item>=8 && item<=11)) {
    sprite(r,sprites::seed_handbag,x-sprites::seed_handbag.w/2,y-30-sprites::seed_handbag.h);
    (void)selected;
  } else food(r,x,y-31,item);
}
inline void person(Raster &r, int x, int y, int dir, int frame,
                   bool npc = false, int swing = 0, int tool = 0,
                   bool draw_shadow = true,int item = 0,int grade = 0,int selected = 0,bool fishing = false,tool_anim::Target target={},bool feminine=false,uint32_t tick=0) {
  gait::AppearanceGuard appearance(feminine);
  if(draw_shadow) person_shadow(r,x,y,dir,frame,npc);
  if(npc) {gait::draw(r,x,y,dir,frame,false,&villager_rig(3,dir),tick);return;}
  if(swing) tool_anim::use(r,x,y,dir,frame,tool,swing,grade,fishing,target);
  else if(item==37){tool_anim::use(r,x,y,dir,frame,7,0,grade,false,{},tick);}
  else if(item==2 || item>=8) {
    gait::draw(r,x,y,dir,frame,true,nullptr,tick);
    carry_item(r,x,y+gait::sample(frame,dir,tick).bob,item,selected);
  } else if(item && item!=4) {
    tool_anim::use(r,x,y,dir,frame,item-1,0,grade,fishing,{},tick);
  } else gait::draw(r,x,y,dir,frame,false,nullptr,tick);
}
inline void fence_shadow(Raster &r, int x, int y, int length) {
  for (int i = 0; i <= length; i += 16)
    contact_patch(r, x + i + 1, y + 15, 3, 2);
}
inline void crop_shadow(Raster &r, int x, int y, int type, int stage,
                        bool ready) {
  if (const auto *plant = crop_sprite(type, stage, ready))
    contact_shadow(r, *plant, x, y);
  else
    contact_patch(r, x, y, 2);
}

inline void chicken_shadow(Raster &r, int x, int y, int frame) {
  shadow_strip(r, x - 3, y - 1, 9, 1);
  // The left planted foot is always on the ground; the right alternates.
  // Disjoint spans avoid darkening the same floor pixel twice.
  shadow_strip(r, x - 3, y, 1, 1);
  shadow_strip(r, x - 2, y, 1, 3);
  shadow_strip(r, x - 1, y, 3, 1);
  shadow_strip(r, x + 2, y, 1, (frame & 1) ? 3 : 1);
  shadow_strip(r, x + 3, y, 2, 1);
}
inline void chicken(Raster &r, int x, int y, int f) {
  y -= 3; // Feet end at ground y-1, matching the character/prop convention.
  r.rect(x - 3, y - 4, 7, 5, Cream);
  r.rect(x + 2, y - 7, 4, 5, rgb(255, 245, 205));
  r.rect(x + 3, y - 8, 2, 2, rgb(199, 79, 46));
  r.rect(x + 4, y - 6, 1, 1, Ink);
  r.rect(x + 6, y - 4, 2, 1, Gold);
  r.rect(x - 2, y + 1, 1, 2, Gold);
  r.rect(x + 2, y + f % 2, 1, 2, Gold);
}
} // namespace art
