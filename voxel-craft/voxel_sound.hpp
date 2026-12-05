#pragma once
#include "voxel_items.hpp"
#include <cmath>
namespace voxel {
enum class SoundMaterial : std::uint8_t { foliage,earth,granular,snow,wood,stone,glass,wool };
inline constexpr SoundMaterial sound_material(std::uint8_t item)noexcept {
    switch(item){
    case kLeaves:case kFern:case kMushroom:case kBush:case kFlower:case kCactus:return SoundMaterial::foliage;
    case kGrass:case kDirt:return SoundMaterial::earth;
    case kSand:case kGravel:return SoundMaterial::granular;
    case kSnow:return SoundMaterial::snow;
    case kWood:case kPlank:case kTable:return SoundMaterial::wood;
    case kGlass:return SoundMaterial::glass;
    case kWool:return SoundMaterial::wool;
    default:return item>=kStick?SoundMaterial::wood:SoundMaterial::stone;
    }
}
enum class Cue : std::uint8_t { grass,stone,wood,splash,shears,hen,sheep,craft,furnace,crunch,
    break_leaves,break_earth,break_gravel,break_snow,break_wood,break_stone,break_glass,break_wool,
    hit_leaves,hit_earth,hit_gravel,hit_snow,hit_wood,hit_stone,hit_glass,hit_wool,hit_animal,
    hurt_grazer,hurt_crawler,hurt_pig,hurt_sheep,hurt_hen,count };
struct CueSpec {const char* path;std::uint8_t track;std::int8_t gain_db;};
// Footfalls, close actions and animal voices can overlap without filling the PCM queue.
inline constexpr CueSpec cues[]={
    {"assets/audio/grass-step.s16",0,-9},{"assets/audio/stone-step.s16",0,-10},
    {"assets/audio/wood-step.s16",0,-10},{"assets/audio/splash.s16",0,-6},
    {"assets/audio/shears.s16",1,-6},{"assets/audio/hen.s16",2,-7},
    {"assets/audio/sheep.s16",2,-8},{"assets/audio/craft.s16",1,-5},
    {"assets/audio/furnace.s16",1,-6},{"assets/audio/crunch.s16",1,-7},
    {"assets/audio/break-leaves.s16",3,-3},
    {"assets/audio/break-earth.s16",3,-3},
    {"assets/audio/break-gravel.s16",3,-3},
    {"assets/audio/break-snow.s16",3,-3},
    {"assets/audio/break-wood.s16",3,-3},
    {"assets/audio/break-stone.s16",3,-3},
    {"assets/audio/break-glass.s16",3,-3},
    {"assets/audio/break-wool.s16",3,-3},
    {"assets/audio/hit-leaves.s16",4,-4},
    {"assets/audio/hit-dirt.s16",4,-4},
    {"assets/audio/hit-gravel.s16",4,-4},
    {"assets/audio/hit-snow.s16",4,-4},
    {"assets/audio/hit-wood.s16",4,-4},
    {"assets/audio/hit-stone.s16",4,-4},
    {"assets/audio/hit-glass.s16",4,-4},
    {"assets/audio/hit-wool.s16",4,-4},
    {"assets/audio/hit-animal.s16",4,-4},
    {"assets/audio/hurt-grazer.s16",2,-4},
    {"assets/audio/hurt-crawler.s16",2,-4},
    {"assets/audio/hurt-pig.s16",2,-4},
    {"assets/audio/hurt-sheep.s16",2,-4},
    {"assets/audio/hurt-hen.s16",2,-4}
};
static_assert(std::size(cues)==unsigned(Cue::count));
// A negative result means silent. Avoid a sqrt and an audio submission
// outside the radius, including the exact outer boundary.
inline int distance_attenuation(float squared,float radius) noexcept {
    if(squared>=radius*radius)return -1;
    if(squared<=1.f)return 0;
    const float t=(std::sqrt(squared)-1.f)/(radius-1.f);
    return int(36.f*t*t+6.f*t+.5f);
}
inline constexpr Cue break_cue(std::uint8_t block) noexcept {
    return Cue(unsigned(Cue::break_leaves)+unsigned(sound_material(block)));
}
inline constexpr Cue hit_cue(Cue breaking) noexcept {
    return Cue(unsigned(Cue::hit_leaves)+unsigned(breaking)-unsigned(Cue::break_leaves));
}
inline constexpr Cue step_cue(std::uint8_t block)noexcept {
    switch(sound_material(block)){
    case SoundMaterial::wood:return Cue::wood;
    case SoundMaterial::stone:case SoundMaterial::glass:return Cue::stone;
    default:return Cue::grass;
    }
}
// Two damped resonances and low-pass contact noise. Generate one Host PCM
// packet at a time; no resident sample bank, DSP cache or per-sample trig.
class ContactSound {
    struct Profile {float hz1,hz2,lowpass,noise,amplitude;};
    static constexpr Profile profiles[]={{220,880,.075f,.95f,1500},
        {110,290,.10f,.65f,3600},{300,670,.20f,.82f,2400},
        {180,420,.06f,.85f,2000},{240,520,.12f,.32f,3200},
        {620,1430,.16f,.35f,2800},{1820,2870,.14f,.05f,2100},
        {90,220,.04f,.85f,1800}};
    Profile profile_;std::uint32_t random_;unsigned position_=0,length_;
    float first_=0,first_old_=0,second_=0,second_old_=0,c1_,c2_,filter_=0,envelope_=1,gain_;
public:
    static constexpr unsigned sample_rate=16000,packet_samples=320;
    ContactSound(std::uint8_t material,unsigned action,std::uint32_t seed,int attenuation=0)noexcept
        :profile_(profiles[unsigned(sound_material(material))]),random_(seed?seed:1),
         // One indivisible packet leaves the existing four-packet voice
         // queue room for a hit, break and next contact in the same tick.
         length_((action==0?12:action==1?20:16)*16),
         gain_(3*profile_.amplitude*(action==0?.55f:action==2?.75f:1.f)) {
        if(attenuation)gain_*=std::exp2(-float(attenuation)/6.0206f);
        const float variation=.96f+.02f*(seed&3);
        const float w1=6.283185307f*profile_.hz1*variation/sample_rate;
        const float w2=6.283185307f*profile_.hz2*variation/sample_rate;
        c1_=2*.996f*std::cos(w1);c2_=2*.992f*std::cos(w2);
        first_=std::sin(w1);second_=std::sin(w2);
    }
    unsigned remaining()const noexcept{return length_-position_;}
    unsigned render(std::span<std::int16_t> output)noexcept {
        const unsigned count=std::min<unsigned>(output.size(),remaining());
        for(unsigned i=0;i<count;++i,++position_){
            random_^=random_<<13;random_^=random_>>17;random_^=random_<<5;
            const float noise=float(std::int32_t(random_>>16)-32768)/32768;
            filter_+=profile_.lowpass*(noise-filter_);
            const float next1=c1_*first_-.996f*.996f*first_old_;
            const float next2=c2_*second_-.992f*.992f*second_old_;
            first_old_=first_;first_=next1;second_old_=second_;second_=next2;
            const float attack=std::min(1.f,float(position_)/32);
            const float release=std::min(1.f,float(length_-position_-1)/48);
            const float contact=profile_.noise*filter_+(1-profile_.noise)*(.72f*first_+.28f*second_);
            output[i]=std::int16_t(contact*gain_*envelope_*attack*release);
            envelope_*=position_<length_/3?.9985f:.994f;
        }
        return count;
    }
};
static_assert(sizeof(ContactSound)<=80);
} // namespace voxel
