#pragma once

#include <pxa/game.hpp>
#include <pxa/game3d.hpp>
#include <algorithm>
#include <array>
#include <cmath>

namespace voxel {

inline int repeat_origin_q4(int low,int high) noexcept {
    constexpr int period=16*16;
    return ((low+high+period)/2)&-period;
}

// A view ray intersects the axis-aligned plane at Z = distance / N·ray.
// UV is evaluated there, so a split at a screen coordinate preserves the
// original repeated texture independently of the old scanline interpolant.
struct ProjectiveFace {
    pxa::game3d::Vec3 normal, u_axis, v_axis;
    float distance, u_origin, v_origin, inverse_focal_q4;
    int center_x_q4, center_y_q4;
    bool allow_affine;

    void sample(pxa::game::Vertex& point, std::uint8_t light) const noexcept {
        const float x=(point.x_q4-center_x_q4)*inverse_focal_q4;
        const float y=(point.y_q4-center_y_q4)*inverse_focal_q4;
        const auto along=[&](const pxa::game3d::Vec3& axis){return axis.x*x+axis.y*y+axis.z;};
        const float z=std::clamp(distance/along(normal),.25f,64.f);
        using pxa::game3d::detail::round_wire_value;
        point.u_q4=std::int16_t(round_wire_value(std::clamp((u_origin+z*along(u_axis))*256.f,-16384.f,16384.f)));
        point.v_q4=std::int16_t(round_wire_value(std::clamp((v_origin-z*along(v_axis))*256.f,-16384.f,16384.f)));
        point.light=light;
        // Keep the common scaling for depth, with a single rounding step.
        point.depth_q8=std::uint16_t(std::max(9,round_wire_value(z*(256.f/7.f))));
    }

    // Each subdivision shares its two cut vertices. The existing half-open
    // fill rule gives one owner to pixels on an internal boundary.
    static constexpr std::size_t max_points=12;
    using Points=std::array<pxa::game::Vertex,max_points>;

