#pragma once
#include "../harbour3d/include/harbour3d/shadow.hpp"
#include <pxa/game_upload.hpp>
#include "materials.hpp"

namespace tide {
// A region update never aliases the in-progress draw list. Sixteen rows
// fit the host's in-place patch path when the previous frame has retired.
struct GroundTile {
    using Stamp = harbour3d::ShadowStamp;
    using Upload = pxa::game::Upload;
    static constexpr int width = Stamp::width, height = Stamp::height;
    static_assert(width*2 == 96 && height == 64);
    Stamp stamp{};
    Stamp::Bounds bounds{};
    struct Rect { int x0,y0,x1,y1; } rect{};
    uint8_t resident[width*height]{};
    bool valid = false;
    bool sync(pxa::game::Renderer *renderer, int u, const Stamp &next) {
        if (!renderer || !next.count || next.overflow ||
            !renderer->supports(pxa::game::RenderCapability::region_upload))
            return false;
        if (valid && stamp.same(next)) return true;
        static std::byte scratch[Upload::header_bytes+width*height];
        auto pixels = reinterpret_cast<uint8_t *>(scratch + Upload::header_bytes);
        const auto fit = next.bake(pixels);
        // Higher occlusion selects a darker cool-grey ramp. Union in the
        // mask avoids multiple 75% blends where wheels and legs cross.
        Rect area{width,height,0,0};
        for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
            auto &v=pixels[y*width+x];
            if (!v) continue;
            area.x0=std::min(x-1,area.x0);
            area.x1=std::max(x+2,area.x1);
            area.y0=std::min(y-1,area.y0);
            area.y1=y+2;
            v=32+std::max(2,13-int(v));
        }
        if (area.x0>=area.x1) return false;
        for (int y=0; y<height;) {
            auto same = [&](int line) {
                return valid && !std::memcmp(resident+line*width,pixels+line*width,width);
            };
            if (same(y)) { ++y; continue; }
            int end = y+1;
            while (end < height && end-y < 16 && !same(end)) ++end;
            auto block = std::span(scratch).subspan(y*width, Upload::header_bytes+(end-y)*width);
            if (!Upload(*renderer,block).update_region({SHADOW}, u,y,width,end-y,
                                                        block.subspan(Upload::header_bytes))) {
                valid = false;
                return false;
            }
            // The following patch may borrow this patch's tail as a header.
            std::memcpy(resident+y*width,pixels+y*width,(end-y)*width);
            y=end;
        }
        bounds=fit;
        rect=area;
        stamp=next;
        valid=true;
        return true;
    }
};
inline GroundTile groundTiles[2];
} // namespace tide
