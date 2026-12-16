#include "../ui.hpp"

#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>

using namespace sky;

// No Host calls should be necessary to paint these overlays.
extern "C" std::int32_t pxa_call(std::uint32_t,std::uint64_t,const std::uint8_t*,std::uint32_t) {
    std::abort();
}

namespace {
constexpr Color background=0x45a3;
struct Fixture {
    World world;
    Game game{world};
    FlightAudio audio;
    Layout layout{{9,9,302,222}};
    std::array<Color,320*240> pixels;
    Canvas canvas{pixels.data(),nullptr,320,240,320};

    void draw(Phase phase,bool pad,View view=View::chase,Menu menu=Menu::none) {
        game.phase=phase;
        pixels.fill(background);
        overlays(canvas,layout,game,menu,{},false,false,view,audio,pad,Action::start);
    }
    bool painted(int x,int y) const { return pixels.at(y*320+x)!=background; }
    bool panel(Rect r) const {
        // Test the complete bottom border. A status readout may reuse one corner.
        for (int x=r.x;x<r.x+r.w;++x) if (!painted(x,r.y+r.h-1)) return false;
        return true;
    }
};

void controls() {
    static Fixture f;
    const auto& l=f.layout;
    f.world.generate();
    for (auto sortie:{Sortie::patrol,Sortie::escort,Sortie::fleet,Sortie::duel}) {
        f.game.reset(Phase::flight,sortie);
        for (bool pad:{false,true,false}) {
            f.draw(Phase::flight,pad);
            for (auto r:{l.pause,l.camera,l.fire,l.missile,l.boost,l.roll,l.loop_up,l.loop_down})
                assert(f.panel(r)==!pad);
            if (sortie==Sortie::fleet) assert(f.panel(l.deck)==!pad);
            if (sortie!=Sortie::duel) assert(f.panel(l.eject)==!pad);
            assert(f.painted(l.stick.x,l.stick.y-19)==!pad);
            assert(f.painted(l.safe.x,l.safe.y)); // Mission and hull status.
            if (pad) assert(f.painted(l.safe.x+l.safe.w-18,l.safe.y+15)); // Energy.
        }
    }
    f.game.reset(Phase::flight);
    for (bool pad:{true,false}) {
        f.draw(Phase::ejection,pad);
        assert(f.panel(l.fire)==!pad);
        f.draw(Phase::parachute,pad);
        assert(f.painted(l.stick.x,l.stick.y-19)==!pad);
        f.draw(Phase::flight,pad,View::chase,Menu::paused);
        assert(f.panel(l.primary));
    }
}

void blending() {
    // Verify the packed RGB565 implementation against separate color channels.
    for (unsigned a=0;a<65536;++a) {
        const Color b=Color(hash(a,91));
        for (unsigned t=0;t<=32;++t) {
            const auto channel=[&](int shift,unsigned mask) {
                return ((((a>>shift)&mask)*(32-t)+((b>>shift)&mask)*t)>>5)<<shift;
            };
            assert(blend(a,b,t)==(channel(11,31)|channel(5,63)|channel(0,31)));
        }
    }
}
}

int main() {
    controls();
    blending();
    std::puts("Flight HUD, input modes, pause, rescue and RGB565 blending passed");
}
