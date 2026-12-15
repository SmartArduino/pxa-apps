// SPDX-License-Identifier: MIT
#pragma once
#include "core.hpp"
#include "player_pose.hpp"
#include "ui_layout.hpp"
#include <pxa/game.hpp>
#include <algorithm>
#include <pxa/canvas.hpp>
#include <pxa/ui_display.hpp>
namespace relic {

struct Face {std::array<int16_t,8> xy,uv;std::array<uint16_t,4> depths;float depth;uint16_t color;int8_t material=-1;uint8_t light=7,palette=0,layer=0;std::array<uint8_t,4> shades{};};
enum class UiIcon {
    Trophy,Coin,Pause,Left,Right,Back,Trail,Temple,Bend,Panther,Shield,Magnet,Rush,
    Journal,Explorer,Help,Quality,Sound,Mute,Home,Retry,Jump,Slide,Check
};
struct Renderer {
    UiTarget pressed=UiTarget::None;
    float camera_pitch_sin=.245f,camera_pitch_cos=.969523f;
    int width=296,height=240,quality=0,count=0,peak_faces=0; float safe_x=0,safe_y=0; bool text_alpha=true; bool textures=true,depth=true;uint8_t mesh_layer=0;uint32_t skipped=0;int theme=0; float time=0,camera_x=0,roll=0,travel=0,bob=0;
    // Retain fitted glyph positions for each running HUD label. The frame
    // still paints its sprite batches onto the new back buffer every tick.
    struct HudLabel {
        char text[96]{};
        UiRect box{};
        float size=0;
        int alignment=0;
        bool small_ascii=false;
        uint8_t counts[2]{};
        pxa::game::Sprite glyphs[2][32]{};
    };
    HudLabel hud_labels[7]{};
    unsigned hud_label_index=0;
    void hud_text(pxa::game::Frame&,const char*,UiRect,float,uint32_t,int);
    Face faces[1088]{};
    uint16_t draw_order[1088]{};
    float camera_height=3.5f,camera_z=-4.65f,runner_x=0,runner_z=.8f;
    float art_scale=1,gallery_scale=1,hud_skin_scale=1;
    bool half_scenery[3]{},half_props=false,effects_loaded=false;
    bool compact_view() const { return width>=height&&height<=240; }
    static constexpr unsigned cast_start=123, cast_rows=5;
    bool cast_palette=false;
    int cast_theme=-1,requested_theme=-1,lighting_retry=0;
    static int biome_at(float distance){return int(distance/400.f)%3;}
    pxa::Result<bool> sync_lighting(pxa::game::Renderer&,const State&);
    uint8_t cast_light(int level) const {
        return uint8_t(cast_palette?cast_start+std::clamp(level-3,0,int(cast_rows)-1):level);
    }
    unsigned stride_skin=runner_count;
    static constexpr int stride_material=57,effect_material=-3;
    enum class Effect : uint8_t { Shadow, Glow, Spark, Shell, Ripple, Flare, Flame, Sun, Ward, Flux, Wake };
    void effect(Effect,V3 center,float span,float height,uint32_t color,uint8_t layer=3);
    void runner_effects(const State&);
    bool gallery_loaded=false, scenery_palette=false,rich_art=false,sanctum_loaded=false,actor_textures=false,mist_palette=false,paving_loaded[3]{},prop_textures=false,tree_textures=false,direct_hud=false,hud_skin_loaded=false,hud_icons_loaded=false;
    void artwork(pxa::game::Frame&,uint8_t slot,UiRect box,UiRect source,bool cutout=false);
    void plaque(pxa::game::Frame&,UiRect);
    enum class HudPlate {Stats, Quest, Pause, Notice, Warning, Status, Empty, Filled};
    void hud_plate(pxa::game::Frame&,UiRect,HudPlate skin=HudPlate::Quest);
    void hud_meter(pxa::game::Frame&,UiRect,float);
    void icon(pxa::game::Frame&,UiIcon,UiRect);
    const pxa::Asset* controls=nullptr;
    void skybox(pxa::game::Frame&, float heading);
    float view_cos=1,view_sin=0,focal=0,screen_y=0;
    struct ClipPlane {V3 normal,absolute;float offset;};
    ClipPlane view_planes[5]{};
    bool object_culling=true;
    uint32_t culled_objects=0;
    pxa::ui::CanvasCommands<4000>* overlay=nullptr;
    const pxa::ui::DisplayMetrics* display=nullptr;
    const pxa::Asset* title_logo=nullptr;
    const pxa::Asset* title_background=nullptr;
    const pxa::Asset* action_lettering=nullptr;
    const pxa::Asset* hud_lettering=nullptr;
    const pxa::Asset* hd_hud=nullptr;
    const pxa::Asset* panel_skin=nullptr;
    const pxa::Asset* button_skin=nullptr;
    std::array<const pxa::Asset*,4> heading_skins{};
    std::array<const pxa::Asset*,9> panel_slices{};
    std::array<const pxa::Asset*,3> button_slices{};
    int heading_pixels=48;
    bool drawing_ui=false,native_menu=false,running_ui=false;
    bool hd_running=false;
    pxa::ui::CanvasRegion canvas_box(UiRect) const;
    void hud_image(pxa::ui::CanvasRegion,UiRect);
    float hud_margin=0;
    void configure_layout();
    UiLayout layout()const{return {float(width),float(height),ui_scale(),safe_x,safe_y,display&&display->shape==2,hud_margin};}
    float ui_scale() const {
        if(display)return ui_pixel_scale(display->width,display->height)*height/display->height;
        return ui_pixel_scale(width,height);
    }
    unsigned runner_skin=0,journal_page=0;uint32_t medal_bits=0;
    bool confirm_unlock=false;
    static constexpr float roster_front=2.95f;
    float roster_yaw=roster_front;
    uint8_t skin_slots[runner_count]{4,13,14};
    bool skin_resident[runner_count]{};
    bool set_runner_skin(pxa::game::Renderer&,unsigned id);
    bool paged=false,run_assets=false;
    bool compact_dialog(Mode mode) const {
        return paged&&direct_hud&&display&&display->shape==2&&(mode==Mode::Paused||mode==Mode::Dead);
    }
    bool upload(pxa::game::Renderer& target,bool page_assets=false);
    bool sync_page(pxa::game::Renderer&,bool running);
    void upload_details(pxa::game::Renderer& target);
    void loading_logo(pxa::game::Frame& frame);
    bool covered_title(const State& state) const { return state.mode==Mode::Title&&native_menu&&display&&title_background; }
    bool visible_box(V3 center,V3 half_extent) const;
    void render(pxa::game::Frame& f,const State& s,const Save& save);
    void face(V3 a,V3 b,V3 c,V3 d,uint32_t color,float light=1,int material=-1,const float (*mapped_uv)[2]=nullptr);
    void box(float x,float y,float z,float w,float h,float d,uint32_t color,int material=-1);
    void limb(V3 a,V3 b,float radius,uint32_t color,int sides=6,bool closed=false,int material=-1);
    void token(V3 center,float width,float height,float yaw,int material,uint32_t color);
    void paving(V3 a,V3 b,V3 c,V3 d,int row,const float uv[4][2],uint32_t stone);
    void update_view_planes();
    void road_segment(const State&,float begin,float end,int exit_direction);

    void broken_bridge(float center, uint32_t stone);
    void fallen_tree(float z);
    void tree(float x,float z,int variant);
    void cliff(int side,int index,float x,float z,int biome);
    bool guardian_texture=false;
    void monster(const State& s);
    void panel(pxa::game::Frame& f,float x,float y,float w,float h,uint32_t fill,uint32_t border);
    void wayside_card(float x,float bottom,float z,float half_width,float height,int material);
    void idol(float x,float z,float scale);
    void runner(const State& s);
    void text(pxa::game::Frame& f,const char* str,float x,float y,float scale,uint32_t color,bool center=false);
    void rect(pxa::game::Frame& f,float x,float y,float w,float h,uint32_t color);
    void text_box(pxa::game::Frame& f,const char* text,UiRect box,float pixels,uint32_t color,int align=1,bool shadow=false);
    bool inscription(pxa::game::Frame&,const char*,UiRect,float,int);
    void heading(pxa::game::Frame& f,const char* text,UiRect box);
};
}
