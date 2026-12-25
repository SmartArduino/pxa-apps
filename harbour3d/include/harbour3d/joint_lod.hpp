#pragma once
#include "rig.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <span>

namespace harbour3d {
// A last distance level for rigidly skinned meshes. Bake one footprint per
// joint from the original mesh, retaining the UV island on its broad face.
// The cards rotate about the joint's local Z axis, then follow the same
// pose, perspective transform and depth test as the source mesh.
template<class Material, unsigned Parts> struct JointLod {
    static_assert(Parts > 0 && Parts <= 256);
    struct Section {
        int16_t x0=32767, y0=32767, z0=32767, x1=-32767, y1=-32767, z1=-32767;
        Material material{};
        bool mapped=false;
        std::array<uint8_t,8> uv{};
    };
    Section parts[Parts]{};

    static constexpr JointLod bake(std::span<const Point> points, std::span<const Poly<Material>> faces) {
        JointLod result;
        unsigned best[Parts]{};
        for (auto &v : points) {
            if (v.part >= Parts) continue;
            auto &b=result.parts[v.part];
            b.x0=std::min(b.x0,v.x); b.x1=std::max(b.x1,v.x);
            b.y0=std::min(b.y0,v.y); b.y1=std::max(b.y1,v.y);
            b.z0=std::min(b.z0,v.z); b.z1=std::max(b.z1,v.z);
        }
        for (auto &face : faces) {
            if (face.n[1]<=0 || face.index(0)>=points.size()) continue;
            auto joint=points[face.index(0)].part;
            if (joint>=Parts) continue;
            auto &b=result.parts[joint];
            int low=32767, high=-32767, left=32767, right=-32767;
            for (int k=0; k<4; ++k) {
                auto index=face.index(k);
                if (index>=points.size() || points[index].part!=joint) return {};
                auto &p=points[index];
                low=std::min<int>(low,p.z); high=std::max<int>(high,p.z);
                left=std::min<int>(left,p.x); right=std::max<int>(right,p.x);
            }
            unsigned area=unsigned(high-low)*unsigned(right-left);
            if (area<=best[joint]) continue;
            best[joint]=area;
            b.material=face.surface;
            b.mapped=true;
            std::copy_n(face.uv,8,b.uv.begin());
        }
        return result;
    }
    constexpr bool complete() const {
        for (auto &p:parts)
            if (!p.mapped || p.z0>=p.z1 || p.x0>=p.x1) return false;
        return true;
    }

    struct Geometry {
        std::array<Point,Parts*4> points;
        std::array<Poly<Material>,Parts> faces;
    };
    // Material overrides can distinguish the back of a head from the face.
    void pose(Geometry &out, std::span<const Bone,Parts> bones, P eye, auto shade) const {
        for (unsigned i=0;i<Parts;++i) {
            const auto &p=parts[i];
            float x=(p.x0+p.x1)*.5f, y=(p.y0+p.y1)*.5f;
            auto origin=bones[i].apply({x*.001f,y*.001f,(p.z0+p.z1)*.0005f});
            auto n=bones[i].inverseRotate({eye.x-origin.x, eye.y-origin.y, eye.z-origin.z});
            float r=n.x*n.x+n.y*n.y;
            if (r<.000001f) { n.x=0; n.y=1; }
            else { float inv=1.f/std::sqrt(r); n.x*=inv; n.y*=inv; }
            float radius=.5f*((p.x1-p.x0)*n.y*n.y+(p.y1-p.y0)*n.x*n.x);
            auto &face=out.faces[i];
            face.surface=p.material;
            std::copy_n(p.uv.begin(),8,face.uv);
            face.n[0]=int8_t(n.x*126); face.n[1]=int8_t(n.y*126); face.n[2]=0;
            shade(i,n.y,face);
            for (int k=0;k<4;++k) {
                float w=(k==0 || k==3) ? radius : -radius;
                face.ids[k]=uint16_t(i*4+k);
                out.points[i*4+k]={int16_t(x+n.y*w),int16_t(y-n.x*w),
                                   k<2 ? p.z0 : p.z1,uint8_t(i),0};
            }
        }
    }
};
} // namespace harbour3d
