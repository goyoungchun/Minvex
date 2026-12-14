#include "GeometryInternal.h"
#include <map>
#include <unordered_map>

namespace lv {
namespace {
using namespace geometry;
using Index = std::uint32_t;
using Triangle = std::array<Index,3>;
using Polygon = std::vector<Point>;
struct Surface {
    std::vector<Point> points;
    std::vector<Triangle> faces;
    double volume = 0;
};

std::uint64_t Edge(Index a, Index b) {
    return (std::uint64_t(a)<<32) | b;
}

Surface ReadSurface(const MeshData& mesh) {
    ValidateMesh(mesh);
    Require(mesh.Vertices.size() <= MaxGeometryVertices && mesh.Indices.size() <= 6*MaxGeometryVertices,
            "Solid exceeds the geometry budget.");
    Surface surface;
    std::map<std::array<float,3>,Index> positions;
    std::vector<Index> remap(mesh.Vertices.size());
    for (auto index : mesh.Indices) {
        const auto& v = mesh.Vertices[index];
        auto [it, added] = positions.try_emplace(v.Position,static_cast<Index>(positions.size()));
        if (added) surface.points.push_back(From(v.Position));
        remap[index] = it->second;
    }
    // Each oriented edge must occur once. Following successive corners must
    // visit a single fan at each welded vertex, including across UV seams.
    std::unordered_map<std::uint64_t,Index> next;
    std::vector<Index> degree(positions.size()), start(positions.size());
    const auto origin = surface.points.front();
    for (std::size_t i = 0; i < mesh.Indices.size(); i += 3) {
        Triangle tri{remap[mesh.Indices[i]],remap[mesh.Indices[i+1]],remap[mesh.Indices[i+2]]};
        auto a = surface.points[tri[0]], b = surface.points[tri[1]], c = surface.points[tri[2]];
        auto normal = (b-a).Cross(c-a);
        Require(normal.Length() > 0, "Degenerate solid face.");
        surface.volume += (a-origin).Dot(normal)/6;
        surface.faces.push_back(tri);
        for (int k = 0; k < 3; ++k) {
            auto u = tri[k], v = tri[(k+1)%3];
            Require(next.emplace(Edge(u,v),tri[(k+2)%3]).second, "Duplicate or reversed solid face.");
            start[u] = v;
            ++degree[u];
        }
    }
    for (Index i = 0; i < degree.size(); ++i) {
        if (!degree[i]) continue;
        Index j = start[i];
        for (Index k = 0; k < degree[i]; ++k) {
            auto it = next.find(Edge(i,j));
            Require(it != next.end(), "Open solid boundary.");
            j = it->second;
            Require((j == start[i]) == (k+1 == degree[i]), "Open or disconnected vertex fan.");
        }
    }
    Positive(surface.volume);
    return surface;
}

struct Plane {
    Point origin, normal;
    double Side(Point p) const { return (p-origin).Dot(normal); }
};
std::vector<Plane> ConvexPlanes(const Surface& surface, double eps) {
    std::vector<Plane> planes;
    for (auto [i,j,k] : surface.faces) {
        auto p = surface.points[i];
        Plane plane{p,(surface.points[j]-p).Cross(surface.points[k]-p).Unit()};
        for (auto v : surface.points)
            Require(plane.Side(v) <= eps, "Boolean inputs must be convex and outward oriented.");
        planes.push_back(plane);
    }
    return planes;
}

struct Patch {
    Polygon boundary;
    Point normal;
};

void Clip(const Surface& source, const std::vector<Plane>& other, SolidOperation op, bool right,
          double eps, std::vector<Patch>& result) {
    const bool subtract = op == SolidOperation::Difference;
    const bool inside = op == SolidOperation::Intersection || (subtract && right);
    for (auto [i,j,k] : source.faces) {
        Polygon poly{source.points[i],source.points[j],source.points[k]};
        auto normal = (poly[1]-poly[0]).Cross(poly[2]-poly[0]).Unit();
        auto emit = [&](Polygon face) {
            Require(result.size() < 8192, "Boolean fragment limit exceeded.");
            if (subtract && right) {
                std::reverse(face.begin(),face.end());
                result.push_back({std::move(face),normal*(-1)});
            } else result.push_back({std::move(face),normal});
        };
        // Avoid fragmenting distant triangles on extensions of unrelated faces.
        if (std::ranges::any_of(other,[&](const Plane& plane) {
            double a = plane.Side(poly[0]), b = plane.Side(poly[1]), c = plane.Side(poly[2]);
            return std::min({a,b,c}) >= -eps && std::max({a,b,c}) > eps;
        })) {
            if (!inside) emit(std::move(poly));
            continue;
        }
        // The intersection of the half spaces is convex. Each outside
        // fragment is final and only the inside portion needs further cuts.
        int coplanar = 0;
        for (auto& plane : other) {
            bool front = false, back = false;
            for (auto p : poly) {
                auto d = plane.Side(p);
                front |= d > eps;
                back |= d < -eps;
            }
            if (!front) {
                if (!back) coplanar = plane.normal.Dot(normal) > 0 ? 1 : -1;
                continue;
            }
            if (!back) {
                if (!inside) emit(std::move(poly));
                poly.clear();
                break;
            }
            Polygon outside, remainder;
            for (std::size_t m = 0; m < poly.size(); ++m) {
                auto a = poly[m], b = poly[(m+1)%poly.size()];
                auto da = plane.Side(a), db = plane.Side(b);
                if (da >= -eps) outside.push_back(a);
                if (da <= eps) remainder.push_back(a);
                if ((da > eps && db < -eps) || (da < -eps && db > eps)) {
                    auto cut = a+(b-a)*(da/(da-db));
                    outside.push_back(cut);
                    remainder.push_back(cut);
                }
            }
            if (!inside) emit(std::move(outside));
            poly = std::move(remainder);
        }
        // Only the left operand owns coincident faces. Opposite-facing
        // contact disappears in a union and stays on the left in a difference.
        if (!poly.empty() && (coplanar ? !right && coplanar == (subtract ? -1 : 1) : inside))
            emit(std::move(poly));
    }
}

MeshData Stitch(std::vector<Patch>& patches, double eps) {
    std::vector<Point> points;
    std::vector<std::vector<Index>> faces;
    std::size_t work = 0;
    const auto budget = [&] {
        work += points.size();
        Require(work <= 64'000'000, "Boolean stitching budget exceeded.");
    };
    for (const auto& patch : patches) {
        auto& ids = faces.emplace_back();
        for (auto p : patch.boundary) {
            budget();
            auto it = std::find_if(points.begin(),points.end(),[&](Point q) {
                auto d = q-p;
                return d.Dot(d) <= eps*eps;
            });
            auto id = static_cast<Index>(it-points.begin());
            if (it == points.end()) points.push_back(p);
            if (ids.empty() || ids.back() != id) ids.push_back(id);
        }
        if (ids.size() > 1 && ids.back() == ids.front()) ids.pop_back();
    }
    Builder out;
    for (std::size_t f = 0; f < faces.size(); ++f) {
        const auto& face = faces[f];
        if (face.size() < 3) continue;
        Polygon boundary;
        for (std::size_t i = 0; i < face.size(); ++i) {
            auto a = face[i], b = face[(i+1)%face.size()];
            auto edge = points[b]-points[a];
            const auto length2 = edge.Dot(edge);
            boundary.push_back(points[a]);
            // A neighboring triangle may have been clipped by a different
            // plane. Insert its edge vertices before triangulating this face.
            budget();
            std::vector<std::pair<double,Index>> splits;
            for (Index j = 0; j < points.size(); ++j) {
                if (j == a || j == b) continue;
                auto v = points[j]-points[a];
                auto t = edge.Dot(v)/length2;
                if (t <= 0 || t >= 1) continue;
                auto delta = v-edge*t;
                if (delta.Dot(delta) <= eps*eps) splits.emplace_back(t,j);
            }
            std::ranges::sort(splits);
            for (auto split : splits) boundary.push_back(points[split.second]);
        }
        Point center{};
        for (auto p : boundary) center = center+p;
        const auto normal = patches[f].normal;
        const auto first = out.Add(center*(1./boundary.size()),normal);
        for (auto p : boundary) out.Add(p,normal);
        const auto n = static_cast<Index>(boundary.size());
        for (Index i = 0; i < n; ++i) out.Triangle(first,first+1+i,first+1+(i+1)%n);
    }
    return out.Finish();
}
}

double SolidVolume(const MeshData& mesh) {
    return ReadSurface(mesh).volume;
}

std::optional<MeshData> CombineSolids(const MeshData& left, const MeshData& right,
                                     SolidOperation op, const Transform& rightTransform) {
    Require(op == SolidOperation::Union || op == SolidOperation::Intersection || op == SolidOperation::Difference,
            "Unknown solid operation.");
    for (auto mesh : {&left,&right})
        Require(mesh->Indices.size() <= 3*2048 && mesh->Vertices.size() <= 8192, "Boolean input budget exceeded.");
    auto a = ReadSurface(left), b = ReadSurface(right);
    auto matrix = rightTransform.Matrix();
    (void)matrix.NormalMatrix();
    for (auto& p : b.points) p = From(matrix.TransformPoint(p.Float()));
    if (matrix.LinearDeterminant() < 0)
        for (auto& face : b.faces) std::swap(face[1],face[2]);

    double extent = 0;
    for (const auto* surface : {&a,&b})
        for (auto p : surface->points) extent = std::max(extent,(p-surface->points.front()).Length());
    Positive(extent);
    const double eps = extent*1e-6;
    auto planesA = ConvexPlanes(a,eps), planesB = ConvexPlanes(b,eps);
    std::vector<Patch> patches;
    Clip(a,planesB,op,false,eps,patches);
    Clip(b,planesA,op,true,eps,patches);
    if (patches.empty()) return std::nullopt;
    auto mesh = Stitch(patches,eps);
    (void)SolidVolume(mesh);
    return mesh;
}
} // namespace lv
