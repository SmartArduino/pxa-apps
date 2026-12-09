#pragma once
#include <pxa/input.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace voxel {
enum class PadAction : unsigned { forward,back,left,right,look_up,look_down,look_left,look_right,
    use,jump,bag,previous,next,place,pause,count };
constexpr unsigned pad_count=unsigned(PadAction::count);
constexpr unsigned action_bit(PadAction a){return 1u<<unsigned(a);}
constexpr unsigned pad_shift=1u<<12; // Either physical modifier in the standard layouts.
enum class PadLayout : unsigned char { xbox,nintendo,compact,custom };
enum class StickMode : unsigned char { dual,swap,move,look,off };
struct PadMap {
    std::array<std::uint16_t,pad_count> keys{};
    PadLayout layout{};
    StickMode sticks{};
};
inline constexpr PadMap preset(PadLayout layout){
    using namespace pxa::input;
    const bool n=layout==PadLayout::nintendo;
    const unsigned up=n?controller_x:controller_y,down=n?controller_b:controller_a,
        left=n?controller_y:controller_x,right=n?controller_a:controller_b;
    const auto key=[](unsigned m){return std::uint16_t(m);};
    PadMap m{{controller_up,controller_down,controller_left,controller_right,
        key(up),key(down),key(left),key(right),controller_r,key(pad_shift|up),key(pad_shift|down),
        key(pad_shift|left),key(pad_shift|right),key(pad_shift|controller_r),controller_start},layout};
    if(layout==PadLayout::compact){
        m.keys[unsigned(PadAction::use)]=controller_down|controller_a; m.keys[unsigned(PadAction::jump)]=controller_down|controller_b;
        m.keys[unsigned(PadAction::bag)]=controller_down|controller_y; m.keys[unsigned(PadAction::previous)]=controller_left|controller_x;
        m.keys[unsigned(PadAction::next)]=controller_right|controller_b; m.keys[unsigned(PadAction::place)]=controller_down|controller_x;
        m.keys[unsigned(PadAction::pause)]=controller_up|controller_y;
    }
    return m;
}

inline constexpr bool uses_dual_stick_bindings(const PadMap& map, unsigned sticks) noexcept {
    if (map.layout != PadLayout::xbox && map.layout != PadLayout::nintendo) return false;
    return (map.sticks == StickMode::dual && (sticks & 2u)) ||
           (map.sticks == StickMode::swap && sticks == 3u);
}

inline constexpr PadMap gameplay_bindings(PadMap map, unsigned sticks) noexcept {
    using namespace pxa::input;
    using enum PadAction;
    if (!uses_dual_stick_bindings(map, sticks)) return map;
    // Keep a digital camera chord available for a custom layout derived from this preset.
    for (unsigned i = unsigned(look_up); i <= unsigned(look_right); ++i)
        map.keys[i] |= controller_select;
    map.keys[unsigned(jump)] = controller_a;
    map.keys[unsigned(place)] = controller_b;
    map.keys[unsigned(use)] = controller_x;
    map.keys[unsigned(bag)] = controller_y;
    map.keys[unsigned(previous)] = controller_l;
    map.keys[unsigned(next)] = controller_r;
    return map;
}

inline constexpr bool binding_overlap(unsigned a,unsigned b){
    using namespace pxa::input;
    if((b&pad_shift)&&!(a&pad_shift))return binding_overlap(b,a);
    return a==b||((a&pad_shift)&&(b==((a^pad_shift)|controller_l)||b==((a^pad_shift)|controller_select)));
}
inline void rebind(PadMap& map,unsigned i,std::uint16_t chord){
    auto& keys=map.keys;
    for(unsigned j=0;j<keys.size();++j)if(i!=j&&binding_overlap(keys[j],chord)){
        keys[j]=keys[i];keys[i]=chord;map.layout=PadLayout::custom;return;
    }
    keys[i]=chord;map.layout=PadLayout::custom;
}
// Chords win over their component buttons. A released chord cannot turn into a
// fresh single-button action until its component has also been released.
inline unsigned resolve_pad(const PadMap& map,unsigned raw,unsigned& suppressed){
    using namespace pxa::input;
    suppressed&=raw;
    unsigned actions=0;
    for(unsigned i=0;i<pad_count;++i){
        unsigned chord=map.keys[i];
        if(std::has_single_bit(chord))continue;
        if(chord&pad_shift){
            const auto modifier=raw&(controller_l|controller_select);
            if(!modifier)continue;
            chord=(chord^pad_shift)|modifier;
        }
        if((chord&raw)==chord){actions|=1u<<i;suppressed|=chord;}
    }
    for(unsigned i=0;i<pad_count;++i){
        const unsigned key=map.keys[i];
        if(std::has_single_bit(key)&&(raw&~suppressed&key))actions|=1u<<i;
    }
    return actions;
}
inline constexpr const char* pad_labels[]={"前进","后退","向左","向右","抬头","低头","向左看","向右看","操作","跳跃上浮","背包","上一格","下一格","连续放置","暂停"};
inline constexpr const char* pad_names[]={"上","下","左","右","A","B","START","SELECT","X","Y","L","R","L/SELECT"};
inline void binding_name(unsigned keys,char (&name)[40]){
    name[0]=0;unsigned length=0;
    for(int i=12;i>=0;--i)if(keys&(1u<<i))
        length+=unsigned(std::snprintf(name+length,sizeof(name)-length,"%s%s",length?"+":"",pad_names[i]));
}
using PadBytes=std::array<std::byte,3+2*pad_count>;
inline PadBytes pack_pad(const PadMap& map){
    PadBytes bytes{std::byte{1},std::byte(map.layout),std::byte(map.sticks)};
    for(unsigned i=0;i<pad_count;++i)pxa::wire::put16(bytes.data()+3+2*i,map.keys[i]);
    return bytes;
}
inline PadMap unpack_pad(const PadBytes& bytes){
    auto map=preset(PadLayout::xbox);
    if(bytes[0]!=std::byte{1}||bytes[1]>std::byte(PadLayout::custom)||bytes[2]>std::byte(StickMode::off))return map;
    PadMap candidate{{},PadLayout(bytes[1]),StickMode(bytes[2])};
    for(unsigned i=0;i<pad_count;++i){
        unsigned key=pxa::wire::get16(bytes.data()+3+2*i);
        if(!key||key>=pad_shift*2||std::popcount(key)>2||
           ((key&pad_shift)&&(key==pad_shift||(key&(pxa::input::controller_select|pxa::input::controller_l)))))return map;
        for(unsigned j=0;j<i;++j)if(binding_overlap(candidate.keys[j],key))return map;
        candidate.keys[i]=key;
    }
    return candidate;
}
struct StickVector {float x=0,y=0;};
inline StickVector stick_vector(std::int16_t x,std::int16_t y){
    constexpr float dead=.18f;
    const float fx=x/32768.f,fy=y/32768.f,squared=fx*fx+fy*fy;
    if(squared<=dead*dead)return {};
    const float length=std::sqrt(squared),scale=(std::min(1.f,length)-dead)/((1.f-dead)*length);
    return {fx*scale,fy*scale};
}
}
