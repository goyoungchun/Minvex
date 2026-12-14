#include "GeometryInternal.h"
#include <numeric>

namespace lv {
namespace {
using namespace geometry;
struct Frame {
    Point center, tangent, u, v;
    double distance = 0;
    Point Offset(double x, double y) const { return u*x + v*y; }
};

Point Transport(Point u, Point a, Point b) {
    // The shortest rotation from a to b, without rolling about the tangent.
    auto axis = a.Cross(b);
    double d = 1 + a.Dot(b);
    Require(d > 1e-9, "Path reverses direction.");
    auto rotated = u + axis.Cross(u) + axis.Cross(axis.Cross(u))*(1/d);
    return (rotated-b*b.Dot(rotated)).Unit();
}

std::vector<Frame> Frames(std::span<const Vec3> path, bool closed) {
    const auto n = path.size();
    Require(n >= (closed ? 3u : 2u) && n <= MaxGeometryPathPoints, "Invalid sweep path size.");
    std::vector<Frame> frames(n);
    std::vector<Point> edges;
    for (std::size_t i = 0; i < n; ++i) {
        frames[i].center = From(path[i]);
        if (i+1 < n || closed) {
            auto edge = From(path[(i+1)%n])-frames[i].center;
            edges.push_back(edge.Unit());
            if (i+1 < n) frames[i+1].distance = frames[i].distance+edge.Length();
        }
    }
    for (std::size_t i = 0; i < n; ++i) {
        auto& f = frames[i];
        if (!closed && !i) f.tangent = edges.front();
        else if (!closed && i+1 == n) f.tangent = edges.back();
        else {
            const auto bisector = edges[(i+n-1)%n]+edges[i];
            Require(bisector.Length() > 1e-6, "A sweep cannot double back on itself.");
            f.tangent = bisector.Unit();
        }
        if (!i) {
            Point ref = std::abs(f.tangent.x) < .9 ? Point{1,0,0} : Point{0,1,0};
            f.u = (ref-f.tangent*ref.Dot(f.tangent)).Unit();
        } else f.u = Transport(frames[i-1].u,frames[i-1].tangent,f.tangent);
        f.v = f.tangent.Cross(f.u);
    }
    if (closed) {
        // Distribute residual twist along arc length, then reuse the exact first frame.
        auto start = frames.front();
        const auto& end = frames.back();
        auto u = Transport(end.u,end.tangent,start.tangent);
        const double twist = std::atan2(-start.v.Dot(u),start.u.Dot(u));
        start.distance = end.distance+(start.center-end.center).Length();
        for (auto& f : frames) {
            double a = twist*f.distance/start.distance;
            f.u = f.Offset(std::cos(a),std::sin(a));
            f.v = f.tangent.Cross(f.u);
        }
        frames.push_back(start);
    }
    return frames;
}

MeshData RoundSweep(std::span<const Vec3> path, double radius, double inner, unsigned sides, bool closed) {
    Sides(sides);
    Positive(radius);
    Require(inner >= 0 && inner < radius, "Invalid pipe wall thickness.");
    const auto frames = Frames(path,closed);
    Require(frames.size()*(sides+1)*(inner > 0 ? 2 : 1) <= MaxGeometryVertices, "Too many sweep vertices.");
    Builder out;
    const auto wall = [&](double r, bool inward) {
        for (std::size_t j = 0; j < frames.size(); ++j) {
            const auto& f = frames[j];
            for (unsigned i = 0; i <= sides; ++i) {
                const auto [x,y] = Circle(i,sides);
                auto normal = f.Offset(x,y);
                auto b = out.Add(f.center+normal*r, inward ? normal*(-1) : normal,
                                 double(i)/sides,f.distance/frames.back().distance);
                if (i && j) {
                    auto a = b-sides-1;
                    if (inward) {
                        out.Triangle(a-1,b-1,a);
                        out.Triangle(a,b-1,b);
                    } else {
                        out.Triangle(a-1,a,b-1);
                        out.Triangle(a,b,b-1);
                    }
                }
            }
        }
    };
    wall(radius,false);
    if (inner > 0) wall(inner,true);
    if (!closed) {
        for (bool end : {false,true}) {
            const auto& f = end ? frames.back() : frames.front();
            const auto normal = end ? f.tangent : f.tangent*(-1);
            const auto center = inner == 0 ? out.Add(f.center,normal,.5,.5) : 0;
            for (unsigned i = 0; i <= sides; ++i) {
                const auto [x,y] = Circle(end ? i : sides-i,sides);
                const auto dir = f.Offset(x,y);
                auto outer = out.Add(f.center+dir*radius,normal,.5+.5*x,.5+.5*y);
                if (inner > 0) {
                    auto inside = out.Add(f.center+dir*inner,normal,.5+.5*x*inner/radius,.5+.5*y*inner/radius);
                    if (i) {
                        out.Triangle(outer-2,outer,inside);
                        out.Triangle(outer-2,inside,inside-2);
                    }
                } else if (i) out.Triangle(center,outer-1,outer);
            }
        }
    }
    return out.Finish();
}

double Orient(ProfilePoint a, ProfilePoint b, ProfilePoint c) {
    return (double(b.X)-a.X)*(double(c.Y)-a.Y)-(double(b.Y)-a.Y)*(double(c.X)-a.X);
}

void Prepare(std::vector<ProfilePoint>& p) {
    auto n = p.size();
    double area = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const auto a = p[i], b = p[(i+1)%n];
        Require(std::isfinite(a.X) && std::isfinite(a.Y) && Orient(a,b,p[(i+2)%n]) != 0,
                "Invalid, repeated or collinear profile point.");
        area += Orient(p[0],a,b);
        for (std::size_t j = i+2; j < n; ++j) {
            if (!i && j == n-1) continue;
            auto c = p[j], d = p[(j+1)%n];
            if (std::max(a.X,b.X) < std::min(c.X,d.X) || std::max(c.X,d.X) < std::min(a.X,b.X) ||
                std::max(a.Y,b.Y) < std::min(c.Y,d.Y) || std::max(c.Y,d.Y) < std::min(a.Y,b.Y)) continue;
            Require(Orient(a,b,c)*Orient(a,b,d) > 0 || Orient(c,d,a)*Orient(c,d,b) > 0,
                    "Self-intersecting sweep section.");
        }
    }
    Require(area != 0, "Zero-area profile.");
    if (area < 0) std::reverse(p.begin(),p.end());
}

void Cap(Builder& out, const Frame& frame, std::span<const ProfilePoint> section, bool end) {
    std::vector<std::uint32_t> ring(section.size());
    std::iota(ring.begin(),ring.end(),0u);
    auto base = static_cast<std::uint32_t>(out.mesh.Vertices.size());
    for (auto p : section)
        out.Add(frame.center+frame.Offset(p.X,p.Y),frame.tangent*(end ? 1 : -1),p.X,p.Y);
    // Ear clipping preserves concave outlines and coincident cap/wall edges.
    while (ring.size() >= 3) {
        const auto n = ring.size();
        for (std::size_t i = 0; i < n; ++i) {
            auto a = ring[(i+n-1)%n], b = ring[i], c = ring[(i+1)%n];
            if (Orient(section[a],section[b],section[c]) <= 0) continue;
            bool contains = false;
            for (auto j : ring) {
                if (j == a || j == b || j == c) continue;
                auto p = section[j];
                if (Orient(section[a],section[b],p) >= 0 && Orient(section[b],section[c],p) >= 0 &&
                    Orient(section[c],section[a],p) >= 0) { contains = true; break; }
            }
            if (contains) continue;
            if (!end) std::swap(a,c);
            out.Triangle(base+a,base+b,base+c);
            ring.erase(ring.begin()+i);
            break;
        }
        Require(ring.size() < n, "Could not triangulate the sweep section.");
    }
}
}

