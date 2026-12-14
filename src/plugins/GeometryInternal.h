#pragma once

#include <minvex/Geometry.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace lv::geometry {
constexpr double Pi = std::numbers::pi;
inline void Require(bool ok, const char* message) {
    if (!ok) throw std::invalid_argument(message);
}
inline void Positive(double n) {
    Require(std::isfinite(n) && n > 0, "Dimensions must be finite and positive.");
}
inline void Sides(unsigned n) {
    Require(n >= 3 && n <= MaxGeometrySides, "Expected 3 to 256 sides.");
}

struct Point {
    double x = 0, y = 0, z = 0;
    Point operator+(Point b) const { return {x+b.x,y+b.y,z+b.z}; }
    Point operator-(Point b) const { return {x-b.x,y-b.y,z-b.z}; }
    Point operator*(double k) const { return {x*k,y*k,z*k}; }
    double Dot(Point b) const { return x*b.x + y*b.y + z*b.z; }
    Point Cross(Point b) const { return {y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x}; }
    double Length() const { return std::hypot(x,y,z); }
    Point Unit() const {
        auto length = Length();
        Positive(length);
        return *this * (1 / length);
    }
    Vec3 Float() const {
        Require(std::isfinite(x) && std::isfinite(y) && std::isfinite(z) &&
                std::max({std::abs(x),std::abs(y),std::abs(z)}) <= std::numeric_limits<float>::max(),
                "Coordinate exceeds float range.");
        return {float(x),float(y),float(z)};
    }
};
inline Point From(Vec3 v) { return {v.X,v.Y,v.Z}; }
inline Point From(const std::array<float,3>& v) { return {v[0],v[1],v[2]}; }

struct Builder {
    MeshData mesh;
    std::uint32_t Add(Point p, Point normal, double u = 0, double v = 0) {
        Require(mesh.Vertices.size() < MaxGeometryVertices, "Geometry vertex limit exceeded.");
        const auto position = p.Float(), n = normal.Unit().Float();
        mesh.Vertices.push_back({{position.X,position.Y,position.Z},{n.X,n.Y,n.Z},{1,1,1,1},{float(u),float(v)}});
        return static_cast<std::uint32_t>(mesh.Vertices.size()-1);
    }
    void Triangle(std::uint32_t a, std::uint32_t b, std::uint32_t c) {
        const auto& v = mesh.Vertices;
        const auto p = From(v[a].Position);
        const auto cross = (From(v[b].Position)-p).Cross(From(v[c].Position)-p);
        const auto normal = From(v[a].Normal)+From(v[b].Normal)+From(v[c].Normal);
        Require(cross.Dot(normal) > 0, "Degenerate or folded triangle. Check dimensions and path curvature.");
        mesh.Indices.insert(mesh.Indices.end(), {a,b,c});
    }
    MeshData Finish() {
        ValidateMesh(mesh);
        return std::move(mesh);
    }
};
inline std::pair<double,double> Circle(unsigned i, unsigned sides) {
    // Bit-identical positions where UV seams and cap vertices meet.
    if ((4*i)%sides == 0) {
        constexpr std::pair<double,double> axes[] = {{1,0},{0,1},{-1,0},{0,-1}};
        return axes[(4*i/sides)%4];
    }
    const double angle = 2*Pi*i/sides;
    return {std::cos(angle),std::sin(angle)};
}
} // namespace lv::geometry