    template<class Paint>
    bool draw(std::span<pxa::game::Vertex> face, std::uint8_t light,
              unsigned splits, Points& output, const Paint& paint) const noexcept {
        return draw_piece<true>(face,light,splits,output,paint);
    }

private:
    template<bool Root,class Paint>
    bool draw_piece(auto face, std::uint8_t light, unsigned splits,
                    Points& output, const Paint& paint) const noexcept {
        const auto at=[&](std::size_t i)->const pxa::game::Vertex& {
            if constexpr(Root)return face[i];
            else return *face[i];
        };
        int left=at(0).x_q4,right=left,top=at(0).y_q4,bottom=top;
        int near=at(0).depth_q8,far=near;
        int u_min=at(0).u_q4,u_max=u_min,v_min=at(0).v_q4,v_max=v_min;
        for(std::size_t i=1;i<face.size();++i){
            const auto& vertex=at(i);
            left=std::min(left,int(vertex.x_q4));right=std::max(right,int(vertex.x_q4));
            top=std::min(top,int(vertex.y_q4));bottom=std::max(bottom,int(vertex.y_q4));
            near=std::min(near,int(vertex.depth_q8));far=std::max(far,int(vertex.depth_q8));
            u_min=std::min(u_min,int(vertex.u_q4));u_max=std::max(u_max,int(vertex.u_q4));
            v_min=std::min(v_min,int(vertex.v_q4));v_max=std::max(v_max,int(vertex.v_q4));
        }
        // Reuse the UV bounds already collected for the interpolation test.
        // A child shares cut vertices with its sibling, so center only its
        // outgoing copy. An unsplit root can be centered in place.
        const auto emit=[&](bool affine){
            auto vertices=std::span{output}.first(face.size());
            if constexpr(Root)vertices=face;
            const int u0=repeat_origin_q4(u_min,u_max),v0=repeat_origin_q4(v_min,v_max);
            for(std::size_t i=0;i<vertices.size();++i){
                if constexpr(!Root)vertices[i]=at(i);
                vertices[i].u_q4-=u0;vertices[i].v_q4-=v0;
            }
            return paint(vertices,affine);
        };
        // A screen-linear combination differs from perspective by the covariance
        // of UV and inverse Z divided by mean inverse Z. The covariance is
        // bounded by one quarter of the product of both ranges. Include the
        // quantization of Z, and admit patches below a quarter of one texel.
        if(allow_affine&&(far-near+1)*std::max(u_max-u_min,v_max-v_min)<=16*near-8){
            return emit(true);
        }
        // For a floor or ceiling, Z is constant along each scanline. Only
        // the two non-horizontal edges can contribute perspective curvature.
        if(allow_affine&&normal.x==0.f&&face.size()<=4){
            bool linear=true;
            auto* a=&at(face.size()-1);
            for(std::size_t i=0;i<face.size();++i){
                const auto& b=at(i);
                if(a->y_q4!=b.y_q4){
                    const int uv=std::max(std::abs(a->u_q4-b.u_q4),std::abs(a->v_q4-b.v_q4));
                    if((std::abs(a->depth_q8-b.depth_q8)+1)*uv>16*std::min(a->depth_q8,b.depth_q8)-8){
                        linear=false;break;
                    }
                }
                a=&b;
            }
            if(linear)return emit(true);
        }
        if(!splits)return emit(false);
        // Short spans limit accumulation in the legacy rasterizer. Leave
        // the exactly constant direction intact, as on horizontal floors.
        const int span_limit=std::clamp(14000/std::max(1,int(far)),32,96)*16;
        const int dx=std::fabs(normal.x)>.002f?right-left:0;
        const int dy=std::fabs(normal.y)>.002f?bottom-top:0;
        const bool long_span=std::max(dx,dy)>span_limit;
        const bool large_patch=allow_affine&&(right-left)*(bottom-top)>=4096*256 && std::max(dx,dy)>=24*16;
        if(long_span||large_patch){
            const bool across=long_span?dx>=dy:dx*std::fabs(normal.x)>=dy*std::fabs(normal.y);
            const int cut=((across?left+right:top+bottom)/32)*16;
            auto position=[&](const pxa::game::Vertex& p){return across?p.x_q4:p.y_q4;};
            using Perimeter=std::array<const pxa::game::Vertex*,max_points>;
            Perimeter first,second;
            std::array<pxa::game::Vertex,2> crossings;
            unsigned crossing_count=0;
            unsigned a=0,b=0;
            const auto same=[](const auto& p,const auto& q){return p.x_q4==q.x_q4&&p.y_q4==q.y_q4;};
            const auto add=[&](Perimeter& out,unsigned& count,const pxa::game::Vertex& p){
                if(count&&same(*out[count-1],p))return;
                if(count<out.size())out[count++]=&p;
            };
            const auto* previous=&at(face.size()-1);
            for(std::size_t i=0;i<face.size();++i){
                const auto& next=at(i);
                const int p=position(*previous)-cut,n=position(next)-cut;
                if((p<0&&n>0)||(p>0&&n<0)){
                    if(crossing_count==crossings.size())return emit(false);
                    const float t=float(p)/float(p-n);
                    auto& edge=crossings[crossing_count++];
                    using pxa::game3d::detail::round_wire_value;
                    edge.x_q4=across?std::int16_t(cut):std::int16_t(round_wire_value(previous->x_q4+(next.x_q4-previous->x_q4)*t));
                    edge.y_q4=across?std::int16_t(round_wire_value(previous->y_q4+(next.y_q4-previous->y_q4)*t)):std::int16_t(cut);
                    sample(edge,light);
                    add(first,a,edge);add(second,b,edge);
                }
                if(n<=0)add(first,a,next);
                if(n>=0)add(second,b,next);
                previous=&next;
            }
            if(a>1&&same(*first[0],*first[a-1]))--a;
            if(b>1&&same(*second[0],*second[b-1]))--b;
            if(a>=3&&b>=3){
                return draw_piece<false>(std::span{first}.first(a),light,splits-1,output,paint)&&
                       draw_piece<false>(std::span{second}.first(b),light,splits-1,output,paint);
            }
        }
        return emit(false);
    }
};

} // namespace voxel