std::vector<Vec3> SampleCatmullRom(std::span<const Vec3> controls, unsigned steps, bool closed) {
    const auto n = controls.size();
    Require(n >= (closed ? 3u : 2u) && n <= MaxGeometryPathPoints && steps && steps <= 256,
            "Invalid spline size or step count.");
    const auto segments = closed ? n : n-1;
    Require(segments*steps + !closed <= MaxGeometryPathPoints, "Too many spline samples.");
    std::vector<Vec3> samples;
    for (std::size_t i = 0; i < segments; ++i) {
        const auto a = From(controls[i]), b = From(controls[(i+1)%n]);
        Positive((b-a).Length());
        const auto before = !closed && i == 0 ? a*2-b : From(controls[(i+n-1)%n]);
        const auto after = !closed && i+2 == n ? b*2-a : From(controls[(i+2)%n]);
        for (unsigned k = 0; k < steps; ++k) {
            const double t = double(k)/steps;
            const auto p = a + ((b-before) + ((before*2-a*5+b*4-after) +
                           (a*3-before-b*3+after)*t)*t)*(.5*t);
            samples.push_back(p.Float());
        }
    }
    if (!closed) samples.push_back(controls.back());
    return samples;
}

MeshData MakeTube(std::span<const Vec3> path, float radius, unsigned sides, bool closed) {
    return RoundSweep(path,radius,0,sides,closed);
}
MeshData MakePipe(std::span<const Vec3> path, float outerRadius, float innerRadius, unsigned sides, bool closed) {
    Positive(innerRadius);
    return RoundSweep(path,outerRadius,innerRadius,sides,closed);
}

MeshData MakeSweep(std::span<const ProfilePoint> section, std::span<const Vec3> path, bool closed) {
    Require(section.size() >= 3 && section.size() <= MaxGeometrySides, "Expected 3 to 256 profile points.");
    const auto frames = Frames(path,closed);
    Require((frames.size()+!closed)*section.size()*2 <= MaxGeometryVertices, "Too many sweep vertices.");
    std::vector<ProfilePoint> points(section.begin(),section.end());
    Prepare(points);
    Builder out;
    for (std::size_t i = 0; i < points.size(); ++i) {
        auto a = points[i], b = points[(i+1)%points.size()];
        for (std::size_t j = 0; j < frames.size(); ++j) {
            const auto& f = frames[j];
            const auto normal = f.Offset(double(b.Y)-a.Y,double(a.X)-b.X);
            const auto v = f.distance/frames.back().distance;
            auto k = out.Add(f.center+f.Offset(a.X,a.Y),normal,0,v);
            out.Add(f.center+f.Offset(b.X,b.Y),normal,1,v);
            if (j) {
                out.Triangle(k-2,k-1,k);
                out.Triangle(k-1,k+1,k);
            }
        }
    }
    if (!closed) {
        Cap(out,frames.front(),points,false);
        Cap(out,frames.back(),points,true);
    }
    return out.Finish();
}

MeshData MakeExtrusion(std::span<const ProfilePoint> section, float depth) {
    Positive(depth);
    const Vec3 path[] = {{0,0,-depth*.5f},{0,0,depth*.5f}};
    return MakeSweep(section,path);
}
} // namespace lv
