#pragma once
#include "Studio.h"
#include <minvex/Measurement.h>
#include <minvex/TransformGizmo.h>

namespace rack {
inline lv::ObjectId Build(lv::Scene& scene) {
    using studio::Color;
    studio::Lighting(scene);
    scene.MainCamera.Position = {3.5f,2.4f,6.25f};
    scene.MainCamera.Target = {0,-.32f,0};
    scene.MainCamera.VerticalFovRadians = .72f;
    const Color ink{.012f,.024f,.044f,1}, shell{.083f,.132f,.184f,1}, silver{.41f,.51f,.6f,1};
    const Color teal{.04f,.83f,.65f,1}, gold{1,.4f,.062f,1};
    studio::Backdrop(scene,{0,-1.54f,0},12);
    studio::Parts base;
    base.Box({0,-1.42f,0},{5.4f,.22f,2.76f},ink,.085f,.48f);
    base.Box({0,-1.29f,0},{5.34f,.09f,2.7f},shell,.04f,.28f);
    for (int i=-1;i<=1;++i) {
        const float x = i*1.5f;
        base.Box({x,-1.225f,0},{1.4f,.05f,1.86f},ink,.02f,.35f);
        for (float sign : {-1.f,1.f}) {
            base.Box({x+sign*.66f,-1.198f,0},{.014f,.004f,1.72f},silver);
            base.Box({x,-1.198f,sign*.86f},{1.33f,.004f,.014f},silver);
        }
        for (int j=0;j<=i+1;++j)
            base.Box({x+(j-(i+1)*.5f)*.075f,-1.24f,1.115f},{.036f,.012f,.112f},teal);
    }
    for (int i=-24;i<=24;++i)
        base.Box({.1f*i,-1.288f,1.352f},{.008f,i%5 ? .02f : .05f,.005f},silver);
    base.Add(scene,"Alignment deck");

    studio::Parts unit;
    unit.Box({},{1.12f,2.4f,1.35f},shell,.045f,.48f,.3f);
    unit.Box({0,0,.68f},{1.035f,2.28f,.045f},ink,.018f);
    for (float side : {-1.f,1.f}) {
        unit.Box({side*.53f,0,.698f},{.042f,2.22f,.055f},silver,.01f,.62f);
        unit.Box({side*.565f,0,0},{.015f,2.13f,1.15f},ink,.006f,.4f);
        for (int v=0;v<18;++v)
            unit.Box({side*.577f,.32f+v*.036f,0},{.015f,.012f,.84f},shell,.003f,.25f);
        unit.Box({side*.577f,-.78f,0},{.015f,.044f,.84f},teal,.003f);
    }
    for (int i=0;i<10;++i) {
        const float y = .855f-i*.205f;
        unit.Box({0,y,.715f},{.954f,.184f,.063f},shell,.014f,.44f);
        for (int j=0;j<7;++j)
            unit.Box({-.312f+j*.106f,y,.751f},{.088f,.118f,.022f},ink,.008f);
        unit.Box({-.414f,y,.76f},{.018f,.112f,.024f},silver,.004f,.6f);
        unit.Box({.394f,y,.758f},{.055f,.036f,.023f},i==6 ? gold : teal,.005f);
    }
    unit.Box({0,1.043f,.716f},{.94f,.112f,.036f},ink,.009f);
    unit.Box({-.282f,1.04f,.742f},{.286f,.024f,.015f},teal);
    for (int i=0;i<3;++i)
        unit.Box({.269f+i*.06f,1.04f,.742f},{.025f,.025f,.015f},silver);
    for (int i=-5;i<=5;++i)
        unit.Box({i*.072f,1.2f,0},{.034f,.007f,.87f},ink,.003f);
    auto id = unit.Add(scene,"Server rack");
    scene.SetUserKey(id,"rack");
    return id;
}
} // namespace rack
