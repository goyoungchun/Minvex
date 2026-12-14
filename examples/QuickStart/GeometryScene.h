#pragma once
#include "Studio.h"
#include <minvex/Geometry.h>

namespace cooling {
struct Assembly {
    lv::ObjectId loop;
    lv::ObjectId pipe;
    std::vector<lv::ObjectId> fins;

    void Lift(lv::Scene& scene, float fraction) const {
        scene.SetTransform(loop,{{0,.75f*fraction,0}});
    }
};

inline Assembly Build(lv::Scene& scene) {
    using namespace lv;
    studio::Lighting(scene);
    scene.MainCamera.Position = {3.25f,2.85f,7.6f};
    scene.MainCamera.Target = {0,.3f,0};
    scene.MainCamera.VerticalFovRadians = .67f;
    studio::Backdrop(scene,{0,-1.54f,0},12);

    constexpr studio::Color ink{.015f,.028f,.047f,1}, steel{.35f,.44f,.53f,1},
        teal{.008f,.33f,.35f,1}, copper{.93f,.303f,.092f,1}, mint{.12f,.95f,.74f,1};
    auto part = [](MeshData mesh,studio::Color color,float metal=.6f,float rough=.27f) {
        MaterialAsset finish;
        finish.Shading = ShadingModel::Pbr;
        finish.BaseColor = color;
        finish.MetallicFactor = metal;
        finish.RoughnessFactor = rough;
        return MakeGeometryModel(std::move(mesh),finish);
    };

    studio::Parts plinth;
    plinth.Box({0,-1.4f,0},{5.3f,.28f,1.93f},ink,.1f,.55f);
    plinth.Box({0,-1.245f,0},{5.18f,.11f,1.82f},steel,.05f,.7f);
    plinth.Box({0,-1.4f,.967f},{2.24f,.026f,.012f},mint);
    plinth.Box({0,-1.1f,0},{2.5f,.2f,1.12f},ink,.045f,.42f);
    plinth.Add(scene,"Cooling skid");

    // Extrude a chamfered section and turn it edge-on. Every fin shares the same model.
    const ProfilePoint outline[] = {{-.59f,-.85f},{-.46f,-.98f},{.46f,-.98f},{.59f,-.85f},
                                    {.59f,.85f},{.46f,.98f},{-.46f,.98f},{-.59f,.85f}};
    auto fin = part(MakeExtrusion(outline,.066f),steel,.78f,.32f);
    auto fins = AddModelArray(scene,fin,{{-1.1f,-.05f,0},studio::Rotate({0,1,0},studio::Pi/2)},
                              {12,1,1},{.2f,0,0});
    const Vec3 line[] = {{-1.74f,0,0},{1.74f,0,0}};
    auto row = part(MakeTube(line,.084f),copper);
    AddModelArray(scene,row,{{0,-.69f,-.41f}},{1,3,2},{0,.64f,.82f});
    auto rail = part(MakeBox({2.45f,.11f,.14f}),ink);
    AddModelArray(scene,rail,{{0,.92f,-.34f}},{1,1,2},{0,0,.68f});

    // Revolved collars seat on the two end tanks.
    constexpr float offset = 1.78f;
    const ProfilePoint collarProfile[] = {{.49f,0},{.52f,.025f},{.52f,.117f},{.49f,.145f}};
    const auto tank = part(MakeCapsule(.49f,2.37f,48),teal,.35f,.22f);
    const auto collar = part(MakeRevolution(collarProfile,48),steel,.8f);
    const auto band = part(MakeCylinder(.493f,.032f,48),ink);
    const auto foot = part(MakeCylinder(.53f,.34f,48),ink);
    // Cut an actual bore through each hex fitting so it is visible when detached.
    auto fitting = CombineSolids(MakeCylinder(.257f,.18f,6),MakeCylinder(.113f,.24f,32),
                                 SolidOperation::Difference);
    if (!fitting) throw std::runtime_error("Missing cooling loop fitting.");
    const auto port = part(std::move(*fitting),steel);
    const Vec3 sleeveAxis[] = {{0,-.052f,0},{0,.052f,0}};
    const auto seal = part(MakePipe(sleeveAxis,.113f,.081f,32),ink);
    const auto flange = part(MakePipe(sleeveAxis,.213f,.108f,32),copper);
    const auto dial = part(MakeCylinder(.19f,.075f,40),ink);
    const auto face = part(MakeCylinder(.149f,.012f,40),steel);
    const auto mark = part(MakeBox({.023f,.128f,.009f}),mint,.05f);
    auto loop = scene.CreateObject("Upper loop");
    for (float x : {-offset,offset}) {
        scene.AddModel(foot,{{x,-1.02f,0}});
        scene.AddModel(tank,{{x,0,0}});
        for (float y : {-.69f,.54f}) {
            scene.AddModel(collar,{{x,y,0}});
            scene.AddModel(band,{{x,y-.038f,0}});
        }
        scene.AddModel(port,{{x,1.2f,0}});
        scene.AddModel(seal,{{x,1.247f,0}});
        scene.AddModel(flange,{{x,1.351f,0}},loop);
        const auto forward = studio::Rotate({1,0,0},studio::Pi/2);
        scene.AddModel(dial,{{x,.18f,.502f},forward});
        scene.AddModel(face,{{x,.18f,.545f},forward});
        scene.AddModel(mark,{{x+.03f,.23f,.556f},studio::Rotate({0,0,1},-.54f)});
    }
    const Vec3 bends[] = {{-offset,1.299f,0},{-offset,1.53f,0},{-1.73f,1.68f,0},{-1.6f,1.78f,0},
                          {-1.43f,1.8f,0},{-.98f,1.8f,0},{.98f,1.8f,0},{1.43f,1.8f,0},
                          {1.6f,1.78f,0},{1.73f,1.68f,0},{offset,1.53f,0},{offset,1.299f,0}};
    auto pipe = scene.AddModel(part(MakePipe(SampleCatmullRom(bends),.108f,.08f,32),copper),{},loop);
    const auto sleeve = part(MakeCylinder(.155f,.22f),steel,.8f);
    AddModelArray(scene,sleeve,{{-.96f,1.8f,0},studio::Rotate({0,0,1},studio::Pi/2)},
                  {2,1,1},{1.92f,0,0},loop);
    return {loop,pipe,std::move(fins)};
}
} // namespace cooling
