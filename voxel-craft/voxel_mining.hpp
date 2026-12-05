#pragma once
#include "voxel_items.hpp"
namespace voxel {
// Bare-hand durations in seconds. Bedrock and liquid have no mining action.
inline constexpr float mining_seconds(std::uint8_t block)noexcept {
    switch(block){
    case kBush:case kFlower:case kFern:case kMushroom:return .20f;
    case kLeaves:return .45f;
    case kSnow:return .40f;
    case kSand:return .55f;
    case kDirt:case kGrass:return .65f;
    case kGravel:return .80f;
    case kGlass:return .60f;
    case kWool:return .90f;
    case kCactus:return 1.f;
    case kWood:case kPlank:case kTable:return 1.6f;
    case kCobble:case kBrick:return 2.4f;
    case kFurnace:case kCopperBlock:return 3.8f;
    case kCoalOre:case kCopperOre:case kIronOre:return 4.f;
    case kStone:return 3.2f;
    default:return 0;
    }
}
struct MiningProgress {
    float elapsed=0;
    std::uint64_t key=0;
    std::uint8_t stage=0;
    void reset()noexcept {elapsed=0;key=0;stage=0;}
    void rebase(int dx,int dz) noexcept {
        if(!key)return;
        const int x=int(key&0xffff)-dx,z=int((key>>16)&0xffff)-dz;
        if(unsigned(x)>=kStreamSide||unsigned(z)>=kStreamSide){reset();return;}
        key=(key&0xffffffff00000000ull)|unsigned(x)|(std::uint64_t(z)<<16);
    }
    float progress()const noexcept {
        auto duration=duration_seconds(std::uint8_t((key>>40)&31),std::uint8_t(key>>48));
        return duration>0?std::min(1.f,elapsed/duration):0;
    }
    static constexpr float duration_seconds(std::uint8_t block,std::uint8_t item=0)noexcept {
        return mining_seconds(block)/(preferred_tool(block)!=Tool::hand&&preferred_tool(block)==tool_kind(item)?tool_speed(item):1);
    }
    static std::uint64_t target_key(const RayHit& hit,std::uint8_t block,std::uint8_t item=0)noexcept {
        if(tool_kind(item)==Tool::hand)item=0;
        return std::uint64_t(hit.x)|(std::uint64_t(hit.z)<<16)|(std::uint64_t(hit.y)<<32)|(std::uint64_t(block)<<40)|(std::uint64_t(item)<<48);
    }
    bool advance(const RayHit& hit,std::uint8_t block,float dt,std::uint8_t item=0)noexcept {
        if(!hit.hit||mining_seconds(block)==0){reset();return false;}
        auto next=target_key(hit,block,item);
        if(next!=key){reset();key=next;}
        const float duration=duration_seconds(block,item);
        elapsed=std::min(elapsed+dt,duration);
        return elapsed+0.000001f>=duration;
    }
};
} // namespace voxel
