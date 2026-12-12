#include <minvex/Inspection.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace lv {
namespace {

struct Point {
    double X, Y, Z;
    Point operator+(Point b) const { return {X+b.X,Y+b.Y,Z+b.Z}; }
    Point operator-(Point b) const { return {X-b.X,Y-b.Y,Z-b.Z}; }
    Point operator*(double scale) const { return {X*scale,Y*scale,Z*scale}; }
    double Dot(Point b) const { return X*b.X+Y*b.Y+Z*b.Z; }
    Point Cross(Point b) const { return {Y*b.Z-Z*b.Y,Z*b.X-X*b.Z,X*b.Y-Y*b.X}; }
    double Length() const { return std::sqrt(Dot(*this)); }
    Vec3 ToVec3() const { return {static_cast<float>(X),static_cast<float>(Y),static_cast<float>(Z)}; }
};

Point TransformPoint(const Mat4& placement, const std::array<float,3>& vertex) {
    const auto& m=placement.Elements;
    const double x=vertex[0],y=vertex[1],z=vertex[2];
    const Point result{m[0]*x+m[4]*y+m[8]*z+m[12],m[1]*x+m[5]*y+m[9]*z+m[13],m[2]*x+m[6]*y+m[10]*z+m[14]};
    for (const double value : {result.X,result.Y,result.Z}) {
        if (!std::isfinite(value) || std::abs(value)>std::numeric_limits<float>::max()) {
            throw std::invalid_argument("Assembly vertex is outside the supported world coordinates.");
        }
    }
    return result;
}

struct Box {
    Point Min, Max;
    void Include(Point p) {
        Min={std::min(Min.X,p.X),std::min(Min.Y,p.Y),std::min(Min.Z,p.Z)};
        Max={std::max(Max.X,p.X),std::max(Max.Y,p.Y),std::max(Max.Z,p.Z)};
    }
    bool Overlaps(const Box& b) const {
        return Min.X<=b.Max.X && Max.X>=b.Min.X && Min.Y<=b.Max.Y && Max.Y>=b.Min.Y && Min.Z<=b.Max.Z && Max.Z>=b.Min.Z;
    }
};

constexpr double RelativeTolerance = 1e-12;

struct Face {
    std::array<Point,3> Vertices;
    Point Normal;
    double Size;
    Box Bounds;
};

struct PartGeometry { std::vector<Face> Faces; Box Bounds{}; };

PartGeometry BuildPart(const Scene& scene, AssemblyPartRef ref, std::size_t& triangleCount) {
    const auto& object=scene.GetObject(ref.Object);
    if (!object.Model || ref.Part>=object.Model->Parts.size()) {
        throw std::invalid_argument("Assembly inspection requires an existing model part.");
    }
    const auto& part=object.Model->Parts[ref.Part];
    if (part.SkinIndex || object.LeaderPose || object.Animation.NeedsEvaluation() || scene.GetClothSurface(ref.Object)) {
        throw std::domain_error("Assembly inspection requires a rigid part in its imported pose.");
    }
    const auto placement=scene.GetWorldTransform(ref.Object)*part.Transform;
    const auto& m=placement.Elements;
    if (!std::ranges::all_of(m,[](float value) { return std::isfinite(value); }) ||
        m[3]!=0 || m[7]!=0 || m[11]!=0 || m[15]!=1 || placement.LinearDeterminant()==0) {
        throw std::invalid_argument("Assembly part placement must be finite, affine and nonsingular.");
    }

    PartGeometry result;
    for (const auto& primitive : object.Model->Meshes.at(part.MeshIndex).Primitives) {
        if (primitive.HasSkinning || !primitive.MorphTargets.empty()) {
            throw std::domain_error("Assembly inspection requires rigid triangles.");
        }
        const auto& [vertices,indices]=primitive.Geometry;
        if (indices.size()%3) { throw std::invalid_argument("Assembly geometry requires triangle indices."); }
        if (indices.size()/3>MaxAssemblyInspectionTriangles-triangleCount) {
            throw std::length_error("Assembly inspection exceeds the triangle limit.");
        }
        triangleCount+=indices.size()/3;
        for (std::size_t index=0;index<indices.size();index+=3) {
            const auto a=TransformPoint(placement,vertices.at(indices[index]).Position);
            const auto b=TransformPoint(placement,vertices.at(indices[index+1]).Position);
            const auto c=TransformPoint(placement,vertices.at(indices[index+2]).Position);
            const auto ab=b-a,ac=c-a;
            const auto area=ab.Cross(ac);
            const auto length=area.Length();
            if (length<=RelativeTolerance*ab.Length()*ac.Length()) { continue; }
            Box bounds{a,a};
            bounds.Include(b);
            bounds.Include(c);
            if (result.Faces.empty()) { result.Bounds=bounds; }
            else {
                result.Bounds.Include(bounds.Min);
                result.Bounds.Include(bounds.Max);
            }
            result.Faces.push_back({{a,b,c},area*(1/length),std::max({ab.Length(),ac.Length(),(c-b).Length()}),bounds});
        }
    }
    if (result.Faces.empty()) { throw std::invalid_argument("Assembly part has no nondegenerate triangles."); }
    return result;
}

struct SliceEnd { Point Position; double Along; };

std::optional<std::array<SliceEnd,2>> Slice(const Face& face, const Face& plane, Point axis, Point origin) {
    std::array<double,3> distances{};
    const double tolerance=RelativeTolerance*std::max(face.Size,plane.Size);
    for (std::size_t i=0;i<face.Vertices.size();++i) {
        const double distance=(face.Vertices[i]-plane.Vertices.front()).Dot(plane.Normal);
        distances[i]=std::abs(distance)>tolerance ? distance : 0;
    }
    const auto [lo,hi]=std::ranges::minmax_element(distances);
    // The plane must cut through the face interior. A point or edge on the
    // plane with the remaining vertices to one side is contact only.
    if (*lo>=0 || *hi<=0) { return std::nullopt; }

    std::array<SliceEnd,2> ends{};
    std::size_t count=0;
    const auto add=[&](Point point) { ends[count++]={point,(point-origin).Dot(axis)}; };
    for (std::size_t i=0;i<face.Vertices.size();++i) {
        const auto next=(i+1)%face.Vertices.size();
        const double start=distances[i],end=distances[next];
        if (start==0) { add(face.Vertices[i]); }
        else if ((start<0 && end>0) || (start>0 && end<0)) {
            add(face.Vertices[i]+(face.Vertices[next]-face.Vertices[i])*(start/(start-end)));
        }
    }
    if (ends[0].Along>ends[1].Along) { std::swap(ends[0],ends[1]); }
    return ends;
}

std::optional<AssemblyCrossing> Cross(const Face& a, const Face& b, double minimumLength) {
    const auto axis=a.Normal.Cross(b.Normal);
    const auto length=axis.Length();
    if (length<=RelativeTolerance) { return std::nullopt; }
    const auto direction=axis*(1/length);
    const auto origin=a.Vertices.front();
    const auto first=Slice(a,b,direction,origin),second=Slice(b,a,direction,origin);
    if (!first || !second) { return std::nullopt; }
    const auto start=std::max(first->front(),second->front(),[](auto x, auto y) { return x.Along<y.Along; });
    const auto end=std::min(first->back(),second->back(),[](auto x, auto y) { return x.Along<y.Along; });
    if (end.Along-start.Along<=std::max(minimumLength,RelativeTolerance*std::max(a.Size,b.Size))) { return std::nullopt; }
    return AssemblyCrossing{start.Position.ToVec3(),end.Position.ToVec3()};
}

AssemblyInterference InspectPair(AssemblyPartPair pair, const PartGeometry& a, const PartGeometry& b,
                                  double minimumLength, std::size_t& remaining) {
    AssemblyInterference result{pair,{}};
    if (!a.Bounds.Overlaps(b.Bounds)) { return result; }
    for (const auto& first : a.Faces) {
        if (!first.Bounds.Overlaps(b.Bounds)) { continue; }
        for (const auto& second : b.Faces) {
            if (!remaining) { throw std::length_error("Assembly inspection reached its triangle pair test limit."); }
            --remaining;
            if (!first.Bounds.Overlaps(second.Bounds)) { continue; }
            const auto hit=Cross(first,second,minimumLength);
            if (!hit) { continue; }
            if (result.Crossings.size()==MaxAssemblyCrossingsPerPair) {
                result.MoreCrossings=true;
                return result;
            }
            result.Crossings.push_back(*hit);
        }
    }
    return result;
}

using InspectionResult=Result<std::vector<AssemblyInterference>>;
InspectionResult Failure(ErrorCode code, const std::exception& error) {
    return InspectionResult::Failure({code,error.what(),{}, {}});
}

} // namespace

