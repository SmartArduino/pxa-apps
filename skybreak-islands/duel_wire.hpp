#pragma once
#include "duel.hpp"
#include <bit>
#include <cstddef>
#include <span>

namespace sky::duel_wire {

constexpr std::uint16_t port=37945;
constexpr std::size_t limit=832;
constexpr std::uint32_t magic=0x32444b53u; // SKD2
enum class Kind : std::uint8_t { hello=1, welcome, input, state, leave };

struct Writer {
    std::array<std::byte,limit> bytes{};
    std::size_t count=0;
    Writer(Kind kind,std::uint32_t token,std::uint32_t sequence=0) {
        word(magic);
        byte(unsigned(kind));
        word(token);
        word(sequence);
    }
    void byte(unsigned value) { bytes[count++]=std::byte(value&255u); }
    void word(std::uint32_t value) {
        for (unsigned i=0;i<4;++i) byte(value>>(i*8));
    }
    void real(float value) { word(std::bit_cast<std::uint32_t>(value)); }
    void vector(Vec p) { real(p.x); real(p.y); real(p.z); }
    std::span<const std::byte> packet() const { return {bytes.data(),count}; }
};

struct Reader {
    std::span<const std::byte> bytes;
    std::size_t count=0;
    bool valid=true;
    unsigned byte() {
        if (count==bytes.size()) { valid=false; return 0; }
        return std::to_integer<unsigned>(bytes[count++]);
    }
    std::uint32_t word() {
        std::uint32_t value=0;
        for (unsigned i=0;i<4;++i) value|=std::uint32_t(byte())<<(i*8);
        return value;
    }
    float real(float low,float high) {
        const auto value=std::bit_cast<float>(word());
        if (!(value>=low && value<=high)) { valid=false; return 0; }
        return value;
    }
    Vec point(float ceiling) { return {real(-7000,13000),real(-50,ceiling),real(-7000,13000)}; }
    bool done() const { return valid && count==bytes.size(); }
};

struct Header { Kind kind; std::uint32_t token,sequence; };
inline bool header(Reader& r,Header& h) {
    if (r.bytes.size()<13 || r.bytes.size()>limit || r.word()!=magic) return false;
    const unsigned kind=r.byte();
    if (kind<unsigned(Kind::hello) || kind>unsigned(Kind::leave)) return false;
    h={Kind(kind),r.word(),r.word()};
    return h.token!=0;
}
inline bool newer(std::uint32_t value,std::uint32_t before) {
    const auto step=value-before;
    return step!=0 && step<0x80000000u;
}
inline void controls(Writer& w,const DuelControls& in) {
    w.byte(unsigned(int(std::round(std::clamp(in.flight.turn,-1.f,1.f)*127))+127));
    w.byte(unsigned(int(std::round(std::clamp(in.flight.climb,-1.f,1.f)*127))+127));
    w.byte(unsigned(in.flight.fire)|unsigned(in.flight.boost)*2|unsigned(in.flight.roll)*4|
           unsigned(in.paused)*8|unsigned(in.waiting)*16);
    w.byte(in.missile);
    w.byte(in.loop);
}
inline bool controls(Reader& r,DuelControls& in) {
    const unsigned turn=r.byte(),climb=r.byte(),flags=r.byte(),missile=r.byte();
    const auto loop=std::uint8_t(r.byte());
    if (!r.done() || turn>254 || climb>254 || flags>31) return false;
    in={{(int(turn)-127)/127.f,(int(climb)-127)/127.f,bool(flags&1),bool(flags&2),bool(flags&4)},
        std::uint8_t(missile),bool(flags&8),bool(flags&16),loop};
    return true;
}

inline void state(Writer& w,const DuelState& s) {
    w.byte(s.seconds);
    w.byte(s.result);
    w.byte(unsigned(s.paused)|unsigned(s.waiting)*2);
    for (const auto& p:s.planes) {
        const auto& c=p.craft;
        w.vector(c.pos);
        w.real(c.yaw); w.real(c.pitch); w.real(c.bank);
        w.real(c.aileron); w.real(c.elevator); w.real(c.rudder);
        w.real(p.speed); w.real(p.energy); w.real(p.heat);
        w.real(p.flight_path);
        w.byte(unsigned(c.type)); w.byte(p.hull); w.byte(p.missiles); w.byte(p.score); w.byte(p.spawn);
        w.byte(c.damage.port); w.byte(c.damage.starboard); w.byte(c.damage.body);
        w.byte(c.damage.missing_tip+1);
        w.byte(unsigned(c.loop));
    }
    const auto count=std::min(unsigned(s.tracers.size()),s.tracer_count);
    w.byte(count);
    for (unsigned i=0;i<count;++i) {
        const auto& shot=s.tracers[i];
        w.vector(shot.pos);
        w.vector(shot.velocity);
        w.byte(unsigned(shot.owner)|unsigned(shot.missile)*2);
    }
}

inline bool state(Reader& r,DuelState& out) {
    DuelState s;
    s.seconds=r.byte();
    s.result=r.byte();
    const unsigned flags=r.byte();
    if (s.seconds>duel_seconds || s.result>3 || flags>3) return false;
    s.paused=flags&1;
    s.waiting=flags&2;
    for (auto& p:s.planes) {
        auto& c=p.craft;
        c.pos=r.point(420);
        c.yaw=r.real(-pi-.01f,pi+.01f);
        c.pitch=r.real(-pi-.01f,pi+.01f);
        c.bank=r.real(-pi-.01f,pi+.01f);
        c.aileron=r.real(-1,1);
        c.elevator=r.real(-1,1);
        c.rudder=r.real(-1,1);
        p.speed=r.real(0,235);
        p.energy=r.real(0,1);
        p.heat=r.real(0,1);
        p.flight_path=r.real(-pi-.01f,pi+.01f);
        const unsigned type=r.byte();
        p.hull=r.byte(); p.missiles=r.byte(); p.score=r.byte(); p.spawn=r.byte();
        c.damage.port=r.byte(); c.damage.starboard=r.byte(); c.damage.body=r.byte();
        const unsigned missing=r.byte();
        const unsigned loop=r.byte();
        if (type>=unsigned(Airframe::count) || p.hull>duel_health || p.missiles>2 ||
            p.score>duel_goal || !p.spawn || missing>2 || loop>unsigned(Loop::down) ||
            c.damage.port>3 || c.damage.starboard>3 || c.damage.body>3) return false;
        c.type=Airframe(type);
        c.damage.missing_tip=int(missing)-1;
        c.loop=Loop(loop);
    }
    s.tracer_count=r.byte();
    if (s.tracer_count>s.tracers.size()) return false;
    for (unsigned i=0;i<s.tracer_count;++i) {
        auto& shot=s.tracers[i];
        shot.pos=r.point(1900);
        shot.velocity={r.real(-620,620),r.real(-620,620),r.real(-620,620)};
        const unsigned kind=r.byte();
        if (kind>3) return false;
        shot.owner=kind&1;
        shot.missile=kind&2;
    }
    if (!r.done()) return false;
    out=s;
    return true;
}

static_assert(13+4+2*(52+10)+DuelState{}.tracers.size()*25<=limit);

} // namespace sky::duel_wire
