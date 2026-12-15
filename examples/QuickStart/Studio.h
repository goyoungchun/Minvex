#pragma once
#include "../ExampleQuality.h"
#include <minvex/Viewer.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>

// Geometry, material batching and lighting shared by the native starter scenes.
// All lengths are in scene units. Colors and lighting are linear RGB.
namespace studio {
using Color = std::array<float,4>;
inline constexpr Color Background{.011f,.021f,.041f,1};
inline constexpr float Pi = std::numbers::pi_v<float>;
inline lv::Quaternion Rotate(lv::Vec3 unitAxis, float radians) {
    const float s = std::sin(radians*.5f);
    return {unitAxis.X*s,unitAxis.Y*s,unitAxis.Z*s,std::cos(radians*.5f)};
}

inline lv::ViewerOptions Options() {
    lv::ViewerOptions options;
    options.AutoFrame = false;
    // Leave slots for the UI and shadow passes alongside the per-finish meshes.
    options.GpuPools.Buffers = 256;
    options.ClearColor = Background;
    options.Quality = minvex_examples::Quality(lv::QualityPreset::High);
    options.Quality.AllowFallback = true;
    options.Quality.Overrides.Ssao = true;
    options.Quality.Overrides.Shadow = lv::ShadowMode::Pcss;
    options.Quality.Overrides.ShadowSourceAngle = 3.5f;
    options.Quality.Overrides.ShadowDepthBias = .00035f;
    options.Quality.Overrides.ShadowSlopeBias = .0015f;
    return options;
}
inline void Lighting(lv::Scene& scene) {
    scene.SetEnvironmentLighting({.Intensity=.34f,.Studio=true});
    scene.Sun = {{.56f,-1,-.45f},{1,.945f,.86f},3.2f,.01f};
    scene.Ambient = {{.65f,.79f,1},.018f};
    scene.RectLights = {
        {{-3,4,3},{3,-3,-3},{0,1,0},{1,.94f,.86f},3,3,4,15},
        {{2,3,-2},{-2,-2,2},{0,1,0},{.50f,.74f,1},12,3,.8f,14},
        {{4,1,2},{-4,0,-2},{0,1,0},{.78f,.88f,1},2,.65f,3,12}
    };
}

// One rigid assembly becomes one model and one primitive per finish. Split it
// only at moving joints or at parts that need their own picking identity.
class Parts {
    lv::ModelAsset model_;
public:
    // Append custom geometry before requesting the next batch. Growing the
    // primitive list may invalidate a previously returned reference.
    lv::MeshData& Batch(Color color, float metal, float rough) {
        auto& primitives = model_.Meshes.front().Primitives;
        for (std::size_t i=0; i<model_.Materials.size(); ++i) {
            const auto& m = model_.Materials[i];
            if (m.BaseColor==color && m.MetallicFactor==metal && m.RoughnessFactor==rough) {
                return primitives[i].Geometry;
            }
        }
        lv::MaterialAsset material;
        material.Shading = lv::ShadingModel::Pbr;
        material.BaseColor = color;
        material.MetallicFactor = metal;
        material.RoughnessFactor = rough;
        primitives.push_back({{},model_.Materials.size()});
        model_.Materials.push_back(material);
        return primitives.back().Geometry;
    }
private:
    static void Vertex(lv::MeshData& mesh, const lv::Mat4& rotation, lv::Vec3 center, lv::Vec3 p, lv::Vec3 n) {
        p = rotation.TransformPoint(p);
        n = rotation.TransformPoint(n);
        mesh.Vertices.push_back({{center.X+p.X,center.Y+p.Y,center.Z+p.Z},{n.X,n.Y,n.Z},{1,1,1,1}});
    }
public:
    Parts() {
        model_.Format = lv::AssetFormat::Custom;
        model_.Meshes.emplace_back();
        model_.Parts.push_back({0});
    }

