#pragma once
#include <pxa/ui_display.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <limits>
namespace voxel {
struct Rect {
    int x=0,y=0,w=0,h=0;
    bool contains(int px,int py)const noexcept{return px>=x&&py>=y&&px<x+w&&py<y+h;}
    int cx()const noexcept{return x+w/2;} int cy()const noexcept{return y+h/2;}
};
// Very tall viewports benefit from putting the two thumb regions beside
// each other. Square and moderately tall screens retain their normal layout.
inline bool needs_landscape(const pxa::WindowMetrics& window) noexcept {
    const auto w=window.pixel_width,h=window.pixel_height;
    if(!w||std::uint64_t(h)*2<std::uint64_t(w)*3)return false;
    const auto landscape_rotations=window.native_width>window.native_height?0b0101:0b1010;
    return (window.supported_rotations&landscape_rotations)!=0;
}

struct ControlLayout {
    pxa::ui::DisplayMetrics display;
    float scale=1, text_scale=1, stick_radius=36;
    Rect menu, bag, actions[5], direct_actions[2], hotbar, move_zone;
    int stick_home_x=0,stick_home_y=0;
    Rect action(int index,bool direct) const noexcept {
        if(direct&&(index==2||index==4))return direct_actions[index==4];
        return actions[index==4?3:index];
    }
    std::pair<int,int> stick_center(int x,int y,bool direct) const noexcept {
        const auto zone=movement_zone(direct);
        const int radius=int(std::ceil(stick_radius*.82f));
        const int cy=std::clamp(y,zone.y+radius,std::max(zone.y+radius,zone.y+zone.h-radius));
        const auto [left,right]=horizontal(cy-radius,2*radius);
        const int min_x=std::max(zone.x,left)+radius;
        return {std::clamp(x,min_x,std::max(min_x,std::min(right,zone.x+zone.w)-radius)),cy};
    }
    int slot=22,gap=2;
    Rect movement_zone(bool tap_blocks)const noexcept {
        if(!tap_blocks)return move_zone;
        // Leave the centre ray and the terrain around it available to the right
        // thumb, including after logical coordinates round to surface pixels.
        const int bottom=move_zone.y+move_zone.h;
        const int top=std::max(move_zone.y,height()*53/100);
        return {move_zone.x,top,std::max(1,width()*38/100-move_zone.x),std::max(1,bottom-top)};
    }
    int width()const noexcept{return int(display.width);} int height()const noexcept{return int(display.height);}
    // Intersection of the safe rectangle and the rounded outline at both
    // vertical edges of a control. Computed only when metrics change.
    std::pair<int,int> horizontal(int y,int h)const noexcept {
        float left=float(display.safe.left),right=float(width()-int(display.safe.right));
        auto edge=[&](int yy){
            float l=0,r=float(width());
            for(int side=0;side<2;++side)for(int bottom=0;bottom<2;++bottom){
                int index=bottom?(side?2:3):(side?1:0);
                float radius=std::min(float(display.corners[index]),float(std::min(width(),height()))/2);
                if(display.shape==2) radius=float(std::min(width(),height()))/2;
                float dy=bottom?float(yy)-(height()-radius):radius-float(yy);
                if(radius>0&&dy>0){
                    float inset=radius-std::sqrt(std::max(0.f,radius*radius-dy*dy));
                    if(side)r=std::min(r,float(width())-inset);else l=std::max(l,inset);
                }
            }
            left=std::max(left,l);right=std::min(right,r);
        };edge(y);edge(y+h);return {int(std::ceil(left)),int(std::floor(right))};
    }
    Rect row(int y,int h,int desired)const noexcept {
        auto [l,r]=horizontal(y,h);int margin=std::max(2,int(5*scale));
        int w=std::max(1,std::min(desired,r-l-2*margin));return {(l+r-w)/2,y,w,h};
    }
    // A menu stays on the screen's centerline unless a cutout intersects it.
    Rect menu_row(int y,int h,int desired)const noexcept {
        auto [left,right]=horizontal(y,h);
        const int pad=std::max(2,int(5*scale));
        left+=pad;right-=pad;
        // Match the larger inset on both sides. Moving a near-full-width
        // panel sideways makes every heading jump between menu pages.
        const int inset=std::max(left,width()-right);
        const int w=std::max(1,std::min(desired,width()-2*inset));
        return {(width()-w)/2,y,w,h};
    }
    int menu_top(int group_height)const noexcept {
        const int safe_top=int(display.safe.top),safe_bottom=height()-int(display.safe.bottom);
        return std::clamp((height()-group_height)/2,safe_top,std::max(safe_top,safe_bottom-group_height));
    }
    int title_top()const noexcept {
        const int group=int(66*scale)+3*std::max(20,int(29*scale))+
            2*std::max(3,int(6*scale))+std::max(4,int(7*scale));
        return menu_top(group);
    }
    static ControlLayout make(pxa::ui::DisplayMetrics d,int quick_count=9)noexcept {
        ControlLayout v;v.display=d;
        // Guard unreasonable host values before conversions and geometry.
        v.display.width=std::clamp(d.width,96u,2047u);v.display.height=std::clamp(d.height,96u,2047u);
        auto& s=v.display.safe;
        s.left=std::min(s.left,v.display.width/3);s.right=std::min(s.right,v.display.width/3);
        s.top=std::min(s.top,v.display.height/3);s.bottom=std::min(s.bottom,v.display.height/3);
        float fit=std::min(float(v.width()-s.left-s.right)/250.f,float(v.height()-s.top-s.bottom)/208.f);
        v.scale=std::clamp(std::min(float(d.density_q16)/65536.f,fit),.4f,3.f);
        v.text_scale=v.scale*std::clamp(float(d.font_scale_q16)/65536.f,1.f,1.4f);
        int pad=std::max(3,int(6*v.scale));int b=std::max(16,int(30*v.scale));
        int y=int(s.top)+pad;auto [l,r]=v.horizontal(y,b);
        v.menu={r-pad-b,y,b,b};
        v.slot=std::max(12,int(23*v.scale));v.gap=std::max(1,int(3*v.scale));
        y=v.height()-int(s.bottom)-pad-v.slot;
        quick_count=std::clamp(quick_count,1,9);
        auto bar=v.row(y,v.slot,(quick_count+1)*v.slot+quick_count*v.gap);
        v.slot=std::min(v.slot,std::max(8,(bar.w-quick_count*v.gap)/(quick_count+1)));
        bar=v.row(y,v.slot,(quick_count+1)*v.slot+quick_count*v.gap);v.hotbar=bar;
        v.bag={bar.x+quick_count*(v.slot+v.gap),bar.y,v.slot,v.slot};
        const int safe_w=v.width()-int(s.left+s.right),safe_h=v.height()-int(s.top+s.bottom);
        // Reserve thumb reach in physical (density-scaled) units on large displays.
        // Narrow viewports devote a smaller share of the playfield to the controls.
        const int reach_x=int(std::clamp(safe_w*.15f,32*v.scale,82*v.scale));
        const int reach_y=int(std::clamp(safe_h*.24f,50*v.scale,94*v.scale));
        const int large=b*5/4;
        const int cy=std::min(v.height()-int(s.bottom)-reach_y,bar.y-pad-(large+1)/2);
        const int bottom=cy-b/2,upper=std::max(v.menu.y+b+pad,bottom-b-pad);
        const auto upper_edges=v.horizontal(upper,b),lower_edges=v.horizontal(bottom,b);
        const int right=std::min(upper_edges.second,lower_edges.second);
        const int min_center=std::max(upper_edges.first+2*(pad+b),lower_edges.first+b+pad)+b/2;
        const int max_center=right-pad-(b+1)/2;
        const int cx=std::clamp(v.width()-int(s.right)-reach_x,std::min(min_center,max_center),max_center);
        v.actions[0]={cx-b/2,upper,b,b};
        v.actions[1]={cx-b/2-pad-b,bottom,b,b};
        v.actions[2]={cx-b/2,bottom,b,b};
        v.actions[3]={cx-b/2-pad-b,upper,b,b};
        v.actions[4]={cx-b/2-2*(pad+b),upper,b,b};
        const auto [dl,dr]=v.horizontal(cy-large/2,large);
        const int direct_right=std::min(dr-pad,std::max(dl+2*large+pad,cx+(large+1)/2));
        v.direct_actions[0]={direct_right-large,cy-large/2,large,large};
        v.direct_actions[1]={direct_right-2*large-pad,cy-large/2,large,large};
        v.stick_radius=std::max(14.f,29*v.scale);
        const int zone_y=std::max(int(s.top),bar.y-std::max(int(130*v.scale),safe_h/2));
        v.move_zone={int(s.left),zone_y,std::max(1,v.width()/2-int(s.left)),bar.y-zone_y};
        const auto home=v.stick_center(int(s.left)+reach_x,cy,true);
        v.stick_home_x=home.first;v.stick_home_y=home.second;
        return v;
    }
};
enum class Screen:std::uint8_t {title,game,pause,settings_page,load_slots,save_slots,inventory,workbench,confirm_title,confirm_overwrite,new_mode,graphics_page,furnace,pad_page,pad_move,pad_buttons,pad_capture};
enum class UiAction:std::uint8_t {none,new_game,load_slots,settings,resume,save_slots,title,back,slot,confirm,fly,sensitivity,invert,distance,auto_jump,defaults,item,quick_slot,craft,craft_cell,sandbox,survival,graphics,quality,visibility,effects,sound,touch_mode,recipe,pad_settings,pad_layout,stick_mode,pad_move,pad_buttons,bind_key};
struct MenuHit {
    struct Bounds {
        std::int16_t x=0,y=0,w=0,h=0;
        bool contains(int px,int py)const noexcept{return px>=x&&py>=y&&px<x+w&&py<y+h;}
        operator Rect()const noexcept{return {x,y,w,h};}
    } rect;
    UiAction action=UiAction::none;
    std::int8_t argument=0;
    MenuHit()=default;
    MenuHit(Rect r,UiAction a,int arg)noexcept:rect{std::int16_t(r.x),std::int16_t(r.y),std::int16_t(r.w),std::int16_t(r.h)},action(a),argument(std::int8_t(arg)){}
};
static_assert(sizeof(MenuHit)==10);

// MenuHit contains only enabled targets. Navigate their actual geometry so
// the same code handles vertical menus, inventory rows and crafting grids.
inline int menu_neighbor(std::span<const MenuHit> hits,int current,int dx,int dy)noexcept {
    if(hits.empty())return -1;
    if(current<0||std::size_t(current)>=hits.size())return 0;
    if(!dx&&!dy)return current;
    const Rect origin=hits[current].rect;
    int next=current;
    auto best=std::numeric_limits<std::int64_t>::max();
    for(std::size_t i=0;i<hits.size();++i){
        const Rect candidate=hits[i].rect;
        const int x=candidate.cx()-origin.cx(),y=candidate.cy()-origin.cy();
        const int forward=dy?y*dy:x*dx,cross=dy?x:y;
        if(forward<=0)continue;
        const auto cost=std::int64_t(forward)*forward+4*std::int64_t(cross)*cross;
        if(cost<best){best=cost;next=int(i);}
    }
    return next;
}
struct Settings {
    std::uint8_t sensitivity=1;bool invert_y=false,auto_distance=true,flight=false,auto_jump=true;
    std::uint8_t quality=1,view_range=2;
    bool effects=true,sound=true,tap_blocks=true;
    static constexpr std::array<float,4> distances{12,18,26,36};
    float max_distance() const noexcept { return distances[view_range]; }
};
using SettingsBytes=std::array<std::byte,8>;
inline SettingsBytes encode_settings(const Settings& value) noexcept {
    return {std::byte{4},std::byte(value.sensitivity),std::byte(value.invert_y),
        std::byte(value.auto_distance),std::byte(value.flight),std::byte(value.auto_jump),
        std::byte(value.quality | (value.view_range<<2)),
        std::byte(value.effects | (value.sound<<1) | (value.tap_blocks<<2))};
}
inline Settings decode_settings(const SettingsBytes& bytes) noexcept {
    const auto b=[&](int index){return std::to_integer<unsigned>(bytes[index]);};
    const unsigned version=b(0);
    if(version<1||version>4||b(1)>2||b(2)>1||b(3)>1||b(4)>1||b(5)>1)return {};
    Settings result{std::uint8_t(b(1)),bool(b(2)),bool(b(3)),bool(b(4)),version==1||bool(b(5))};
    result.tap_blocks=false; // Preserve the controls of existing installations.
    if(version>=3&&b(6)<16&&(b(6)&3)<3&&b(7)<(version==4?8u:4u)){
        result.quality=std::uint8_t(b(6)&3);
        result.view_range=std::uint8_t(b(6)>>2);
        result.effects=(b(7)&1)!=0;
        result.sound=(b(7)&2)!=0;
        result.tap_blocks=version==4&&(b(7)&4)!=0;
    }
    return result;
}
} // namespace voxel
