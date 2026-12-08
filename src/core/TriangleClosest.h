#pragma once

#include <minvex/Math.h>

namespace lv::detail {

// Barycentric coordinates of the closest point, including the triangle's edges.
inline std::array<float,3> ClosestTriangleWeights(Vec3 p, Vec3 a, Vec3 b, Vec3 c) {
    const auto sub = [](Vec3 x, Vec3 y) { return Vec3{x.X-y.X,x.Y-y.Y,x.Z-y.Z}; };
    const auto dot = [](Vec3 x, Vec3 y) { return x.X*y.X+x.Y*y.Y+x.Z*y.Z; };
    const auto ab = sub(b,a), ac = sub(c,a), ap = sub(p,a);
    const float d1 = dot(ab,ap), d2 = dot(ac,ap);
    if (d1 <= 0 && d2 <= 0) { return {1,0,0}; }
    const auto bp = sub(p,b);
    const float d3 = dot(ab,bp), d4 = dot(ac,bp);
    if (d3 >= 0 && d4 <= d3) { return {0,1,0}; }
    const float vc = d1*d4-d3*d2;
    if (vc <= 0 && d1 > 0 && d3 <= 0) { const auto t = d1/(d1-d3); return {1-t,t,0}; }
    const auto cp = sub(p,c);
    const float d5 = dot(ab,cp), d6 = dot(ac,cp);
    if (d6 >= 0 && d5 <= d6) { return {0,0,1}; }
    const float vb = d5*d2-d1*d6;
    if (vb <= 0 && d2 > 0 && d6 <= 0) { const auto t = d2/(d2-d6); return {1-t,0,t}; }
    const float va = d3*d6-d5*d4;
    if (va <= 0 && d4 > d3 && d5 >= d6) {
        const auto t = (d4-d3)/(d4-d3+d5-d6);
        return {0,1-t,t};
    }
    const auto area = va+vb+vc;
    if (area > 0) { return {va/area,vb/area,vc/area}; }
    return {1,0,0};
}

} // namespace lv::detail
