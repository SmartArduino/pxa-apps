#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "dial.hpp"

namespace harbour3d {
// Nine slices share endpoints, even when an inset HUD rounds to odd sizes.
// The source border is measured after baking the panel at HUD resolution.
struct NineSlice {
    int side, border;
    template<class Emit> void draw(int w,int h,Emit emit) const {
        if (w<=0 || h<=0 || border<0 || 2*border>=side) return;
        const int bx=std::min(w/2,border), by=std::min(h/2,border);
        const int src[]={0,border,side-border,side};
        const int x[]={0,bx,w-bx,w}, y[]={0,by,h-by,h};
        for (int j=0;j<3;++j) for (int i=0;i<3;++i)
            if (x[i+1]>x[i] && y[j+1]>y[j])
                emit(x[i],y[j],x[i+1]-x[i],y[j+1]-y[j],
                     src[i],src[j],src[i+1]-src[i],src[j+1]-src[j]);
    }
};

// Analytic coverage of a notched direction marker. The outline and core
// are adjacent A8 cells. Distances to finite segments preserve the tip.
struct BearingArrow {
    static float segment(float x,float y,float u,float v) {
        float t=std::clamp((x*u+y*v)/(u*u+v*v),0.f,1.f);
        x-=t*u; y-=t*v;
        return x*x+y*y;
    }
    static void bake(uint8_t *dst,int side,float angle,float radius,float stroke) {
        if (!dst || side<1 || radius<=0) return;
        const float c=std::cos(angle),s=std::sin(angle);
        for (int j=0;j<side;++j) for (int i=0;i<side;++i) {
            const float dx=i+.5f-.5f*side, dy=j+.5f-.5f*side;
            const float x=std::abs(c*dx+s*dy), y=s*dx-c*dy;
            float d=std::sqrt(std::min(segment(x,y-1.26f*radius,radius,-2.21f*radius),
                                       segment(x,y+.50f*radius,radius,-.45f*radius)));
            if (y>1.26f*radius-2.21f*x || y<-.50f*radius-.45f*x) d=-d;
            auto *p=dst+j*side*2+i;
            p[0]=Dial::alpha(d+stroke,.97f,1.32f);
            p[side]=Dial::alpha(d,1.f,1.18f);
        }
    }
};
} // namespace harbour3d