    // For solid-color parts, keep one primitive per surface finish.
    void BatchColors() {
        Parts combined;
        for (std::size_t i=0;i<model_.Materials.size();++i) {
            const auto& m=model_.Materials[i];
            auto& dst=combined.Batch({1,1,1,1},m.MetallicFactor,m.RoughnessFactor);
            const auto& src=model_.Meshes.front().Primitives[i].Geometry;
            const auto base=static_cast<std::uint32_t>(dst.Vertices.size());
            for (auto vertex:src.Vertices) {
                for (int k=0;k<4;++k) vertex.Color[k]*=m.BaseColor[k];
                dst.Vertices.push_back(vertex);
            }
            for (auto index:src.Indices) dst.Indices.push_back(base+index);
        }
        model_=std::move(combined.model_);
    }

    // Project the face grid onto a rounded rectangular solid. Vertices along
    // each bevel share normals with the adjacent face, including the corners.
    void Box(lv::Vec3 center, lv::Vec3 size, Color color, float bevel=0, float metal=0,
             float rough=.45f, lv::Quaternion orientation={}) {
        const float h[]{size.X*.5f,size.Y*.5f,size.Z*.5f};
        const auto smallest = std::min({h[0],h[1],h[2]});
        if (!(smallest>0)) { throw std::invalid_argument("Box dimensions must be positive."); }
        bevel = std::clamp(bevel,0.f,smallest*.99f);
        const auto rotation = lv::Mat4::Rotation(orientation);
        auto& mesh = Batch(color,metal,rough);
        const unsigned steps = bevel>0 ? 7 : 1;
        const auto axisPoint = [=](unsigned i, float half) {
            if (steps==1) { return i==0 ? -half : half; }
            const float edge = half - bevel*static_cast<float>(std::min(i,steps-i))/3;
            return i<=3 ? -edge : edge;
        };
        for (int axis=0; axis<3; ++axis) {
            const auto u=(axis+1)%3, v=(axis+2)%3;
            for (const float sign : {-1.f,1.f}) {
                for (unsigned j=0; j<=steps; ++j) {
                    for (unsigned i=0; i<=steps; ++i) {
                        float p[3]{}, n[3]{};
                        p[axis]=sign*h[axis];
                        p[u]=sign*axisPoint(i,h[u]);
                        p[v]=axisPoint(j,h[v]);
                        n[axis]=sign;
                        if (bevel>0) {
                            for (int k=0; k<3; ++k) { n[k]=p[k]-std::clamp(p[k],bevel-h[k],h[k]-bevel); }
                            const auto length=std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
                            for (int k=0; k<3; ++k) { n[k]/=length; p[k]+=n[k]*(bevel-length); }
                        }
                        const auto d=static_cast<std::uint32_t>(mesh.Vertices.size());
                        Vertex(mesh,rotation,center,{p[0],p[1],p[2]},{n[0],n[1],n[2]});
                        if (i && j) {
                            const auto a=d-steps-2;
                            mesh.Indices.insert(mesh.Indices.end(),{a,a+1,d,a,d,d-1});
                        }
                    }
                }
            }
        }
    }

    // The axis is +Y before rotation. A nonzero bore makes a real open ring.
    void Cylinder(lv::Vec3 center, float radius, float height, Color color, float metal=0,
                  float rough=.45f, lv::Quaternion orientation={}, float bevel=0, float bore=0) {
        if (!(height>0 && radius>bore && bore>=0)) { throw std::invalid_argument("Invalid cylinder profile."); }
        auto& mesh=Batch(color,metal,rough);
        const auto rotation=lv::Mat4::Rotation(orientation);
        const auto segments = radius<.042f ? 20u : radius<.2f ? 40u : 96u;
        const auto half=height*.5f;
        bevel=std::clamp(bevel,0.f,.49f*std::min(height,radius-bore));
        float previousRadius=0;
        const auto row = [&](float r,float y,float nr,float ny,bool connect) {
            const auto first=static_cast<std::uint32_t>(mesh.Vertices.size());
            for (unsigned i=0; i<segments; ++i) {
                const auto angle=2*Pi*static_cast<float>(i)/static_cast<float>(segments);
                const float x=std::cos(angle), z=-std::sin(angle);
                Vertex(mesh,rotation,center,{x*r,y,z*r},{x*nr,ny,z*nr});
                if (connect) {
                    const auto a=first+i, b=first+(i+1)%segments;
                    if (previousRadius>0) {
                        mesh.Indices.insert(mesh.Indices.end(),{a-segments,b-segments,a});
                    }
                    if (r>0) { mesh.Indices.insert(mesh.Indices.end(),{b-segments,b,a}); }
                }
            }
            previousRadius=r;
        };
        row(bore,-half,0,-1,false);
        row(radius-bevel,-half,0,-1,true);
        if (bevel>0) { row(radius,-half+bevel,1,0,true); }
        else { row(radius,-half,1,0,false); }
        row(radius,half-bevel,1,0,true);
        row(radius-bevel,half,0,1,bevel>0);
        row(bore,half,0,1,true);
        if (bore>0) {
            row(bore,half,-1,0,false);
            row(bore,-half,-1,0,true);
        }
    }

