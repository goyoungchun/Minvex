#pragma once

#include "Studio.h"
#include <minvex/Simulation.h>

namespace route::port {
using studio::Color;
using studio::Parts;
using studio::Rotate;
using studio::Pi;

inline constexpr Color Iron{.056f,.086f,.132f,1}, Hull{.025f,.043f,.069f,1},
    Paving{.057f,.083f,.122f,1}, White{.82f,.85f,.79f,1}, Amber{1,.51f,.042f,1},
    Cobalt{.043f,.21f,.48f,1}, Tide{.007f,.419f,.473f,1}, Red{.93f,.117f,.055f,1},
    Steel{.42f,.51f,.56f,1}, Mint{.016f,.92f,.77f,1};

// Every container occupies a declared grid rectangle. The same bounds drive
// the solid obstacles, the loading pads and the visible corrugated sides.
struct Stack {
    lv::NavigationObstacle Cells;
    Color Finish;
    int Levels=1;
};
inline constexpr Stack Freight[]{
    {{1,0,1,2},Red},{{3,1,3,1},Tide,2},{{3,2,3,1},White},{{3,4,3,1},Cobalt},
    {{1,4,1,1},Amber},{{3,6,3,1},Red},{{3,8,3,1},Tide},
    {{1,10,2,1},White},{{6,10,2,1},Cobalt},
    {{9,0,1,4},Cobalt,2},{{9,6,1,3},Amber},
    {{12,0,2,1},White,2},{{12,1,2,1},Red},{{16,0,2,1},Tide},
    {{12,3,3,1},Tide},{{12,5,3,1},Amber},{{12,7,3,1},Cobalt},
    {{12,9,3,1},Red},{{16,6,1,3},White}
};

inline void Container(Parts& p,lv::Vec3 at,float length,float width,float h,Color color,bool across=false) {
    const auto box=[&](lv::Vec3 offset,lv::Vec3 size,Color finish,float bevel=0) {
        if (across) { std::swap(size.X,size.Z); std::swap(offset.X,offset.Z); }
        p.Box({at.X+offset.X,at.Y+offset.Y,at.Z+offset.Z},size,finish,bevel,.24f,.42f);
    };
    const float x=length/2,z=width/2;
    box({0,h/2,0},{length,h,width},color,.039f);
    for (float sign:{-1.f,1.f}) {
        box({0,h,sign*(z-.028f)},{length,.052f,.056f},color);
        box({0,.043f,sign*z},{length,.045f,.031f},color);
        for (float end:{-1.f,1.f}) {
            box({end*(x-.036f),h/2,sign*z},{.072f,h,.064f},color);
            box({end*(x-.04f),h+.023f,sign*(z-.041f)},{.062f,.025f,.057f},Iron);
            box({end*x,h/2,sign*.23f*width},{.045f,h-.09f,.031f},Steel);
        }
    }
    for (float rib=.15f-x;rib<x-.1f;rib+=.19f) {
        box({rib,h,0},{.059f,.023f,width-.15f},color);
        box({rib,h*.51f,z},{.058f,h*.81f,.023f},color);
        box({rib,h*.51f,-z},{.058f,h*.81f,.023f},color);
    }
    box({x-.25f,h*.65f,z+.021f},{.23f,.099f,.015f},color==White ? Iron : White);
}

inline lv::ObjectId Terminal(lv::Scene& scene,Parts& quay) {
    quay.Box({0,-.385f,-1.67f},{19.85f,.42f,15.2f},Hull,.18f,.4f);
    quay.Box({0,-.204f,0},{19.74f,.345f,11.78f},Iron,.091f,.43f);
    // Keep the pickable floor independent of the raised freight and path.
    Parts paving;
    paving.Box({0,-.048f,0},{19,.096f,11},Paving,.035f);
    const auto floor=paving.Add(scene,"Navigation surface");
    scene.SetUserKey(floor,"route.floor");
    for (float x=-9.5f;x<10;x+=1) {
        quay.Box({x,.002f,0},{.017f,.003f,11},Hull,0,.24f,.42f);
        for (float z=-5.5f;z<6;z+=1) {
            quay.Box({x,.008f,z},{.053f,.007f,.053f},Steel,0,.24f,.42f);
        }
    }
    for (float z=-5.5f;z<6;z+=1) { quay.Box({0,.002f,z},{19,.003f,.017f},Hull,0,.24f,.42f); }
    for (float side:{-1.f,1.f}) {
        quay.Box({9.58f*side,.008f,0},{.078f,.031f,11.3f},Amber);
        quay.Box({0,.008f,5.58f*side},{19.2f,.031f,.078f},Amber);
        for (int i=-9;i<=9;++i) {
            quay.Box({float(i),.023f,side*5.748f},{.81f,.117f,.19f},Steel,.029f,.25f);
            quay.Box({float(i),.086f,side*5.748f},{.41f,.015f,.16f},Iron);
        }
    }
    for (int i=-7;i<=7;++i) {
        quay.Box({1.28f*i,-.21f,5.883f},{.347f,.276f,.094f},Hull,.032f);
        quay.Box({1.28f*i,-.19f,5.938f},{.202f,.06f,.017f},Amber);
    }
    for (const auto& stack:Freight) {
        const auto b=stack.Cells;
        const float x=b.X-9.5f+b.Width*.5f,z=b.Z-5.5f+b.Depth*.5f;
        quay.Box({x,.025f,z},{b.Width-.014f,.05f,b.Depth-.014f},Hull,.018f);
        for (int i=0;i<stack.Levels;++i) {
            Container(quay,{x,.056f+.675f*i,z},float(std::max(b.Width,b.Depth))-.135f,.841f,.642f,
                      i==0 ? stack.Finish : stack.Finish==White ? Cobalt : White,b.Depth>b.Width);
        }
    }
    return floor;
}

inline void Harbour(Parts& ship) {
    ship.Box({0,-.16f,-7.507f},{19.62f,.081f,3.393f},{.006f,.121f,.202f,1},.036f,.43f,.16f);
    for (int i=0;i<64;++i) {
        const float x=std::sin(i*12.13f)*9.32f,z=std::cos(i*7.37f)*1.445f;
        ship.Box({x,-.116f,z-7.49f},{.152f+.075f*(i%5),.008f,.032f},i%3 ? Tide : Steel);
    }
    ship.Box({-3.51f,.118f,-7.36f},{10.71f,.49f,1.95f},Hull,.21f,.27f);
    ship.Box({-3.51f,.057f,-7.36f},{10.65f,.094f,1.973f},Red,.042f);
    ship.Box({-3.48f,.345f,-7.36f},{10.55f,.097f,1.884f},Steel,.043f,.26f);
    ship.Box({-7.503f,.769f,-7.36f},{1.6f,.818f,1.57f},White,.086f);
    ship.Box({-7.42f,1.288f,-7.36f},{1.327f,.29f,1.594f},Hull,.068f);
    for (int i=-2;i<=2;++i) {
        ship.Box({-7.42f+.233f*i,1.294f,-6.562f},{.18f,.168f,.026f},Tide);
    }
    ship.Box({-7.421f,1.466f,-7.36f},{1.53f,.096f,1.763f},White,.041f);
    ship.Cylinder({-7.933f,1.702f,-7.35f},.211f,.412f,Red,.3f);
    ship.Cylinder({-7.933f,1.964f,-7.35f},.214f,.124f,Hull,.3f);
    ship.Cylinder({-7.09f,1.794f,-7.45f},.034f,.702f,Steel);
    ship.Box({-7.09f,2.107f,-7.45f},{.574f,.072f,.078f},White,.02f);
    for (float side:{-1.f,1.f}) {
        ship.Box({-7.09f,1.55f,-7.36f+.613f*side},{.266f,.103f,.164f},Tide,.018f);
        for (int i=0;i<10;++i) {
            ship.Box({-8.f+i*1.018f,.171f,-7.36f+.989f*side},{.142f,.287f,.061f},Hull,.023f);
        }
    }
    for (int i=0;i<4;++i) {
        const float x=-5.582f+i*1.953f;
        Container(ship,{x,.394f,-7.799f},1.83f,.741f,.643f,i%2==0 ? Amber : Tide);
        Container(ship,{x,.394f,-6.942f},1.83f,.741f,.643f,i%2==0 ? Cobalt : Red);
    }
    auto& crane=ship;
    for (float x:{4.3f,7.3f}) {
        for (float z:{-7.4f,-5.757f}) {
            crane.Box({x,.146f,z},{.542f,.424f,.477f},Iron,.048f,.34f);
            crane.Box({x,1.78f,z},{.205f,3.037f,.233f},Amber,.026f,.34f);
            crane.Box({x,.581f,z},{.225f,.182f,.254f},Hull);
        }
        crane.Box({x,3.318f,-6.394f},{.321f,.299f,4.462f},Amber,.036f,.34f);
        crane.Box({x,3.489f,-6.394f},{.09f,.065f,4.322f},Iron);
    }
    for (float z:{-7.4f,-5.757f}) {
        crane.Box({5.8f,3.301f,z},{3.52f,.32f,.26f},Amber,.029f,.34f);
        for (int i=0;i<8;++i) {
            crane.Box({4.569f+i*.35f,3.299f,z+.136f},{.151f,.29f,.014f},Hull,0,0,.45f,Rotate({0,0,1},-.48f));
        }
        for (float side:{-1.f,1.f}) {
            crane.Box({5.8f+1.164f*side,2.81f,z},{.127f,1.127f,.131f},Amber,0,.34f,.45f,Rotate({0,0,1},side*.77f));
        }
    }
    crane.Box({5.8f,3.19f,-6.534f},{.975f,.368f,1.36f},Iron,.04f);
    crane.Box({5.8f,3.421f,-6.534f},{.78f,.132f,1.077f},Amber,.035f);
    for (int i=-2;i<=2;++i) {
        crane.Box({5.8f,3.49f,-6.534f+i*.132f},{.541f,.032f,.056f},Iron);
    }
    for (float x:{5.476f,6.124f}) {
        crane.Cylinder({x,2.561f,-6.534f},.026f,1.113f,Hull);
    }
    crane.Box({5.8f,2.038f,-6.534f},{1.61f,.215f,.561f},Amber,.048f);
    Container(crane,{5.8f,1.283f,-6.534f},2.48f,.808f,.661f,Red);
}

inline lv::ObjectId Carrier(lv::Scene& scene) {
    Parts bot;
    bot.Box({0,.186f,0},{.684f,.234f,.745f},Hull,.075f,.33f);
    bot.Box({0,.32f,0},{.737f,.188f,.77f},White,.073f,.28f);
    bot.Box({0,.327f,.388f},{.573f,.067f,.03f},Mint,.013f);
    for (float s:{-1.f,1.f}) {
        for (float z:{-.204f,.204f}) {
            bot.Cylinder({.325f*s,.127f,z},.123f,.108f,Iron,.21f,.42f,Rotate({0,0,1},Pi/2),.023f);
        }
    }
    bot.Box({0,.438f,0},{.645f,.075f,.684f},Tide,.03f);
    bot.Box({0,.587f,-.05f},{.548f,.273f,.478f},Amber,.04f);
    for (float x:{-.136f,.136f}) {
        bot.Box({x,.587f,-.05f},{.053f,.284f,.489f},Hull,.007f);
    }
    bot.Cylinder({0,.499f,.258f},.074f,.077f,Iron,.37f);
    bot.Cylinder({0,.562f,.258f},.055f,.051f,Mint);
    return bot.Add(scene,"Autonomous carrier");
}

inline lv::ObjectId Gate(lv::Scene& scene,float z) {
    Parts barrier;
    for (float side:{-1.f,1.f}) {
        barrier.Box({0,.294f,.769f*side},{.393f,.583f,.26f},Iron,.043f);
        barrier.Box({0,.637f,.769f*side},{.304f,.105f,.192f},Red,.029f);
    }
    barrier.Box({0,.337f,0},{.344f,.433f,1.79f},Red,.047f);
    for (int i=-2;i<=2;++i) {
        barrier.Box({0,.337f,i*.276f},{.354f,.445f,.129f},White,.01f);
    }
    return barrier.Add(scene,"Retractable barrier",lv::NoObject,{{0,0,z}});
}
} // namespace route::port
