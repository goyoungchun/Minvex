#pragma once

#include <minvex/Asset.h>

#include <cmath>
#include <numbers>
#include <utility>

// Geometry only. SkinningScene.h binds the finished assembly to two bones.
namespace skinning::detail {
inline constexpr float FlexStart = .54f, FlexEnd = 1.46f;
inline constexpr float Tau = 2 * std::numbers::pi_v<float>;
inline constexpr unsigned Folds = 15, Strips = Folds * 10, Sides = 64;

// Sweep a profile around the X axis. A separate ring on each side of a
// machined corner keeps that edge crisp. Bellows share smooth normals.
inline void Ring(lv::MeshData& mesh, float x, float radius, float nx, float nr,
                 bool connect, float y = 0, float z = 0, unsigned sides = Sides) {
    const auto start = static_cast<std::uint32_t>(mesh.Vertices.size());
    for (unsigned i = 0; i < sides; ++i) {
        const float a = Tau * i / sides, c = std::cos(a), s = std::sin(a);
        lv::Vertex v{};
        v.Position = {x, y + radius*c, z + radius*s};
        v.Normal = {nx, nr*c, nr*s};
        v.Color = {1,1,1,1};
        mesh.Vertices.push_back(v);
        if (connect) {
            const auto j = start + i, k = start + (i+1)%sides;
            mesh.Indices.insert(mesh.Indices.end(), {j-sides,k-sides,j, j,k-sides,k});
        }
    }
}

// Beveled hollow collar with a closed inner wall. An almost-zero bore
// gives solid fasteners without collapsed triangles at the poles.
inline void Collar(lv::MeshData& mesh, float start, float end, float radius, float bevel,
                   float bore = .001f, float y = 0, float z = 0, unsigned sides = Sides) {
    const auto segment = [&](float x0, float r0, float x1, float r1) {
        const float length = std::hypot(x1-x0, r1-r0);
        const float nx = (r0-r1)/length, nr = (x1-x0)/length;
        Ring(mesh,x0,r0,nx,nr,false,y,z,sides);
        Ring(mesh,x1,r1,nx,nr,true,y,z,sides);
    };
    segment(start, bore, start, radius-bevel);
    segment(start, radius-bevel, start+bevel, radius);
    segment(start+bevel, radius, end-bevel, radius);
    segment(end-bevel, radius, end, radius-bevel);
    segment(end, radius-bevel, end, bore);
    segment(end, bore, start, bore);
}

inline void MakeCoupling(lv::ModelAsset& model) {
    lv::MeshAsset mesh;
    mesh.Name = "Flexible coupling";
    const auto material = [&](const char* name, std::array<float,4> color, float metal, float rough) {
        lv::MaterialAsset m;
        m.Name = name;
        m.BaseColor = color;
        m.Shading = lv::ShadingModel::Pbr;
        m.MetallicFactor = metal;
        m.RoughnessFactor = rough;
        model.Materials.push_back(m);
        mesh.Primitives.push_back({{},model.Materials.size()-1,true});
        return mesh.Primitives.size()-1;
    };
    const auto boot = material("Bellows", {.015f,.31f,.34f,1},.08f,.36f);
    const auto steel = material("Brushed aluminium", {.63f,.72f,.79f,1},.77f,.29f);
    const auto shell = material("Graphite", {.039f,.06f,.08f,1},.48f,.32f);
    const auto insulator = material("Ceramic", {.8f,.81f,.74f,1},.1f,.32f);
    const auto seal = material("Amber seal", {1,.26f,.025f,1},.08f,.36f);
    const auto contact = material("Contact pins", {.94f,.53f,.16f,1},.72f,.24f);

    // Analytic normals keep each convolution smooth through the bend.
    for (unsigned i = 0; i <= Strips; ++i) {
        const float t = float(i)/Strips, angle = t*Tau*Folds;
        const float radius = .131f - .015f*std::cos(angle);
        const float slope = .015f*std::sin(angle)*Tau*Folds/(FlexEnd-FlexStart);
        const float length = std::hypot(slope,1.f);
        Ring(mesh.Primitives[boot].Geometry,std::lerp(FlexStart,FlexEnd,t),radius,
             -slope/length,1/length,i!=0);
    }
    auto& metal = mesh.Primitives[steel].Geometry;
    auto& dark = mesh.Primitives[shell].Geometry;
    auto& white = mesh.Primitives[insulator].Geometry;
    auto& orange = mesh.Primitives[seal].Geometry;
    // The flange at the left is secured to the support. The right-hand
    // contact block is rigidly attached to the moving end of the bellows.
    Collar(dark,0,.54f,.128f,.008f);
    Collar(metal,.013f,.18f,.182f,.008f);
    Collar(white,.189f,.394f,.166f,.012f);
    Collar(orange,.204f,.225f,.168f,.002f,.16f);
    Collar(dark,.393f,.477f,.172f,.009f);
    Collar(metal,.477f,.528f,.154f,.006f);
    Collar(orange,.528f,.54f,.142f,.003f);

    Collar(dark,1.46f,1.962f,.128f,.008f);
    Collar(orange,1.46f,1.472f,.142f,.003f);
    Collar(metal,1.472f,1.523f,.154f,.006f);
    Collar(dark,1.523f,1.607f,.172f,.009f);
    Collar(white,1.607f,1.78f,.166f,.012f);
    Collar(orange,1.714f,1.751f,.168f,.002f,.16f);
    Collar(metal,1.777f,1.909f,.184f,.009f);
    Collar(dark,1.909f,2,.174f,.009f,.143f);
    Collar(metal,1.969f,1.997f,.176f,.003f,.17f);
    for (float x : {.420f,.444f,1.543f,1.567f,1.811f,1.84f,1.869f}) {
        const bool grip = x < 1.8f;
        Collar(grip ? metal : dark,x,x+.008f,grip ? .173f : .185f,.001f,.16f);
    }
    for (int i = 0; i < 7; ++i) {
        const float r = i==6 ? 0.f : .081f;
        const float y = r*std::cos(i*Tau/6), z = r*std::sin(i*Tau/6);
        Collar(white,1.96f,1.973f,.026f,.002f,.001f,y,z,24);
        Collar(mesh.Primitives[contact].Geometry,1.971f,1.997f,.017f,.004f,.001f,y,z,24);
    }
    model.Meshes.push_back(std::move(mesh));
    model.ModelBounds = {{0,-.185f,-.185f},{2,.185f,.185f}};
}
} // namespace skinning::detail
