#pragma once

#include <minvex/Math.h>

#include <cmath>

namespace lv::detail {

inline Vec3 AddVector(Vec3 a, Vec3 b) { return {a.X+b.X,a.Y+b.Y,a.Z+b.Z}; }
inline Vec3 SubtractVector(Vec3 a, Vec3 b) { return {a.X-b.X,a.Y-b.Y,a.Z-b.Z}; }
inline Vec3 ScaleVector(Vec3 v,float s) { return {v.X*s,v.Y*s,v.Z*s}; }
inline float DotVector(Vec3 a,Vec3 b) { return a.X*b.X+a.Y*b.Y+a.Z*b.Z; }

inline Vec3 BlendPoint(Vec3 a,Vec3 b,Vec3 c,std::array<float,3> w) {
    return AddVector(AddVector(ScaleVector(a,w[0]),ScaleVector(b,w[1])),ScaleVector(c,w[2]));
}

} // namespace lv::detail
