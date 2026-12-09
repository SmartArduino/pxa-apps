// SPDX-License-Identifier: MIT
#pragma once
#include "core.hpp"
#include <algorithm>
#include <cmath>
namespace relic {
struct V3 {float x,y,z;};
namespace motion {
constexpr float pi=3.14159265f;
inline V3 add(V3 a,V3 b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
inline V3 sub(V3 a,V3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
inline V3 mul(V3 a,float k){return {a.x*k,a.y*k,a.z*k};}
inline float dot(V3 a,V3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline float length(V3 a){return std::sqrt(dot(a,a));}
inline V3 unit(V3 a){return mul(a,1/std::max(.0001f,length(a)));}
inline float smooth(float a,float b,float x){x=std::clamp((x-a)/(b-a),0.f,1.f);return x*x*(3-2*x);}
inline float mix(float a,float b,float t){return a+(b-a)*t;}
inline V3 mix(V3 a,V3 b,float t){return add(a,mul(sub(b,a),t));}
}
}
