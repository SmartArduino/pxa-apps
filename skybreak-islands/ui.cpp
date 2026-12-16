#include "ui.hpp"
#include "effects.hpp"
#include "duel.hpp"

#include <cstdio>
#include <string_view>

namespace sky {

struct Glyph { char32_t cp; int advance; std::array<std::uint16_t,12> rows; };
#include "glyphs.inc"
#include "title_logo.inc"
#include "cockpit_art.inc"

// Pixel lettering for the cockpit selector.
constexpr Glyph cockpit_glyph{U'内',12,{0x020,0x020,0x7fe,0x422,0x422,0x462,
                                        0x452,0x48a,0x502,0x402,0x402,0x602}};
constexpr Color hud_dark=rgb(0x122a38), hud_line=rgb(0x568187), hud_cream=rgb(0xffefca);
constexpr Color mint=rgb(0xa5e1c5), ember=rgb(0xf88d5d), quiet=rgb(0xb6d2cb);

inline const Glyph* next_glyph(std::string_view& s) {
    const auto first=std::uint8_t(s.front());
    char32_t key=first;
    unsigned length=1;
    if (first>=0xe0 && s.size()>=3) {
        key=((first&0x0f)<<12) | ((std::uint8_t(s[1])&0x3f)<<6) | (std::uint8_t(s[2])&0x3f);
        length=3;
    }
    s.remove_prefix(length);
    if (key==cockpit_glyph.cp) return &cockpit_glyph;
    const auto* it=std::lower_bound(std::begin(glyphs),std::end(glyphs),key,
                                    [](const Glyph& a,char32_t b){return a.cp<b;});
    return it!=std::end(glyphs) && it->cp==key ? it : nullptr;
}
inline int text_width(std::string_view s,int scale=1) {
    int w=0;
    while (!s.empty()) {
        const auto* glyph=next_glyph(s);
        w+=(glyph ? glyph->advance : 6)*scale;
    }
    return w;
}
inline void text(Canvas& d,int x,int y,std::string_view s,Color c=hud_cream,int scale=1) {
    while (!s.empty()) {
        const auto* glyph=next_glyph(s);
        if (!glyph) {
            d.frame({x+1,y+scale,4*scale,8*scale},c);
            x+=6*scale;
            continue;
        }
        for (int j=0;j<12;++j) {
            unsigned bits=glyph->rows[j];
            while (bits) {
                const int k=__builtin_ctz(bits);
                if (scale==1) d.pixel(x+k,y+j,c);
                else d.fill({x+k*scale,y+j*scale,scale,scale},c);
                bits&=bits-1;
            }
        }
        x+=glyph->advance*scale;
    }
}
inline void centered(Canvas& d,int x,int y,std::string_view s,Color c=hud_cream,int scale=1) {
    text(d,x-text_width(s,scale)/2,y,s,c,scale);
}

void title_logo(Canvas& d,Rect area) {
    const int width=std::min({title_width,area.w-12,area.h*3/4});
    if (width<=0) return;
    const int height=std::max(1,width*title_height/title_width);
    const int x0=area.x+(area.w-width)/2,y0=area.y+std::max(8,area.h/12);
    for (int y=0;y<height;++y) {
        const auto* source=title_texels.data()+(y*title_height/height)*title_width;
        for (int x=0;x<width;++x) {
            const auto texel=source[x*title_width/width];
            if (texel) d.pixel(x0+x,y0+y,texel);
        }
    }
}

inline void panel(Canvas& d,Rect r,Color edge,int alpha=27) {
    d.tint(r,hud_dark,alpha);
    d.frame(r,hud_line);
    d.fill({r.x,r.y,std::min(11,r.w),1},edge);
    d.fill({r.x,r.y,1,std::min(7,r.h)},edge);
}
inline void button(Canvas& d,Rect r,std::string_view label,Color color=hud_cream,bool active=false,
                   std::string_view key={}) {
    panel(d,r,color,active ? 32 : 24);
    if (active) d.frame(r,color);
    const int center=r.x+r.w/2;
    if (key.empty()) {
        centered(d,center,r.y+(r.h-12)/2,label,color);
    } else if (r.h<23) {
        const int x=center-(text_width(label)+4+text_width(key))/2;
        const int y=r.y+(r.h-12)/2;
        text(d,x,y,label,color);
        text(d,x+text_width(label)+4,y,key,color==quiet ? quiet : mint);
    } else {
        const int y=r.y+(r.h-23)/2;
        centered(d,center,y,label,color);
        centered(d,center,y+11,key,color==quiet ? quiet : mint);
    }
}

struct Buttons {
    Canvas& canvas;
    bool controller;
    void operator()(Rect box,std::string_view label,std::string_view key,Color color=hud_cream,
                    bool active=false) const {
        button(canvas,box,label,color,active,controller ? key : std::string_view{});
    }
};

void lobby_overlay(Canvas& d,const Layout& l,const Lobby& lobby,bool controller_hints) {
    const Buttons control{d,controller_hints};
    const LobbyLayout geometry(l);
    const auto box=geometry.panel;
    const int cx=box.x+box.w/2;
    panel(d,box,mint,32);
    centered(d,cx,box.y+5,lobby.invalid ? "IPv4 地址无效" : "局域网对战",lobby.invalid ? ember : mint);
    control(geometry.back(),"返回","B");

    if (lobby.stage==LinkStage::idle) {
        centered(d,cx,box.y+21,"双人空战",quiet);
        constexpr std::string_view options[]{"创建房间","搜索房间","输入地址"};
        for (unsigned i=0;i<3;++i) {
            const bool selected=controller_hints && lobby.focus==i;
            control(geometry.row(i),options[i],selected ? "A" : "",mint,selected);
        }
        return;
    }
    if (lobby.stage==LinkStage::browsing && lobby.typing) {
        const std::string_view address(lobby.address.data(),lobby.address_size);
        const auto label=address.empty() ? std::string_view("输入房主的 IP") : address;
        centered(d,cx,box.y+21,label,lobby.invalid ? ember : hud_cream);
        constexpr std::string_view keys="123456789.0<";
        for (unsigned i=0;i<keys.size();++i) {
            const bool selected=controller_hints && i==lobby.focus;
            control(geometry.key(i),keys.substr(i,1),selected ? "A" : "",mint,selected);
        }
        control(geometry.right(),"加入","START",mint,true);
        return;
    }
    centered(d,cx,box.y+21,lobby.message,lobby.stage==LinkStage::error ? ember : quiet);
    char address[24];
    if (lobby.stage==LinkStage::hosting) {
        if (lobby.local[0]) {
            std::snprintf(address,sizeof address,"%u.%u.%u.%u",
                          unsigned(lobby.local[0]),unsigned(lobby.local[1]),unsigned(lobby.local[2]),unsigned(lobby.local[3]));
            centered(d,cx,box.y+55,address,mint);
        } else centered(d,cx,box.y+55,"在系统网络中查看 IP",mint);
    }
    if (lobby.stage==LinkStage::browsing) {
        const unsigned focus=std::min(lobby.focus,lobby.room_count);
        for (unsigned i=0;i<lobby.room_count;++i) {
            const auto& room=lobby.rooms[i];
            std::snprintf(address,sizeof address,"%u.%u.%u.%u",
                          unsigned(room[0]),unsigned(room[1]),unsigned(room[2]),unsigned(room[3]));
            const bool selected=controller_hints && i==focus;
            control(geometry.row(i),address,selected ? "A" : "",mint,selected);
        }
        const bool manual=controller_hints && focus==lobby.room_count;
        control(geometry.right(),"输入 IP",manual ? "A" : "",mint,manual);
    }
}
inline void stick(Canvas& d,const Layout& l,Input input) {
    d.disk(l.stick,l.radius,hud_dark,23);
    const int inner=l.radius-4;
    constexpr Point dots[]{{100,0},{98,20},{92,38},{83,56},{71,71},{56,83},{38,92},{20,98}};
    for (const auto p:dots) {
        const int a=p.x*inner/100,b=p.y*inner/100;
        d.pixel(l.stick.x+a,l.stick.y+b,hud_line);
        d.pixel(l.stick.x-b,l.stick.y+a,hud_line);
        d.pixel(l.stick.x-a,l.stick.y-b,hud_line);
        d.pixel(l.stick.x+b,l.stick.y-a,hud_line);
    }
    for (int sign:{-1,1}) {
        d.line({l.stick.x+sign*(inner-7),l.stick.y},{l.stick.x+sign*inner,l.stick.y},mint);
        d.line({l.stick.x,l.stick.y+sign*(inner-7)},{l.stick.x,l.stick.y+sign*inner},mint);
    }
    const Point center{l.stick.x+int(input.turn*(inner-8)),l.stick.y-int(input.climb*(inner-8))};
    d.disk(center,7,hud_line);
    d.disk(center,5,mint,25);
    d.pixel(center.x,center.y,hud_dark);
}
inline void diamond(Canvas& d,Point c,int size,Color color) {
    d.line({c.x-size,c.y},{c.x,c.y-size},color);
    d.line({c.x,c.y-size},{c.x+size,c.y},color);
    d.line({c.x+size,c.y},{c.x,c.y+size},color);
    d.line({c.x,c.y+size},{c.x-size,c.y},color);
}
void friendly_marker(Canvas& d,Point p,int size) {
    constexpr Color teal=rgb(0x77ebd1);
    d.line({p.x-size,p.y+size},{p.x,p.y-size},teal);
    d.line({p.x,p.y-size},{p.x+size,p.y+size},teal);
    d.line({p.x+size,p.y+size},{p.x-size,p.y+size},teal);
}
const char* surface_name(const SurfaceUnit& unit) {
    switch (unit.role) {
    case SurfaceRole::ally_carrier: return "友舰";
    case SurfaceRole::enemy_carrier: return "敌航母";
    case SurfaceRole::gunboat: return "炮艇";
    case SurfaceRole::battery: return "岸炮";
    }
    return "";
}
inline void radar(Canvas& d,const Layout& l,const Game& g) {
    const int y=l.safe.y+35;
    const int x=l.safe.x+l.safe.w-20;
    d.disk({x,y+21},19,hud_dark,26);
    for (int i=-1;i<=1;++i) {
        d.pixel(x+i,y+4,mint); d.pixel(x+i,y+38,hud_line);
        d.pixel(x-17,y+21+i,hud_line); d.pixel(x+17,y+21+i,hud_line);
    }
    d.line({x-10,y+21},{x+10,y+21},hud_line);
    d.line({x,y+11},{x,y+31},hud_line);
    const auto axes=attitude(g.player.yaw);
    for (const auto& e:g.enemies) if (e.health) {
        Vec p=e.craft.pos-g.player.pos;
        const float sx=dot(p,axes.right),sy=dot(p,axes.front);
        const float factor=17/std::max(530.f,std::hypot(sx,sy));
        d.fill({x+int(sx*factor)-1,y+21-int(sy*factor)-1,3,3},ember);
    }
    if (g.wingman.hull) {
        const Vec p=g.wingman.craft.pos-g.player.pos;
        const float sx=dot(p,axes.right),sy=dot(p,axes.front);
        const float factor=16/std::max(250.f,std::hypot(sx,sy));
        friendly_marker(d,{x+int(sx*factor)-2,y+21-int(sy*factor)},2);
    }
    if (g.sortie==Sortie::escort) {
        const Vec p=g.convoy.pos-g.player.pos;
        const float sx=dot(p,axes.right),sy=dot(p,axes.front);
        const float factor=16/std::max(530.f,std::hypot(sx,sy));
        diamond(d,{x+int(sx*factor),y+21-int(sy*factor)},2,mint);
    }
    if (g.sortie==Sortie::fleet) for (const auto& unit:g.fleet.units) if (unit.hull) {
        const Vec p=unit.pos-g.player.pos;
        const float sx=dot(p,axes.right),sy=dot(p,axes.front);
        const float scale=16/std::max(680.f,std::hypot(sx,sy));
        diamond(d,{x+int(sx*scale),y+21-int(sy*scale)},unit.carrier() ? 3 : 2,
                unit.friendly() ? mint : ember);
    }
    d.fill({x-1,y+20,3,3},hud_cream);
}
inline void bracket(Canvas& d,Point p,int span,Color c) {
    for (int x:{-1,1}) for (int y:{-1,1}) {
        const Point corner{p.x+x*span,p.y+y*span};
        d.line(corner,{corner.x-x*4,corner.y},c);
        d.line(corner,{corner.x,corner.y-y*4},c);
    }
}
inline void sights(Canvas& d,const Game& g,const Layout& l,View view,int locked,int surface_lock) {
    const bool compact=l.compact();
    const auto cam=flight_camera(g,d.width,d.height,0,compact,view);
    const auto pose=attitude(g.player.yaw,g.player.pitch);
    const auto direction=cam.local(g.player.pos+pose.front*(cam.overhead ? 31.f : 730.f));
    const auto aim=direction.z>Scene::near ? cam.project(direction) : Vec{-100,-100,0};
    const bool cockpit=view==View::cockpit;
    const auto bank=cockpit ? CanopyBank::project(g.player.bank,d.width,d.height) : CanopyBank{};
    const float eye_y=d.height*CanopyBank::eye_line;
    const Point a=cockpit ? Point{d.width/2,int(eye_y)} : Point{int(aim.x),int(aim.y)};
    const int hud_height=g.sortie!=Sortie::patrol ? 47 : compact ? 30 : 35;
    const int top=l.safe.y+hud_height+6;
    const int bottom=cockpit ? cockpit_deck_y(l,d.height)-7 : d.height-13;
    if (cockpit) {
        const auto track=attitude(g.player.yaw+g.side_slip,g.flight_path).front;
        const Vec course=cam.local(g.player.pos+track*730.f);
        const Vec path=course.z>Scene::near ? bank.to_screen(cam.project(course),cam.cx,eye_y) : Vec{-100,-100,0};
        const int x=int(path.x),y=int(path.y);
        if (x>=l.safe.x+13 && x<l.safe.x+l.safe.w-13 && y>=top+12 && y<bottom-7 &&
            (std::abs(x-a.x)>8 || std::abs(y-a.y)>9)) {
            constexpr Point rim[]{{-3,-1},{-1,-3},{1,-3},{3,-1},{3,1},{1,3},{-1,3},{-3,1},{-3,-1}};
            for (unsigned i=1;i<std::size(rim);++i)
                d.line({x+rim[i-1].x,y+rim[i-1].y},{x+rim[i].x,y+rim[i].y},mint);
            d.line({x-8,y},{x-4,y},mint);
            d.line({x+4,y},{x+8,y},mint);
            d.line({x,y-6},{x,y-4},mint);
        }
    }
    if (a.x>=0 && a.x<d.width && a.y>=top && a.y<bottom) {
        d.line({a.x-12,a.y},{a.x-5,a.y},hud_cream);
        d.line({a.x+5,a.y},{a.x+12,a.y},hud_cream);
        d.line({a.x,a.y+5},{a.x,a.y+10},hud_cream);
        d.pixel(a.x,a.y,mint);
        if (g.player.bank!=0 && !cam.overhead && !cockpit) {
            const float cx=std::cos(g.player.bank),sy=-std::sin(g.player.bank);
            for (int side:{-1,1}) {
                const float offset=side*18.f;
                const Point mark{a.x+int(offset*cx),a.y+int(offset*sy)};
                d.line(mark,{mark.x+int(5*side*cx),mark.y+int(5*side*sy)},quiet);
            }
        }
        if (g.hit_feedback>0) {
            const int inset=5+int(g.hit_feedback*9);
            const Color flash=g.hit_feedback>.23f ? mint : hud_cream;
            for (int sx:{-1,1}) for (int sy:{-1,1})
                d.line({a.x+sx*inset,a.y+sy*inset},{a.x+sx*(inset+3),a.y+sy*(inset+3)},flash);
        }
    }
    for (unsigned i=0;i<g.enemies.size();++i) {
        const auto& e=g.enemies[i];
        if (!e.health) continue;
        const Vec p=cam.local(e.craft.pos);
        if (p.z<25 || p.z>1800) continue;
        const auto projected=cam.project(p);
        const auto screen=cockpit ? bank.to_screen(projected,cam.cx,eye_y) : projected;
        if (screen.x<13 || screen.x>d.width-13 || screen.y<top || screen.y>bottom) continue;
        const bool is_lock=int(i)==locked;
        const Point mark{int(screen.x),int(screen.y)};
        const int size=std::clamp(int(cam.scale_at(p.z)*bank.extent*17),5,23)+(is_lock ? 3 : 0);
        if (compact && mark.y-size<top) continue;
        const auto& profile=enemy_profile(e.craft.type);
        bracket(d,mark,size,is_lock ? profile.accent : hud_cream);
        if (is_lock && !compact) {
            char dist[12];
            std::snprintf(dist,sizeof dist,"%s %d M",profile.code,int(std::sqrt(norm2(e.craft.pos-g.player.pos))));
            centered(d,mark.x,mark.y-size-13,dist,profile.accent);
        }
    }
    if (g.wingman.hull) {
        const Vec p=cam.local(g.wingman.craft.pos);
        if (p.z>Scene::near+5 && p.z<490) {
            const auto position=cam.project(p);
            const auto marker=cockpit ? bank.to_screen(position,cam.cx,eye_y) : position;
            const int x=int(marker.x),y=int(marker.y);
            const int lift=std::clamp(int(cam.scale_at(p.z)*bank.extent*7.5f),7,17);
            if (x>=l.safe.x+15 && x<l.safe.x+l.safe.w-15 && y-lift>top+15 && y<bottom-9) {
                friendly_marker(d,{x,y-lift},4);
                if (!compact) centered(d,x,y-lift-17,"友机",mint);
            }
        }
    }
    if (g.sortie==Sortie::fleet) {
        const SurfaceUnit* closest=nullptr;
        float closest_range=1e12f;
        bool closest_visible=false;
        for (unsigned i=0;i<g.fleet.units.size();++i) {
            const auto& unit=g.fleet.units[i];
            if (!unit.hull) continue;
            const auto p=cam.local(unit.aim());
            const auto projected=p.z>Scene::near ? cam.project(p) : Vec{-100,-100,0};
            const auto screen=cockpit ? bank.to_screen(projected,cam.cx,eye_y) : projected;
            const bool visible=screen.x>=l.safe.x+12 && screen.x<l.safe.x+l.safe.w-12 &&
                               screen.y>=top+10 && screen.y<std::min(bottom,l.boost.y-8);
            const float distance=norm2(unit.pos-g.player.pos);
            if (!unit.friendly() && distance<closest_range) {
                closest=&unit;
                closest_range=distance;
                closest_visible=visible;
            }
            if (!visible) continue;
            const Point marker{int(screen.x),int(screen.y)};
            const Color tint=unit.friendly() ? mint : ember;
            if (int(i)==surface_lock) bracket(d,marker,9,tint);
            else diamond(d,{marker.x,marker.y-5},4,tint);
            if (!compact || int(i)==surface_lock) {
                const int width=text_width(surface_name(unit));
                const int label_x=std::clamp(marker.x,l.safe.x+width/2,l.safe.x+l.safe.w-width/2);
                centered(d,label_x,marker.y-24,surface_name(unit),tint);
            }
        }
        if (surface_lock<0 && closest && !closest_visible) {
            const bool right=dot(closest->pos-g.player.pos,pose.right)>=0;
            char label[26];
            std::snprintf(label,sizeof label,right ? "%s %dM >" : "< %s %dM",surface_name(*closest),
                          int(std::sqrt(closest_range)));
            const int width=text_width(label)+8;
            button(d,{right ? l.safe.x+l.safe.w-width : l.safe.x,l.safe.y+l.safe.h*44/100,width,17},label,ember);
        }
    }
    if (g.sortie==Sortie::escort) {
        const auto p=cam.local(g.convoy.pos+Vec{0,11,0});
        const auto tint=g.convoy.damage_flash>0 ? ember : mint;
        if (p.z>Scene::near) {
            const auto projected=cam.project(p);
            const auto screen=cockpit ? bank.to_screen(projected,cam.cx,eye_y) : projected;
            const int floor=cockpit ? bottom : std::min(bottom,l.boost.y-9);
            if (screen.x>=l.safe.x+11 && screen.x<l.safe.x+l.safe.w-11 &&
                screen.y>=l.safe.y+62 && screen.y<floor) {
                const Point pos{int(screen.x),int(screen.y)-8};
                diamond(d,pos,4,tint);
                return;
            }
        }
        const auto offset=g.convoy.pos-g.player.pos;
        const bool right=dot(offset,pose.right)>=0;
        char bearing[24];
        const int meters=int(std::hypot(offset.x,offset.z));
        std::snprintf(bearing,sizeof bearing,right ? "船 %dM >" : "< 船 %dM",meters);
        const int width=text_width(bearing)+10;
        const int x=right ? l.safe.x+l.safe.w-width : l.safe.x;
        const int y=l.safe.y+l.safe.h*46/100;
        button(d,{x,y,width,17},bearing,tint);
    }
}

int cockpit_deck_y(const Layout& l,int height) {
    return std::max(height/2+14,std::min(height*67/100,l.eject.y-32));
}

int cockpit_meter_y(const Layout& l,int height) {
    return std::min(cockpit_deck_y(l,height)+12,l.eject.y-29);
}

void attitude_instrument(Canvas& d,Rect box,const Craft& craft) {
    const int radius=std::max(5,std::min(box.w,box.h)/2-4);
    const Point c{box.x+box.w/2,box.y+box.h/2};
    const auto pose=attitude(craft.yaw,craft.pitch,craft.bank);
    constexpr Color blue=rgb(0x326a85),earth=rgb(0x9a6d49);
    for (int y=-radius;y<=radius;++y) {
        for (int x=-radius;x<=radius;++x) {
            const int r=x*x+y*y;
            if (r>radius*radius) continue;
            const float relative=radius*pose.front.y*1.25f+x*pose.right.y-y*pose.up.y;
            const Color color=r>(radius-1)*(radius-1) ? quiet :
                              std::abs(relative)<.8f ? hud_cream : relative>0 ? blue : earth;
            d.pixel(c.x+x,c.y+y,color);
        }
    }
    d.line({c.x-4,c.y},{c.x-1,c.y},ember);
    d.line({c.x+1,c.y},{c.x+4,c.y},ember);
    d.pixel(c.x,c.y+1,ember);
}

void cockpit_trim(Canvas& d,int top) {
    const int width=std::max(9,d.width/10);
    const int step=(cockpit_pillar_width<<14)/width;
    for (int y=0;y<top;++y) {
        const auto* source=cockpit_pillar_texels.data()+(y*cockpit_pillar_height/top)*cockpit_pillar_width;
        auto* destination=d.pixels+y*d.stride;
        bool trim=false;
        for (int x=0,u=0;x<width;++x,u+=step) {
            const Color pixel=source[u>>14];
            trim|=pixel!=0;
            if (!pixel && trim) continue;
            const auto color=pixel ? pixel : rgb(0x101d2b);
            destination[x]=color;
            destination[d.width-1-x]=color;
        }
    }
}

void cockpit_panel_skin(Canvas& d,int top) {
    const int step=(cockpit_panel_width<<14)/d.width;
    int previous=-1;
    for (int y=top;y<d.height;++y) {
        const int source_y=(y-top)*cockpit_panel_height/(d.height-top);
        auto* destination=d.pixels+y*d.stride;
        if (source_y==previous) {
            std::copy_n(destination-d.stride,d.width,destination);
            continue;
        }
        previous=source_y;
        const auto* source=cockpit_panel_texels.data()+source_y*cockpit_panel_width;
        for (int x=0,u=0;x<d.width;++x,u+=step) destination[x]=source[u>>14];
    }
}

void cockpit_instruments(Canvas& d,const Layout& l,const Game& g) {
    const int deck=cockpit_deck_y(l,d.height);
    constexpr Color bevel=rgb(0x425362),shadow=rgb(0x1b2b3a);
    cockpit_trim(d,deck+6);
    cockpit_panel_skin(d,deck+6);
    const int shoulder=d.width/7;
    d.fill({shoulder,deck,d.width-2*shoulder,2},bevel);
    d.fill({shoulder/2,deck+2,d.width-shoulder,4},shadow);

    const int left=l.roll.x+l.roll.w+6,right=l.safe.x+l.safe.w-2;
    const int y=cockpit_meter_y(l,d.height),height=std::clamp(l.eject.y-y-3,25,39);
    const int spacing=(right-left)/4;
    char number[12];
    for (int i=0;i<4;++i) {
        const Rect meter{left+spacing*i,y,spacing-3,height};
        panel(d,meter,mint,32);
        if (i==1) {
            attitude_instrument(d,meter,g.player);
            continue;
        }
        const int cx=meter.x+meter.w/2;
        const char* label=i==0 ? "SPD" : i==2 ? "ALT" : "HDG";
        const int reading=i==0 ? int(g.speed*3.6f) :
            i==2 ? int(std::max(0.f,g.player.pos.y-g.world.ground(g.player.pos))) :
                   (int(g.player.yaw*180/pi+360.f)%360);
        std::snprintf(number,sizeof number,"%03d",reading);
        centered(d,cx,meter.y+2,label,quiet);
        centered(d,cx,meter.y+14,number,mint);
    }
}

inline void hud(Canvas& d,const Layout& l,const Game& g,Input input,bool lock_failed,bool loop_denied,
                View view,bool controller_hints) {
    const Buttons control{d,controller_hints};
    const int x=l.safe.x,y=l.safe.y,bottom=y+l.safe.h;
    const bool compact=l.compact();
    if (!controller_hints) {
        control(l.pause,"暂停","START");
        const View next=next_view(g.phase,view);
        control(l.camera,next==View::overhead ? "俯视" : next==View::cockpit ? "机内" : "追尾","R",mint);
    }
    char info[36];
    if (g.phase==Phase::flight) {
        const bool escort=g.sortie==Sortie::escort;
        const bool fleet=g.sortie==Sortie::fleet;
        const bool duel=g.sortie==Sortie::duel;
        const auto deck=g.fleet.deck.phase;
        const bool in_deck_operation=deck!=DeckPhase::free;
        panel(d,{x,y,std::min(106,l.safe.w-42),escort || fleet || duel ? 47 : compact ? 30 : 35},mint);
        if (escort)
            std::snprintf(info,sizeof info,"护航 %02d%%",int(g.convoy.progress*100));
        else if (fleet) std::snprintf(info,sizeof info,"目标 %d/3",3-g.fleet.remaining());
        else if (duel) std::snprintf(info,sizeof info,"%u:%u  %02u:%02u",g.score,g.duel.opponent_score,
                                   g.duel.seconds/60,g.duel.seconds%60);
        else std::snprintf(info,sizeof info,"波次%u/3 击落%02u",g.wave,g.score);
        text(d,x+6,y+4,info);
        if (escort) {
            const Color tint=g.convoy.hull<=3 || g.convoy.damage_flash>0 ? ember : mint;
            text(d,x+6,y+17,"船体",tint);
            for (unsigned i=0;i<Convoy::max_hull;++i)
                d.fill({x+34+int(i)*7,y+20,5,5},i<g.convoy.hull ? tint : hud_line);
        } else if (fleet) {
            const auto& ship=g.fleet.units[0];
            std::snprintf(info,sizeof info,"友舰 %02d/10",ship.hull);
            text(d,x+6,y+17,info,ship.hull<=4 || ship.flash>0 ? ember : mint);
        } else if (duel) {
            std::snprintf(info,sizeof info,"对手机体 %u",g.duel.opponent_hull);
            text(d,x+6,y+17,info,ember);
        }
        const int hull_y=y+(escort || fleet || duel ? 30 : 17);
        text(d,x+6,hull_y,"机体",quiet);
        for (unsigned i=0;i<(duel ? duel_health : 5u);++i)
            d.fill({x+34+int(i)*11,hull_y+3,8,5},i<g.hull ? (g.hull<3 ? ember : mint) : hud_line);
        if (!compact) radar(d,l,g);
        const int surface=fleet && !in_deck_operation ? g.surface_lock() : -1;
        const int locked=surface<0 && !in_deck_operation ? g.target(.74f,930) : -1;
        if (!in_deck_operation) sights(d,g,l,view,locked,surface);
        if (controller_hints) {
            // Preserve ammo and throttle information without any touch targets.
            const int right=x+l.safe.w;
            const bool ready=!in_deck_operation && (locked>=0 || surface>=0 || g.surface_aim()) && g.rockets;
            std::snprintf(info,sizeof info,"导弹 %u",g.rockets);
            d.tint({right-48,y,48,20},hud_dark,24);
            text(d,right-44,y+1,info,ready ? mint : hud_cream);
            d.fill({right-44,y+15,40,2},hud_line);
            d.fill({right-44,y+15,int(40*saturate(g.energy)),2},input.boost ? ember : mint);
            if (input.roll) text(d,right-44,y+21,"ROLL",ember);
        } else {
            control(l.fire,"机炮",in_deck_operation ? "" : "A",in_deck_operation ? quiet : hud_cream,
                    input.fire && !in_deck_operation);
            std::snprintf(info,sizeof info,"导弹 %u",g.rockets);
            control(l.missile,info,in_deck_operation ? "" : "B",
                    !in_deck_operation && (locked>=0 || surface>=0 || g.surface_aim()) && g.rockets ? mint : quiet);
            control(l.boost,"加速","X",mint,input.boost);
            const auto b=l.boost;
            d.fill({b.x+3,b.y+b.h-4,int((b.w-6)*g.energy),2},mint);
            if (!duel) control(l.eject,"弹射","Y",ember);
            control(l.roll,"横滚","L",input.roll ? ember : quiet,input.roll);
            const int instrument_top=view==View::cockpit ? cockpit_meter_y(l,d.height) : 0;
            control(l.loop_button(Loop::up,instrument_top),"上筋斗","↑+L",
                   g.can_loop(Loop::up) || g.player.loop==Loop::up ? mint : quiet,
                   g.player.loop==Loop::up);
            control(l.loop_button(Loop::down,instrument_top),"下筋斗","↓+L",
                   g.can_loop(Loop::down) || g.player.loop==Loop::down ? mint : quiet,
                   g.player.loop==Loop::down);
            const bool ready_to_land=fleet && g.can_approach_deck();
            if (fleet) {
                const char* action=deck==DeckPhase::parked ? "起飞" : deck==DeckPhase::approach ? "取消" : "着舰";
                control(l.deck,action,deck==DeckPhase::parked ? "A" : "SELECT",
                        ready_to_land || deck==DeckPhase::parked ? mint : quiet,
                        ready_to_land || deck==DeckPhase::parked);
            }
        }
        const bool low_altitude=g.player.pos.y-g.world.ground(g.player.pos)<27;
        const char* duel_status=!duel ? nullptr : g.duel.waiting ? "等待网络同步" :
            g.duel.paused ? "对战暂停" : !g.hull ? "重返空域" : g.elapsed<2.8f ? "先得 3 分" : nullptr;
        if (duel_status) {
            const int cx=x+l.safe.w/2;
            panel(d,{cx-49,y+52,98,20},mint);
            centered(d,cx,y+56,duel_status,mint);
        } else if (in_deck_operation) {
            const int cx=x+l.safe.w/2;
            const char* status=deck==DeckPhase::approach ? "着舰进场" : deck==DeckPhase::arrest ? "甲板制动" :
                               deck==DeckPhase::parked ? "已停稳" : "甲板起飞";
            panel(d,{cx-43,y+52,86,20},mint);
            centered(d,cx,y+56,status,mint);
        } else if (low_altitude || lock_failed || loop_denied) {
            const int cx=x+l.safe.w/2;
            panel(d,{cx-49,y+45,98,21},ember);
            centered(d,cx,y+49,low_altitude ? "低空 拉升" : loop_denied ? "筋斗条件不足" : "未锁定目标",ember);
        } else if (g.hull<=1) {
            const int cx=x+l.safe.w/2;
            panel(d,{cx-41,y+46,82,20},ember);
            centered(d,cx,y+50,"机体重损",ember);
        } else if ((escort && g.convoy.resupply_flash>0) || (fleet && g.fleet.supply_flash>0)) {
            const int cx=x+l.safe.w/2;
            panel(d,{cx-46,y+52,92,21},mint);
            centered(d,cx,y+56,"补给完成",mint);
        } else if (g.wave_delay>0) {
            const int cx=x+l.safe.w/2;
            panel(d,{cx-54,y+48,108,21},mint);
            centered(d,cx,y+52,g.wave==3 ? "空域清除" : "下一波接近",mint);
        } else if ((g.rockets<4 || g.hull<5) &&
                   ((escort && !g.convoy.resupplied && norm2(g.convoy.pos-g.player.pos)<208.f*208.f) ||
                    (fleet && !g.fleet.supplied && norm2(g.fleet.units[0].pos-g.player.pos)<220.f*220.f))) {
            const int cx=x+l.safe.w/2;
            panel(d,{cx-45,y+52,90,20},mint);
            centered(d,cx,y+56,"低空接近补给",mint);
        }
    } else {
        panel(d,{x,y,std::min(103,l.safe.w-42),25},ember);
        const char* message=g.phase==Phase::pickup ? "救援机接收" :
            g.phase==Phase::parachute ? (g.rescue_visible ? "救援机接近" : "降落伞已展开") : "飞行员已弹射";
        text(d,x+6,y+6,message,g.phase==Phase::ejection ? ember : mint);
        if (!controller_hints && g.phase==Phase::ejection) control(l.fire,"开伞","A",ember);
    }
    if (!controller_hints && (g.phase==Phase::flight || g.phase==Phase::parachute)) stick(d,l,input);
    if (view==View::cockpit) return;
    const bool flight=g.phase==Phase::flight;
    const Vec p=flight ? g.player.pos : g.pilot;
    const int speed=flight ? int(g.speed*3.6f) : int(std::hypot(g.drift.x,g.drift.z)*3.6f);
    const int tape_w=compact ? 42 : 53;
    const int free=l.boost.x-(l.stick.x+l.radius);
    const int tape_x=controller_hints ? x : compact ? x+l.safe.w-tape_w : free>=tape_w+8 ? l.boost.x-tape_w-5 : x;
    const int tape_y=controller_hints ? bottom-34 : compact ? y+54 : free>=tape_w+8 ? bottom-34 : l.roll.y-39;
    panel(d,{tape_x,tape_y,tape_w,34},mint);
    std::snprintf(info,sizeof info,"%03d M",std::max(0,int(p.y-g.world.ground(p))));
    centered(d,tape_x+tape_w/2,tape_y+2,info,mint);
    std::snprintf(info,sizeof info,compact ? "%03dKMH" : "%03d KM/H",speed);
    centered(d,tape_x+tape_w/2,tape_y+16,info);
}

void overlays(Canvas& d,const Layout& l,const Game& g,Menu menu,Input input,bool failed,bool loop_denied,View view,
              const FlightAudio& audio,bool controller_hints,Action title_selection) {
    const Buttons control{d,controller_hints};
    view=active_view(g.phase,view);
    const bool duel=g.sortie==Sortie::duel;
    if (duel && g.duel.result) {
        const LobbyLayout geometry(l);
        const auto box=geometry.panel;
        const int cx=box.x+box.w/2;
        panel(d,{box.x,box.y,box.w,70},mint,32);
        const char* title=g.duel.result==1 ? "对战胜利" : g.duel.result==2 ? "对战落败" : "双方平局";
        centered(d,cx,box.y+12,title,g.duel.result==2 ? ember : mint,2);
        char score[26];
        std::snprintf(score,sizeof score,"最终比分 %u:%u",g.score,g.duel.opponent_score);
        centered(d,cx,box.y+48,score);
        control(l.primary,"返回大厅","A",mint,true);
        return;
    }
    if (view==View::cockpit) {
        cockpit_instruments(d,l,g);
        if (g.player.damage.body || g.hull<=2) {
            const int direction=g.player.damage.missing_tip>0 ? -1 : 1;
            const int x=direction>0 ? l.safe.x+16 : l.safe.x+l.safe.w-16;
            const int y=d.height*31/100;
            const auto point=[&](int a,int b){return Point{x+a*direction,y+b};};
            const auto glass=rgb(0xa8c6ca);
            d.line(point(0,6),point(8,0),glass);
            d.line(point(8,0),point(16,3),glass);
            d.line(point(16,3),point(24,-4),glass);
            d.line(point(8,0),point(9,-6),glass);
            if (g.hull<=2) {
                d.line(point(16,3),point(21,11),glass);
                d.line(point(21,11),point(30,13),glass);
            }
        }
    }
    if (menu==Menu::none && g.in_air()) {
        if (g.phase==Phase::flight) {
            render_speed_streaks(d,g,view);
            if (g.damage_feedback>0) {
                const int alpha=int(g.damage_feedback*49);
                for (int i=0;i<4;++i) {
                    const int height=d.height*(5-i)/18,y=(d.height-height)/2;
                    d.tint({i,y,1,height},ember,alpha-i*alpha/5);
                    d.tint({d.width-1-i,y,1,height},ember,alpha-i*alpha/5);
                }
            }
        }
        hud(d,l,g,input,failed,loop_denied,view,controller_hints);
        return;
    }
    const auto b=l.safe;
    const int cx=b.x+b.w/2;
    const int panel_width=std::min(198,b.w+10);
    const Rect card{cx-panel_width/2,b.y+std::max(12,b.h/9),panel_width,66};
    const bool title=g.phase==Phase::title && menu==Menu::none;
    const auto sound_mode=audio.mode();
    const char* sound=audio.unavailable() ? "声音不可用" : sound_mode==AudioMode::all ? "声音 开" :
                      sound_mode==AudioMode::effects ? "仅音效" : "静音";
    if (menu==Menu::help) {
        const bool roomy=b.h>=182;
        Rect help{cx-panel_width/2,b.y+3,panel_width,roomy ? 137 : 123};
        panel(d,help,mint,31);
        centered(d,cx,help.y+6,"飞行操作",hud_cream);
        const std::string_view pad_help[]{
            "方向键转向与升降", "机炮 A   导弹 B", "加速 X   弹射 Y", "暂停 START  视角 R",
            "开伞 A 或自动", "L 横滚  ↑/↓+L 筋斗",
            g.phase==Phase::title ? "方向键选择  A 确认" : "SELECT 切换声音", "SELECT 舰队 / 着舰"};
        const std::string_view touch_help[]{
            "拖动摇杆转向与升降", "按住机炮或加速", "对准目标后发射导弹", "点右上角切换视角",
            "弹射后可手动开伞", "横滚与筋斗是独立动作", "从舰尾进入着舰区", "停稳后可从甲板起飞"};
        const auto* lines=controller_hints ? pad_help : touch_help;
        for (int i=0;i<(roomy ? 8 : 7);++i) text(d,help.x+9,help.y+21+i*14,lines[i],i==0 ? mint : hud_cream);
        control(l.primary,"返回","B",mint);
        return;
    }
    if (title) {
        title_logo(d,b);
        const auto option=[&](Action action,Rect box,std::string_view label,std::string_view shortcut,
                              Color color=hud_cream) {
            const bool focused=controller_hints && action==title_selection;
            control(box,label,focused ? "A" : shortcut,color,focused || (!controller_hints && action==Action::start));
        };
        option(Action::sound,l.sound,sound,"",sound_mode==AudioMode::all && !audio.unavailable() ? mint : quiet);
        const auto& model=airframe(g.player.type);
        char selection[24];
        std::snprintf(selection,sizeof selection,"%s %s >",model.code,model.role);
        option(Action::aircraft,l.aircraft,selection,"L / R",mint);
        option(Action::escort,l.escort,"海峡护航","Y",mint);
        option(Action::fleet,l.fleet,"舰队突袭","SELECT");
        option(Action::lan,l.lan,"局域网对战","X",mint);
        option(Action::start,l.primary,"开始巡航","START",mint);
        option(Action::help,l.secondary,"操作","B");
        return;
    }
    panel(d,card,mint);
    if (menu==Menu::paused) {
        centered(d,cx,card.y+15,"飞行暂停",hud_cream,2);
        control(l.sound,sound,audio.unavailable() ? "" : "SELECT",
                sound_mode==AudioMode::all && !audio.unavailable() ? mint : quiet);
        control(l.primary,"继续飞行","A",mint,true);
        if (!duel) control(l.secondary,"操作","B");
        control(l.home,duel ? "离开对战" : "返回标题","Y");
    } else {
        const bool escort=g.sortie==Sortie::escort;
        const bool fleet=g.sortie==Sortie::fleet;
        const char* title=g.phase==Phase::rescued ? (g.airlift ? "空中获救" : g.wet ? "水上获救" : "安全着陆")
                          : g.phase==Phase::victory ? (fleet ? "突袭完成" : escort ? "护航完成" : "空域清除")
                          : g.phase==Phase::escort_lost ? (fleet ? "友舰失守" : "运输船失守") : "飞行失事";
        centered(d,cx,card.y+10,title,hud_cream,2);
        char summary[36];
        if (escort && g.phase==Phase::victory)
            std::snprintf(summary,sizeof summary,"击落 %02u   船体 %u/%u",g.score,g.convoy.hull,Convoy::max_hull);
        else if (escort) std::snprintf(summary,sizeof summary,"击落 %02u   护航 %02d%%",g.score,int(g.convoy.progress*100));
        else if (fleet) std::snprintf(summary,sizeof summary,"目标 %d/3  击落 %02u",3-g.fleet.remaining(),g.score);
        else if (g.wingman_score)
            std::snprintf(summary,sizeof summary,"击落 %02u   友机 %02u",g.score,g.wingman_score);
        else std::snprintf(summary,sizeof summary,"击落 %02u   波次 %u/3",g.score,g.wave);
        centered(d,cx,card.y+44,summary,mint);
        control(l.primary,"再次出击","A",mint,true);
        control(l.secondary,"返回","Y");
    }
}

} // namespace sky
