// SPDX-License-Identifier: MIT
#pragma once
#include "core.hpp"
#include <algorithm>
#include <cmath>
namespace relic::track {
inline constexpr float edges[]={-2.9f,-1.82f,-.54f,.64f,1.79f,2.9f};
inline constexpr float near_lip[]={.30f,1.21f,.24f,1.57f,.59f,1.33f};
inline constexpr float far_lip[]={1.47f,.31f,1.08f,.29f,1.72f,.54f};
inline constexpr float junction_half_width=2.9f;
// Each arm crosses the other's full deck width at the junction. Include
// the prop's front/back extent when reserving that space.
inline bool clear_of_junction(float at,float begin,float end,float half_depth){
 const float clearance=junction_half_width+half_depth;
 return at-begin>=clearance&&end-at>=clearance;
}
inline float row_edge(int row){
 return paving_origin+(row-.5f)*paving_length;
}
inline float gap_joint(float distance){
 return row_edge(int(std::floor((distance-paving_origin)/paving_length))+1);
}
inline float gap_edge(float joint,float x,int side){
 const float* lips=side<0?near_lip:far_lip;
 unsigned i=0;
 while(i<4&&x>edges[i+1])++i;
 float t=std::clamp((x-edges[i])/(edges[i+1]-edges[i]),0.f,1.f);
 return joint+side*(paving_length-(lips[i]+(lips[i+1]-lips[i])*t));
}
struct TrunkSection {float x,y,z,radius;};
inline constexpr TrunkSection trunk[]={{-2.76f,.48f,-.50f,.44f},{-.9f,.39f,-.16f,.36f},{.8f,.30f,.24f,.30f},{2.77f,.25f,.48f,.23f}};
inline TrunkSection trunk_at(float x){
 unsigned i=x<trunk[1].x?0:x<trunk[2].x?1:2;
 auto a=trunk[i],b=trunk[i+1];
 float t=std::clamp((x-a.x)/(b.x-a.x),0.f,1.f);
 return {x,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t,a.radius+(b.radius-a.radius)*t};
}
inline constexpr float rock_half_width=.59f,rock_half_depth=.56f,rock_height=1.20f;
inline constexpr float gate_under=1.08f,gate_half_depth=.33f;
}
