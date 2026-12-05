#pragma once

#include <pxa/game.hpp>
#include <algorithm>
#include <array>

namespace voxel {

// Each tile records a conservative far depth only when one opaque polygon
// covers the entire tile. Partial and cutout geometry never become occluders.
class OcclusionTiles {
    static constexpr int max_columns=24, rows=16;
    int columns_,dx_,dy_;
    std::array<std::uint16_t,max_columns*rows> depth_{};
    bool populated_=false;

public:
    OcclusionTiles(int width,int height) noexcept
        : columns_(width>=640?max_columns:12),
          dx_(std::max(16,(width*16+columns_-1)/columns_)),
          dy_(std::max(16,(height*16+rows-1)/rows)) {}

    bool hidden(std::span<const pxa::game::Vertex> face,bool opaque) noexcept {
        if(face.size()<3||(!populated_&&!opaque))return false;
        int x0=face[0].x_q4,x1=x0,y0=face[0].y_q4,y1=y0;
        auto near=face[0].depth_q8,far=near;
        for(const auto& v:face.subspan(1)){
            x0=std::min(x0,int(v.x_q4));x1=std::max(x1,int(v.x_q4));
            y0=std::min(y0,int(v.y_q4));y1=std::max(y1,int(v.y_q4));
            near=std::min(near,v.depth_q8);far=std::max(far,v.depth_q8);
        }
        if(populated_){
            bool covered=true;
            const int end_x=std::min(columns_-1,x1/dx_);
            const int end_y=std::min(rows-1,y1/dy_);
            for(int y=y0/dy_;covered&&y<=end_y;++y)
                for(int x=x0/dx_;x<=end_x;++x){
                    const auto bound=depth_[y*columns_+x];
                    if(!bound||near<=bound){covered=false;break;}
                }
            if(covered)return true;
        }
        if(!opaque||x1-x0<dx_||y1-y0<dy_)return false;
        const int start_x=(x0+dx_-1)/dx_, end_x=std::min(columns_,x1/dx_);
        const int start_y=(y0+dy_-1)/dy_, end_y=std::min(rows,y1/dy_);
        if(start_x>=end_x||start_y>=end_y)return false;
        const auto cross=[](const auto& a,const auto& b,const auto& c){
            return (b.x_q4-a.x_q4)*(c.y_q4-a.y_q4)-(b.y_q4-a.y_q4)*(c.x_q4-a.x_q4);
        };
        // Reject degenerate or wire-rounded nonconvex perimeters.
        int sign=0;
        for(unsigned i=0;i<face.size();++i){
            const int turn=cross(face[i],face[(i+1)%face.size()],face[(i+2)%face.size()]);
            if(!turn)continue;
            const int next=turn>0?1:-1;
            if(sign&&sign!=next)return false;
            sign=next;
        }
        if(!sign)return false;
        struct Edge { int nx,ny,constant; };
        std::array<Edge,10> edges;
        if(face.size()>edges.size())return false;
        unsigned count=0;
        for(unsigned i=0;i<face.size();++i){
            const auto& a=face[i];const auto& b=face[(i+1)%face.size()];
            const int nx=sign*(a.y_q4-b.y_q4),ny=sign*(b.x_q4-a.x_q4);
            if(nx||ny)edges[count++]={nx,ny,nx*a.x_q4+ny*a.y_q4+16*(std::abs(nx)+std::abs(ny))};
        }
        // Convert a three-unit reciprocal-depth margin back to Q8 once
        // per large occluder. Each hidden test then compares integers.
        const auto bound=std::uint16_t(std::min(65535u,524288u/(524288u/far-3u)));
        for(int y=start_y;y<end_y;++y)for(int x=start_x;x<end_x;++x){
            auto& tile=depth_[y*columns_+x];
            if(tile&&tile<=bound)continue;
            bool inside=true;
            for(const auto& [nx,ny,constant]:std::span{edges}.first(count)){
                // Test the extreme corner and keep one pixel of guard for
                // scanline edge rounding.
                const int px=(x+(nx<0))*dx_,py=(y+(ny<0))*dy_;
                if(nx*px+ny*py<=constant){
                    inside=false;break;
                }
            }
            if(inside){tile=bound;populated_=true;}
        }
        return false;
    }
};

} // namespace voxel
