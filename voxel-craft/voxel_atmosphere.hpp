#pragma once

#include <array>
#include <cstdint>

namespace voxel {
inline constexpr unsigned kBasePaletteRows=16, kFogLightRows=13;
inline constexpr std::array<std::uint16_t,4> kFogColors{0xc6ff,0x9498,0x320c,0x1b51};
inline constexpr std::array<std::uint16_t,3> kZenithColors{0x347b,0x4a94,0x0884};
inline constexpr std::array<unsigned,4> kFogWeights{0,2,5,7};
inline constexpr unsigned kSkyPaletteRow=kBasePaletteRows+kFogLightRows*kFogColors.size()*(kFogWeights.size()-1);
inline constexpr unsigned kHurtPaletteRow=kSkyPaletteRow+kZenithColors.size();
inline constexpr std::uint8_t kSkyTextureSlot=14;

constexpr unsigned sky_phase(unsigned darkness) noexcept {
    return darkness<2?0u:darkness<5?1u:2u;
}

constexpr std::uint16_t blend565(unsigned from,unsigned to,unsigned weight,unsigned scale) noexcept {
    const auto channel=[&](unsigned shift,unsigned mask){
        return (((from>>shift)&mask)*(scale-weight)+((to>>shift)&mask)*weight+scale/2)/scale<<shift;
    };
    return std::uint16_t(channel(11,31)|channel(5,63)|channel(0,31));
}

inline constexpr unsigned kSkyRampSteps=64;
inline constexpr auto kSkyRamp=[] {
    std::array<std::array<std::uint16_t,kSkyRampSteps+1>,kZenithColors.size()> colors{};
    for(unsigned phase=0;phase<kZenithColors.size();++phase)
        for(unsigned step=0;step<=kSkyRampSteps;++step)
            colors[phase][step]=blend565(kFogColors[phase],kZenithColors[phase],step,kSkyRampSteps);
    return colors;
}();

constexpr unsigned fog_palette_row(unsigned light,unsigned phase,unsigned band) noexcept {
    return band?kBasePaletteRows+(phase*(kFogWeights.size()-1)+band-1)*kFogLightRows+light:light;
}

inline unsigned fog_band(float depth,float far) noexcept {
    if(depth<far*.58f)return 0;
    if(depth<far*.72f)return 1;
    if(depth<far*.86f)return 2;
    return 3;
}
} // namespace voxel
