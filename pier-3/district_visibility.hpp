#pragma once
#include "district.hpp"
#include "../harbour3d/include/harbour3d/blockmap.hpp"
#include "../harbour3d/include/harbour3d/frustum.hpp"
#include "../harbour3d/include/harbour3d/visibility.hpp"
namespace tide {
#include "generated/visibility.inc"
static_assert(streetVisibility.objects == std::size(districtGroups));
using DistrictFrustum = harbour3d::Frustum<DistrictBounds,200>;
inline constexpr int districtHorizon = 114;
inline constexpr int groupRange(const DistrictGroup &group) {
    return group.lod || group.range == 150 ? districtHorizon :
           group.range == 145 ? 60 : group.range == 91 ? 70 : group.range == 29 ? 21 : group.range;
}
inline constexpr bool districtInCell(harbour3d::GridCell cell, std::size_t i) {
    const auto &g = districtGroups[i];
    return cell.disc(.005f * g.x, .005f * g.z, groupRange(g) + .005f * g.radius + .025f);
}
using DistrictGrid = harbour3d::BlockMap<std::size(districtGroups), 32, 4, districtInCell>;
} // namespace tide