Result<std::vector<AssemblyInterference>> InspectAssemblyInterference(
    const Scene& scene, std::span<const AssemblyPartPair> pairs, const AssemblyInterferenceOptions& options) {
    try {
        if (!std::isfinite(options.MinimumCrossingMeters) || options.MinimumCrossingMeters<0 || !options.MaxTrianglePairTests) {
            throw std::invalid_argument("Assembly inspection requires a finite nonnegative crossing length and a positive work limit.");
        }
        if (pairs.size()>MaxAssemblyInspectionPairs) { throw std::length_error("Assembly inspection exceeds the part pair limit."); }
        std::set<AssemblyPartPair> ordered;
        for (auto pair : pairs) {
            if (pair.First==pair.Second || !scene.Contains(pair.First.Object) || !scene.Contains(pair.Second.Object)) {
                throw std::invalid_argument("Assembly inspection requires two distinct parts on existing objects.");
            }
            if (pair.Second<pair.First) { std::swap(pair.First,pair.Second); }
            ordered.insert(pair);
        }

        std::map<AssemblyPartRef,PartGeometry> geometry;
        std::size_t triangleCount=0;
        auto remaining=options.MaxTrianglePairTests;
        const auto getPart=[&](AssemblyPartRef ref) -> const PartGeometry& {
            const auto [part,inserted]=geometry.try_emplace(ref);
            if (inserted) { part->second=BuildPart(scene,ref,triangleCount); }
            return part->second;
        };
        std::vector<AssemblyInterference> results;
        for (const auto& pair : ordered) {
            const auto& first=getPart(pair.First);
            const auto& second=getPart(pair.Second);
            auto result=InspectPair(pair,first,second,options.MinimumCrossingMeters,remaining);
            if (!result.Crossings.empty()) { results.push_back(std::move(result)); }
        }
        return InspectionResult::Success(std::move(results));
    } catch (const std::domain_error& error) {
        return Failure(ErrorCode::UnsupportedFeature,error);
    } catch (const std::out_of_range& error) {
        return Failure(ErrorCode::InvalidData,error);
    } catch (const std::length_error& error) {
        return Failure(ErrorCode::InsufficientResource,error);
    } catch (const std::bad_alloc& error) {
        return Failure(ErrorCode::InsufficientResource,error);
    } catch (const std::invalid_argument& error) {
        return Failure(ErrorCode::InvalidArgument,error);
    }
}

} // namespace lv
