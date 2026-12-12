#pragma once

#include "FlexCoupling.h"
#include "Studio.h"
#include <minvex/Scene.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <utility>

namespace skinning {
inline lv::ObjectId AddArm(lv::Scene& scene) {
    constexpr float elbowX = 1;
    auto model = std::make_shared<lv::ModelAsset>();
    model->Format = lv::AssetFormat::Custom;

    // Skeleton entries use the same indices and parents as ModelNode entries.
    // The mesh node is not a bone. It keeps vertices in model space at bind time.
    constexpr lv::JointId meshNode = 0, root = 1, elbow = 2;
    model->Nodes.resize(3);
    model->Nodes[meshNode].Name = "Arm mesh";
    model->Nodes[meshNode].MeshIndex = 0;
    model->Nodes[meshNode].SkinIndex = 0;
    model->Nodes[root].Name = "Upper arm";
    model->Nodes[elbow].Name = "Elbow";
    model->Nodes[elbow].Parent = root;

    lv::Transform elbowLocal;
    elbowLocal.Position = {elbowX, 0, 0};
    const auto elbowBind = elbowLocal.Matrix(); // Root bind transform is identity.
    model->Nodes[elbow].LocalTransform = elbowBind;
    model->Skeleton.Joints = {
        {"Arm mesh"},
        {"Upper arm", lv::NoJoint, {}, lv::Mat4::Identity(), true, true},
        {"Elbow", root, elbowLocal, elbowBind, true, true}
    };
    model->Skeleton.Signature = lv::SkeletonSignature(model->Skeleton);

    // Vertex joints are palette slots 0 and 1. Those map to skeleton nodes 1 and 2.
    // Each inverse bind converts a model-space bind vertex to the bone's local space.
    model->Skins.push_back({"Arm skin", {root, elbow}, {lv::Mat4::Identity(), elbowBind.InverseAffine()}});

    detail::MakeCoupling(*model);
    for (auto& primitive : model->Meshes.front().Primitives) {
        // Keep both plugs rigid. Across the flexible boot the elbow's influence
        // eases from zero to one, reaching exactly half at the bend centre.
        for (auto& vertex : primitive.Geometry.Vertices) {
            const auto x = vertex.Position[0];
            const float t = std::clamp((x-detail::FlexStart)/(detail::FlexEnd-detail::FlexStart),0.f,1.f);
            const float weight = t*t*(3-2*t);
            vertex.Joints = {0, 1, 0, 0};
            vertex.Weights = {1 - weight, weight, 0, 0};
        }
    }
    model->Parts.push_back({0, lv::Mat4::Identity(), meshNode, 0});

    const float halfBend = std::numbers::pi_v<float> / 4; // 90 degrees around +Z.
    lv::AnimationTrack bend;
    bend.Joint = elbow; // Tracks use skeleton node IDs, not palette slots.
    bend.Path = lv::AnimationPath::Rotation;
    bend.Times = {0, 1, 2};
    bend.Values = {{0, 0, 0, 1}, {0, 0, std::sin(halfBend), std::cos(halfBend)}, {0, 0, 0, 1}};
    lv::AnimationClip clip;
    clip.Name = "Bend";
    clip.Duration = 2;
    clip.Tracks.push_back(std::move(bend));
    model->Animations.push_back(std::move(clip));

    lv::ValidateModel(*model); // Validate geometry, hierarchy, palette and clip before publishing.
    const auto arm = scene.AddModel(std::move(model));
    scene.MainCamera.Position = {3.12f, 1.61f, 4.5f};
    scene.MainCamera.Target = {.92f, .24f, 0};
    scene.MainCamera.Projection = lv::CameraProjection::Orthographic;
    scene.MainCamera.OrthographicHeight = 2.f;
    return arm;
}

// Keep the fixture out of the skin. Only the flexible coupling is animated.
inline lv::ObjectId Build(lv::Scene& scene) {
    const auto arm = AddArm(scene);
    scene.SetName(arm,"Flex coupling");
    studio::Lighting(scene);
    constexpr studio::Color graphite{.06f,.085f,.115f,1}, alloy{.43f,.52f,.61f,1},
                            black{.014f,.025f,.037f,1}, amber{1,.26f,.025f,1};
    studio::Parts jig;
    studio::Backdrop(scene,{.94f,-.38f,0},2.1f);
    jig.Box({.94f,-.359f,0},{2.69f,.042f,.84f},black,.014f,.32f);
    jig.Box({.94f,-.303f,0},{2.73f,.08f,.88f},graphite,.019f,.56f);
    for (float z : {-.33f,.33f}) {
        jig.Box({.95f,-.261f,z},{2.58f,.005f,.031f},black,.002f,.62f);
        jig.Box({.95f,-.258f,z},{2.50f,.004f,.009f},alloy,.001f,.7f);
    }
    // A split mounting plate grips the fixed ferrule at X = 0.1.
    jig.Box({.10f,-.156f,0},{.24f,.211f,.447f},graphite,.023f,.38f);
    jig.Cylinder({.10f,0,0},.225f,.24f,graphite,.38f,.35f,
                 studio::Rotate({0,0,1},studio::Pi/2),.009f,.173f);
    for (float side : {-1.f,1.f}) {
        jig.Box({.10f,-.213f,side*.205f},{.345f,.10f,.135f},graphite,.014f,.55f);
        for (float x : {-.015f,.215f}) {
            jig.Cylinder({x,-.16f,side*.237f},.025f,.018f,alloy,.72f,.31f,{},.003f);
            jig.Cylinder({x,-.15f,side*.237f},.012f,.003f,black);
        }
    }
    // A 0.05-unit pitch along the rail makes the tip's travel easy to read.
    for (int i=0; i<=40; ++i) {
        const bool major = i%5 == 0;
        jig.Box({i*.05f,-.301f,.441f},{major ? .006f : .003f,major ? .038f : .018f,.003f},
                i%20==0 ? amber : alloy);
    }
    // The gauge sits behind the socket. Align its centre with the elbow
    // along the initial orthographic view so the tip tracks the scale.
    constexpr float z = -.28f, radius = 1.10f;
    constexpr float cx = 1+z*2.2f/4.5f, cy = z*1.37f/4.5f;
    jig.Box({cx+radius,-.175f,z},{.107f,.19f,.093f},graphite,.01f,.41f);
    jig.Box({cx+radius,-.24f,z},{.23f,.05f,.15f},black,.007f,.35f);
    const auto scale = [&](float degrees, lv::Vec3 size, float front, studio::Color color) {
        const float angle = degrees*studio::Pi/180;
        jig.Box({cx+radius*std::cos(angle),cy+radius*std::sin(angle),z+front},
                size,color,0,.22f,.43f,studio::Rotate({0,0,1},angle));
    };
    for (int i=0; i<90; ++i) {
        scale(i+.5f,{.085f,.021f,.039f},0,graphite);
    }
    for (int i=0; i<=90; i+=3) {
        const bool major = i%15 == 0;
        scale(float(i),{major ? .065f : .034f,major ? .012f : .006f,.003f},.021f,
              i%45==0 ? amber : alloy);
    }
    jig.Add(scene,"Calibrated coupling fixture");
    return arm;
}
} // namespace skinning
