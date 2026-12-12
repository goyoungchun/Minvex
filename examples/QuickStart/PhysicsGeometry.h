#pragma once

#include <minvex/Asset.h>
#include <minvex/RobotSimulation.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace physics_view {

struct Ring { float Radius, Height, NormalRadial, NormalY; };

inline lv::MeshData RoundMesh(const lv::RobotGeometry& shape) {
    constexpr float Pi=std::numbers::pi_v<float>;
    constexpr unsigned Sides=32, Steps=8;
    const float radius=shape.Size.X;
    const float half=shape.Kind==lv::RobotGeometryKind::Sphere ? 0 : shape.Size.Y;
    std::vector<Ring> rings;
    if (shape.Kind==lv::RobotGeometryKind::Cylinder) {
        rings={{0,-half,0,-1},{radius,-half,0,-1},{radius,-half,1,0},
            {radius,half,1,0},{radius,half,0,1},{0,half,0,1}};
    } else {
        for (unsigned i=0;i<=2*Steps;++i) {
            const float angle=Pi*(static_cast<float>(i)/static_cast<float>(2*Steps)-.5f);
            const float radial=i==0 || i==2*Steps ? 0.f : std::cos(angle);
            const float sine=std::sin(angle);
            if (i==Steps && half>0) { rings.push_back({radius,-half,1,0}); }
            rings.push_back({radius*radial,radius*sine+(i<Steps ? -half : half),radial,sine});
        }
    }

    lv::MeshData mesh;
    for (const auto& ring : rings) {
        for (unsigned side=0;side<Sides;++side) {
            const float angle=2*Pi*static_cast<float>(side)/static_cast<float>(Sides);
            const auto x=std::cos(angle),z=std::sin(angle);
            lv::Vertex vertex{};
            vertex.Position={ring.Radius*x,ring.Height,ring.Radius*z};
            vertex.Normal={ring.NormalRadial*x,ring.NormalY,ring.NormalRadial*z};
            vertex.Color={1,1,1,1};
            mesh.Vertices.push_back(vertex);
        }
    }
    for (unsigned row=0;row+1<rings.size();++row) {
        const auto& bottom=rings[row];
        const auto& top=rings[row+1];
        if (bottom.Radius==top.Radius && bottom.Height==top.Height) { continue; }
        for (unsigned side=0;side<Sides;++side) {
            const unsigned a=row*Sides+side,b=row*Sides+(side+1)%Sides;
            const unsigned c=a+Sides,d=b+Sides;
            if (bottom.Radius>0) { mesh.Indices.insert(mesh.Indices.end(),{a,c,b}); }
            if (top.Radius>0) { mesh.Indices.insert(mesh.Indices.end(),{b,c,d}); }
        }
    }
    return mesh;
}

inline lv::ModelHandle MakeGeometry(const lv::RobotGeometry& shape) {
    lv::MeshPrimitive primitive;
    if (shape.Kind==lv::RobotGeometryKind::Box || shape.Kind==lv::RobotGeometryKind::Plane) {
        const bool plane=shape.Kind==lv::RobotGeometryKind::Plane;
        const auto half=plane ? lv::Vec3{std::max(shape.Size.X,1.f),.022f,std::max(shape.Size.Y,1.f)} : shape.Size;
        primitive.Geometry=lv::MakeCube();
        for (auto& vertex : primitive.Geometry.Vertices) {
            vertex.Position[0]*=2*half.X;
            vertex.Position[1]=vertex.Position[1]*2*half.Y-(plane ? half.Y : 0);
            vertex.Position[2]*=2*half.Z;
        }
    } else if (shape.Kind!=lv::RobotGeometryKind::Other) { primitive.Geometry=RoundMesh(shape); }
    else { return {}; }
    auto model=std::make_shared<lv::ModelAsset>();
    model->Parts.push_back({});
    model->ModelBounds.Min=model->ModelBounds.Max={};
    for (const auto& vertex : primitive.Geometry.Vertices) {
        const auto& [x,y,z]=vertex.Position;
        auto& [lo,hi]=model->ModelBounds;
        lo={std::min(lo.X,x),std::min(lo.Y,y),std::min(lo.Z,z)};
        hi={std::max(hi.X,x),std::max(hi.Y,y),std::max(hi.Z,z)};
    }
    model->Meshes.push_back({shape.Name,{std::move(primitive)}});
    auto& material=model->Materials.emplace_back();
    material.BaseColor=shape.Color;
    material.RoughnessFactor=.55f;
    return model;
}

} // namespace physics_view
