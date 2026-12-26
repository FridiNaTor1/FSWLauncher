#pragma once
#include "scene/anim.h"
#include <algorithm>

namespace fsw::scene::ik {
inline float distance(Vec3 v) { return std::sqrt(Dot(v,v)); }
struct Arm { Vec3 elbow, wrist; };

// As in CSoldier::Tick (0x1135d0), solve the triangle with the two measured
// segment lengths. Project the elbow hint onto the circle of solutions.
inline Arm solve(Vec3 shoulder, Vec3 target, Vec3 hint, float upper, float lower) {
    const auto reach=target-shoulder;
    auto axis=distance(reach)>1e-5f ? Normalize(reach) : Vec3{0,0,-1};
    float d=std::clamp(distance(reach),std::abs(upper-lower)+1e-5f,upper+lower);
    auto pole=hint-axis*Dot(hint,axis);
    if (distance(pole)<1e-4f) pole=Cross(axis,std::abs(axis.x)<.8f ? Vec3{1,0,0} : Vec3{0,1,0});
    float along=(d*d+upper*upper-lower*lower)/(2*d);
    float radius=std::sqrt(std::max(0.f,upper*upper-along*along));
    return {shoulder+axis*along+Normalize(pole)*radius,shoulder+axis*d};
}
// How much longer than `length` an arm has to be for its hand to be at `target`, at most `most`
inline float longer(Vec3 shoulder, Vec3 target, float length, float most) {
    return std::clamp(distance(target-shoulder)/std::max(length,.01f)*1.001f,1.f,most);
}
inline Mat4 rotate(Vec3 from,Vec3 to,Vec3 origin,Vec3 dest) {
    auto a=Normalize(from), b=Normalize(to);
    auto axis=Cross(a,b);
    float w=1+Dot(a,b);
    if (w<1e-5f) {
        axis=Normalize(Cross(a,std::abs(a.x)<.8f ? Vec3{1,0,0} : Vec3{0,1,0}));
        w=0;
    }
    float k=1/std::sqrt(Dot(axis,axis)+w*w);
    auto q=PoseMatrix({axis.x*k,axis.y*k,axis.z*k,w*k},{});
    return Mul(Mul(PoseMatrix({},origin*-1),q),PoseMatrix({},dest));
}
} // namespace fsw::scene::ik
