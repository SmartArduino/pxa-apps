#pragma once
#include "scene.hpp"
#include "lobby.hpp"
#include "flight_audio.hpp"

namespace sky {

enum class Action { none, steer, cannon, missile, boost, eject, camera, pause, help, start, escort, fleet, home, aircraft, roll, loop_up, loop_down, deck, lan, sound };
enum class Menu { none, paused, help, lan };

struct TitleSelection {
    unsigned row=3,column=0;
    Action action() const {
        constexpr Action rows[][2]{
            {Action::sound,Action::sound}, {Action::fleet,Action::lan},
            {Action::aircraft,Action::escort}, {Action::start,Action::help},
        };
        return rows[row][column];
    }
    void move(int horizontal,int vertical) {
        row=unsigned((int(row)+vertical+4)%4);
        if (horizontal) column=unsigned(horizontal>0);
    }
};

struct Layout {
    Rect safe, fire, missile, boost, eject, pause, camera, primary, secondary, home, aircraft, escort, fleet, roll, loop_up, loop_down, deck,lan,sound;
    Point stick;
    int radius=29;
    bool compact() const { return safe.w<158; }
    Layout(Rect bounds) : safe(bounds) {
        const int right=safe.x+safe.w,bottom=safe.y+safe.h;
        const int bw=std::clamp(safe.w/5,39,58), bh=compact() ? 23 : 28, gap=5;
        fire={right-bw,bottom-bh,bw,bh};
        missile={right-bw,bottom-2*bh-gap,bw,bh};
        boost={right-bw*2-gap,bottom-bh,bw,bh};
        eject={right-bw*2-gap,bottom-2*bh-gap,bw,bh};
        pause={right-38,safe.y,38,24};
        sound={right-66,safe.y,66,23};
        camera=compact() ? Rect{pause.x,pause.y+27,38,24} : Rect{pause.x-43,pause.y,38,24};
        radius=std::clamp(safe.w/8,22,30);
        stick={safe.x+radius,bottom-radius};
        const int center=safe.x+safe.w/2;
        const int row=std::min(safe.w,166), first=row*3/5;
        primary={center-row/2,bottom-38,first,34};
        secondary={primary.x+first+6,bottom-38,row-first-6,34};
        home={center-39,bottom-76,78,29};
        aircraft={primary.x,home.y,primary.w,home.h};
        escort={secondary.x,home.y,secondary.w,home.h};
        fleet={center-row/2,home.y-33,row/2-3,28};
        lan={fleet.x+row/2+3,fleet.y,row-row/2-3,fleet.h};
        roll={safe.x,stick.y-radius-30,44,23};
        deck={safe.x,roll.y-28,53,23};
        loop_up={deck.x+deck.w+5,std::max(deck.y,safe.y+50),43,23};
        loop_down={loop_up.x+loop_up.w+5,loop_up.y,loop_up.w,loop_up.h};
    }

    Rect loop_button(Loop direction,int instrument_top=0) const {
        auto rect=direction==Loop::up ? loop_up : loop_down;
        if (instrument_top>0) rect.y=std::min(rect.y,instrument_top-rect.h-5);
        return rect;
    }

    Action action(Phase phase,Menu menu,int x,int y,bool fleet_mission=false,int instrument_top=0) const {
        if (menu==Menu::help) return primary.contains(x,y) ? Action::help : Action::none;
        if (menu==Menu::paused) {
            if (sound.contains(x,y)) return Action::sound;
            if (primary.contains(x,y)) return Action::pause;
            if (secondary.contains(x,y)) return Action::help;
            return home.contains(x,y) ? Action::home : Action::none;
        }
        if (phase==Phase::title || phase==Phase::rescued || phase==Phase::lost ||
            phase==Phase::escort_lost || phase==Phase::victory) {
            if (phase==Phase::title && sound.contains(x,y)) return Action::sound;
            if (primary.contains(x,y)) return Action::start;
            if (phase==Phase::title && aircraft.contains(x,y)) return Action::aircraft;
            if (phase==Phase::title && escort.contains(x,y)) return Action::escort;
            if (phase==Phase::title && fleet.contains(x,y)) return Action::fleet;
            if (phase==Phase::title && lan.contains(x,y)) return Action::lan;
            return secondary.contains(x,y) ? (phase==Phase::title ? Action::help : Action::home) : Action::none;
        }
        if (pause.contains(x,y)) return Action::pause;
        if (camera.contains(x,y)) return Action::camera;
        if (fire.contains(x,y) && (phase==Phase::flight || phase==Phase::ejection)) return Action::cannon;
        if (phase==Phase::flight) {
            if (fleet_mission && deck.contains(x,y)) return Action::deck;
            if (missile.contains(x,y)) return Action::missile;
            if (boost.contains(x,y)) return Action::boost;
            if (eject.contains(x,y)) return Action::eject;
            if (roll.contains(x,y)) return Action::roll;
            if (loop_button(Loop::up,instrument_top).contains(x,y)) return Action::loop_up;
            if (loop_button(Loop::down,instrument_top).contains(x,y)) return Action::loop_down;
        }
        if ((phase==Phase::flight || phase==Phase::parachute) &&
            x<stick.x+radius+13 && y>=stick.y-radius-12)
            return Action::steer;
        return Action::none;
    }
};

struct LobbyLayout {
    Rect panel;
    explicit LobbyLayout(const Layout& l) {
        const int width=std::min(186,l.safe.w),height=std::min(150,l.safe.h);
        panel={l.safe.x+(l.safe.w-width)/2,l.safe.y+(l.safe.h-height)/2,width,height};
    }
    Rect row(unsigned i) const { return {panel.x+8,panel.y+38+int(i)*25,panel.w-16,22}; }
    Rect key(unsigned i) const {
        const int w=(panel.w-20)/3;
        return {panel.x+10+int(i%3)*w,panel.y+38+int(i/3)*19,w-2,17};
    }
    Rect back() const { return {panel.x+8,panel.y+panel.h-23,(panel.w-21)/2,20}; }
    Rect right() const { const auto b=back(); return {b.x+b.w+5,b.y,b.w,b.h}; }
};

int cockpit_deck_y(const Layout& layout,int height);
int cockpit_meter_y(const Layout& layout,int height);
void overlays(Canvas& d,const Layout& l,const Game& g,Menu menu,Input input,bool failed,bool loop_denied,
              View view,const FlightAudio& audio,bool controller_hints,Action title_selection);
void lobby_overlay(Canvas& d,const Layout& l,const Lobby& lobby,bool controller_hints);

} // namespace sky