    lv::ObjectId Add(lv::Scene& scene, const char* name, lv::ObjectId parent=lv::NoObject,
                     lv::Transform transform={}) const {
        auto model=std::make_shared<lv::ModelAsset>(model_);
        model->Meshes.front().Name=name;
        auto& bounds=model->ModelBounds;
        bool first=true;
        for (const auto& primitive : model->Meshes.front().Primitives) {
            for (const auto& v : primitive.Geometry.Vertices) {
                const auto& p=v.Position;
                if (first) { bounds.Min=bounds.Max={p[0],p[1],p[2]}; first=false; }
                bounds.Min={std::min(bounds.Min.X,p[0]),std::min(bounds.Min.Y,p[1]),std::min(bounds.Min.Z,p[2])};
                bounds.Max={std::max(bounds.Max.X,p[0]),std::max(bounds.Max.Y,p[1]),std::max(bounds.Max.Z,p[2])};
            }
        }
        lv::ValidateModel(*model);
        const auto id=scene.AddModel(std::move(model),transform,parent);
        scene.SetName(id,name);
        return id;
    }
};

// A radial sweep fades into the clear color without a rectangular horizon.
inline void Backdrop(lv::Scene& scene,lv::Vec3 center,float radius) {
    lv::MeshData sweep;
    constexpr unsigned sides=96;
    constexpr float stops[]{0,.65f,.98f,1.06f,1.35f,1.8f,2.5f,3.2f};
    constexpr float level[]{.03f,.03f,.065f,.25f,.58f,.53f,.24f,0};
    const auto clear=Background;
    for (unsigned j=0;j<std::size(stops);++j) {
        for (unsigned i=0;i<sides;++i) {
            const float a=static_cast<float>(i)*2*Pi/sides;
            const float t=level[j]*(.65f+.35f*std::sin(a));
            sweep.Vertices.push_back({{radius*stops[j]*std::cos(a),0,-radius*stops[j]*std::sin(a)},
                {0,1,0},{clear[0]+.06f*t,clear[1]+.111f*t,clear[2]+.168f*t,1}});
            if (j>0) {
                const auto v=j*sides+i,w=j*sides+(i+1)%sides;
                sweep.Indices.insert(sweep.Indices.end(),{v-sides,v,w});
                if (j>1) { sweep.Indices.insert(sweep.Indices.end(),{v-sides,w,w-sides}); }
            }
        }
    }
    auto model=std::make_shared<lv::ModelAsset>();
    model->Format=lv::AssetFormat::Custom;
    model->Meshes.push_back({"Backdrop",{{std::move(sweep),0,false}}});
    model->Materials.emplace_back().Shading=lv::ShadingModel::Unlit;
    model->Parts.push_back({0});
    const float r=radius*stops[std::size(stops)-1];
    model->ModelBounds={{-r,0,-r},{r,0,r}};
    lv::ValidateModel(*model);
    scene.SetName(scene.AddModel(std::move(model),{center}),"Backdrop");
}

inline void Floor(lv::Scene& scene, float y, float radius) {
    Parts stage;
    stage.Cylinder({0,y-.07f,0},radius,.14f,{.082f,.107f,.145f,1},.22f,.52f,{},.022f);
    stage.Cylinder({0,y-.15f,0},radius*.985f,.032f,{.022f,.031f,.045f,1},.55f,.32f,{},.009f);
    stage.Add(scene,"Studio plinth");
    Backdrop(scene,{0,y-.168f,0},radius);
}
} // namespace studio
