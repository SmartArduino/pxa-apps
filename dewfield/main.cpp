// SPDX-License-Identifier: MIT
#include "art.hpp"
#include "core.hpp"
#include "living.hpp"
#include "collections.hpp"
#include "fish_art.hpp"
#include "palette.hpp"
#include "runtime.hpp"
#include "multiplayer_actions.hpp"
#include "multiplayer_wire.hpp"
#include "scene.hpp"
#include "terrain.hpp"
#include "weather_fx.hpp"
#include "title_art.hpp"
#include "opening_art.hpp"
#include "ui_icons.hpp"
#include "ui_layout.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
namespace {
using namespace pocket;
using namespace farm;
State state;
enum class Page {
  Farm,
  Shop,
  Bag,
  Guide,
  Sleep,
  Morning,
  Fishing,
  Letter,
  Settings,
  World,
  People,
  Story,
  Dialogue,
  Orders,
  Kitchen, Calendar, Forecast, Shipping, Collections, Ranch, Animal, Supply, Incubate, Butcher, Intro, MineJournal, MineStairs, MineLift, MineChest, Eat, Multiplayer, Character
};
void open_multiplayer();
void close_multiplayer();
farm_ui::Rect multiplayer_title_button();
Page page = Page::Farm;
bool title_screen = true, save_locked = false, base_dirty = true,
     moving = false, route = false, route_action = false;
bool walking = false;
bool manual_step=false;
bool repeat_use = false, mine_letter = false;
uint32_t walk_distance = 0;
int camx, camy, dir = 2, stepx, stepy, targetx, targety, selected_row = 0;
int route_portal = -1;
bool approaching_portal = false;
bool scene_targets_dirty=true,arrival_frame_pending=false;
uint32_t clock_acc = 0, move_acc = 0, anim_acc = 0, animation = 0, swing = 0,
         toast_ms = 0, morning_gold = 0;
FishingSession fishing;
int collection_category=0;
Page collection_parent=Page::Guide;
struct GatherEffect {int x=0,y=0,item=0,count=0;uint32_t remaining=0;};
GatherEffect gather_effects[4];
art::fx::Footprint footprints[3];
unsigned next_effect=0;
void item_icon(int,int,int);
void gather_effect(int x,int y,int item,int count) {
  gather_effects[next_effect++%4]={x*16+8,y*16+8,item,count,800};
}
char toast[96]{}, letter[512]{};
int following_npc = -1,following_animal=-1;
int shipping_selection=0,shipping_page=0,food_item=0;
void shipping_draw(int,int);void shipping_key(Key);void shipping_tap(int,int);void eat_action(bool);
int talking_npc = -1, journey_region = -1, journey_x = 0, journey_y = 0;
bool journey_use = false;
void go_to(Region, int, int, bool);
void dialogue_action(int);
void start_intro(bool replay=false);
void choose_character();void character_confirm();void character_draw(int,int);
void draw_intro();
void intro_next();
void open_ranch();
void mine_ui_draw(int,int);void mine_ui_tap(int,int);void mine_ui_key(Key);
farm_ui::Rect mine_quick(int);
void mine_quick_action(int);
bool mine_page_active(){return page==Page::MineJournal||page==Page::MineStairs||page==Page::MineLift||page==Page::MineChest;}
void ranch_draw(int,int);
void ranch_tap(int,int);
void ranch_key(Key);
int ranch_index=0,ranch_page=0,supply_kind=1,butcher_pending=-1;
bool supply_male=false,intro_replay=false,intro_skip=false;
int intro_scene=0;uint32_t intro_elapsed=0;
bool ranch_page_active() {return page==Page::Ranch||page==Page::Animal||page==Page::Supply||page==Page::Incubate||page==Page::Butcher;}
int touchx, touchy, stickx, sticky;
bool stick = false, touch_down = false;
struct WorldTouch {
  bool active=false,following=false,ground=false,food=false,interactive=false,portal=false;
  int x=0,y=0,wx=0,wy=0,tx=0,ty=0,animal=-1,npc=-1,region=0;
  uint32_t elapsed=0;
} world_touch;
int held_direction = -1;
int bag_page=0;
int bag_selection = 0, drag_from = -1, drag_x = 0, drag_y = 0;
bool drag_active = false, action_hold = false, action_touch = false;
int hit_obstacle = -1, action_tool = 0,resource_x=0,resource_y=0,combat_target=-1;
int action_direction=2,action_grade=0;
art::tool_anim::Target action_target;
struct PendingTool {int x=0,y=0;bool active=false;} pending_tool;
bool committing_tool=false;
void action(int,int);
void cancel_tool() {pending_tool.active=false;swing=0;action_target.valid=false;}
uint32_t hit_ms = 0, deposit_ms=0;
art::fx::Chop chop;
int deposited_item=0;
int held_item() {
  return state.active_slot < InventorySize ? state.slots[state.active_slot] : 0;
}

constexpr int WorldPixelsW = MapW * Tile, WorldPixelsH = MapH * Tile;
alignas(4) uint16_t base[WorldPixelsW * WorldPixelsH];
alignas(4) uint16_t unlit_base[WorldPixelsW * WorldPixelsH];
terrain::Map terrain_map;
int cached_geometry=-1;
art::LightPalette light_palette;
art::LightPalette farmer_palette;
int cached_light=-1;
farm_scene::Queue world_objects;
art::LowScenery low_scenery;
uint8_t cached_plots[PlotCount]{};
uint8_t plot_visual(const Plot &p) {
  return uint8_t(bool(p.tilled) | (bool(p.wet) << 1) | (bool(p.crop) << 2));
}
bool plots_changed() {
  auto range = plot_range(state.region);
  for (int i = range.first; i < range.end; ++i)
    if (cached_plots[i] != plot_visual(state.plots[i]))
      return true;
  return false;
}
constexpr uint16_t Border = farm_palette::Ink, Paper = farm_palette::Paper,
                   Text = farm_palette::Ink, Muted = farm_palette::Muted,
                   Soft = farm_palette::Soft, Sage = farm_palette::Sage;
farm_ui::Layout layout() {
  auto insets = navigation_insets();
  // Leave the top row of crops (y=32) visible and tappable.
  return {WIDTH, HEIGHT, insets.left, insets.right, insets.bottom,
          !state.region && state.py < 8 * Tile, insets.circular};
}
struct IconCanvas {
  void blit(const sprites::Sprite &image, int left, int top) {
    pocket::sprite(left, top, image);
  }
  void rect(int x, int y, int w, int h, uint16_t c) {
    pocket::rect(x, y, w, h, c);
  }
  void line(int x, int y, int xx, int yy, uint16_t c) {
    pocket::line(x, y, xx, yy, c);
  }
};
const char *tool_cn[] = {"锄头", "种子", "水壶", "采收",
                         "斧头", "镐子", "鱼竿", "短剑"};
const char *tool_en[] = {"Hoe", "Seeds", "Water", "Harvest",
                         "Axe", "Pick",  "Rod", "Sword"};
const char *seasons_cn[] = {"春", "夏", "秋", "冬"};
const char *seasons_en[] = {"Spring", "Summer", "Fall", "Winter"};
int season() { return season_of(state.day); }
void msg(const char *cn, const char *en) {
  std::snprintf(toast, sizeof(toast), "%s", tr(en, cn));
  toast_ms = 2200;
  redraw();
}
void changed() {
  sync_inventory(state);
  select_slot(state, state.active_slot == 255 ? -1 : state.active_slot);
  save();
  redraw();
}
void center_text(int x, int y, const char *s, uint16_t c = Text,
                 int scale = 1) {
  text(x - text_width(s, scale) / 2, y, s, c, scale);
}
void rounded_rect(int x, int y, int w, int h, uint16_t color, int radius = 6) {
  if (w <= 0 || h <= 0)
    return;
  constexpr uint8_t inset[9][8] = {{0},
                                   {0},
                                   {1, 0},
                                   {1, 0, 0},
                                   {2, 1, 0, 0},
                                   {3, 1, 1, 0, 0},
                                   {4, 2, 1, 1, 0, 0},
                                   {4, 3, 2, 1, 0, 0, 0},
                                   {5, 3, 2, 1, 1, 0, 0, 0}};
  int r = std::clamp(radius, 0, std::min({8, w / 2, h / 2}));
  rect(x, y + r, w, h - 2 * r, color);
  for (int yy = 0; yy < r; ++yy) {
    int skip = inset[r][yy];
    rect(x + skip, y + yy, w - 2 * skip, 1, color);
    rect(x + skip, y + h - 1 - yy, w - 2 * skip, 1, color);
  }
}
void panel(int x, int y, int w, int h) {
  rounded_rect(x + 1, y + 2, w, h, farm_palette::Shadow, 8);
  rounded_rect(x, y, w, h, Border, 8);
  rounded_rect(x + 1, y + 1, w - 2, h - 3, farm_palette::Wood, 7);
  rounded_rect(x + 3, y + 3, w - 6, h - 7, Paper, 5);
}
void button(int x, int y, int w, int h, const char *s, bool active = false) {
  rounded_rect(x, y, w, h, Border, 6);
  rounded_rect(x + 1, y + 1, w - 2, h - 3,
               active ? farm_palette::Selected : farm_palette::Button, 5);
  rect(x + 4, y + 1, w - 8, 1, farm_palette::Highlight);
  rect(x + 3, y + h - 3, w - 6, 1, farm_palette::WoodDark);
  if (w > 42) {
    rect(x + 5, y + h - 7, 5, 1, farm_palette::Grain);
    rect(x + w - 13, y + 5, 5, 1, farm_palette::Grain);
  }
  center_text(x + w / 2, y + (h - 12) / 2 - 1, s, Text);
}
void icon_button(farm_ui::Rect r, farm_ui::Icon icon) {
  button(r.x, r.y, r.w, r.h, "");
  IconCanvas canvas;
  farm_ui::icon(canvas, r.center_x() - 8, r.center_y() - 8, icon);
}
void icon_label_button(farm_ui::Rect r, farm_ui::Icon icon, const char *label,
                       bool active = false) {
  button(r.x, r.y, r.w, r.h, "", active);
  IconCanvas canvas;
  farm_ui::icon(canvas, r.x + 7, r.center_y() - 8, icon);
  center_text(r.x + (r.w + 20) / 2, r.y + (r.h - 12) / 2 - 1, label, Text);
}
constexpr uint16_t TitleBark = farm_palette::Ink,
                   TitleCream = farm_palette::Highlight;
void title_shape(int x, int y, int w, int h, uint16_t c) {
  rect(x + 3, y, w - 6, h, c);
  rect(x + 1, y + 1, w - 2, h - 2, c);
  rect(x, y + 3, w, h - 6, c);
}
void title_wood(farm_ui::Rect r, bool light = false, bool pressed = false) {
  int x = r.x, y = r.y + int(pressed), w = r.w, h = r.h;
  title_shape(x + 1, y + (pressed ? 1 : 3), w, h, art::rgb(65, 47, 30));
  title_shape(x, y, w, h, TitleBark);
  title_shape(x + 1, y + 1, w - 2, h - 3, farm_palette::WoodDark);
  title_shape(x + 3, y + 3, w - 6, h - 7,
              light ? farm_palette::Button : farm_palette::Wood);
  rect(x + 5, y + 2, w - 10, 1, farm_palette::Brass);
  rect(x + 3, y + 4, 1, h - 9, art::rgb(213, 150, 72));
  rect(x + 4, y + h - 5, w - 8, 2, art::rgb(130, 76, 36));
  // Low-contrast grain in short, irregular clusters like the cottage timber.
  for (int row = 0; row < (h - 10) / 8; ++row) {
    int yy = y + 7 + row * 8;
    for (int i = 0; i < 5; ++i) {
      auto hash = art::hash(row + 31, i + (light ? 7 : 2));
      int xx = x + 7 + int(hash % unsigned(w - 27));
      rect(xx, yy + int((hash >> 9) & 1), 3 + int((hash >> 5) % 6), 1,
           light ? art::rgb(190, 129, 63) : farm_palette::Grain);
    }
  }
}
void title_sprig(int x, int y, int direction = 1) {
  line(x, y, x + direction * 9, y - 8, art::rgb(70, 90, 38));
  IconCanvas canvas;
  art::leaf(canvas, x + direction * 2, y - 3, direction);
  art::leaf(canvas, x + direction * 5, y - 6, -direction);
}
void title_overlay() {
  auto logo = layout().title_logo(), enter = layout().title_enter();
  for (int x : {logo.x + 25, logo.x + logo.w - 27}) {
    rect(x, 0, 2, logo.y + 2, TitleBark);
    rect(x, 0, 1, logo.y, art::rgb(192, 155, 92));
    rect(x - 1, logo.y - 2, 4, 3, art::rgb(115, 76, 41));
  }
  title_wood(logo);
  center_text(WIDTH / 2 + 1, logo.y + 11, "晴露农场", TitleBark, 2);
  center_text(WIDTH / 2, logo.y + 10, "晴露农场", TitleCream, 2);
  center_text(WIDTH / 2, logo.y + 43, "D E W F I E L D",
              art::rgb(231, 184, 108));
  title_sprig(logo.x + 6, logo.y + logo.h - 5);
  title_sprig(logo.x + logo.w - 6, logo.y + 14, -1);
  bool pressed = touch_down && enter.contains(touchx, touchy);
  auto together=multiplayer_title_button();
  title_wood(together,true,touch_down&&together.contains(touchx,touchy));
  center_text(WIDTH/2,together.y+8,tr("PLAY TOGETHER","一起种田"),TitleBark);
  title_wood(enter, true, pressed);
  int label_y = enter.y + 8 + int(pressed);
  center_text(WIDTH / 2 + 5, label_y, tr("ENTER THE FARM", "走进晴露谷"),
              TitleBark);
  title_sprig(enter.x + 11, enter.y + 20 + int(pressed));
  line(enter.x + enter.w - 16, enter.y + 11, enter.x + enter.w - 12,
       enter.y + 15, TitleBark);
  line(enter.x + enter.w - 12, enter.y + 15, enter.x + enter.w - 16,
       enter.y + 19, TitleBark);
  const char *caption =
      tr("A little farm. A slower life.", "种下希望，收获慢时光。");
  int caption_y=layout().title_caption_y();
  for (int dx : {-1, 1})
    center_text(WIDTH / 2 + dx, caption_y, caption, TitleBark);
  center_text(WIDTH / 2, caption_y+1, caption, TitleBark);
  center_text(WIDTH / 2, caption_y, caption, TitleCream);
}
// Bake stationary outdoor shadows into the existing lit ground. Both passes
// read unlit_base, so intersecting live shadows never darken a cast twice.
using ShadowPass=farm_scene::Queue::ShadowPass;
bool diffuse_sky() { return state.rain || indoors(state.region) || state.minute>=1080; }
void shadow_source(art::Raster& r) {
  r.shadow_ground=unlit_base;
  r.shadow_source_unlit=true;
  r.shadow_width=WorldPixelsW;r.shadow_height=WorldPixelsH;
  r.shadow_materials=indoors(state.region)?nullptr:terrain_map.materials;
  r.shadow_diffuse=diffuse_sky();
  r.shadow_limit=r.shadow_diffuse?2:3;
}
void restore_ground(int at,int count) {
  if(cached_light>0) {
    for(int i=at;i<at+count;++i)base[i]=light_palette[unlit_base[i]];
  } else std::copy_n(unlit_base+at,count,base+at);
}
struct LandscapeShadows {
  static constexpr int Plants=std::size(Obstacles)+WildTreeCount;
  uint8_t previous[Plants+PlotCount]{};
  bool diffuse=false;
  int left=WorldPixelsW,top=WorldPixelsH,right=0,bottom=0;
  void dirty(int x,int y,int w,int h) {
    left=std::min(left,x);top=std::min(top,y);
    right=std::max(right,x+w);bottom=std::max(bottom,y+h);
  }
  void observe(int index,int x,int y,int stage,bool full) {
    if(!full && previous[index]!=uint8_t(stage)) {
      // Covers root contacts, the widest willow and its oblique penumbra.
      int radius=index>=Plants?16:44;
      int l=std::max(0,x*Tile+8-radius),end=std::min(WorldPixelsW,x*Tile+8+radius);
      int start=std::max(0,y*Tile-4),stop=std::min(WorldPixelsH,y*Tile+28);
      for(int row=start;row<stop;++row)restore_ground(row*WorldPixelsW+l,end-l);
      dirty(l,start,end-l,stop-start);
    }
    previous[index]=uint8_t(stage);
  }
  void update(bool full) {
    diffuse=diffuse_sky();
    if(indoors(state.region))return;
    if(full)dirty(0,0,WorldPixelsW,WorldPixelsH);
    auto range=plot_range(state.region);
    for(int i=range.first;i<range.end;++i) {
      const auto& p=state.plots[i];
      uint8_t key=p.crop | (p.growth<<3) | (((state.sprinklers[i/8]>>(i%8))&1)<<7);
      if(full)previous[Plants+i]=key;
      else if(key!=previous[Plants+i]) {
        auto tile=plot_tile(i);
        observe(Plants+i,tile.x,tile.y,key,false);
      }
    }
    if(!state.region) {
      for(unsigned i=0;i<std::size(Obstacles);++i) {
        auto o=Obstacles[i];
        if(o.kind!=2)observe(i,o.x,o.y,farm_scene::obstacle_stage(state,i),full);
      }
    } else for(int i=0;i<WildTreeCount;++i) {
      auto t=WildTrees[i];
      if(unsigned(t.region)==state.region)
        observe(std::size(Obstacles)+i,t.x,t.y,state.wild_age[i],full);
    }
    if(right<=left || bottom<=top)return;
    // Reuse the queue before the camera pass. Reapplying overlapping strips
    // outside the patch is idempotent, including edits by another player.
    farm_scene::View view{};view.season=season();
    world_objects.build(state,view,{left-12,top-12,right-left+24,bottom-top+24});
    art::Raster ground{base,WorldPixelsW,WorldPixelsH};
    if(cached_light>0)ground.tint=&light_palette;
    shadow_source(ground);
    world_objects.shadows(ground,state,view,ShadowPass::Landscape);
    scene_targets_dirty=true;
    left=WorldPixelsW;top=WorldPixelsH;right=bottom=0;
  }
} landscape_shadows;
void draw_plots(bool restore) {
  bool dirty[PlotCount]{};
  auto range = plot_range(state.region);
  for (int index = range.first; index < range.end; ++index) {
    uint8_t visual = plot_visual(state.plots[index]);
    unsigned change = cached_plots[index] ^ visual;
    cached_plots[index] = visual;
    if (!restore || !change)
      continue;
    dirty[index] = true;
    if (change & 3) {
      auto center = plot_tile(index);
      for (int row = center.y - 1; row <= center.y + 1; ++row)
        for (int column = center.x - 1; column <= center.x + 1; ++column) {
          int neighbor = plot_index(column, row, state.region);
          if (neighbor >= 0)
            dirty[neighbor] = true;
        }
    }
  }
  auto visit_dirty = [&](auto operation) {
    for (int index = range.first; index < range.end; ++index) {
      if (!dirty[index])
        continue;
      auto tile = plot_tile(index);
      int left = tile.x * Tile;
      int top = tile.y * Tile;
      for (int row = top; row < top + Tile; ++row)
        operation(left, row, row * WorldPixelsW + left);
    }
  };
  if (restore) {
    int period = season();
    visit_dirty([&](int left, int row, int offset) {
      for (int pixel = 0; pixel < Tile; ++pixel)
        unlit_base[offset + pixel] = terrain_map.pixel(left + pixel, row, period);
    });
  }
  art::Raster ground{unlit_base, WorldPixelsW, WorldPixelsH};
  terrain::plots(ground, state, restore ? dirty : nullptr);
  if (restore)
    visit_dirty([](int left, int row, int offset) {
      restore_ground(offset,Tile);
      if(row%Tile==0)landscape_shadows.dirty(left,row,Tile,Tile);
    });
}

struct Ripple {
  int16_t left, row;
  uint16_t deep_water, span;
  bool clear_center;
};
Ripple ripples[35];
struct WaterArea {int left, top, width, height;};
constexpr WaterArea water_area(Region region) {
  switch (region) {
  case Region::Lake: return {55,68,268,255};
  case Region::Forest: return {34,12,50,338};
  case Region::Town: return {50,275,82,42};
  case Region::Orchard: return {371,163,64,41};
  default: return {24*Tile,14*Tile,88,110};
  }
}
void cache_ripples() {
  auto area=water_area(Region(state.region));
  for (unsigned index = 0; index < std::size(ripples); ++index) {
    auto &wave = ripples[index];
    wave.left = area.left + art::hash(index, 3) % area.width;
    wave.row = area.top + art::hash(index, 7) % area.height;
    int length = 3 + art::hash(index, 2) % 5;
    wave.span = (1u << length) - 1;
    wave.deep_water = 0;
    wave.clear_center = false;
    if ((state.region==unsigned(Region::Town)||state.region==unsigned(Region::Orchard)) && index>=9)
      continue;
    for (int offset = 0; offset < 13; ++offset) {
      int column = wave.left + offset;
      if (terrain_map.material(column, wave.row) == terrain::Pond &&
          terrain_map.distance(column, wave.row, true, 4) >= 4 &&
          unlit_base[wave.row * WorldPixelsW + column] == terrain_map.pixel(column, wave.row, season()))
        wave.deep_water |= 1u << offset;
    }
    // Only animate a reflection/rain ring if the entire footprint is
    // open water. In particular, reject the boards and mooring posts.
    if ((wave.deep_water & 0x7ffu) == 0x7ffu) {
      wave.clear_center=true;
      for(int y=wave.row-2;y<=wave.row+2;++y)for(int x=wave.left;x<=wave.left+10;++x)
        if(terrain_map.material(x,y)!=terrain::Pond ||
           unlit_base[y*WorldPixelsW+x]!=terrain_map.pixel(x,y,season()))wave.clear_center=false;
    }
  }
}
void draw_ripples(art::Raster &canvas) {
  for (unsigned index = 0; index < std::size(ripples); ++index) {
    const auto &wave = ripples[index];
    if (!wave.deep_water || wave.row < canvas.oy-2 || wave.row >= canvas.oy + canvas.h+2 ||
        wave.left >= canvas.ox + canvas.w || wave.left + 13 <= canvas.ox)
      continue;
    unsigned phase=animation+index*11;
    // Ping-pong the crest instead of snapping six pixels on wrap.
    unsigned offset=phase%12;
    unsigned visible=wave.deep_water & (wave.span << (offset<=6?offset:12-offset));
    while (visible) {
      int start = __builtin_ctz(visible);
      int count = __builtin_ctz(~(visible >> start));
      canvas.rect(wave.left + start, wave.row, count, 1, art::rgb(143, 196, 189));
      visible &= ~(((1u << count) - 1) << start);
    }
    if(wave.clear_center) {
      if(state.rain)art::fx::ring(canvas,wave.left+5,wave.row,phase%10,art::rgb(165,207,207));
      else art::fx::sparkle(canvas,wave.left+5,wave.row,phase%23,
            state.minute>=1080?art::rgb(175,217,239):art::rgb(223,244,210));
    }
  }
}
// World anchors keep the insects at their own flowerbeds as the camera pans.
void meadow_life(art::Raster &r) {
  if (state.rain || season()>1 || indoors(state.region) || in_mine(state)) return;
  constexpr Point sites[][4]={
    {{60,127},{141,288},{432,96},{372,331}},
    {{211,68},{335,223},{72,244},{450,145}},
    {{153,175},{194,308},{355,266},{445,162}},
    {{118,119},{141,306},{332,290},{414,157}},
    {},
    {{186,105},{374,143},{316,263},{201,305}}};
  if(state.region>=std::size(sites))return;
  constexpr int8_t arc[]={0,3,6,8,9,8,6,3,0,-3,-6,-8,-9,-8,-6,-3};
  bool dusk=state.minute>=1080 || state.minute<420;
  for(int i=0;i<4;++i) {
    auto p=sites[state.region][i];
    unsigned tick=animation+13*i;
    int x=p.x+arc[(tick/2)&15],y=p.y-15+arc[(tick/3+5)&15]/2+arc[tick&15]/3;
    if(x<camx-4||x>=camx+world_width()+4||y<camy-4||y>=camy+world_height()+4 ||
       (std::abs(x-state.px)<12 && std::abs(y-state.py+16)<20)) continue;
    if(dusk) {
      if(tick%21>12)continue;
      auto old=r.tint;r.tint=nullptr;
      art::fx::glow(r,x,y,5,art::rgb(197,223,78),4+std::min(int(tick%21),12-int(tick%21)));
      if(tick%21>3&&tick%21<10) {
        r.rect(x-1,y,3,1,art::rgb(171,201,85));
        r.rect(x,y-1,1,3,art::rgb(171,201,85));
      }
      r.rect(x,y,1,1,art::rgb(255,250,171));r.tint=old;
    } else {
      int span=1+int(tick%4==1)+2*int(tick%4==2);
      r.rect(x,y-1,1,3,art::Dark);
      for(int side:{-1,1}) {
        int wing=side<0?x-span:x+1;
        r.rect(wing,y-1,span,2,i%2?art::rgb(250,177,63):art::rgb(177,223,232));
        r.rect(wing+(side>0?span-1:0),y-2,1,2,art::Cream);
      }
    }
  }
}
void tint_base() {
  restore_ground(0,WorldPixelsW*WorldPixelsH);
  landscape_shadows.update(true);
}
void draw_base() {
  low_scenery.count = 0;
  art::Raster r{unlit_base, WorldPixelsW, WorldPixelsH};
  int se = season();
  if(in_mine(state)) {art::mine_floor_art(r,state.mine_depth);}
  else if(!indoors(state.region)) {
    int geometry=state.region+(state.story>=3?256:0);
    if (geometry != cached_geometry) {
      terrain_map.build(state);
      cached_geometry = geometry;
    }
    terrain_map.draw(r,se);
  }
  if (!state.region) {
    art::pond_garden(r,se,low_scenery);
  } else if (indoors(state.region)&&!in_mine(state)) {
    r.rect(0,0,512,384,art::rgb(65,63,47));
    art::world_room(r,state.region==unsigned(Region::SeedShop),state.region==unsigned(Region::Lodge),state.region>=unsigned(Region::SeedHome)?state.region-unsigned(Region::SeedHome):-1);
    if(state.region>=unsigned(Region::SeedHome))art::home_details(r,state.region-unsigned(Region::SeedHome));
    art::room_partitions(r,state.region);
  } else {
    if (state.region == uint8_t(Region::Forest)) {
      if (state.story>=3) art::pier(r,4*Tile+8,12*Tile+8);
      else {
        for (int side : {-1,1}) {
          int post=72+side*23;
          for (int offset : {-6,5}) {
            r.rect(post-2,199+offset,5,7,Border);
            r.rect(post-1,199+offset,3,5,art::Earth);
            r.rect(post-1,199+offset,3,2,art::Gold);
          }
          r.rect(post-4,197,9,3,art::Earth);
          r.rect(post-3,202,7,3,art::Earth);
        }
      }
    }
    if (state.region == uint8_t(Region::Lake)) {
      art::pier(r,22*Tile+8,12*Tile);
      low_scenery.add(sprites::cattails,331,176);
      low_scenery.add(sprites::cattails,354,224);
    }
  }
  if(!indoors(state.region)) {
    art::settlement_ground(r,state,low_scenery);
    if (plot_range(state.region).end) draw_plots(false);
    if(!in_mine(state)) cache_ripples();
  }
  for (const auto &portal : Portals)
    if (unsigned(portal.from)==state.region) {
      int x=portal.x*16+8,y=portal.y*16+8;
      if(indoors(state.region)) {
        int heading=portal_heading(portal);
        if(indoors(uint8_t(portal.to))&&(heading==1||heading==3)) {
          r.rect(x-5,y-22,11,27,art::Ink);r.rect(x-3,y-20,7,23,art::Earth);
          r.line(x,y-18,x,y+1,art::Gold);r.rect(x+(heading==1?-2:1),y-7,2,2,art::Cream);
          art::world_rug(r,x-12,y+3,24,8);
        } else if(!in_mine(state)&&heading==2)art::room_material(r,room_wall_sprites::Mat,x-13,y-10,26,12);
        else art::world_rug(r,x-14,y-4,28,11);
      }
    }
  tint_base();
  base_dirty = false;
}
void camera() {
  camx = std::clamp(int(state.px) - world_width() / 2, 0,
                    std::max(0, WorldPixelsW - world_width()));
  camy = std::clamp(int(state.py) - (world_height() - 8) / 2, 0,
                    std::max(0, WorldPixelsH - world_height()));
}
void scene() {
  auto tone=ambient_light(state);
  // The farmer carries a small pool of warm light after sundown. Preserve
  // colour contrast on the sprite without a post-process over the viewport.
  int lift=std::max(0,int(tone.amount)-76)*3/4;
  int light=tone.key();
  bool relight=light!=cached_light;
  if(light!=cached_light) {
    cached_light=light;
    if(light)light_palette.build([tone](uint16_t color){ return apply_light(color,tone); });
    if(lift) {
      Lighting near=tone;
      near.amount-=lift;
      farmer_palette.build([near](uint16_t color){return apply_light(color,near);});
    }
  }
  if (base_dirty)
    draw_base();
  else {
    if(plots_changed())draw_plots(true);
    if(relight || landscape_shadows.diffuse!=diffuse_sky())tint_base();
    else landscape_shadows.update(false);
  }
  camera();
  auto outside=indoors(state.region)?art::rgb(65,63,47):art::Sky;
  copy_background(base, WorldPixelsW, WorldPixelsH, camx, camy, cached_light>0?light_palette[outside]:outside);
  art::Raster r{framebuffer(), world_width(), world_height(), camx, camy};
  r.tint=cached_light>0?&light_palette:nullptr;
  profile(DrawStage::Ground);
  if (!indoors(state.region) && !in_mine(state))
    draw_ripples(r);
  farm_scene::View view{swing?action_direction:dir,
                        walking ? walk_frame(walk_distance) : 0,
                        int(swing),
                        swing ? action_tool : int(state.tool),
                        season(),
                        animation,
                        swing ? 0 : held_item(),
                        swing?action_grade:tool_grade(state,state.tool),
                        int(state.selected),
                        hit_obstacle,
                        hit_ms,
                        page == Page::Fishing};
  view.subminute_ms=clock_acc;
  view.tool_target=action_target;
  view.chop=chop;
  if(lift)view.farmer_light=&farmer_palette;
  farm_scene::RemoteFarmer peers[3];
  unsigned peer_count=0;
  auto &network=dewfield_net::room;
  if(network.active())for(unsigned id=0;id<dewfield_net::MaxPlayers;++id){
    auto p=network.interpolated(id);
    if(id==network.my_id||!p.active||p.region!=state.region||p.depth!=state.mine_depth)continue;
    peers[peer_count++]={int(p.x),int(p.y),int(p.dir),int(p.frame),int(p.swing),int(p.tool),int(p.item),int(p.grade),int(p.seed),int(id+1),{p.target_x,p.target_y,p.swing>0},int(p.appearance)};
  }
  view.farmers=peers;view.farmer_count=peer_count;
  profile(DrawStage::Water);
  world_objects.build(state, view, {camx, camy, world_width(), world_height()});
  world_objects.remote_farmers(view);
  scene_targets_dirty=false;
  profile(DrawStage::Queue);
  shadow_source(r);
  world_objects.shadows(r,state,view,indoors(state.region)?ShadowPass::All:ShadowPass::Live);
  if(lift>=8)art::fx::glow(r,state.px,state.py-5,19,art::rgb(255,193,93),lift/8);
  farm_fx::weather(r,state,animation,false);
  for(const auto& step:footprints)step.draw(r);
  profile(DrawStage::Shadows);
  int fx = state.px / 16 + (dir == 1) - (dir == 3),
      fy = state.py / 16 + (dir == 2) - (dir == 0);
  if (route) {
    fx = targetx;
    fy = targety;
  }
  int oi = state.region ? -1 : obstacle_index(fx, fy);
  if (route || plot_index(fx, fy, state.region) >= 0 ||
      (oi >= 0 && !state.cleared[oi])) {
    for (int dx : {0, 13})
      for (int dy : {0, 13}) {
        r.rect(fx * 16 + dx, fy * 16 + dy, 3, 1, art::Cream);
        r.rect(fx * 16 + dx + (dx ? 2 : 0), fy * 16 + dy, 1, 3, art::Cream);
      }
  }
  world_objects.objects(r, state, view, &low_scenery);
  meadow_life(r);
  if(deposit_ms) {
    int t=360-deposit_ms,xx=(int(state.px)*(360-t)+(ShippingX*16+8)*t)/360;
    int yy=((int(state.py)-36)*(360-t)+(ShippingY*16-6)*t)/360-t*(360-t)/5000;
    art::carry_item(r,xx,yy+31,deposited_item,state.selected);
  }
  profile(DrawStage::Bodies);
  farm_fx::weather(r,state,animation,true);
  for(const auto &effect:gather_effects)if(effect.remaining) {
    art::fx::harvest(r,effect.x,effect.y-18,800-effect.remaining);
    int x=effect.x-camx,y=effect.y-camy-24-int((800-effect.remaining)/45);
    if(x>=12 && x<world_width()-26 && y>=2 && y<world_height()-16) {
      item_icon(x-5,y+6,effect.item);
      char amount[16];std::snprintf(amount,sizeof(amount),"+%d",effect.count);
      text(x+6,y,amount,farm_palette::Highlight);
    }
  }
  profile(DrawStage::Effects);
  if(arrival_frame_pending){arrival_frame_pending=false;reset_frame_clock();}
}
void stop_motion() {
  world_touch={};
  butcher_pending=-1;combat_target=-1;
  route = false;
  moving = false;
  manual_step=false;
  walking = false;
  move_acc = 0;
  route_portal = -1;
  approaching_portal = false;
  state.px = state.px / 16 * 16 + 8;
  state.py = state.py / 16 * 16 + 8;
  stick = false;
  held_direction = -1;
  action_hold = false;
  repeat_use = false;
}
void prepare_arrival() {
  hit_ms=0;
  chop={};
  for(auto& step:footprints)step.remaining=0;
  // Old releases must not become a fresh tap on a different map. Preserve a
  // new DOWN after this point, with the new camera and picking geometry ready.
  touch_down=false;action_touch=false;drag_from=-1;drag_active=false;
  scene_targets_dirty=true;arrival_frame_pending=true;world_objects.count=0;
  camera();reset_frame_clock();
}
void open_page(Page p) {
  if(page==Page::Intro&&p!=Page::Intro){cancel_opening_image();base_dirty=true;}
  mine_letter=p==Page::Letter&&in_mine(state);
  cancel_tool();
  stop_motion();
  page = p;following_animal=-1;
  sound(dewfield_audio::Sfx::Menu);
  if(p==Page::Animal&&ranch_index>=0&&ranch_index<AnimalMax&&state.animals[ranch_index].kind)sound(dewfield_audio::Sfx(unsigned(dewfield_audio::Sfx::Chicken)+state.animals[ranch_index].kind-1));
  if(p==Page::Shipping){shipping_selection=state.active_slot<InventorySize?state.active_slot:0;shipping_page=shipping_selection/21;}
  selected_row = p==Page::Calendar?season_day(state.day)-1:0;
  if(p==Page::Collections)collection_category=0;
  if(p==Page::Ranch)ranch_page=std::min(ranch_page,std::max(0,(animal_count(state)-1)/3));
  if (p == Page::Bag) {
    bag_selection = state.active_slot < InventorySize ? state.active_slot : 0;
    bag_page=bag_selection/28;
    selected_row=-1;
  }
  redraw();
}
void open_collections(int category=0,int index=0,Page parent=Page::Guide) {
  open_page(Page::Collections);collection_category=category;selected_row=index;collection_parent=parent;
}
void talk_to(int npc) {
  if(npc<0||npc>=NpcCount)return;
  journey_region=following_npc=-1;open_page(Page::Dialogue);talking_npc=npc;
  dewfield_actions::chat(state,npc);bool personal=dewfield_actions::personal_event(state,npc);
  std::snprintf(letter,sizeof(letter),"%s",npc_line(state,npc,personal,english()));changed();
}
void feedback(Result result) {
  using Effect=dewfield_audio::Sfx;
  if(result==Result::Tilled)sound(Effect::Hoe);
  else if(result==Result::Watered)sound(Effect::Water);
  else if(result==Result::Refilled)sound(Effect::Refill);
  else if(result==Result::Planted)sound(Effect::Seed);
  else if(result==Result::Harvested||result==Result::Foraged||result==Result::MineForaged)sound(Effect::Harvest);
  else if(result==Result::Cleared||result==Result::Struck) {
    if(chop.side)sound(chop.felled?Effect::Timber:Effect::Axe);
    else if(state.tool==unsigned(Tool::Pick))sound(result==Result::Cleared?Effect::Crack:Effect::Pick);
    else sound(Effect::Hoe);
  }
  else if(result==Result::Attacked)sound(Effect::Sword);
  else if(result==Result::Ship)sound(Effect::Ship);
  switch (result) {
  case Result::Attacked:changed();return;
  case Result::Cooldown:return;
  case Result::NeedSword:msg("拿起短剑，或按SELECT切换","Equip the sword, or press SELECT");return;
  case Result::MineStairs:open_page(Page::MineStairs);return;
  case Result::MineLift:open_page(Page::MineLift);return;
  case Result::MineChest:open_page(Page::MineChest);return;
  case Result::MineForaged:repeat_use=false;action_hold=false;msg("拾起洞穴作物，拿起可恢复体力和生命","Cave forage collected. Food restores energy and health");changed();return;
  case Result::Ranch: open_ranch();return;
  case Result::Animal: {
    int i=following_animal>=0?following_animal:animal_at(state,targetx,targety);
    if(i>=0){ranch_index=i;open_page(Page::Animal);}return;
  }
  case Result::Sleep:
    open_page(Page::Sleep);
    return;
  case Result::Shop:
    open_page(Page::Shop);
    return;
  case Result::Talk: {
    uint32_t before = state.quests; // quest has already been evaluated by act()
    (void)before;
    open_page(Page::Letter);
    const char *cn =
        state.quests == 0 ? "想尝尝你的新鲜蔬菜！\n收获 3 份作物，奖励 60 金。"
        : state.quests == 1
            ? "农场越来越有生气了。\n累计出货 120 金，奖励 100 金。"
        : state.quests == 2
            ? "可以帮我带 3 条鲜鱼吗？\n交付后奖励 140 金。"
            : "谢谢你，让晴露谷热闹起来！\n去田里享受慢慢生长的日子吧。";
    const char *en =
        state.quests == 0   ? "Harvest 3 crops.\nReward: 60 gold."
        : state.quests == 1 ? "Earn 120 gold from shipping.\nReward: 100 gold."
        : state.quests == 2 ? "Bring me 3 fresh fish.\nReward: 140 gold."
                            : "Thank you for helping our village!";
    std::snprintf(letter, sizeof(letter), "%s", tr(en, cn));
    changed();
    return;
  }
  case Result::Fish:
    open_page(Page::Fishing);
    action_tool = 6;
    swing = art::tool_anim::duration(6);
    action_direction=dir;action_grade=0;
    if(dewfield_net::room.active()){dewfield_net::room.local(dewfield_net::Op::FishBegin);fishing=dewfield_net::room.farmers[dewfield_net::room.my_id].fishing;}else fishing.begin(state);
    changed();
    return;
  case Result::NoBait:msg("需要鱼饵：种子铺可购买，每次抛竿消耗一份", "Buy bait at the seed shop; each cast uses one");return;
  case Result::FullFish:
    msg("鲜鱼已经装满，先出货或交付委托吧", "Fish stack full. Ship or deliver some first");
    return;
  case Result::Tilled:
    msg("松软的土地，准备播种", "Soil ready for seeds");
    break;
  case Result::Planted:
    msg("种下了！每天记得浇水", "Planted! Water it daily");
    break;
  case Result::Watered:
    msg("浇水完成", "Watered");
    break;
  case Result::Harvested:
    msg("收获了！放进出货箱吧", "Harvested! Use shipping crate");
    break;
  case Result::Struck: {
    char cn[80], en[80];
    int wi=wild_tree_at(state,resource_x,resource_y),oi=ore_at(state,resource_x,resource_y);
    int hits=wi>=0?wild_hits(state,wi):oi>=0?ore_hits(state,oi):strikes_left(state,hit_obstacle,Tool(state.tool));
    std::snprintf(cn, sizeof(cn), "还需 %d 次，继续挥动工具", hits);
    std::snprintf(en, sizeof(en), "%d swings left", hits);
    msg(cn, en);
    break;
  }
  case Result::Cleared:
    if(in_mine(state))msg("矿石已收入背包","Ore collected into your bag");else if(state.region)msg("木材已收好，树桩会重新萌芽","Wood collected. The stump will sprout again");else msg("收集材料，腾出新田地", "Materials collected");
    break;
  case Result::NoSeeds:
    msg("种子用完了，去商店补货", "Buy more seeds at the shop");
    break;
  case Result::NoEnergy:
    msg("体力不足，回小屋睡一觉吧", "Low energy. Rest at home");
    break;
  case Result::NoWater:
    msg("水壶空了，去井边或池塘补水", "Refill at the well or pond");
    break;
  case Result::Refilled:
    msg("清水已装满", "Water refilled");
    break;
  case Result::NotReady:
    if(in_mine(state))msg("碎3处矿石或击败2只怪物，寻找梯子","Break 3 ore nodes or defeat 2 foes to find stairs");else msg("还在生长，浇水后睡一觉", "Still growing. Water and rest");
    break;
  case Result::Blocked:
    msg("树用斧头，石头用镐，杂草用锄头",
        "Axe: trees. Pick: rocks. Hoe: weeds");
    break;
  case Result::Ship:
    msg("出货已入箱，明早收到货款", "Shipped! Paid tomorrow morning");
    break;
  default:
    return;
  }
  if(result==Result::NoEnergy||result==Result::NoWater||result==Result::NoSeeds) {
    action_hold=false;cancel_tool();changed();return;
  }
  action_tool = result == Result::Harvested||result==Result::Refilled ? 3 : result==Result::Planted?1:state.tool;
  if(!committing_tool) {
    swing = art::tool_anim::duration(action_tool, tool_grade(state,action_tool));
    action_direction=dir;action_grade=tool_grade(state,action_tool);
    moving=walking=false;move_acc=0;
  }
  if (result == Result::NoEnergy || result == Result::NoWater ||
      result == Result::NoSeeds)
    action_hold = false;
  changed();
}
void action(int x, int y) {
  if (swing&&!committing_tool)
    return;
  bool cave_interaction=in_mine(state)&&((cave_forage_at(state,x,y)>=0&&mob_at(state,x,y)<0)||(x==16&&y==2)||(x==25&&y==17&&mob_at(state,x,y)<0));
  if(in_mine(state)&&Tool(state.tool)==Tool::Sword&&!cave_interaction){x=state.px/16+(dir==1)-(dir==3);y=state.py/16+(dir==2)-(dir==0);}
  if(!committing_tool) {
    auto tool=Tool(state.tool);
    if(tool==Tool::Hoe||tool==Tool::Axe||tool==Tool::Pick||tool==Tool::Water||tool==Tool::Sword) {
      State preview=state;auto result=act(preview,x,y);
      if(result==Result::Tilled||result==Result::Watered||result==Result::Struck||result==Result::Cleared||result==Result::Attacked) {
        action_tool=state.tool;action_grade=tool_grade(state,state.tool);action_direction=dir;
        action_target={x*16+8,y*16+8-art::tool_anim::surface_offset(action_tool),true};pending_tool={x,y,true};
        swing=art::tool_anim::duration(action_tool,action_grade);
        moving=walking=false;move_acc=0;redraw();return;
      }
    }
    action_target={x*16+8,y*16+8,true};
  }
  if(!state.region&&x==ShippingX&&y==ShippingY){open_page(Page::Shipping);return;}
  if(!state.region&&animal_at(state,x,y)>=0){ranch_index=animal_at(state,x,y);bool confirm=butcher_pending==ranch_index;open_page(confirm?Page::Butcher:Page::Animal);return;}
  uint32_t oldq = state.quests;bool had_sword=state.sword_owned;
  int cave_item=0;int cave=cave_forage_at(state,x,y);if(cave>=0)cave_item=cave_forage_item(state,cave);
  int npc = npc_at(state, x, y);
  int offered_item=held_item();
  int crop=plot_index(x,y,state.region),forage=forage_at(state,x,y);
  int gathered_item=crop>=0&&state.plots[crop].crop?11+state.plots[crop].crop:
    forage>=0?Foraging[forage].item:0;
  unsigned old_count=item_count(state,gathered_item);
  bool was_known=discovered_item(state,gathered_item);
  const Portal *crossing=portal_at(state,x,y);
  int old_tree=-1;
  if(state.tool==unsigned(Tool::Axe)) {
    int i=state.region?wild_tree_at(state,x,y):obstacle_index(x,y);
    if(i>=0)old_tree=state.region?wild_stage(state,i):tree_stage(state,i);
  }
  auto res = in_mine(state)&&committing_tool&&action_tool==7?dewfield_actions::mine_strike(state,x,y):dewfield_actions::act(state, x, y);
  if(res==Result::Harvested || res==Result::Foraged)
    gather_effect(x,y,gathered_item,int(item_count(state,gathered_item)-old_count));
  if(res==Result::MineForaged)gather_effect(x,y,cave_item,1);
  if(res==Result::Ship){deposited_item=offered_item;deposit_ms=360;}
  if (res == Result::Travel) {
    sound(dewfield_audio::Sfx::Door);
    if(crossing)dir=arrival_heading(*crossing);
    for(auto &effect:gather_effects)effect.remaining=0;
    stop_motion();
    swing = 0;
    hit_ms = 0;
    base_dirty = true;
    move_acc = 0;
    page = Page::Farm;
    prepare_arrival();
    msg(region_name(Region(state.region)),
        region_name(Region(state.region), true));
    changed();
    if (journey_region >= 0) {
      int region = journey_region;
      journey_region = -1;
      go_to(Region(region), journey_x, journey_y, journey_use);
    }
    if(in_mine(state)&&!had_sword){std::snprintf(letter,sizeof(letter),"%s",tr("Alan left you a short sword.\nSELECT swaps sword and pick.\n3 ore nodes or 2 foes: stairs.\nRed flash: dodge. Food heals.\nUse the upper lift to leave.","阿岚留下了一把短剑。\nSELECT切换镐和剑。\n碎3矿或胜2怪，就能找到梯子。\n红光提示攻击，食物可回血。\n上方升降梯可随时返回林间。"));open_page(Page::Letter);}
    return;
  }
  if (res == Result::Dialogue) {
    talk_to(npc);
    return;
  }
  if (res == Result::Locked) {
    journey_region = -1;
    msg("旧桥断了，打开手册查看修桥目标",
        "Bridge broken. Check your story journal");
    return;
  }
  if (res == Result::Foraged) {
    msg(was_known?"拾起了路边的物资，明天再来看看":"新发现已收进收藏册！",was_known?"Supplies gathered. More tomorrow":"New discovery in your collection!");
    changed();
    return;
  }
  if(res==Result::Calendar || res==Result::Forecast || res==Result::EmptyShipping) {
    open_page(res==Result::Calendar?Page::Calendar:res==Result::Forecast?Page::Forecast:Page::Shipping);return;
  }
  if(res==Result::Closed) {msg("尚未营业：种子铺 09–17，周三休息；会馆 08–20","Closed: seeds 09-17, Wed off; lodge 08-20");return;}
  if(res==Result::WrongSeason) {msg("非当季种子可在果园西南种植","Try the southwest orchard plot");return;}
  if (res == Result::Orders || res == Result::Kitchen) {
    open_page(res == Result::Orders ? Page::Orders : Page::Kitchen);
    return;
  }
  if (state.quests != oldq)
    msg("委托完成！奖励已到账", "Quest complete! Reward received");
  if (res == Result::Struck || res == Result::Cleared) {
    resource_x=x;resource_y=y;int wi=wild_tree_at(state,x,y),oi=ore_at(state,x,y);
    hit_obstacle=wi>=0?32+wi:oi>=0?96+oi:obstacle_index(x,y);
    hit_ms=art::fx::Chop::Lifetime;
    chop={};
    if(old_tree>=0) {
      int heading=committing_tool?action_direction:dir;
      chop.side=heading==1?1:heading==3?-1:((x+y)&1?1:-1);
      chop.felled=old_tree==2 && res==Result::Cleared;
    }
  }
  feedback(res);
  if(res==Result::Harvested&&!was_known)msg("首次收获！收藏册已记录这种作物", "First harvest! Added to your collection");
}
void begin_route(int x, int y, bool use) {
  if (x < 0 || y < 0 || x >= MapW || y >= MapH)
    return;
  combat_target=-1;route = true;manual_step=false;
  route_action = use;
  targetx = x;
  targety = y;
  route_portal=-1;approaching_portal=false;
  if(const auto*p=portal_at(state,x,y)) {
    route_portal=int(p-Portals);approaching_portal=true;
    auto front=portal_approach(*p);targetx=front.x;targety=front.y;
    route_action=false;
  }
  redraw();
}
void facing_action() {
  if (page != Page::Fishing && swing)
    return;
  if (page == Page::Fishing) {
    if(fishing.phase==FishingSession::Phase::Caught || fishing.phase==FishingSession::Phase::Escaped) {
      if(state.bait && state.energy && state.fish<999 && dewfield_actions::spend_energy(state,4)) {
        feedback(Result::Fish);
      } else {page=Page::Farm;msg("先整理背包或吃点东西，再来钓鱼吧", "Ship your catch or eat before fishing again");}
    } else {
      bool caught;
      if(dewfield_net::room.active()){dewfield_net::room.farmers[dewfield_net::room.my_id].fishing=fishing;caught=dewfield_net::room.local(dewfield_net::Op::FishPress,0,0,fishing.elapsed);fishing=dewfield_net::room.farmers[dewfield_net::room.my_id].fishing;}else caught=fishing.press(state);
      if(caught)changed();else redraw();
    }
    return;
  }
  // Walkable pickups and ladders remain usable after stepping onto them.
  if(in_mine(state)) {
    int tx=state.px/16,ty=state.py/16;
    bool stairs=tx==25&&ty==17&&(state.mine_depth<30?ladder_ready(state):!state.mobs[5].hp);
    if(cave_forage_at(state,tx,ty)>=0||stairs){action(tx,ty);return;}
  }
  int front_x=state.px/16+(dir==1)-(dir==3),front_y=state.py/16+(dir==2)-(dir==0);
  if(!state.region&&front_x==ShippingX&&front_y==ShippingY) {action(front_x,front_y);return;}
  if (food_energy(held_item())) {
    food_item=held_item();open_page(Page::Eat);selected_row=1;return;
  }
  if (held_item() >= 12&&held_item()!=37) {
    msg("物品可出货，材料可用于制作",
        "Ship produce; use materials for crafting");
    return;
  }
  int x = state.px / 16 + (dir == 1) - (dir == 3),
      y = state.py / 16 + (dir == 2) - (dir == 0);
  action(x, y);
}
void interact_facing() {
  if(swing)return;
  int x=state.px/16+(dir==1)-(dir==3),y=state.py/16+(dir==2)-(dir==0);
  int npc=npc_at(state,x,y);
  if(npc<0)npc=npc_at(state,state.px/16,state.py/16);
  if(npc>=0){auto p=npc_pose(state,npc,clock_acc);talk_to(npc);if(page==Page::Dialogue&&held_item()>=8)selected_row=1;return;}
  if(!state.region){int id=animal_at(state,x,y);if(id<0)id=animal_at(state,state.px/16,state.py/16);if(id>=0){ranch_index=id;open_page(Page::Animal);return;}}
  if(portal_at(state,x,y)||ground(state,x,y)==Ground::Wall||ground(state,x,y)==Ground::Water||forage_at(state,x,y)>=0||!state.region&&x==RanchX&&y==RanchY||in_mine(state))action(x,y);
  else msg("B互动：对准村民、动物或建筑；A使用或食用","Face a person, animal or building: B interacts; A uses or eats");
}
void navigate(int d) {
  following_animal=-1;
  butcher_pending=-1;combat_target=-1;
  if(swing)return;
  journey_region = following_npc = -1;
  route = false;
  route_portal=-1;approaching_portal=false;
  if (moving)
    return;
  dir = d;
  if(const auto*p=portal_at(state,state.px/16,state.py/16);
     p && d==portal_heading(*p)) {
    action(p->x,p->y);return;
  }
  int x = state.px / 16 + (d == 1) - (d == 3),
      y = state.py / 16 + (d == 2) - (d == 0);
  if (walkable(state, x, y)) {
    stepx = x * 16 + 8;
    stepy = y * 16 + 8;
    moving = true;
    manual_step=true;
  }
  redraw();
}
void sleep_now(bool forced = false) {
  if(dewfield_net::room.guest()){msg("请让主持设备回家休息，大家一起迎接明天","Ask the host to rest and start the next day");return;}
  cancel_tool();
  for(auto &effect:gather_effects)effect.remaining=0;
  morning_gold = farm::sleep(state,forced);
  state.region = uint8_t(Region::Home);
  state.px = 16 * 16 + 8;
  state.py = 17 * 16 + 8;
  state.visited |= 1u << state.region;
  journey_region = -1;
  base_dirty = true;
  page = Page::Morning;
  prepare_arrival();
  clock_acc = 0;
  changed();
}
int panel_left() { return (WIDTH - 228) / 2; }
int panel_top() { return (HEIGHT - 210) / 2; }
void tool_icon(int x, int y, int which, bool active) {
  const sprites::Sprite *icons[] = {
      &sprites::hoe, &sprites::seeds, &sprites::can, &sprites::basket,
      &sprites::axe, &sprites::pick,  &sprites::rod,&sprites::mine_sword_icon};
  auto &s = *icons[which];
  pocket::sprite(x - s.w / 2, y - s.h / 2, s);
  if ((which == 4 || which == 5) && state.tool_grade[which]) {
    uint16_t metal = state.tool_grade[which] == 1 ? art::rgb(190, 118, 66)
                                                  : art::rgb(191, 210, 203);
    rect(x + 5, y - 9, 4, 4, metal);
    rect(x + 5, y - 9, 3, 1, art::Cream);
  }
  (void)active;
}
void item_label(char *b, size_t n, int item, bool quantity = true) {
  if (!item) {
    std::snprintf(b, n, "%s", tr("Empty hands", "空手"));
    return;
  }
  if (item <= 7 && item != 2) {
    int t = item - 1, grade = state.tool_grade[t];
    std::snprintf(b, n, "%s%s",
                  grade == 1   ? tr("Copper ", "铜")
                  : grade == 2 ? tr("Iron ", "铁")
                               : "",
                  english() ? tool_en[t] : tool_cn[t]);
    return;
  }
  if(item==37){std::snprintf(b,n,"%s",state.sword_grade==2?tr("Iron blade","铁刃短剑"):state.sword_grade?tr("Copper-hilt sword","铜柄短剑"):tr("Old short sword","旧短剑"));return;}
  int seed = item == 2                 ? state.selected
             : item >= 8 && item <= 11 ? item - 8
                                       : -1;
  const char *name = seed >= 0    ? tr(Crops[seed].en, Crops[seed].cn)
                     : item <= 15 ? tr(Crops[item - 12].en, Crops[item - 12].cn)
                     : item == 16 ? tr("Fish", "鲜鱼")
                     : item == 17 ? tr("Wood", "木材")
                     : item == 18 ? tr("Stone", "石料")
                                  : item==46?tr("Bait","鱼饵"):item==47?tr("Waterway trash","水域垃圾"):item>=38?mineral_name(item,english()):item>=29?animal_good(item,english()):item>=24?seasonal_name(item,english()):tr(Foods[item - 19].en, Foods[item - 19].cn);
  unsigned count = seed >= 0 ? state.seeds[seed] : item_count(state, item);
  std::snprintf(b, n, "%s%s", name, seed >= 0 ? tr(" seeds", "种子") : "");
  if (quantity) {
    char label[72];
    std::snprintf(label, sizeof(label), "%s x%u", b, count);
    std::snprintf(b, n, "%s", label);
  }
}
void item_icon(int x, int y, int item) {
  if (!item)
    return;
  if(item==37){tool_icon(x,y,7,false);return;}
  if (item <= 7) {
    tool_icon(x, y, item - 1, false);
    return;
  }
  if (item <= 11) {
    auto &pouch = sprites::seed_pouch;
    pocket::sprite(x - pouch.w/2, y + 6 - pouch.h, pouch);
    constexpr uint16_t accents[] = {
        art::rgb(224, 183, 139), art::rgb(197, 151, 76), art::rgb(205, 83, 42),
        art::rgb(224, 142, 45)};
    rect(x + 1, y - 3, 3, 2, accents[item - 8]);
  } else { IconCanvas c; art::food(c, x, y + 6, item); }
}
void inventory_item(farm_ui::Rect cell, int item) {
  bool stack = item >= 8 && item != 37;
  // The 12px number glyphs have two blank rows above and below their ink.
  // Leave one blank pixel between the icon and the eight rows of digits.
  int baseline = cell.y + cell.h - 10;
  item_icon(cell.center_x(), stack ? baseline - 7 : cell.y + 12, item);
  if (stack) {
    char count[16];
    std::snprintf(count, sizeof(count), "%u", item_count(state, item));
    int w = text_width(count);
    text(cell.x + cell.w - w - 2, baseline - 2, count, Text);
  }
}
void inventory_cell(farm_ui::Rect cell, int slot, bool bag) {
  int item = state.slots[slot];
  bool active = slot == state.active_slot;
  rounded_rect(cell.x, cell.y, cell.w, cell.h,
               active ? farm_palette::Brass : farm_palette::Frame);
  rounded_rect(cell.x + 1, cell.y + 1, cell.w - 2, cell.h - 2,
               active              ? farm_palette::Selected
               : slot < HotbarSize ? farm_palette::Soft
                                   : farm_palette::Paper);
  if (bag && slot == bag_selection)
    outline(cell.x + 1, cell.y + 1, cell.w - 2, cell.h - 2, Sage);
  if (drag_active && drag_from == slot)
    return;
  inventory_item(cell,item);
}
void drag_overlay() {
  if (!drag_active || drag_from < 0)
    return;
  int x = std::clamp(drag_x, 14, WIDTH - 14),
      y = std::clamp(drag_y, 14, HEIGHT - 14);
  rounded_rect(x - 13, y - 14, 27, 28, farm_palette::Shadow);
  rounded_rect(x - 13, y - 15, 26, 27, farm_palette::Selected);
  item_icon(x, y - 2, state.slots[drag_from]);
}
void setting_action(int index) {
  if (index == 0)
    state.show_joystick = !state.show_joystick;
  if (index == 1)
    state.show_action = !state.show_action;
  if (index == 2) {
    state.music = !state.music;
    music_enabled(state.music);effects_enabled(state.sound_effects);
  }
  if (index == 3)
    state.auto_run = !state.auto_run;
  if (index == 4)
    switch_language();
  if(index==6){choose_character();return;}
  if(index==5){state.sound_effects=!state.sound_effects;effects_enabled(state.sound_effects);}
  changed();
}
void cycle_seeds() {
  for(int next=1;next<=4;++next) {
    int seed=(state.selected+next)%4;
    if(state.seeds[seed]){equip_item(state,8+seed);changed();return;}
  }
  select_slot(state,-1);changed();
}
void tool_upgrade_action() {
  int item = state.slots[bag_selection];
  if (item != 5 && item != 6)
    return;
  if (dewfield_actions::upgrade_tool(state, Tool(item - 1)))
    msg("工具升级完成", "Tool upgraded");
  else
    msg("金币、木材或石料不足", "Need more gold, wood or stone");
  changed();
}
int wrapped(const char *source, char lines[][128], int max_lines, int width) {
  int row = 0, len = 0, used = 0;
  lines[0][0] = 0;
  while (*source && row < max_lines) {
    if (*source == '\n') {
      source++;
      lines[row][len] = 0;
      if (++row == max_lines)
        break;
      len = used = 0;
      lines[row][0] = 0;
      continue;
    }
    if (static_cast<unsigned char>(*source) < 128 && *source != ' ') {
      const char *end = source;
      while (*end && *end != ' ' && *end != '\n' &&
             static_cast<unsigned char>(*end) < 128)
        ++end;
      int word = int(end - source) * 6;
      if (used && word <= width && used + word > width) {
        lines[row][len] = 0;
        if (++row == max_lines)
          break;
        len = used = 0;
        lines[row][0] = 0;
      }
    }
    const char *start = source;
    pocket_ui::next_utf8(source);
    int bytes = int(source - start);
    char one[5]{};
    std::memcpy(one, start, bytes);
    int advance = text_width(one);
    if (used + advance > width) {
      lines[row][len] = 0;
      if (++row == max_lines)
        break;
      len = used = 0;
      lines[row][0] = 0;
    }
    if (!used && *start == ' ')
      continue;
    if (len + bytes >= 127)
      break;
    std::memcpy(lines[row] + len, start, bytes);
    len += bytes;
    lines[row][len] = 0;
    used += advance;
  }
  return std::min(row + 1, max_lines);
}
void fit_text(int x, int y, const char *s, int width, uint16_t color = Text) {
  char b[128]{};
  int n = 0, used = 0;
  if (text_width(s) <= width) {
    text(x, y, s, color);
    return;
  }
  while (*s) {
    const char *at = s;
    pocket_ui::next_utf8(s);
    int bytes = int(s - at);
    char one[5]{};
    std::memcpy(one, at, bytes);
    int w = text_width(one);
    if (used + w + 12 > width || n + bytes >= 120)
      break;
    std::memcpy(b + n, at, bytes);
    n += bytes;
    used += w;
  }
  std::memcpy(b + n, "…", 4);
  text(x, y, b, color);
}
void paragraph(int x, int y, const char *s, int width, int max_lines,
               uint16_t color = Text) {
  char lines[6][128]{};
  int n = wrapped(s, lines, std::min(max_lines, 6), width);
  for (int i = 0; i < n; ++i)
    text(x, y + i * 15, lines[i], color);
}
void coin(int x, int y) {
  rounded_rect(x, y, 7, 7, art::rgb(153, 105, 45));
  rounded_rect(x + 1, y, 5, 6, art::Gold);
  rect(x + 2, y + 1, 2, 3, art::Cream);
}
void weather_icon(int x, int y) {
  if(state.weather==unsigned(Weather::Snow)) {
    line(x+7,y,x+7,y+12,art::Water);line(x+1,y+6,x+13,y+6,art::Water);
    line(x+3,y+2,x+11,y+10,art::Water);line(x+3,y+10,x+11,y+2,art::Water);
  } else if(state.weather==unsigned(Weather::Wind)) {
    for(int i=0;i<3;++i)line(x,y+i*4+2,x+12-i*2,y+i*4+2,Sage);
  } else if (state.rain) {
    rounded_rect(x, y + 2, 14, 6, art::rgb(139, 165, 158));
    rounded_rect(x + 3, y, 8, 7, art::rgb(183, 199, 178));
    for (int i = 0; i < 3; ++i)
      line(x + 3 + i * 4, y + 10, x + 2 + i * 4, y + 12,
           art::rgb(79, 137, 151));
  } else {
    rounded_rect(x + 4, y + 3, 7, 7, art::Gold);
    rect(x + 6, y, 2, 2, art::Gold);
    rect(x + 6, y + 11, 2, 2, art::Gold);
    rect(x + 1, y + 5, 2, 2, art::Gold);
    rect(x + 12, y + 5, 2, 2, art::Gold);
    rect(x + 5, y + 4, 2, 2, Paper);
  }
}
int caption_width() {
  char b[80];
  item_label(b, sizeof(b), held_item());
  return std::clamp(text_width(b) + 18 + (food_energy(held_item())?text_width(tr(" · Tap to eat"," · 点此食用")):0), 66, 146);
}
farm_scene::Rect scene_bounds(farm_ui::Rect b) {
  const int x = scene_x(b.x), y = scene_y(b.y);
  return {x, y, scene_x(b.x + b.w) - x, scene_y(b.y + b.h) - y};
}
bool caption_over_entry() {
  if(!farm::walls::front_exit(state.region))return false;
  auto b=layout().caption(caption_width());const auto&door=farm::walls::FrontDoor;
  auto chip = scene_bounds(b);
  chip.x += camx; chip.y += camy;
  // The illustrated front facade has windows as well as the entrance. Keep
  // the passive item label off that frame instead of obscuring either one.
  return chip.intersects({door.x,door.y,door.w,door.h})||chip.intersects({104,334,304,40});
}
struct Notice {
  farm_ui::Rect box{};
  char lines[2][128]{};
  int count = 0;
};
Notice notice() {
  Notice n;
  if (!toast_ms && (!route || world_touch.active))
    return n;
  const char *s =
      toast_ms ? toast : tr("Walking to destination…", "正在前往目的地…");
  int margin = layout().round_hud()?64:12;
  n.count = wrapped(s, n.lines, 2, WIDTH - margin - 26);
  int width = 0;
  for (int i = 0; i < n.count; ++i)
    width = std::max(width, text_width(n.lines[i]));
  int w = std::clamp(width + 24, 80, WIDTH - margin), h = n.count * 13 + 8,
      x = (WIDTH - w) / 2, y = layout().round_hud()?(in_mine(state)?135:108):70;
  farm_scene::Rect actor{int(state.px) - camx - 11, int(state.py) - camy - 34,
                         22, 37};
  if (actor.intersects(scene_bounds({x, y, w, h})))
    y = layout().belt().y - h - 2;
  n.box = {x, y, w, h};
  return n;
}
int hud_opacity(farm_ui::Rect box,int normal=8) {
  int height=carrying_item(held_item())?54:33;
  farm_scene::Rect actor{int(state.px)-camx-12,int(state.py)-camy-height,24,height+3};
  return actor.intersects(scene_bounds(box))?std::min(normal,3):normal;
}
struct HudLayer {
  explicit HudLayer(farm_ui::Rect box,int normal=8) {
    begin_hud(box.x-4,box.y-4,box.w+8,box.h+9,hud_opacity(box,normal));
  }
  ~HudLayer(){end_hud();}
};
void notification() {
  auto n = notice();
  if (!n.count)
    return;
  auto r = n.box;
  HudLayer layer(r);
  panel(r.x, r.y, r.w, r.h);
  rect(r.x + 5, r.y + 5, 2, n.count * 13 - 1, Sage);
  for (int i = 0; i < n.count; ++i)
    text(r.x + 12, r.y + 3 + i * 13, n.lines[i], Text);
}
void hud() {
  auto ui = layout();
  auto calendar = ui.calendar();
  {
  HudLayer layer(calendar);
  panel(calendar.x, calendar.y, calendar.w, calendar.h);
  char b[96];
  std::snprintf(b, sizeof(b), "%s %u",
                english() ? seasons_en[season()] : seasons_cn[season()],
                season_day(state.day));
  int date_y = calendar.y + (ui.north_field ? 6 : 4);
  if (ui.north_field && english())
    std::snprintf(b,sizeof(b),"%.2s %u",seasons_en[season()],season_day(state.day));
  text(calendar.x+6, date_y, b, Text);
  std::snprintf(b, sizeof(b), "%02u:%02u", (state.minute / 60) % 24,
                state.minute % 60);
  text(calendar.x + calendar.w - 6 - text_width(b), date_y, b, Muted);
  if (!ui.north_field) {
    coin(calendar.x+7, calendar.y+21);
    std::snprintf(b, sizeof(b), "%u G", state.gold);
    text(calendar.x+18, calendar.y+18, b, Text);
    weather_icon(calendar.x+85, calendar.y+17);
  }
  }
  char b[96];
  const farm_ui::Icon icons[] = {farm_ui::Icon::Backpack,
                                 farm_ui::Icon::Journal, farm_ui::Icon::Pause};
  for (int i = 0; i < 3; ++i) {
    HudLayer layer(ui.header_button(i));
    icon_button(ui.header_button(i), icons[i]);
  }
  if (state.region) {
    auto region=ui.region_label();
    HudLayer layer(region);
    panel(region.x,region.y,region.w,region.h);
    if(in_mine(state)){char label[96];std::snprintf(label,sizeof(label),english()?"%s %uF":"%s %u层",mine_theme(state.mine_depth,english()),state.mine_depth);fit_text(region.x+6,region.y+3,label,100,Sage);}
    else fit_text(region.x+6,region.y+3,region_name(Region(state.region), english()),100,Sage);
  }
  auto vitals = ui.vitals();
  {
  HudLayer layer(vitals);
  panel(vitals.x, vitals.y, vitals.w, vitals.h);
  for (int row = 0; row < 2; ++row) {
    int y = vitals.y + (ui.north_field ? 3 + row * 10 : 4 + row * 12), x = vitals.x + 6;
    if (row == 0) {
      rect(x, y + 3, 5, 3, Sage);
      rect(x + 2, y + 1, 4, 3, Sage);
      line(x, y + 7, x + 5, y + 1, art::Leaf);
    } else if(in_mine(state)){rect(x,y+2,3,3,art::rgb(185,95,71));rect(x+4,y+2,3,3,art::rgb(185,95,71));rect(x+1,y+4,5,2,art::rgb(185,95,71));rect(x+2,y+6,3,1,art::rgb(185,95,71));}
    else {
      rect(x + 2, y + 1, 2, 2, art::rgb(94, 150, 164));
      rect(x + 1, y + 3, 4, 4, art::rgb(94, 150, 164));
      rect(x + 2, y + 4, 1, 2, Paper);
    }
    int amount = row ? (in_mine(state)?state.health:state.water) : state.energy,
        maximum = row ? (in_mine(state)?100:state.capacity) : 100;
    rect(x + 10, y + 3, 33, 5, farm_palette::Frame);
    rect(x + 11, y + 4, 31, 3, Soft);
    if (amount)
      rect(x + 11, y + 4, std::max(1, 31 * amount / maximum), 3,
           row ? (in_mine(state)?art::rgb(185,95,71):farm_palette::Water) : state.energy<20?art::rgb(181,83,53):farm_palette::Sage);
    if (ui.north_field) continue;
    std::snprintf(b, sizeof(b), "%u", amount);
    text(vitals.x + vitals.w - 7 - text_width(b), y - 1, b,
         row ? (in_mine(state)?art::rgb(185,95,71):farm_palette::Water) : Sage);
  }
  }
  if(in_mine(state))for(int i=0;i<5;++i) {
    auto q=mine_quick(i);HudLayer layer(q,6);
    if(i==2)icon_button(q,farm_ui::Icon::Journal);
    else {
      button(q.x,q.y,q.w,q.h,"",i<2&&state.tool==(i?7:5));
      if(i<2)tool_icon(q.center_x(),q.center_y(),i?7:5,false);
      else {IconCanvas c;if(i==3)art::mine_ladder(c,q.center_x(),q.y+20,true,state.mine_depth==30?!state.mobs[5].hp:ladder_ready(state));else {int food=mine_food_item(state);art::food(c,q.center_x(),q.y+20,food?food:43);}}
    }
  }
  auto belt = ui.belt();
  {
  HudLayer layer(belt);
  panel(belt.x, belt.y, belt.w, belt.h);
  for (int i = 0; i < HotbarSize; ++i)
    inventory_cell(ui.tool(i), i, false);
  }
  if (!toast_ms && !route && !caption_over_entry()) {
    auto label = ui.caption(caption_width());
    HudLayer layer(label);
    panel(label.x, label.y, label.w, label.h);
    char name[80];item_label(name,sizeof(name),held_item());
    std::snprintf(b,sizeof(b),"%s%s",name,food_energy(held_item())?tr(" · Tap to eat"," · 点此食用"):"");
    if(text_width(b)<=label.w-16)center_text(label.center_x(),label.y+2,b,Sage);
    else fit_text(label.x+8,label.y+2,b,label.w-16,Sage);
  }
  if (!using_controller() && state.show_joystick) {
    auto joystick = ui.joystick();
    HudLayer layer(joystick,6);
    int cx = joystick.center_x(), cy = joystick.center_y(),
        px = stick ? 20 : 18, py = 0, error = 1 - px;
    while (px >= py) {
      for (int sign : {-1, 1}) {
        rect(cx + sign * (px + 1), cy + py, 1, 1, Border);
        rect(cx + sign * (px + 1), cy - py, 1, 1, Border);
        rect(cx + sign * py, cy + px + 1, 1, 1, Border);
        rect(cx + sign * py, cy - px - 1, 1, 1, Border);
        rect(cx + sign * px, cy + py, 1, 1, Paper);
        rect(cx + sign * px, cy - py, 1, 1, Paper);
        rect(cx + sign * py, cy + px, 1, 1, Paper);
        rect(cx + sign * py, cy - px, 1, 1, Paper);
      }
      ++py;
      if (error < 0)
        error += 2 * py + 1;
      else {
        --px;
        error += 2 * (py - px) + 1;
      }
    }
    if (stick) {
      line(cx - 14, cy, cx + 14, cy, Paper);
      line(cx, cy - 14, cx, cy + 14, Paper);
      rounded_rect(stickx - 4, sticky - 4, 9, 9, Border);
      rounded_rect(stickx - 3, sticky - 3, 7, 7, art::Gold);
    } else {
      line(cx - 4, cy, cx + 4, cy, Paper);
      line(cx, cy - 4, cx, cy + 4, Paper);
    }
  }
  if (!using_controller() && state.show_action) {
    HudLayer layer(ui.action(),5);
    icon_button(ui.action(),food_energy(held_item())?farm_ui::Icon::Eat:farm_ui::Icon::Use);
  }
  notification();
}
#include "ranch_ui.inc"
#include "opening.inc"
#include "mine_ui.inc"
void collection_action() {
  if(collection_category!=3)return;
  if(dewfield_actions::claim_collection_reward(state,selected_row)) {
    changed();msg("徽章奖励已领取，继续探索晴露谷吧！", "Badge reward claimed. Keep exploring!");
  } else msg("完成目标后可以领取，已领过的不会重复发放", "Reach the goal to claim each badge once");
}
void draw_collections(int x,int y) {
  const char *tabs[]={tr("Crops","农作"),tr("Forage","山野"),tr("Fish","鱼类"),tr("Badges","徽章")};
  auto ui=layout();char b[128];IconCanvas canvas;
  for(int i=0;i<4;++i) {auto r=ui.collection_tab(i);button(r.x,r.y,r.w,r.h,tabs[i],collection_category==i);}
  int count=collection_category==3?MilestoneCount:collection_size(collection_category);
  for(int i=0;i<count;++i) {
    auto r=ui.collection_cell(collection_category,i);
    rounded_rect(r.x,r.y,r.w,r.h,selected_row==i?farm_palette::Selected:Soft,4);
    if(collection_category==3) {
      auto m=milestone(state,i);bool claimed=state.collection_rewards&(1u<<i);
      fit_text(r.x+5,r.y+2,english()?m.en:m.cn,82,claimed?Muted:Sage);
      std::snprintf(b,sizeof(b),"%d/%d  %s%dG",std::min(m.goal,m.progress),m.goal,claimed?"":"+",m.reward);
      fit_text(r.x+5,r.y+16,b,90,claimed?Muted:Text);
      if(claimed) {line(r.x+87,r.y+8,r.x+90,r.y+11,Sage);line(r.x+90,r.y+11,r.x+95,r.y+5,Sage);}
    } else {
      bool known=collected(state,collection_category,i);
      if(collection_category==2) {
        art::fish_portrait(canvas,r.x+4,r.y+7,i,1,known);
        std::snprintf(b,sizeof(b),"%s",english()?FishSpeciesList[i].en:FishSpeciesList[i].cn);
      } else {
        int item=collection_item(collection_category,i);
        if(known)item_icon(r.x+12,r.y+12,item);else center_text(r.x+12,r.y+6,"?",Muted);
        item_label(b,sizeof(b),item,false);
      }
      fit_text(r.x+24,r.y+6,b,72,known?Sage:Muted);
    }
  }
  if(collection_category==3) {
    auto m=milestone(state,selected_row);auto r=ui.confirm(173,25);
    bool claimed=state.collection_rewards&(1u<<selected_row);
    button(r.x,r.y,r.w,r.h,claimed?tr("CLAIMED","奖励已领取"):m.progress>=m.goal?tr("CLAIM REWARD","领取徽章奖励"):tr("KEEP EXPLORING","继续探索，完成目标"),!claimed&&m.progress>=m.goal);
  } else {
    if(collection_category==2) {
      const auto &f=FishSpeciesList[selected_row];
      char best[48],skill[48];int level=fishing_level(state),goal=level==0?8:level==1?25:level==2?60:0;
      if(state.fish_records[selected_row])std::snprintf(best,sizeof(best),english()?"Best %ucm":"记录%u厘米",state.fish_records[selected_row]);
      else std::snprintf(best,sizeof(best),"%s",tr("Not caught","尚未钓获"));
      if(goal)std::snprintf(skill,sizeof(skill),english()?"Lv%d %u/%d":"钓技%d %u/%d",level+1,state.fish_caught,goal);
      else std::snprintf(skill,sizeof(skill),"%s",tr("Lv4 / MAX","钓技4 · 满级"));
      std::snprintf(b,sizeof(b),"%s · %s",best,skill);
      fit_text(x+12,y+174,b,202,Sage);
      fit_text(x+12,y+190,english()?f.hint_en:f.hint_cn,202,Muted);
    } else {
      int item=collection_item(collection_category,selected_row);
      if(collection_category==0) {
        if(item<=15)std::snprintf(b,sizeof(b),english()?"Grow %s; %u watered nights":"种下%s，浇水照料%u夜",english()?Crops[item-12].en:Crops[item-12].cn,Crops[item-12].days);
        else std::snprintf(b,sizeof(b),"%s",tr("Cook at your cottage stove","在农舍灶台制作后即可收录"));
      } else {
        const Forage *source=nullptr;for(const auto &f:Foraging)if(f.item==item){source=&f;break;}
        char available[64]{};size_t at=0;
        for(int season=0;season<4;++season)if(source&&(source->seasons&(1u<<season)))
          at+=std::snprintf(available+at,sizeof(available)-at,"%s%s",at?" ":"",english()?seasons_en[season]:seasons_cn[season]);
        std::snprintf(b,sizeof(b),"%s\n%s",source?region_name(source->region,english()):"",available);
      }
      paragraph(x+12,y+174,b,202,2,Muted);
    }
  }
}
void draw_fishing(int x,int y) {
  using Phase=FishingSession::Phase;
  bool caught=fishing.phase==Phase::Caught,escaped=fishing.phase==Phase::Escaped;
  IconCanvas canvas;char b[96];
  if(caught&&fishing.junk) {
    art::food(canvas,x+114,y+86,47);
    center_text(x+114,y+102,tr("A soggy catch","钓起了水域垃圾"),Muted);
    paragraph(x+18,y+124,tr("Bait is spent. Cleaner, deeper lake water has less trash.","这次没有鱼。鱼饵已消耗；湖畔水域更清澈，钓技提高也能减少垃圾。"),194,3,Muted);
    icon_label_button(layout().confirm(174,25),farm_ui::Icon::Rod,tr("CAST AGAIN","再钓一竿"));return;
  }
  if(caught) {
    rounded_rect(x+20,y+38,188,51,Soft,6);
    art::fish_portrait(canvas,x+88,y+46,fishing.species,3);
    const auto &f=FishSpeciesList[fishing.species];
    center_text(x+114,y+96,english()?f.en:f.cn,Sage);
    std::snprintf(b,sizeof(b),english()?"%d cm   Fish +%d":"%d 厘米   鲜鱼 +%d",fishing.length,fishing.count);
    center_text(x+114,y+114,b);
    fit_text(x+18,y+134,fishing.discovered?tr("NEW DISCOVERY! Check your journal","新发现！已记入晴露收藏册"):fishing.record?tr("A new personal length record!","刷新了这种鱼的最大长度记录！"):tr("Fresh fish: ship, gift or deliver","鲜鱼可以出货、送礼或交付委托"),194,Sage);
    if(fishing.perfect)center_text(x+114,y+151,fishing.count==2?tr("PERFECT! Double catch","完美收竿！双份渔获"):tr("PERFECT! Fish stack full","完美收竿！鲜鱼已经装满"),farm_palette::WoodDark);
    icon_label_button({x+12,y+174,100,25},farm_ui::Icon::Journal,tr("COLLECTION","收藏册"));
    icon_label_button({x+117,y+174,100,25},farm_ui::Icon::Rod,tr("CAST AGAIN","再钓一竿"));
    return;
  }
  if(escaped) {
    art::fish_portrait(canvas,x+90,y+50,std::max(0,fishing.species),3,false);
    center_text(x+114,y+98,fishing.no_bait?tr("You need bait","鱼饵用完了"):tr("The fish slipped away","鱼溜走了，下次还有机会"),Muted);
    paragraph(x+20,y+123,tr("Reel on the bite, then stop the marker inside the green zone.","浮漂下沉时提竿，再让指针停在绿色区域。每条鱼有两次收线机会。"),188,3,Muted);
    icon_label_button(layout().confirm(174,25),farm_ui::Icon::Rod,tr("TRY AGAIN","再试一次"));
    return;
  }
  bool reeling=fishing.phase==Phase::Reeling,bite=fishing.phase==Phase::Bite;
  rounded_rect(x+19,y+40,190,66,farm_palette::Water,5);
  for(int i=0;i<7;++i)rect(x+30+i*24,y+72+(i%2)*6,12,1,art::rgb(149,197,175));
  if(reeling)art::fish_portrait(canvas,x+90+fishing.cursor()/70,y+66,fishing.species,2);
  else {
    int bob=int(fishing.elapsed/250)%2;
    line(x+75,y+43,x+116,y+78,Paper);
    rect(x+113,y+(bite?91:77+bob),6,5,Border);
    rect(x+114,y+(bite?91:77+bob),4,2,Paper);
    rect(x+114,y+(bite?93:79+bob),4,2,farm_palette::Brass);
    if(bite)center_text(x+142,y+50,"!",Paper,2);
  }
  if(reeling) {
    int start=x+25,width=178;
    rounded_rect(start-2,y+114,width+4,18,Border,3);
    rect(start,y+117,width,12,Soft);
    int lo=(fishing.center-fishing.radius)*width/1000,hi=(fishing.center+fishing.radius)*width/1000;
    rect(start+lo,y+117,hi-lo,12,Sage);
    rect(start+(fishing.center-55)*width/1000,y+117,110*width/1000,12,farm_palette::GrassLight);
    int marker=start+fishing.cursor()*width/1000;
    rect(marker-1,y+112,3,22,Paper);
    std::snprintf(b,sizeof(b),english()?"Stop in green / %d tries":"停在绿区收线 · 剩%d次",fishing.attempts);
    center_text(x+114,y+142,b,Sage);
  } else center_text(x+114,y+126,bite?tr("BITE! Set the hook!","咬钩了！快提竿！"):tr("Wait for the float to dip...","等浮漂下沉，再提竿…"),bite?Sage:Muted);
  icon_label_button(layout().confirm(174,25),farm_ui::Icon::Rod,reeling?tr("REEL IN","收线"):tr("SET HOOK","提竿"),bite||reeling);
}
#include "shipping_ui.inc"
#include "multiplayer_ui.inc"
void modal() {
  int x = panel_left(), y = panel_top();
  panel(x, y, 228, 210);
  rounded_rect(x + 7, y + 5, 214, 25, farm_palette::Button);
  const char *name =
      page == Page::Shop       ? tr("DEWFIELD SEEDS", "晴露种子铺")
      : page == Page::Bag      ? tr("BAG / TOP ROW HOTBAR", "背包 · 首排物品栏")
      : page == Page::World    ? tr("VALLEY MAP", "晴露谷地图")
      : page == Page::People   ? tr("VILLAGERS", "村民与日程")
      : page == Page::Story    ? tr("STORY JOURNAL", "故事手册")
      : page == Page::Dialogue ? npc_name(talking_npc, english())
      : page == Page::Character ? tr("YOUR FARMER", "你的农场主") : page == Page::Settings ? tr("SETTINGS", "设置")
      : page == Page::Orders   ? tr("VILLAGE REQUESTS", "晴露镇每日委托")
      : page == Page::Calendar ? tr("SEASON CALENDAR", "晴露谷日历")
      : page == Page::Forecast ? tr("WEATHER CHANNEL", "农舍天气频道")
      : page == Page::Eat ? tr("EAT THIS ITEM?", "要吃这个吗？")
      : page == Page::Shipping ? tr("SHIPPING BIN", "出货箱")
      : page == Page::Collections ? tr("VALLEY COLLECTION", "晴露收藏册")
      : page == Page::Kitchen  ? tr("COTTAGE KITCHEN", "农舍小厨房")
      : page == Page::Guide    ? tr("FARM JOURNAL", "农场手册")
      : page == Page::Fishing  ? tr("A QUIET MOMENT", "池畔垂钓")
      : page == Page::Letter   ? tr("VALLEY LETTER", "晴露谷来信")
      : page == Page::Sleep    ? tr("HOME, SWEET HOME", "回到温暖的小屋")
                               : tr("A NEW MORNING", "又是美好的一天");
  char title[64];
  if(mine_page_active())name=page==Page::MineJournal?tr("ECHO MINE JOURNAL","回声矿洞手册"):page==Page::MineLift?tr("MINE LIFT","矿洞升降梯"):page==Page::MineStairs?tr("THE NEXT FLOOR","通往下一层"):tr("THE LAMP HEART","矿灯的晶心");
  if(ranch_page_active())name=page==Page::Ranch?tr("DEWFIELD RANCH","晴露牧场"):page==Page::Animal?tr("ANIMAL CARE","动物照料"):page==Page::Supply?tr("RANCH SUPPLIES","牧场补给"):page==Page::Butcher?tr("CONFIRM","确认取肉"):tr("INCUBATOR","温暖孵化箱");
  if(page==Page::Multiplayer)name=tr("PLAY TOGETHER","一起种田");
  if(page==Page::Calendar) {
    std::snprintf(title,sizeof(title),english()?"%s / Year %u":"%s · 第%u年日历",english()?seasons_en[season()]:seasons_cn[season()],(state.day-1)/112+1);name=title;
  }
  if(page==Page::Bag){std::snprintf(title,sizeof(title),english()?"BAG %d/2":"背包 %d/2",bag_page+1);name=title;}
  if(page==Page::Collections) {
    std::snprintf(title,sizeof(title),english()?"COLLECTION %d/%d":"晴露收藏册 %d/%d",discovered_total(state),CollectionTotal);name=title;
  }
  center_text(x + 114, y + 10, name);
  icon_button(layout().close(), farm_ui::Icon::Close);
  line(x + 12, y + 31, x + 215, y + 31, art::Earth);
  char b[96];
  if(page==Page::Character)character_draw(x,y);
  else if(page==Page::Multiplayer)draw_multiplayer(x,y);
  else if(page==Page::Collections)draw_collections(x,y);
  else if(page==Page::Calendar) {
    const char *days[]={"M","T","W","T","F","S","S"};
    for(int i=0;i<7;++i)center_text(x+27+i*29,y+40,days[i],Muted);
    for(int day=1;day<=28;++day) {
      int xx=x+14+(day-1)%7*29,yy=y+57+(day-1)/7*25;
      rounded_rect(xx,yy,26,22,day==selected_row+1?Sage:Soft,3);
      std::snprintf(b,sizeof(b),"%d",day);center_text(xx+13,yy+4,b,day==selected_row+1?Paper:Text);
      constexpr int birthdays[]={7,12,19,25};
      if(day==birthdays[season()])rect(xx+11,yy+18,4,2,art::Gold);
      if(day==14)rect(xx+11,yy+18,4,2,Sage);
    }
    fit_text(x+12,y+161,calendar_event((state.day-1)/28*28+selected_row+1,english()),202,Sage);
    fit_text(x+12,y+181,tr("Gold: birthday; green: gathering", "金点生日 · 绿点聚会"),202,Muted);
  } else if(page==Page::Forecast) {
    auto w=weather_on(state.day==65535?1:state.day+1);
    IconCanvas rr;art::world_appliance(rr,x+114,y+83,true);
    std::snprintf(b,sizeof(b),"%s%s",tr("Tomorrow: ","明天天气："),weather_name(w,english()));
    center_text(x+114,y+101,b,Sage);
    paragraph(x+14,y+126,wet_weather(w)?tr("Rain waters outdoor crops. Pack a meal for a forest walk.","雨水会浇湿露天农田。\n带上食物，去林间走走吧。"):
      w==Weather::Snow?tr("Snow does not water crops. Winter roots grow in the woods.","积雪不会浇水。\n冬日林间可以找到冬根菜。"):
      tr("Remember to water your crops. The forecast stays the same all day.","记得给作物浇水。\n明天醒来，天气就和预报一致。"),200,4,Muted);
  } else if(page==Page::Shipping) {
    shipping_draw(x,y);
  } else if(page==Page::Eat) {
    food_preview(x+114,y+82,food_item);item_label(b,sizeof(b),food_item,false);center_text(x+114,y+94,b,Sage);
    std::snprintf(b,sizeof(b),english()?"Restore %d energy":"恢复%d体力",food_energy(food_item));center_text(x+114,y+116,b,Text);
    fit_text(x+12,y+141,using_controller()?tr("A eat / B cancel; B talks","A吃下 · B取消；B对人互动"):tr("Tap Eat to confirm; Cancel keeps it","点吃掉确认，取消会保留食物"),202,Muted);
    button(x+12,y+177,98,25,using_controller()?tr("CANCEL / B","取消 / B"):tr("CANCEL","取消"),selected_row==0);
    button(x+117,y+177,99,25,using_controller()?tr("EAT / A","吃掉 / A"):tr("EAT","吃掉"),selected_row==1);
  } else if (page == Page::Shop) {
    for (int i = 0; i < 4; ++i) {
      int yy = y + 39 + i * 23;
      rounded_rect(x + 11, yy - 1, 206, 22, Soft);
      pocket::sprite(x + 14, yy + 2, sprites::seeds);
      text(x + 37, yy, tr(Crops[i].en, Crops[i].cn));
      std::snprintf(b, sizeof(b), "%uG / %u%s", Crops[i].price, Crops[i].days,
                    tr("days", "天"));
      text(x + 37, yy + 12, b, Muted);
      auto r = layout().shop_buy(i);
      button(r.x, r.y, r.w, r.h, crop_in_season(state.day,i)?tr("BUY", "购买"):
             seed_available(state,i)?tr("GROW", "果园"):tr("OFF", "非当季"),
             using_controller() && selected_row == i);
    }
    std::snprintf(b, sizeof(b), "%s %uG", tr("Gold:", "余额："), state.gold);
    fit_text(x + 12, y + 135, toast_ms ? toast : b, 204,
             toast_ms ? Sage : Muted);
    button(x+12,y+151,202,21,tr("10 bait / 20G", "鱼饵 10 份 / 20G"),selected_row==4);
    button(x + 12, y + 174, 202, 24,
           state.capacity < 60 ? tr("Bigger can  180G", "升级水壶 180G / 60 格")
                               : tr("Watering can upgraded", "水壶已升级"));
  } else if (page == Page::Bag) {
    button(x+12,y+7,20,20,"<");button(x+170,y+7,20,20,">");
    for(int i=bag_page*28;i<std::min(InventorySize,bag_page*28+28);++i)
      inventory_cell(layout().bag_slot(i), i, true);
    int item = state.slots[bag_selection];
    if (item == 5 || item == 6) {
      auto cost = tool_cost(state, Tool(item - 1));
      if (cost.gold) {
        std::snprintf(b, sizeof(b), "%uG %s%u %s%u", cost.gold, tr("W", "木"),
                      cost.wood, tr("S", "石"), cost.stone);
        fit_text(x + 12, y + 155, b, 143, Muted);
        auto r = layout().bag_upgrade();
        button(r.x, r.y, r.w, r.h, tr("UPGRADE", "升级"));
      } else {
        item_label(b, sizeof(b), item, false);
        fit_text(x + 12, y + 155, b, 202, Sage);
      }
    } else {
      item_label(b, sizeof(b), item);
      fit_text(x + 12, y + 155, b, 202, Muted);
    }
    icon_label_button(layout().bag_action(0), farm_ui::Icon::Journal,
                      tr("JOURNAL", "农场手册"),
                      using_controller() && selected_row == 0);
    icon_label_button(layout().bag_action(1), farm_ui::Icon::Sprinkler,
                      tr("SPRINKLER", "造洒水器"),
                      using_controller() && selected_row == 1);
  } else if(mine_page_active()) {
    mine_ui_draw(x,y);
  } else if(ranch_page_active()) {
    ranch_draw(x,y);
  } else if (page == Page::Settings) {
    const char *labels[] = {
        tr("Virtual joystick", "虚拟摇杆"), tr("Action button", "悬浮按钮"),
        tr("Background music", "背景音乐"), tr("Auto run", "自动跑步"),
        tr("Language", "语言"),tr("Sound effects","音效"),tr("Farmer appearance","主角形象")};
    bool on[] = {state.show_joystick, state.show_action, state.music, state.auto_run,false,state.sound_effects,false};
    for (int i = 0; i < 7; ++i) {
      auto r = layout().setting(i);
      button(r.x, r.y, r.w, r.h, "", using_controller() && selected_row == i);
      text(r.x + 9, r.y + 5, labels[i], Text);
      const char *value = i==6?(state.appearance?tr("Girl","女生"):tr("Boy","男生")):i == 4  ? tr("English", "中文")
                          : on[i] ? tr("ON", "开")
                                  : tr("OFF", "关");
      text(r.x + r.w - 9 - text_width(value), r.y + 5, value, Sage);
    }
  } else if (page == Page::Guide) {
    icon_button({x+12,y+7,20,20},farm_ui::Icon::Network);
    const char *labels[] = {
        tr("HOME", "小屋休息"),   tr("SEED SHOP", "购买种子"),
        tr("SHIPPING", "出货箱"), tr("WELL", "井边补水"),
        tr("POND", "池塘钓鱼"),   tr("RANCH", "牧场照料"),
        tr("REQUESTS", "每日委托"), tr("KITCHEN", "厨房料理")};
    for (int i = 0; i < 8; ++i)
      button(x + 12 + (i % 2) * 105, y + 40 + (i / 2) * 29, 100, 25, labels[i],
             selected_row == i);
    const char *tabs[] = {tr("MAP", "地图"), tr("PEOPLE", "村民"),
                          tr("STORY", "剧情"),tr("FINDS","收藏")};
    for (int i = 0; i < 4; ++i) {
      auto r=layout().journal_tab(i);button(r.x,r.y,r.w,r.h,tabs[i]);
    }
    if(int ready=ready_collection_rewards(state)) {
      std::snprintf(b,sizeof(b),english()?"%d badge rewards ready / Y: finds":"%d枚徽章可领奖 · 收藏册查看",ready);
      fit_text(x+12,y+191,b,202,Sage);
    } else fit_text(x+12,y+191,using_controller()?tr("A use/eat / B interact / X bag","A使用食用 · B互动 · X背包"):story_goal(state,english()),202,Muted);
  } else if (page == Page::Orders) {
    for (int i=0;i<NpcCount;++i) {
      auto order = daily_order(state,i); int yy=y+36+i*33;
      rounded_rect(x+12,yy,202,31,Soft,4);
      item_icon(x+25,yy+14,order.item);
      text(x+40,yy+2,npc_name(i,english()));
      std::snprintf(b,sizeof(b),"+%uG",order.reward);
      text(x+102,yy+2,b,Sage);
      char label[64];item_label(label,sizeof(label),order.item,false);
      std::snprintf(b,sizeof(b),"%s %u/%u",label,item_count(state,order.item),order.count);
      fit_text(x+40,yy+16,b,118,Muted);
      button(x+163,yy+5,48,22,order.done?tr("DONE","已交"):tr("GIVE","交付"),
             using_controller()&&selected_row==i);
    }
    bool here=state.region==unsigned(Region::Town)&&near(state,18,10);
    button(x+12,y+173,98,25,tr("CALENDAR / Y","日历 / Y"),using_controller()&&selected_row==4);
    button(x+117,y+173,99,25,here?tr("JOURNAL","返回手册"):tr("NOTICEBOARD","前往公告栏"),using_controller()&&selected_row==5);
  } else if (page == Page::Kitchen) {
    for(int i=0;i<2;++i) {
      const auto&r=Recipes[i];int yy=y+39+i*59;
      rounded_rect(x+12,yy,202,55,Soft,5);item_icon(x+26,yy+18,r.item);
      item_label(b,sizeof(b),r.item,false);fit_text(x+43,yy+4,b,114);
      std::snprintf(b,sizeof(b),"+%u %s",Foods[r.item-19].energy,tr("energy","体力"));
      text(x+43,yy+19,b,Sage);
      char first[40],second[40];item_label(first,sizeof(first),r.first,false);item_label(second,sizeof(second),r.second,false);
      std::snprintf(b,sizeof(b),"%s %u/%u + %s %u/%u",first,item_count(state,r.first),r.first_count,second,item_count(state,r.second),r.second_count);
      fit_text(x+20,yy+39,b,185,Muted);
      button(x+163,yy+7,48,24,tr("COOK","制作"),using_controller()&&selected_row==i);
    }
    bool here=state.region==unsigned(Region::Home)&&near(state,21,10);
    button(x+12,y+164,202,24,here?tr("BACK TO JOURNAL","返回手册"):
           tr("WALK TO COTTAGE STOVE","前往农舍灶台"),using_controller()&&selected_row==2);
    paragraph(x+12,y+192,toast_ms?toast:tr("Hold food and use it to eat","拿起食物，点操作按钮即可食用"),202,1,Muted);
  } else if (page == Page::World) {
    auto map=layout();
    for(const auto &p:Portals)if(!indoors(unsigned(p.from))&&!indoors(unsigned(p.to))&&unsigned(p.from)<unsigned(p.to)) {
      auto a=map.world_destination(unsigned(p.from)),b=map.world_destination(unsigned(p.to));
      line(a.center_x(),a.center_y(),b.center_x(),b.center_y(),Muted);
    }
    text(x+16,y+46,tr("N","北"),Sage);line(x+43,y+61,x+43,y+43,Sage);line(x+43,y+43,x+39,y+48,Sage);line(x+43,y+43,x+47,y+48,Sage);
    const char *cn[]={"晴露农场","晴露镇","林间小径","镜光湖畔","农舍","蜜风果园","种子铺","会馆","矿洞","小禾家","阿岚家","澄的家","林婆家"};
    const char *en[]={"Farm","Town","Woods","Lake","Home","Orchard","Seeds","Lodge","Mine","Xiaohe","Alan","Cheng","Lin"};
    for(int i=0;i<RegionCount;++i){auto r=map.world_destination(i);button(r.x,r.y,r.w,r.h,english()?en[i]:cn[i],selected_row==i);}
    paragraph(x+12,y+174,tr("Fields: N farm, SW woods, NW lake.\nSW orchard grows all year.","农场北田、林间西南、湖畔西北\n果园西南有四季田"),202,2,Muted);
  } else if (page == Page::People) {
    for (int i = 0; i < 4; ++i) {
      auto p = npc_pose(state, i);
      int yy = y + 36 + i * 33;
      button(x + 12, yy, 202, 30, "", selected_row == i);
      text(x + 18, yy + 3, npc_name(i, english()), Text);
      std::snprintf(b, sizeof(b), "%u/4", state.bonds[i] / 10);
      text(x + 200 - text_width(b), yy + 3, b, Sage);
      std::snprintf(b,sizeof(b),"%s · %s",region_name(p.region,english()),npc_activity(state,i,english()));
      fit_text(x + 18, yy + 16,b,187, Muted);
    }
    fit_text(
        x + 12, y + 179,
        tr("Choose a friend to walk to them", "点村民名字，沿路前往他的位置"),
        202, Muted);
    fit_text(x+12,y+194,tr("2/3 hearts unlock personal stories","2心倾听 · 3心与朋友续写故事"),202,Muted);
  } else if (page == Page::Story) {
    fit_text(x + 12, y + 40, story_title(state, english()), 202, Sage);
    paragraph(x + 12, y + 61, story_line(state, english()), 202, 6, Text);
    paragraph(x + 12, y + 143, story_goal(state, english()), 202, 3, Muted);
    button(x+12,y+177,104,25,tr("JOURNAL","返回手册"));
    button(x+126,y+177,90,25,tr("PROLOGUE / Y","重看序章"));
  } else if (page == Page::Dialogue) {
    const auto &portrait = art::villager_sprite(talking_npc, 2);
    pocket::sprite(x + 15, y + 35, portrait);
    text(x + 47, y + 38, npc_job(talking_npc, english()), Sage);
    std::snprintf(b, sizeof(b), "%s %u/4", tr("Hearts", "好感"),
                  state.bonds[talking_npc] / 10);
    text(x + 47, y + 55, b, Muted);
    paragraph(x + 14, y + 78, letter, 200, 6, Text);
    const char *ranch_label=friend_story_ready(state,talking_npc)&&!ranch_story_ready(state,talking_npc)?tr("LISTEN","倾听心事"):ranch_story_ready(state,talking_npc)?tr("DELIVER","交付心愿"):ranch_contact(state)==talking_npc?tr("RANCH","牧场心愿"):tr("STORY","聊近况");
    const char *labels[] = {ranch_label, tr("GIFT", "送礼物"),
                            tr("BYE", "回头见")};
    for (int i = 0; i < 3; ++i)
      button(x + 12 + i * 69, y + 177, 65, 25, labels[i], selected_row == i);
  } else if (page == Page::Sleep) {
    center_text(x + 114, y + 62,
                tr("Rest until tomorrow?", "睡到明天早晨吗？"));
    center_text(
        x + 114, y + 86,
        tr("Watered crops grow overnight.", "浇过水的作物会在夜里生长。"),
        Muted);
    std::snprintf(b, sizeof(b), "%s %uG", tr("Shipping:", "待结算："),
                  state.shipping);
    center_text(x + 114, y + 110, b);
    button(x + 24, y + 160, 180, 30, tr("SLEEP", "晚安，晴露谷"), true);
  } else if (page == Page::Morning) {
    std::snprintf(b, sizeof(b), "%s %u", tr("DAY", "第"), state.day);
    center_text(x + 114, y + 47, b, Text, 2);
    std::snprintf(b, sizeof(b), "+ %u G", morning_gold);
    center_text(x + 114, y + 86, b, art::Green, 2);
    center_text(x + 114, y + 120,
                tr("Energy and water restored", "体力和水壶已恢复"), Muted);
    center_text(
        x + 114, y + 139,
        state.rain
            ? tr("Rain waters every crop today", "今天下雨，田地已自动浇水")
            : tr("A good day to grow something", "今天也适合种下新的希望"),
        Muted);
    button(x + 24, y + 169, 180, 28, tr("GOOD MORNING", "开始新的一天"), true);
  } else if (page == Page::Letter) {
    paragraph(x + 14, y + 48, letter, 200, mine_letter?8:4, Text);
    if(!mine_letter) {
      std::snprintf(b, sizeof(b), "%s %u / 3", tr("Friendship", "友好度"),state.friendship);
      text(x + 14, y + 111, b, Muted);
      text(x + 14, y + 137,tr("Come back when you are ready.", "完成目标后，再来找我吧。"),Muted);
    }
    button(x + 24, y + 171, 180, 27, mine_letter?tr("CONTINUE","继续冒险"):tr("SEE YOU", "回头见"));
  } else if (page == Page::Fishing) {
    draw_fishing(x,y);
  }
}
int scene_target(int wx, int wy, int &tx, int &ty) {
  int animal=-1;world_objects.pick(wx,wy,state,tx,ty,&animal,&following_npc);return animal;
}
void refresh_scene_targets() {
 if(!scene_targets_dirty)return;
 camera();farm_scene::View view{};view.subminute_ms=clock_acc;
 world_objects.build(state,view,{camx,camy,world_width(),world_height()});scene_targets_dirty=false;
}
void request_eat() {
  if(!food_energy(held_item())||swing)return;
  food_item=held_item();open_page(Page::Eat);selected_row=1;
}
bool world_touch_start(int x,int y) {
  refresh_scene_targets();
  auto ui=layout();
  if(ui.belt().contains(x,y)||ui.calendar().contains(x,y)||ui.vitals().contains(x,y))return false;
  for(int i=0;i<3;++i)if(ui.header_button(i).contains(x,y))return false;
  if(in_mine(state))for(int i=0;i<5;++i)if(mine_quick(i).contains(x,y))return false;
  if((toast_ms||route)&&notice().box.contains(x,y))return false;
  if(!toast_ms&&!route&&!caption_over_entry()&&ui.caption(caption_width()).contains(x,y))return false;
  WorldTouch t;t.active=true;t.x=x;t.y=y;t.wx=scene_x(x)+camx;t.wy=scene_y(y)+camy;t.region=state.region;
  t.tx=t.wx/16;t.ty=t.wy/16;
  bool picked=world_objects.pick(t.wx,t.wy,state,t.tx,t.ty,&t.animal,&t.npc);
  if(!picked)if(const auto*p=portal_touch_at(state,t.wx,t.wy)){t.tx=p->x;t.ty=p->y;}
  t.portal=portal_at(state,t.tx,t.ty)!=nullptr;
  farm_ui::Rect actor{int(state.px)-camx-12,int(state.py)-camy-(carrying_item(held_item())?54:33),24,36+(carrying_item(held_item())?21:0)};
  t.food=!t.portal&&food_energy(held_item())&&t.animal<0&&t.npc<0&&actor.contains(scene_x(x),scene_y(y));
  t.interactive=t.animal>=0||t.npc>=0||plot_index(t.tx,t.ty,state.region)>=0||!walkable(state,t.tx,t.ty)||
    portal_at(state,t.tx,t.ty)||npc_at(state,t.tx,t.ty)>=0||forage_at(state,t.tx,t.ty)>=0||cave_forage_at(state,t.tx,t.ty)>=0||
    (in_mine(state)&&t.tx==25&&t.ty==17)||(!state.region&&t.ty==7&&t.tx==6)||
    (state.region==unsigned(Region::Town)&&t.tx==5&&t.ty==7);
  t.ground=!t.interactive&&!t.food;
  journey_region=following_npc=following_animal=-1;route=false;route_portal=-1;approaching_portal=false;
  world_touch=t;
  // Empty terrain responds on DOWN. Actions stay deferred until a real tap
  // finishes; holding/dragging across an object must never use a tool on it.
  if(!t.food)begin_route(t.tx,t.ty,t.interactive);
  return true;
}
void world_touch_follow() {
  if(world_touch.following)return;
  world_touch.following=true;route=false;route_action=false;
  journey_region=following_npc=following_animal=-1;combat_target=-1;route_portal=-1;approaching_portal=false;
}
bool world_touch_dragged(int x,int y){
 int dx=x-touchx,dy=y-touchy;
 return world_touch.portal?dx*dx+dy*dy>=144:std::abs(dx)+std::abs(dy)>=5;
}
int finger_direction() {
  // Re-evaluate in screen coordinates each logic tick, including a stationary
  // held finger while the camera scrolls. No BFS is performed in this mode.
  int dx=scene_x(world_touch.x)+camx-int(state.px),dy=scene_y(world_touch.y)+camy-int(state.py);
  if(std::abs(dx)<=8&&std::abs(dy)<=8)return -1;
  int horizontal=dx>0?1:3,vertical=dy>0?2:0;
  int primary=std::abs(dx)>std::abs(dy)?horizontal:vertical,secondary=primary==horizontal?vertical:horizontal;
  auto clear=[&](int d){return walkable(state,state.px/16+(d==1)-(d==3),state.py/16+(d==2)-(d==0))||
    (portal_at(state,state.px/16,state.py/16)&&d==portal_heading(*portal_at(state,state.px/16,state.py/16)));};
  if(clear(primary))return primary;
  if((primary==horizontal?std::abs(dy):std::abs(dx))>8&&clear(secondary))return secondary;
  return -1;
}
void world_touch_finish() {
  auto t=world_touch;world_touch={};
  if(t.region!=state.region)return;
  if(t.following){route=false;route_action=false;redraw();return;}
  if(t.portal)return; // Keep the entrance authorized on DOWN; do not restart it on UP.
  if(t.food){request_eat();return;}
  if(t.ground)return; // Keep the original DOWN destination, despite camera movement.
  following_animal=t.animal;following_npc=t.npc;
  if(t.animal>=0||t.npc>=0){begin_route(t.tx,t.ty,true);return;}
  int mob=mob_at(state,t.tx,t.ty),ore=ore_at(state,t.tx,t.ty);
  if(mob>=0)equip_item(state,37);else if(ore>=0)equip_item(state,6);
  begin_route(t.tx,t.ty,t.interactive);
  if(mob>=0)combat_target=mob;
}
void go_to(Region region, int x, int y, bool use) {
  page = Page::Farm;
  stop_motion();
  if (state.region == unsigned(region)) {
    journey_region = -1;
    begin_route(x, y, use);
    return;
  }
  int portal = next_portal(state, region);
  if (portal < 0)
    return;
  journey_region = int(region);
  journey_x = x;
  journey_y = y;
  journey_use = use;
  begin_route(Portals[portal].x, Portals[portal].y, true);
}
void guide_route(int i) {
  if (i == 6 || i == 7) { open_page(i == 6 ? Page::Orders : Page::Kitchen); return; }
  if (i < 0 || i >= 6) return;
  following_npc = -1;
  const int goals[][2] = {{10, 9}, {15, 10}, {ShippingX, ShippingY}, {WellX, WellY}, {PierEnd+1, PierRow}, {RanchX, RanchY}};
  if (i == 4)
    equip_item(state, 7);
  Region r = i == 0 ? Region::Home : i == 1 ? Region::SeedShop : Region::Farm;
  go_to(r, goals[i][0], goals[i][1], true);
}
void order_action(int choice) {
  bool here=state.region==unsigned(Region::Town)&&near(state,18,10);
  if (!here) { go_to(Region::Town,18,10,true); return; }
  if(choice==4){open_page(Page::Calendar);return;}
  if(choice==5){open_page(Page::Guide);return;}
  if (dewfield_actions::deliver_order(state,choice)) msg("交付完成，金币和好感已增加", "Delivered! Gold and friendship gained");
  else msg("物品不足，或这份委托今天已完成", "Need the items; each request is once a day");
  changed();
}
void kitchen_action(int choice) {
  bool here=state.region==unsigned(Region::Home)&&near(state,21,10);
  if (!here) { go_to(Region::Home,21,10,true); return; }
  if (choice == 2) { open_page(Page::Guide); return; }
  if (dewfield_actions::cook(state,choice)) msg("料理完成！拿起食物可以恢复体力", "Cooked! Hold food and use it to eat");
  else msg("材料不足，或料理已装满背包", "Need ingredients and space for the meal");
  changed();
}
void dialogue_action(int choice) {
  if (talking_npc < 0 || talking_npc >= 4)
    return;
  if (choice == 0) {
    if(dewfield_actions::ranch_story(state,talking_npc)) {
      std::snprintf(letter,sizeof(letter),"%s",ranch_completion(state.ranch_chapter,english()));
    } else if(dewfield_actions::friend_story(state,talking_npc)) {
      base_dirty=true;sound(dewfield_audio::Sfx::Gift);
      std::snprintf(letter,sizeof(letter),"%s",friend_story_line(talking_npc,state.friend_chapter[talking_npc],english()));
    } else if (dewfield_actions::advance_story(state, talking_npc)) {
      base_dirty = true;
      std::snprintf(letter, sizeof(letter), "%s",
                    story_completion(state.story, english()));
    } else if(ranch_contact(state)==talking_npc) {
      std::snprintf(letter,sizeof(letter),"%s",ranch_prompt(state,english()));
    } else
      std::snprintf(letter, sizeof(letter), "%s\n%s",
                    story_line(state, english()), story_goal(state, english()));
  } else if (choice == 1) {
    if (dewfield_actions::gift(state, talking_npc, held_item())) {
      sound(dewfield_audio::Sfx::Gift);
      bool personal = dewfield_actions::personal_event(state, talking_npc);
      std::snprintf(letter, sizeof(letter), "%s",
                    personal ? npc_line(state, talking_npc, true, english())
                             : tr("Thank you! I'll treasure this.",
                                  "谢谢你！这份礼物我会好好珍惜。"));
    } else
      std::snprintf(letter, sizeof(letter), "%s",
                    tr("Hold a gift; one gift per friend each day.",
                       "先在背包拿起礼物。每位村民每天可收一份。"));
  } else {
    page = Page::Farm;
  }
  changed();
}
void bag_action(int index) {
  if (index == 0) {
    open_page(Page::Guide);
    return;
  }
  int i = plot_index(state.px / 16, state.py / 16, state.region);
  if (dewfield_actions::craft_sprinkler(state, i))
    msg("洒水器已放置，明早自动浇水", "Sprinkler placed. Active tomorrow");
  else
    msg("站在田里，需要 8 木材和 6 石头",
        "Stand in field. Need 8 wood + 6 stone");
  changed();
  page = Page::Farm;
}
bool character_from_settings=false;
uint8_t character_before=0;
void choose_character(){character_from_settings=page==Page::Settings;character_before=state.appearance;open_page(Page::Character);selected_row=state.appearance;}
void character_confirm(){state.character_chosen=true;changed();if(character_from_settings)open_page(Page::Settings);else if(state.intro<IntroScenes)start_intro();else open_page(Page::Farm);}
void character_draw(int x,int y) {
  fit_text(x+16,y+37,tr("Choose your farmer","选择你的农场主"),196,Sage);
  for(int gender=0;gender<2;++gender) {
    int xx=x+12+gender*105;
    rounded_rect(xx,y+58,98,94,state.appearance==gender?Sage:Soft,5);
    uint16_t preview[28*34]{};art::Raster r{preview,28,34};r.rect(0,0,28,34,Paper);
    art::person(r,14,32,2,0,false,0,3,true,0,0,0,false,{},gender);
    for(int py=0;py<34;++py)for(int px=0;px<28;++px)rect(xx+21+px*2,y+60+py*2,2,2,preview[py*28+px]);
    center_text(xx+49,y+134,gender?tr("GIRL","女生"):tr("BOY","男生"),state.appearance==gender?Paper:Text);
  }
  fit_text(x+12,y+159,tr("Same farm, your own appearance","同样的农场生活，你喜欢的形象"),202,Muted);
  button(x+12,y+177,202,25,character_from_settings?tr("SAVE APPEARANCE","保存形象"):tr("BEGIN MY STORY","开始我的故事"));
}
void shop_action(int index) {
  if (index < 4) {
    if (!seed_available(state,index))
      msg("先到果园，可购买非当季种子", "Visit the orchard for all seeds");
    else if (dewfield_actions::buy_seed(state, index))
      msg("种子已放进背包", "Seeds added to backpack");
    else
      msg("金币不足", "Not enough gold");
  } else if(index==4){
    msg(dewfield_actions::buy_seed(state,4,10)?"鱼饵已装好":"金币不足或背包已满", "Bait purchase processed");
  } else {
    if (dewfield_actions::upgrade(state))
      msg("水壶升级完成", "Watering can upgraded");
    else
      msg("需要 180 金币", "You need 180 gold");
  }
  changed();
}
void panel_tap(int px, int py) {
  if(page==Page::Character) {
    auto m=layout().modal();
    if(farm_ui::Rect{m.x+12,m.y+42,98,110}.contains(px,py)){state.appearance=0;redraw();}
    else if(farm_ui::Rect{m.x+117,m.y+42,98,110}.contains(px,py)){state.appearance=1;redraw();}
    else if(farm_ui::Rect{m.x+12,m.y+177,202,25}.contains(px,py))character_confirm();
    return;
  }
  if(page==Page::Multiplayer){multiplayer_tap(px,py);return;}
  if(page==Page::Guide){auto m=layout().modal();if(farm_ui::Rect{m.x+12,m.y+7,20,20}.contains(px,py)){open_multiplayer();return;}}

  auto m=layout().modal();
  if(page==Page::Calendar && px>=m.x+14 && px<m.x+217 && py>=m.y+57 && py<m.y+157) {
    selected_row=(py-m.y-57)/25*7+(px-m.x-14)/29;redraw();return;
  }

  auto ui = layout();
  if (!ui.modal().contains(px, py))
    return;
  if (ui.close().contains(px, py)) {
    if(page==Page::Fishing)cancel_tool();
    page = page==Page::Collections?collection_parent:Page::Farm;
    return;
  }
  if(page==Page::Shipping){shipping_tap(px,py);return;}
  if(page==Page::Eat){if(farm_ui::Rect{m.x+12,m.y+177,98,25}.contains(px,py))eat_action(false);else if(farm_ui::Rect{m.x+117,m.y+177,99,25}.contains(px,py))eat_action(true);return;}
  if(page==Page::Bag&&(farm_ui::Rect{m.x+12,m.y+7,20,20}.contains(px,py)||farm_ui::Rect{m.x+170,m.y+7,20,20}.contains(px,py))) {
    bag_page=1-bag_page;bag_selection=bag_page*28;selected_row=-1;redraw();return;
  }
  if(mine_page_active()){mine_ui_tap(px,py);return;}
  if(ranch_page_active()){ranch_tap(px,py);return;}
  if(page==Page::Story&&farm_ui::Rect{m.x+126,m.y+177,90,25}.contains(px,py)){start_intro(true);return;}
  if(page==Page::Collections) {
    for(int i=0;i<4;++i)if(ui.collection_tab(i).contains(px,py)) {
      collection_category=i;selected_row=0;redraw();return;
    }
    int count=collection_category==3?MilestoneCount:collection_size(collection_category);
    for(int i=0;i<count;++i)if(ui.collection_cell(collection_category,i).contains(px,py)) {
      selected_row=i;redraw();return;
    }
    if(collection_category==3&&ui.confirm(173,25).contains(px,py))collection_action();
  } else if(page==Page::Fishing) {
    if(fishing.phase==FishingSession::Phase::Caught&&fishing.junk){if(ui.confirm(174,25).contains(px,py))facing_action();return;}
    if(fishing.phase==FishingSession::Phase::Caught) {
      if(farm_ui::Rect{m.x+12,m.y+174,100,25}.contains(px,py))open_collections(2,fishing.species,Page::Fishing);
      else if(farm_ui::Rect{m.x+117,m.y+174,100,25}.contains(px,py))facing_action();
    } else if(ui.confirm(174,25).contains(px,py))facing_action();
  } else if (page == Page::Orders) {
    for(int i=0;i<4;++i) if(farm_ui::Rect{ui.modal().x+163,ui.modal().y+41+i*33,48,22}.contains(px,py)) {
      order_action(i);return;
    }
    if(farm_ui::Rect{ui.modal().x+12,ui.modal().y+173,98,25}.contains(px,py))order_action(4);
    if(farm_ui::Rect{ui.modal().x+117,ui.modal().y+173,99,25}.contains(px,py))order_action(5);
  } else if (page == Page::Kitchen) {
    for(int i=0;i<2;++i) if(farm_ui::Rect{ui.modal().x+163,ui.modal().y+46+i*59,48,24}.contains(px,py)) {
      kitchen_action(i);return;
    }
    if(farm_ui::Rect{ui.modal().x+12,ui.modal().y+164,202,24}.contains(px,py)) kitchen_action(2);
  } else if (page == Page::Dialogue) {
    for (int i = 0; i < 3; ++i)
      if (farm_ui::Rect{ui.modal().x + 12 + i * 69, ui.modal().y + 177, 65, 25}
              .contains(px, py)) {
        dialogue_action(i);
        return;
      }
  } else if (page == Page::World) {
    for (int i = 0; i < RegionCount; ++i)
      if (ui.world_destination(i).contains(px, py)) {
        following_npc = -1;
        go_to(Region(i),
              i == 4||i==8 ? 16
              : i == 3 ? 24
                       : 15,
              i==8?4:i == 4 ? 17 : 12, false);
        return;
      }
  } else if (page == Page::People) {
    for (int i = 0; i < 4; ++i)
      if (farm_ui::Rect{ui.modal().x + 12, ui.modal().y + 36 + i * 33, 202, 30}
              .contains(px, py)) {
        following_npc = i;
        auto p = npc_pose(state, i);
        go_to(p.region, p.x / 16, p.y / 16, true);
        return;
      }
  } else if (page == Page::Story) {
    if (ui.confirm(177, 25).contains(px, py))
      open_page(Page::Guide);
  } else if (page == Page::Shop) {
    for (int i = 0; i < 4; ++i)
      if (ui.shop_buy(i).contains(px, py)) {
        shop_action(i);
        return;
      }
    if(farm_ui::Rect{m.x+12,m.y+151,202,21}.contains(px,py)){shop_action(4);return;}
    if (ui.upgrade().contains(px, py))
      shop_action(5);
  } else if (page == Page::Settings) {
    for (int i = 0; i < 7; ++i)
      if (ui.setting(i).contains(px, py)) {
        setting_action(i);
        return;
      }
  } else if (page == Page::Bag) {
    if (ui.bag_upgrade().contains(px, py)) {
      tool_upgrade_action();
      return;
    }
    for (int i = 0; i < 2; ++i)
      if (ui.bag_action(i).contains(px, py)) {
        bag_action(i);
        return;
      }
  } else if (page == Page::Guide) {
    for (int i = 0; i < 4; ++i)
      if (ui.journal_tab(i).contains(px,py)) {
        if(i==3)open_collections();else open_page(i == 0 ? Page::World : i == 1 ? Page::People : Page::Story);
        return;
      }
    for (int i = 0; i < 8; ++i)
      if (ui.destination(i).contains(px, py)) {
        guide_route(i);
        return;
      }
  } else if (page == Page::Sleep && ui.confirm(160, 30).contains(px, py))
    sleep_now();
  else if (page == Page::Morning && ui.confirm().contains(px, py))
    page = Page::Farm;
  else if (page == Page::Letter && ui.confirm(171, 27).contains(px, py))
    page = Page::Farm;
}
} // namespace
namespace game {
const char *title() { return "晴露农场 Dewfield"; }
const char *app_id() { return "dewfield"; }
bool input_active() { return moving || route || stick || touch_down; }
bool back() {
  if(page==Page::Multiplayer){if(multiplayer_edit){multiplayer_edit=false;redraw();}else close_multiplayer();return true;}
  if(page==Page::Character){state.appearance=character_before;if(character_from_settings)open_page(Page::Settings);else {title_screen=true;page=Page::Farm;}redraw();return true;}
  if(page==Page::Intro){intro_skip=!intro_skip;redraw();return true;}
  if (!title_screen && page != Page::Farm) {
    stop_motion();
    cancel_tool();
    page = page==Page::Collections?collection_parent:Page::Farm;
    redraw();
    return true;
  }
  return false;
}
void init() {
  dewfield_net::room.bind(state);
  hit_ms=0;chop={};
  world_touch={};
  fresh(state);
  base_dirty=true;
  scene_targets_dirty=true;arrival_frame_pending=false;
  scene_surface(false);
  music_enabled(state.music);effects_enabled(state.sound_effects);
}
void settings() { open_page(Page::Settings); }
void reset() { /* Restart is deliberately not a save-deleting action. */ }
size_t serialize(uint8_t *d, size_t n) {
  if (save_locked || dewfield_net::room.guest())
    return 0;
  return encode_storage(state, d, n);
}
void load(const uint8_t *d, size_t n) {
  if (!decode(state, d, n)) {
    save_locked = true;
    msg("存档损坏，已保护原存档", "Save damaged. Original protected");
  }
  music_enabled(state.music);effects_enabled(state.sound_effects);
  base_dirty = true;
  scene_targets_dirty=true;
}
void network_update() {
  using namespace dewfield_net;auto &r=room;
  static Mode previous=Mode::Offline;static uint8_t region=0,depth=0,story=0;
  if(r.mode==Mode::Guest&&previous!=Mode::Guest){title_screen=false;page=Page::Farm;scene_surface(true);}
  if(r.teleported){cancel_tool();stop_motion();prepare_arrival();for(auto &effect:gather_effects)effect.remaining=0;hit_ms=deposit_ms=0;base_dirty=true;r.teleported=false;}
  if(region!=state.region||depth!=state.mine_depth||story!=state.story){base_dirty=true;region=state.region;depth=state.mine_depth;story=state.story;}
  if(r.changed){redraw();r.changed=false;}
  if(r.durable_dirty&&r.mode==Mode::Hosting){save();r.durable_dirty=false;}
  if(r.fish_changed){if(page==Page::Fishing)fishing=r.farmers[r.my_id].fishing;r.fish_changed=false;}
  if(r.active())for(unsigned i=0;i<MaxPlayers;++i)if(i!=r.my_id&&r.farmers[i].pose.active&&r.farmers[i].pose.walking&&r.farmers[i].pose.region==state.region)redraw();
  if(previous==Mode::Guest&&r.mode==Mode::Offline){page=Page::Farm;stop_motion();base_dirty=true;music_enabled(state.music);effects_enabled(state.sound_effects);save();msg("已离开联机，返回自己的农场","Left the room. Your farm is restored");}
  previous=r.mode;
}
bool menu_hit(int x, int y) {
  return !title_screen && page == Page::Farm &&
         layout().header_button(2).contains(x, y);
}
void draw_menu(bool paused, int row, bool exiting) {
  if (!paused)
    return;
  begin_ui();
  shade();
  int x = (WIDTH - 192) / 2, y = (HEIGHT - 180) / 2;
  panel(x, y, 192, 180);
  center_text(WIDTH / 2, y + 12, tr("PAUSED", "农场小憩"));
  const char *labels[] = {
      tr("CONTINUE", "继续游戏"), tr("SAVE PROGRESS", "保存进度"),
      tr("SAVE AND EXIT", "保存并退出"), tr("SETTINGS", "设置")};
  for (int i = 0; i < 4; ++i)
    button(x + 8, y + 40 + i * 30, 176, 27, labels[i], i == row);
  if (exiting)
    center_text(WIDTH / 2, y + 162, tr("Saving...", "保存中…"));
}
void key(Key k) {
  if(page==Page::Character){
    if(k==Key::LEFT||k==Key::RIGHT){state.appearance^=1;redraw();}
    else if(k==Key::A)character_confirm();
    else if(k==Key::B)back();
    return;
  }
  if(page==Page::Multiplayer){multiplayer_key(k);return;}
  if (title_screen) {
    if(k==Key::Y){open_multiplayer();redraw();return;}
    if(k==Key::B)return;
  if (k == Key::A) {
      title_screen = false;
      scene_surface(true);
      if(!state.character_chosen)choose_character();else if(state.intro<IntroScenes)start_intro();else msg("欢迎！点开背包里的农场手册", "Welcome! Open the farm journal");
    }
    return;
  }
  if(page==Page::Shipping){shipping_key(k);return;}
  if(page==Page::Eat){if(k==Key::A)eat_action(selected_row==1);else if(k==Key::B)eat_action(false);else if(k==Key::LEFT||k==Key::RIGHT){selected_row=1-selected_row;redraw();}return;}
  if(page==Page::Intro){if(k==Key::B)intro_skip=!intro_skip;else if(k==Key::A)intro_next();redraw();return;}
  if(page==Page::Bag&&(k==Key::L||k==Key::R)){bag_page=1-bag_page;bag_selection=bag_page*28;selected_row=-1;redraw();return;}
  if(mine_page_active()){mine_ui_key(k);redraw();return;}
  if(ranch_page_active()){ranch_key(k);redraw();return;}
  if(page==Page::Story&&k==Key::Y){start_intro(true);return;}
  if(in_mine(state)&&page==Page::Farm&&k==Key::SELECT){equip_item(state,held_item()==37?6:37);changed();return;}
  if (page == Page::Fishing) {
    if(k==Key::B) {cancel_tool();page=Page::Farm;redraw();}
    else if(k==Key::X && fishing.phase==FishingSession::Phase::Caught&&!fishing.junk)open_collections(2,fishing.species,Page::Fishing);
    else if (k == Key::A)
      facing_action();
    return;
  }
  if(page==Page::Collections) {
    int count=collection_category==3?MilestoneCount:collection_size(collection_category);
    if(k==Key::L||k==Key::R) {
      collection_category=(collection_category+(k==Key::L?3:1))%4;selected_row=0;
    } else if(k==Key::LEFT && selected_row%2)--selected_row;
    else if(k==Key::RIGHT && selected_row%2==0 && selected_row+1<count)++selected_row;
    else if(k==Key::UP && selected_row>=2)selected_row-=2;
    else if(k==Key::DOWN && selected_row+2<count)selected_row+=2;
    else if(k==Key::A)collection_action();
    else if(k==Key::B)page=collection_parent;
    redraw();return;
  }
  if (page != Page::Farm) {
    if(page==Page::Orders&&k==Key::Y){open_page(Page::Calendar);return;}
    if(page==Page::Guide&&k==Key::X){open_multiplayer();return;}
    if(page==Page::Guide&&k==Key::Y){open_collections();return;}
    if(page==Page::Forecast||page==Page::Calendar) {
      if(page==Page::Calendar&&(k==Key::LEFT||k==Key::RIGHT||k==Key::UP||k==Key::DOWN)) {
        selected_row=std::clamp(selected_row+(k==Key::LEFT?-1:k==Key::RIGHT?1:k==Key::UP?-7:7),0,27);redraw();return;
      }
      if(k==Key::A&&page==Page::Shipping) {if(dewfield_actions::unship(state))changed();}
      else if(k==Key::A||k==Key::B)page=Page::Farm;
      redraw();return;
    }
    if (page == Page::Guide &&
        (k == Key::L || k == Key::R || k == Key::SELECT)) {
      open_page(k == Key::L   ? Page::World
                : k == Key::R ? Page::People
                              : Page::Story);
      return;
    }
    if (k == Key::B) {
      page = Page::Farm;
      return;
    }
    if(page==Page::World) {
      int dx=(k==Key::RIGHT)-(k==Key::LEFT),dy=(k==Key::DOWN)-(k==Key::UP);
      if(dx||dy)selected_row=layout().world_neighbor(selected_row,dx,dy);
    } else if (page == Page::Guide) {
      if (k == Key::UP && selected_row >= 2)
        selected_row -= 2;
      if (k == Key::DOWN && selected_row + 2 < (page == Page::World ? RegionCount : 8))
        selected_row += 2;
      if (k == Key::LEFT && (selected_row % 2))
        --selected_row;
      if (k == Key::RIGHT && !(selected_row % 2) && selected_row + 1 < (page == Page::World ? RegionCount : 8))
        ++selected_row;
    } else if (page == Page::People || page == Page::Dialogue) {
      int count = page == Page::People ? 4 : 3;
      if (k == Key::UP || k == Key::LEFT)
        selected_row = (selected_row + count - 1) % count;
      if (k == Key::DOWN || k == Key::RIGHT)
        selected_row = (selected_row + 1) % count;
    } else if (page == Page::Orders || page == Page::Kitchen) {
      int count=page==Page::Orders?6:3;
      if(k==Key::UP||k==Key::LEFT) selected_row=(selected_row+count-1)%count;
      if(k==Key::DOWN||k==Key::RIGHT) selected_row=(selected_row+1)%count;
    } else if (page == Page::Settings) {
      if (k == Key::UP)
        selected_row = (selected_row + 6) % 7;
      if (k == Key::DOWN)
        selected_row = (selected_row + 1) % 7;
    } else if (page == Page::Bag) {
      if (k == Key::SELECT)
        tool_upgrade_action();
      if(k==Key::Y){open_page(Page::Guide);return;}
      if(selected_row<0) {
        if(k==Key::LEFT&&bag_selection%7) --bag_selection;
        if(k==Key::RIGHT&&bag_selection%7<6) ++bag_selection;
        if(k==Key::UP&&bag_selection%28>=7) bag_selection-=7;
        if(k==Key::DOWN) {
          if(bag_selection%28<21&&bag_selection+7<InventorySize)bag_selection+=7;
          else selected_row=bag_selection%7>=3?1:0;
        }
      } else {
        if(k==Key::LEFT)selected_row=0;
        if(k==Key::RIGHT)selected_row=1;
        if(k==Key::UP){bag_selection=std::min(InventorySize-1,bag_page*28+21+bag_selection%7);selected_row=-1;}
      }
    } else {
      if (k == Key::UP)
        selected_row = std::max(0, selected_row - 1);
      if (k == Key::DOWN)
        selected_row = std::min(page==Page::Shop?5:4, selected_row + 1);
    }
    if (k == Key::A) {
      if (page == Page::World) {
        following_npc = -1;
        go_to(Region(selected_row),
              selected_row == 4||selected_row==8 ? 16
              : selected_row == 3 ? 24
                                  : 15,
              selected_row==8?4:selected_row == 4 ? 17 : 12, false);
      } else if (page == Page::People) {
        following_npc = selected_row;
        auto p = npc_pose(state, selected_row);
        go_to(p.region, p.x / 16, p.y / 16, true);
      } else if (page == Page::Orders) order_action(selected_row);
      else if (page == Page::Kitchen) kitchen_action(selected_row);
      else if (page == Page::Dialogue)
        dialogue_action(selected_row);
      else if (page == Page::Story)
        open_page(Page::Guide);
      else if (page == Page::Shop) {
        shop_action(selected_row);
      } else if (page == Page::Guide)
        guide_route(selected_row);
      else if (page == Page::Sleep)
        sleep_now();
      else if (page == Page::Settings)
        setting_action(selected_row);
      else if (page == Page::Bag) {
        if(selected_row>=0)bag_action(selected_row);
        else {select_slot(state,state.active_slot==bag_selection?-1:bag_selection);changed();}
      }
      else
        page = Page::Farm;
    }
    redraw();
    return;
  }
  if (unsigned(k) < 4) {
    navigate(int(k));
    return;
  }
  if(k==Key::B){interact_facing();redraw();return;}
  if (k == Key::A) {
    repeat_use=held_item()<12||held_item()==37;
    facing_action();
  }
  else if(swing&&(k==Key::L||k==Key::R||k==Key::SELECT))return;
  else if (k == Key::X)
    open_page(Page::Bag);
  else if (k == Key::Y)
    open_page(Page::Guide);
  else if (k == Key::L) {
    select_slot(state,
                (int(state.active_slot < 7 ? state.active_slot : 0) + 6) % 7);
    changed();
  } else if (k == Key::R) {
    select_slot(state,
                (int(state.active_slot < 7 ? state.active_slot : 6) + 1) % 7);
    changed();
  } else if (k == Key::SELECT) {
    cycle_seeds();
  }
}
void pointer(Phase phase, int x, int y) {
  if (phase == Phase::CANCEL) {
    if(world_touch.active){route=false;route_action=false;journey_region=following_npc=following_animal=-1;}
    world_touch={};
    touch_down = false;
    drag_from = -1;
    drag_active = false;
    action_hold = action_touch = false;
    stick = false;
    held_direction = -1;
    if (title_screen)
      redraw();
    return;
  }
  if (phase == Phase::DOWN) {
    touch_down = true;
    touchx = x;
    touchy = y;
    drag_from = -1;
    drag_active = false;
    if (title_screen) {
      redraw();
      return;
    }
    auto ui = layout();
    if(page==Page::Farm&&swing&&ui.belt().contains(x,y)) {touch_down=false;return;}
    if (page == Page::Bag) {
      for(int i=bag_page*28;i<std::min(InventorySize,bag_page*28+28);++i)
        if (ui.bag_slot(i).contains(x, y)) {
          bag_selection = i;
          drag_from = i;
          drag_x = x;
          drag_y = y;
          redraw();
          return;
        }
    }
    if (page == Page::Farm) {
      for (int i = 0; !swing && i < HotbarSize; ++i)
        if (ui.tool(i).contains(x, y)) {
          drag_from = i;
          drag_x = x;
          drag_y = y;
          return;
        }
      if (state.show_joystick && ui.joystick().contains(x, y)) {
        stick = true;
        stickx = x;
        sticky = y;
        route = false;
      } else if (state.show_action && ui.action().contains(x, y)) {
        repeat_use=held_item()<12||held_item()==37;
        action_hold = action_touch = true;
        facing_action();
      } else world_touch_start(x,y);
    }
    return;
  }
  if(phase==Phase::MOVE&&page==Page::Bag&&drag_from>=0) {
    auto m=layout().modal();
    int requested=farm_ui::Rect{m.x+12,m.y+7,20,20}.contains(x,y)?0:farm_ui::Rect{m.x+170,m.y+7,20,20}.contains(x,y)?1:bag_page;
    if(requested!=bag_page){bag_page=requested;drag_active=true;redraw();}
  }
  if (phase == Phase::MOVE) {
    if(world_touch.active) {
      world_touch.x=std::clamp(x,0,WIDTH-1);world_touch.y=std::clamp(y,0,HEIGHT-1);
      if(world_touch_dragged(x,y))world_touch_follow();
      return;
    }
    if (drag_from >= 0) {
      drag_x = x;
      drag_y = y;
      if (state.slots[drag_from] &&
          std::abs(x - touchx) + std::abs(y - touchy) >= 5)
        drag_active = true;
      redraw();
      return;
    }
    if (stick) {
      auto joystick = layout().joystick();
      stickx =
          std::clamp(x, joystick.center_x() - 20, joystick.center_x() + 20);
      sticky =
          std::clamp(y, joystick.center_y() - 20, joystick.center_y() + 20);
    }
    return;
  }
  if (phase != Phase::UP || !touch_down)
    return;
  touch_down = false;
  if(world_touch.active){
    // A fast swipe can arrive as DOWN/UP with its intermediate MOVE coalesced.
    if(world_touch_dragged(x,y))world_touch_follow();
    world_touch_finish();return;
  }
  if (action_touch) {
    repeat_use=false;
    action_hold = action_touch = false;
    return;
  }
  if (drag_from >= 0) {
    int source = drag_from;
    drag_from = -1;
    if (drag_active) {
      int destination = -1;
      for(int i=page==Page::Bag?bag_page*28:0;i<(page==Page::Bag?std::min(InventorySize,bag_page*28+28):HotbarSize);++i)
        if ((page == Page::Bag ? layout().bag_slot(i) : layout().tool(i))
                .contains(x, y))
          destination = i;
      if (destination >= 0 && swap_slots(state, source, destination))
        changed();
    } else if (page == Page::Farm && layout().tool(source).contains(x, y)) {
      select_slot(state, state.active_slot == source ? -1 : source);
      changed();
    } else if (page == Page::Bag && source < InventorySize &&
               layout().bag_slot(source).contains(x, y)) {
      select_slot(state, state.active_slot == source ? -1 : source);
      changed();
    }
    drag_active = false;
    redraw();
    return;
  }
  if (stick) {
    stick = false;
    held_direction = -1;
    return;
  }
  if (std::abs(x - touchx) + std::abs(y - touchy) > 18)
    return;
  if (title_screen) {
    if(multiplayer_title_button().contains(x,y)){open_multiplayer();redraw();return;}
    title_screen = false;
    scene_surface(true);
    if(!state.character_chosen)choose_character();else if(state.intro<IntroScenes)start_intro();
    else if(state.day==1&&state.minute<=365&&!state.harvested)msg("点地块自动操作，背包里有手册", "Tap tiles to farm. Journal in bag");
    else toast_ms=0;
    redraw();
    return;
  }
  if(page==Page::Intro) {
    if(intro_skip_button().contains(x,y))intro_skip=!intro_skip;
    else if(intro_next_button().contains(x,y))intro_next();redraw();return;
  }
  if (page != Page::Farm) {
    panel_tap(x, y);
    redraw();
    return;
  }
  auto ui = layout();
  if(in_mine(state))for(int i=0;i<5;++i)if(mine_quick(i).contains(x,y)){mine_quick_action(i);return;}
  if (ui.header_button(0).contains(x, y)) {
    open_page(Page::Bag);
    return;
  }
  if (ui.header_button(1).contains(x, y)) {
    open_page(Page::Guide);
    return;
  }
  if(ui.calendar().contains(x,y)){open_page(Page::Calendar);return;}
  if (ui.vitals().contains(x, y) ||
      ui.header_button(2).contains(x, y))
    return;
  if (ui.belt().contains(x, y))
    return;
  if ((toast_ms || route) && notice().box.contains(x, y)) {
    if (toast_ms) {
      toast_ms = 0;
      redraw();
    }
    return;
  }
  if (!toast_ms && !route && !caption_over_entry() && ui.caption(caption_width()).contains(x, y)) {
    if(food_energy(held_item()))request_eat();
    else if (held_item() >= 8 && held_item() <= 11)cycle_seeds();
    return;
  }
  if (state.show_action && ui.action().contains(x, y)) {
    facing_action();
    return;
  }
}
void tick(uint32_t elapsed) {
  for(auto& step:footprints)step.remaining=elapsed<step.remaining?step.remaining-elapsed:0;
  soundscape(title_screen?0:state.region,title_screen?0:state.weather,title_screen?600:state.minute);
  for(auto &effect:gather_effects)if(effect.remaining) {
    effect.remaining=effect.remaining>elapsed?effect.remaining-elapsed:0;redraw();
  }
  if(deposit_ms) {deposit_ms=deposit_ms>elapsed?deposit_ms-elapsed:0;redraw();}
  if (hit_ms) {
    hit_ms = hit_ms > elapsed ? hit_ms - elapsed : 0;
    redraw();
  }

  if (toast_ms) {
    bool expires = toast_ms <= elapsed;
    toast_ms = expires ? 0 : toast_ms - elapsed;
    if (expires)
      redraw();
  }
  if (title_screen)
    return;
  if(page==Page::Intro){intro_elapsed+=elapsed;redraw();return;}
  if (swing) {
    auto before=swing;
    swing = swing > elapsed ? swing - elapsed : 0;
    // Only sound the downswing of a pending, valid action. A long tick
    // spanning contact must never replace the actual impact with a swish.
    if(pending_tool.active && swing>unsigned(art::tool_anim::impact_remaining(action_tool,action_grade))) {
      bool pour=action_tool==int(Tool::Water);
      unsigned cue=art::tool_anim::duration(action_tool,action_grade)*
                   (256-(pour?art::tool_anim::FirstDrop:84))/256;
      if(before>cue && swing<=cue)
        sound(pour?dewfield_audio::Sfx::Pour:dewfield_audio::Sfx::Swing);
    }
    if(pending_tool.active && swing<=unsigned(art::tool_anim::impact_remaining(action_tool,action_grade))) {
      auto pending=pending_tool;pending_tool.active=false;
      committing_tool=true;action(pending.x,pending.y);committing_tool=false;
    }
    redraw();
  }
  if (page == Page::Fishing) {
    auto phase=fishing.phase;fishing.tick(elapsed);
    if(phase!=FishingSession::Phase::Caught&&phase!=FishingSession::Phase::Escaped)redraw();
    return;
  }
  if (page != Page::Farm)
    return;
  if(in_mine(state)&&!dewfield_net::room.active()) {
    int old_health=state.health;bool nearby=false;for(auto &m:state.mobs)if(m.hp&&std::abs(int(m.x)-state.px)+std::abs(int(m.y)-state.py)<160)nearby=true;
    if(mine_tick(state,elapsed)){cancel_tool();stop_motion();prepare_arrival();base_dirty=true;page=Page::Letter;mine_letter=true;std::snprintf(letter,sizeof(letter),"%s",tr("Alan found you in the mine and brought you home. You kept your belongings; rescue costs up to 500G. Rest, eat, and try again.","阿岚把你从矿洞带回了家。背包物品保留，救援最多花费500金币。先休息、吃点东西，再准备下一次探险吧。"));changed();return;}
    if(nearby||state.invulnerable)redraw();if(old_health!=state.health){sound(dewfield_audio::Sfx::Hurt);changed();}
  }
  // NPCs share the player's continuous movement clock. Refresh while a
  // visible villager walks; keep the low idle rate when everyone is still.
  for(int id=0;id<NpcCount;++id) {
    auto p=npc_pose(state,id,clock_acc);
    if(unsigned(p.region)==state.region && p.walking && p.x>=camx-24 && p.x<camx+world_width()+24 && p.y>=camy-32 && p.y<camy+world_height()+32) {redraw();break;}
  }
  if(state.overwork>=10) { stop_motion();sleep_now(true);msg("体力透支，醒来时已回到家中","Overworked. You woke up at home");return; }
  if(!action_hold && !held(Key::A))repeat_use=false;
  if ((action_hold || held(Key::A)) && repeat_use && !swing)
    facing_action();
  static uint32_t ambience_ms=0;ambience_ms+=elapsed;
  if(ambience_ms>=9000){ambience_ms=0;
    if(!state.region&&state.ranch&&state.px/16>=8&&state.px/16<=24&&state.py/16>=16){int kind=0;static unsigned voice=0;for(int n=0;n<AnimalMax;++n){auto &a=state.animals[voice++%AnimalMax];if(a.kind){kind=a.kind;break;}}if(kind)sound(dewfield_audio::Sfx(unsigned(dewfield_audio::Sfx::Chicken)+kind-1));}
    else if(!indoors(state.region))sound(state.minute>=1080?dewfield_audio::Sfx::Crickets:dewfield_audio::Sfx::Birds);
  }
  static uint32_t rain_ms=0;rain_ms+=elapsed;
  if(rain_ms>=1100){rain_ms=0;if(!indoors(state.region)&&state.rain)sound(dewfield_audio::Sfx::Rain);}
  clock_acc += elapsed;
  if (clock_acc >= 500) {
    clock_acc -= 500;
    if(!dewfield_net::room.active())++state.minute;
    if(state.minute==1440)msg("已经午夜，记得回家休息","Midnight. Remember to rest at home");
    if(state.minute==1500)msg("凌晨一点，两点就会昏睡","1 AM. You will pass out at 2 AM");
    if (state.minute >= 1560) {
      stop_motion();
      sleep_now(true);
      msg("夜深了，农夫也需要休息", "Time to rest");
      return;
    }
    if (state.minute % 20 == 0)
      save();
    redraw();
  }
  anim_acc += elapsed;
  unsigned frame_ms = in_mine(state) ? 100 : 160;
  if (anim_acc >= frame_ms) {
    anim_acc %= frame_ms;
    ++animation;
    redraw();
  }
  bool was_walking = walking;
  walking = false;
  if(world_touch.active){world_touch.elapsed=std::min(1000u,world_touch.elapsed+elapsed);if(!world_touch.portal&&world_touch.elapsed>=220)world_touch_follow();}
  int d = -1;
  for (int i = 0; i < 4; ++i)
    if (held(Key(i)))
      d = i;
  if (stick) {
    auto joystick = layout().joystick();
    int dx = stickx - joystick.center_x(), dy = sticky - joystick.center_y();
    if (std::abs(dx) > 5 || std::abs(dy) > 5)
      d = std::abs(dx) > std::abs(dy) ? (dx > 0 ? 1 : 3) : (dy > 0 ? 2 : 0);
  }
  if(world_touch.active&&world_touch.following)d=finger_direction();
  if (d >= 0 && !moving && !swing)
    navigate(d);
  if(route&&!moving&&in_mine(state)&&combat_target>=0){auto &m=state.mobs[combat_target];if(!m.hp){route=false;combat_target=-1;}else{targetx=m.x/16;targety=m.y/16;route_action=true;}}
  if (route && !moving && following_npc >= 0) {
    auto p = npc_pose(state, following_npc);
    if (unsigned(p.region) != state.region) {
      // Preserve the approach/threshold stages while tracking someone in
      // another region. Replanning on every tick would restart the doorway.
      if(journey_region!=int(p.region))go_to(p.region,p.x/16,p.y/16,true);
      else {journey_x=p.x/16;journey_y=p.y/16;}
    }
    else {
      if(!moving&&near(state,p.x/16,p.y/16)){int id=following_npc;talk_to(id);return;}
      journey_region = -1;
      route_portal=-1;approaching_portal=false;route_action=true;
      targetx = p.x / 16;
      targety = p.y / 16;
    }
  }
  if(following_animal>=0) {
    int id=following_animal;
    if(state.region||!state.animals[id].kind){following_animal=-1;route=false;}
    else {auto p=animal_pose(state,id,clock_acc);targetx=p.x/16;targety=p.y/16;route_action=true;
      if(!moving&&near(state,targetx,targety)){ranch_index=id;open_page(Page::Animal);return;}
    }
  }
  if (route && !moving && !swing) {
    int tx = state.px / 16, ty = state.py / 16;
    if ((route_action && near(state, targetx, targety)) ||
        (!route_action && tx == targetx && ty == targety)) {
      // Pressing may approach an object immediately, but only releasing a tap
      // authorizes using it. A drag/hold takes over as movement instead.
      if(world_touch.active&&!world_touch.ground&&!world_touch.following&&!world_touch.portal){if(was_walking)redraw();return;}
      if(route_portal>=0 && approaching_portal) {
        const auto &p=Portals[route_portal];
        approaching_portal=false;targetx=p.x;targety=p.y;
        dir=portal_heading(p);redraw();return;
      }
      if (route_action && swing) {
        redraw();
        return;
      }
      bool use = route_action;
      route = false;
      if(targetx!=tx||targety!=ty)
        dir = std::abs(targetx - tx) > std::abs(targety - ty)
                  ? (targetx > tx ? 1 : 3)
                  : (targety > ty ? 2 : 0);
      if(combat_target>=0&&in_mine(state)){auto &m=state.mobs[combat_target];int dx=int(m.x)-state.px,dy=int(m.y)-state.py;dir=std::abs(dx)>std::abs(dy)?(dx>0?1:3):(dy>0?2:0);combat_target=-1;}
      if (use)action(targetx, targety);
    } else {
      int nx, ny;
      if (next_step(state, targetx, targety, nx, ny, route_action)) {
        stepx = nx * 16 + 8;
        stepy = ny * 16 + 8;
        dir = nx != tx ? (nx > tx ? 1 : 3) : (ny > ty ? 2 : 0);
        moving = true;
        manual_step=false;
      } else {
        route = false;
        msg("暂时走不到，先清理挡路的杂物",
            "Path blocked. Clear obstacles first");
      }
    }
  }
  if (moving && !swing) {
    move_acc += elapsed * movement_speed(state);
    int amount = move_acc / 1000;
    move_acc %= 1000;
    int before_x = state.px, before_y = state.py;
    int dx = stepx - state.px, dy = stepy - state.py;
    if (dx)
      state.px += std::clamp(dx, -amount, amount);
    if (dy)
      state.py += std::clamp(dy, -amount, amount);
    int traveled =
        std::abs(int(state.px) - before_x) + std::abs(int(state.py) - before_y);
    walk_distance += traveled;
    // Carry distance through a tile boundary instead of losing the final
    // pixels every step, especially when frame delivery is uneven.
    if ((route || d >= 0) && amount > traveled)
      move_acc += unsigned(amount - traveled) * 1000;
    // A fractional-pixel tick is still walking; never flash the idle pose.
    walking = traveled > 0 || (moving && amount == 0);
    if (state.px == stepx && state.py == stepy) {
      moving = false;
      if (const auto *p=portal_at(state,state.px/16,state.py/16);
          p && (manual_step||route_portal==int(p-Portals)) && crossed_portal(*p,before_x,before_y,state.px,state.py,dir)) {
        action(state.px / 16, state.py / 16);
        return;
      }
      save();
    }
    redraw();
  }
  static unsigned sounded_step=0;
  if(walking&&walk_distance/24!=sounded_step) {
    sounded_step=walk_distance/24;
    bool interior=indoors(state.region);
    bool grass=!interior && ground(state,state.px/16,state.py/16)==Ground::Grass;
    sound(interior?dewfield_audio::Sfx::StepWood:grass?dewfield_audio::Sfx::StepGrass:dewfield_audio::Sfx::StepDirt);
    if(!interior || in_mine(state)) {
      using Step=art::fx::Footprint;
      int side=(sounded_step&1)?1:-1;
      auto kind=in_mine(state)?Step::Dust:state.rain?Step::Wet:
                season()==3?Step::Snow:grass?Step::Grass:Step::Dust;
      footprints[sounded_step%3]={int16_t(state.px+(dir&1 ? 0 : side*3)),
                                  int16_t(state.py),int8_t(side),kind,Step::Lifetime};
    }
  }
  if (walking != was_walking)
    redraw();
}
void draw() {
  dewfield_net::Pose pose;pose.dir=uint8_t(swing?action_direction:dir);pose.frame=uint8_t(walking?walk_frame(walk_distance):0);
  pose.walking=walking;pose.distance=uint16_t(walk_distance);pose.swing=uint16_t(swing);
  pose.target_x=int16_t(std::clamp(action_target.x,0,511));pose.target_y=int16_t(std::clamp(action_target.y,0,383));
  dewfield_net::room.update_visual(pose);
  if (title_screen) {
    cover_background(title_art::pixels, title_art::Width, title_art::Height);
    title_overlay();
    return;
  }
  if(page==Page::Intro){draw_intro();return;}
  if(page==Page::Multiplayer&&multiplayer_from_title)cover_background(title_art::pixels,title_art::Width,title_art::Height);
  else scene();
  bool casting = page == Page::Fishing && swing && action_tool == 6 &&
                 fishing.phase == FishingSession::Phase::Waiting;
  if (page != Page::Farm && !casting)
    shade();
  begin_ui();
  if (casting) {
    icon_button(layout().close(), farm_ui::Icon::Close);
    int baseline = layout().belt().y;
    panel(WIDTH / 2 - 46, baseline, 92, 22);
    center_text(WIDTH / 2, baseline + 5, tr("Casting...", "抛竿中…"));
  } else if (page == Page::Farm)
    hud();
  else {
    modal();
  }
  drag_overlay();
  if (save_locked) {
    panel(4, 39, WIDTH - 8, 21);
    center_text(
        WIDTH / 2, 43,
        tr("Save damaged: original protected", "存档损坏：原文件已保护"));
  }
}
} // namespace game
