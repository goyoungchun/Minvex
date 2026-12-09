#pragma once

#include <minvex/Math.h>

#include <algorithm>
#include <cmath>

namespace lv::detail::cloth {

inline constexpr double MinLength = 1e-8;

// Keep the solver and its contact calculations in double precision.
struct Vector {
    double X = 0, Y = 0, Z = 0;
    Vector operator+(Vector b) const { return {X+b.X, Y+b.Y, Z+b.Z}; }
    Vector operator-(Vector b) const { return {X-b.X, Y-b.Y, Z-b.Z}; }
    Vector operator*(double s) const { return {X*s, Y*s, Z*s}; }
    Vector& operator+=(Vector b) { return *this = *this+b; }
    double Dot(Vector b) const { return X*b.X + Y*b.Y + Z*b.Z; }
    Vector Cross(Vector b) const { return {Y*b.Z-Z*b.Y, Z*b.X-X*b.Z, X*b.Y-Y*b.X}; }
    double Length() const { return std::sqrt(Dot(*this)); }
    std::array<float, 3> Array() const {
        return {static_cast<float>(X), static_cast<float>(Y), static_cast<float>(Z)};
    }
};

inline Vector ToVector(Vec3 p) { return {p.X, p.Y, p.Z}; }
inline Vec3 ToPoint(const std::array<float, 3>& p) { return {p[0], p[1], p[2]}; }
inline void Include(Bounds& bounds, Vec3 point) {
    auto& [lo,hi] = bounds;
    lo = {std::min(lo.X,point.X),std::min(lo.Y,point.Y),std::min(lo.Z,point.Z)};
    hi = {std::max(hi.X,point.X),std::max(hi.Y,point.Y),std::max(hi.Z,point.Z)};
}
inline Bounds Expand(Bounds bounds,float margin) {
    return {{bounds.Min.X-margin,bounds.Min.Y-margin,bounds.Min.Z-margin},
            {bounds.Max.X+margin,bounds.Max.Y+margin,bounds.Max.Z+margin}};
}
inline bool Contains(Bounds bounds,Vector point) {
    return point.X >= bounds.Min.X && point.X <= bounds.Max.X && point.Y >= bounds.Min.Y && point.Y <= bounds.Max.Y &&
           point.Z >= bounds.Min.Z && point.Z <= bounds.Max.Z;
}
inline bool Overlaps(Bounds a,Bounds b) {
    return a.Min.X<=b.Max.X && a.Max.X>=b.Min.X && a.Min.Y<=b.Max.Y && a.Max.Y>=b.Min.Y &&
           a.Min.Z<=b.Max.Z && a.Max.Z>=b.Min.Z;
}
inline Vector TransformNormal(const Mat4& matrix, const std::array<float,3>& normal) {
    const auto& m = matrix.Elements;
    const auto n = ToVector(ToPoint(normal));
    return {m[0]*n.X+m[4]*n.Y+m[8]*n.Z, m[1]*n.X+m[5]*n.Y+m[9]*n.Z, m[2]*n.X+m[6]*n.Y+m[10]*n.Z};
}

} // namespace lv::detail::cloth
