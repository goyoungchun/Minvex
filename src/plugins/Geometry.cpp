#include "GeometryInternal.h"

namespace lv {
namespace {
using namespace geometry;

struct Ring {
    double radius, height, radialNormal, verticalNormal;
};

std::uint32_t AddRing(Builder& out, const Ring& r, unsigned sides, double v) {
    const auto first = static_cast<std::uint32_t>(out.mesh.Vertices.size());
    for (unsigned i = 0; i <= sides; ++i) {
        const auto [x,z] = Circle(i,sides);
        out.Add({r.radius*x,r.height,-r.radius*z}, {r.radialNormal*x,r.verticalNormal,-r.radialNormal*z},
                double(i)/sides,v);
    }
    return first;
}

void Cap(Builder& out, const Ring& r, unsigned sides, int sign) {
    if (r.radius == 0) return;
    const Point n{0,double(sign),0};
    auto center = out.Add({0,r.height,0},n,.5,.5);
    for (unsigned i = 0; i < sides; ++i) {
        const auto [x,z] = Circle(i,sides);
        out.Add({r.radius*x,r.height,-r.radius*z},n,.5+.5*x,.5+.5*z);
    }
    for (unsigned i = 0; i < sides; ++i) {
        auto a = center+1+i, b = center+1+(i+1)%sides;
        if (sign < 0) std::swap(a,b);
        out.Triangle(center,a,b);
    }
}

MeshData Lathe(std::span<const Ring> rings, unsigned sides, bool smooth) {
    Sides(sides);
    Builder out;
    Cap(out,rings.front(),sides,-1);
    std::uint32_t lower = 0;
    const double span = rings.back().height - rings.front().height;
    Positive(span);
    for (std::size_t j = 1; j < rings.size(); ++j) {
        auto a = rings[j-1], b = rings[j];
        Positive(b.height-a.height);
        Require(a.radius >= 0 && b.radius >= 0 && std::isfinite(a.radius+b.radius) &&
                a.radius+b.radius > 0 && (j == 1 || a.radius > 0), "Invalid revolution radius or interior pole.");
        if (!smooth) {
            a.radialNormal = b.radialNormal = b.height-a.height;
            a.verticalNormal = b.verticalNormal = a.radius-b.radius;
        }
        if (j == 1 || !smooth) lower = AddRing(out,a,sides,(a.height-rings.front().height)/span);
        auto upper = AddRing(out,b,sides,(b.height-rings.front().height)/span);
        for (unsigned i = 0; i < sides; ++i) {
            if (a.radius > 0) out.Triangle(lower+i,lower+i+1,upper+i);
            if (b.radius > 0) out.Triangle(lower+i+1,upper+i+1,upper+i);
        }
        lower = upper;
    }
    Cap(out,rings.back(),sides,1);
    return out.Finish();
}
}

MeshData MakeBox(Vec3 size) {
    Positive(size.X);
    Positive(size.Y);
    Positive(size.Z);
    auto mesh = MakeCube();
    constexpr std::array<float,2> uv[] = {{0,0},{1,0},{1,1},{0,1}};
    for (std::size_t i = 0; i < mesh.Vertices.size(); ++i) {
        auto& v = mesh.Vertices[i];
        v.Position[0] *= size.X;
        v.Position[1] *= size.Y;
        v.Position[2] *= size.Z;
        v.Color = {1,1,1,1};
        v.TexCoord = uv[i%4];
    }
    for (float x : mesh.Vertices.front().Position) Positive(std::abs(x));
    ValidateMesh(mesh);
    return mesh;
}

MeshData MakeCylinder(float radius, float height, unsigned sides) {
    Positive(radius);
    Positive(height);
    const Ring rings[] = {{radius,-height*.5,1,0},{radius,height*.5,1,0}};
    return Lathe(rings,sides,true);
}

MeshData MakeCone(float radius, float height, unsigned sides) {
    Positive(radius);
    Positive(height);
    const Ring rings[] = {{radius,-height*.5,0,0},{0,height*.5,0,0}};
    return Lathe(rings,sides,false);
}

MeshData MakeCapsule(float radius, float totalHeight, unsigned sides, unsigned hemisphereSteps) {
    Positive(radius);
    Positive(totalHeight);
    Require(totalHeight >= 2.*radius && hemisphereSteps >= 1 && hemisphereSteps <= 128,
            "Capsule needs total height >= diameter and 1 to 128 steps per hemisphere.");
    const double offset = totalHeight*.5-radius;
    std::vector<Ring> rings;
    for (int sign : {-1,1}) {
        for (unsigned i = 0; i <= hemisphereSteps; ++i) {
            const auto j = sign < 0 ? hemisphereSteps-i : i;
            if (sign > 0 && !offset && !j) continue;
            const auto [c,s] = Circle(j,4*hemisphereSteps);
            rings.push_back({radius*c,sign*(offset+radius*s),c,sign*s});
        }
    }
    return Lathe(rings,sides,true);
}

MeshData MakeSphere(float radius, unsigned sides, unsigned hemisphereSteps) {
    return MakeCapsule(radius,2*radius,sides,hemisphereSteps);
}

MeshData MakeRevolution(std::span<const ProfilePoint> profile, unsigned sides) {
    Require(profile.size() >= 2 && profile.size() <= 256, "Expected 2 to 256 radius/height points.");
    std::vector<Ring> rings;
    for (auto p : profile) rings.push_back({p.X,p.Y,0,0});
    return Lathe(rings,sides,false);
}

ModelHandle MakeGeometryModel(MeshData mesh, const MaterialAsset& material) {
    ValidateMesh(mesh);
    auto model = std::make_shared<ModelAsset>();
    model->Format = AssetFormat::Custom;
    auto& bounds = model->ModelBounds;
    bounds.Min = bounds.Max = From(mesh.Vertices.front().Position).Float();
    for (const auto& v : mesh.Vertices) {
        auto [x,y,z] = v.Position;
        bounds.Min = {std::min(bounds.Min.X,x),std::min(bounds.Min.Y,y),std::min(bounds.Min.Z,z)};
        bounds.Max = {std::max(bounds.Max.X,x),std::max(bounds.Max.Y,y),std::max(bounds.Max.Z,z)};
    }
    model->Meshes.emplace_back().Primitives.emplace_back().Geometry = std::move(mesh);
    model->Materials.push_back(material);
    model->Parts.emplace_back();
    ValidateModel(*model);
    return model;
}

std::vector<ObjectId> AddModelArray(Scene& scene, ModelHandle model, const Transform& first,
                                    std::array<unsigned,3> counts, Vec3 spacing, ObjectId parent) {
    Require(model && (!parent || scene.Contains(parent)), "Missing array model or parent.");
    std::size_t count = 1;
    for (auto n : counts) {
        Require(n && n <= MaxArrayInstances/count, "Expected 1 to 4096 instances.");
        count *= n;
    }
    (void)first.Matrix().NormalMatrix();
    (void)Mat4::Translation(spacing);
    const auto position = [&](unsigned x, unsigned y, unsigned z) {
        return (From(first.Position)+Point{double(x)*spacing.X,double(y)*spacing.Y,double(z)*spacing.Z}).Float();
    };
    (void)position(counts[0]-1,counts[1]-1,counts[2]-1);
    std::vector<ObjectId> ids;
    ids.reserve(count);
    try {
        for (unsigned z = 0; z < counts[2]; ++z)
            for (unsigned y = 0; y < counts[1]; ++y)
                for (unsigned x = 0; x < counts[0]; ++x) {
                    auto t = first;
                    t.Position = position(x,y,z);
                    ids.push_back(scene.AddModel(model,t,parent));
                }
    } catch (...) {
        for (auto id : ids) scene.RemoveObject(id);
        throw;
    }
    return ids;
}
} // namespace lv
