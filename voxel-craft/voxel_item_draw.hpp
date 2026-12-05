#pragma once
#include "voxel_items.hpp"
#include <pxa/game.hpp>
namespace voxel {
inline void draw_tool_icon(pxa::game::Frame& frame,std::uint8_t item,
                           float x,float y,float width,float height)noexcept {
    if(item<kStick||item>=kItemEnd)return;
    const unsigned tile=25+item-kStick;
    const pxa::game::Sprite icon{std::int16_t(std::lround(x)),std::int16_t(std::lround(y)),
        std::uint16_t(std::max(1l,std::lround(width))),std::uint16_t(std::max(1l,std::lround(height))),
        std::uint16_t(tile%8*16),std::uint16_t(tile/8*16),16,16};
    frame.sprites({kSurvivalAtlas},{&icon,1},{.transparent_index0=true});
}
}
