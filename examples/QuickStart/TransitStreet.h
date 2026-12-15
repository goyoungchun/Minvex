#pragma once
#include "Studio.h"
#include "StopVisuals.h"
#include "../SdkConsumer/LabData.h"

namespace lab {
using namespace lv;
using studio::Color;
inline constexpr Color Ink{.025f,.045f,.073f,1},White{.86f,.89f,.82f,1},Teal{.025f,.64f,.54f,1},
    Saffron{1,.42f,.04f,1},Blue{.033f,.27f,.61f,1},Coral{.95f,.095f,.043f,1},
    Lake{.03f,.42f,.86f,1},Plum{.63f,.14f,.63f,1};
inline ModelHandle Solid(MeshData mesh,Color tint,bool unlit=false) {
    MaterialAsset m;
    m.BaseColor=tint;
    m.Unlit=unlit;
    m.Shading=ShadingModel::Pbr;
    m.MetallicFactor=.04f;
    m.RoughnessFactor=.54f;
    return MakeGeometryModel(std::move(mesh),m);
}

namespace street {
constexpr Color Curb{.68f,.66f,.58f,1},Glass{.083f,.19f,.245f,1},Slate{.12f,.16f,.18f,1},
    Lawn{.18f,.39f,.16f,1},Wood{.55f,.28f,.12f,1},Yellow{1,.62f,.055f,1};

// Approach coordinates are metres forward and to the driver's right.
struct Approach {
    float x,z;
    bool vertical;
    float sign;
    Vec3 Point(float f,float y,float r) const {
        return vertical?Vec3{x-sign*r,y,z+sign*f}:Vec3{x+sign*f,y,z+sign*r};
    }
    void Box(studio::Parts& p,float f,float y,float r,float w,float h,float d,Color color) const {
        p.Box(Point(f,y,r),vertical?Vec3{d,h,w}:Vec3{w,h,d},color);
    }
    void Crossing(studio::Parts& p,float width) const {
        const int n=width>3?5:4;
        for (int i=-n;i<=n;++i) Box(p,-4.4f,.014f,.56f*i,1.46f,.015f,.31f,White);
        Box(p,-5.53f,.012f,width*.5f,.19f,.014f,width-.36f,White);
        for (float side:{-1.f,1.f}) Box(p,-4.4f,.12f,(width+.27f)*side,1.45f,.026f,.45f,Yellow);
    }
    void Arrow(studio::Parts& p,float t,float r) const {
        Box(p,t,.016f,r,1.9f,.012f,.16f,White);
        auto& mark=p.Batch(White,0,.45f);
        const auto start=std::uint32_t(mark.Vertices.size());
        for (auto v:{Point(t+1.91f,.022f,r),Point(t+.9f,.022f,r-.45f),Point(t+.9f,.022f,r+.45f)})
            mark.Vertices.push_back({{v.X,v.Y,v.Z},{0,1,0},{1,1,1,1}});
        mark.Indices.insert(mark.Indices.end(),{start,start+1,start+2});
    }
    void Shelter(studio::Parts& p,float stop,Color line) const {
        constexpr Color steel{.174f,.192f,.197f,1},panel{.028f,.057f,.102f,1};
        // Keep the same roof envelope and a continuous clear strip along
        // the front. The post and sensor anchors are shared with look A.
        Box(p,stop,2.505f,5.32f,4.39f,.103f,1.31f,steel);
        Box(p,stop,2.564f,5.32f,4.33f,.046f,1.24f,White);
        for (int i=-2;i<=2;++i) {
            const float f=stop+.851f*i;
            p.Box(Point(f,2.597f,5.32f),vertical?Vec3{1.18f,.028f,.824f}:Vec3{.824f,.028f,1.18f},
                  panel,0,.23f,.19f);
            for (int j=-2;j<=2;++j) Box(p,f+.138f*j,2.613f,5.32f,.007f,.006f,1.18f,Slate);
            for (int j=-3;j<=3;++j) Box(p,f,2.613f,5.32f+.15f*j,.82f,.006f,.006f,Slate);
        }
        for (const float s:{-1.f,1.f}) {
            const float f=stop+s*1.88f;
            Box(p,stop,2.49f,5.32f+.659f*s,4.38f,.098f,.043f,line);
            Box(p,f,.184f,5.62f,.23f,.153f,.236f,Slate);
            Box(p,f,1.342f,5.62f,.094f,2.31f,.12f,steel);
            Box(p,f,2.393f,5.32f,.091f,.139f,1.25f,steel);
            for (int j=0;j<4;++j) Box(p,f,2.337f+j*.034f,5.59f-j*.066f,.054f,.082f,.11f,steel);
            Box(p,stop+s*1.193f,.336f,5.248f,.092f,.451f,.345f,steel);
            Box(p,stop+s*1.193f,.796f,5.56f,.088f,.67f,.078f,steel);
        }
        Box(p,stop,2.441f,4.977f,3.44f,.033f,.086f,White);
        for (int i=0;i<5;++i) {
            const Color slat={.364f+.042f*(i%3),.14f+.037f*(i%3),.047f,1};
            Box(p,stop,.587f,5.082f+.093f*i,3.112f,.072f,.08f,slat);
            if (i<4) Box(p,stop,.824f+.098f*i,5.504f,3.112f,.082f,.051f,slat);
        }
        // Glazed information wall, etched safety band and route diagram.
        for (float i:{-1.f,0.f,1.f}) {
            const auto center=stop+i*1.225f;
            p.Box(Point(center,1.32f,5.631f),vertical?Vec3{.018f,1.967f,1.187f}:Vec3{1.187f,1.967f,.018f},
                  Glass,0,.23f,.19f);
            Box(p,center,1.285f,5.613f,1.188f,.031f,.023f,White);
            Box(p,center,.362f,5.617f,1.188f,.04f,.053f,steel);
        }
        for (float s:{-1.f,1.f}) Box(p,stop+s*.61f,1.32f,5.624f,.039f,2.24f,.053f,steel);
        const auto map=stop+1.216f;
        Box(p,map,1.762f,5.568f,.993f,1.012f,.083f,Ink);
        Box(p,map,1.762f,5.518f,.93f,.973f,.03f,White);
        Box(p,map,2.131f,5.491f,.795f,.125f,.033f,line);
        Box(p,map-.31f,1.686f,5.486f,.041f,.599f,.039f,line);
        for (int i=0;i<5;++i) {
            Box(p,map-.31f,1.405f+i*.142f,5.47f,.077f,.077f,.033f,Ink);
            Box(p,map+.049f,1.405f+i*.142f,5.49f,.422f+.071f*(i%3),.041f,.033f,Slate);
        }
    }
    void Station(studio::Parts& site,float stop,StopLook look) const {
        const bool blue=vertical==(stop<0);
        const auto line=blue?Lake:Saffron;
        const auto signOfStop=stop>0?1.f:-1.f;
        const float bay=stop+1.85f*signOfStop;
        if (look==StopLook::A) Box(site,bay,.007f,1.37f,9.32f,.01f,2.28f,{.46f,.064f,.036f,1});
        for (float s:{-1.f,1.f}) {
            Box(site,bay,.017f,1.37f+1.12f*s,9.32f,.009f,.071f,White);
            Box(site,bay+4.62f*s,.017f,1.37f,.075f,.009f,2.24f,White);
        }
        // Stretched pavement lettering, read in the direction of travel.
        constexpr const char* word[]={"##..#.#.###","#.#.#.#.#..","##..#.#.###","#.#.#.#...#","##..###.###"};
        for (int i=0;i<5;++i) for (int j=0;j<11;++j)
            if (word[i][j]=='#') Box(site,stop+4*signOfStop+(2-i)*.31f,.021f,1.37f+(j-5)*.16f,
                                     .31f,.013f,.16f,White);
        Box(site,stop,.127f,2.86f,5.16f,.034f,.44f,line);
        for (int i=-5;i<=5;++i) Box(site,stop+.44f*i,.15f,2.86f,.16f,.015f,.24f,White);
        if (look>=StopLook::C) Shelter(site,stop,line);
        else {
            // Keep a clear boarding path between the curb and the bench.
            for (float s:{-1.f,1.f}) {
                Box(site,stop+1.88f*s,1.32f,5.59f,.12f,2.48f,.12f,Ink);
                Box(site,stop+1.19f*s,.33f,5.27f,.12f,.46f,.37f,Slate);
            }
            Box(site,stop,1.51f,5.63f,3.74f,1.44f,.08f,Glass);
            Box(site,stop,.6f,5.29f,2.96f,.13f,.52f,Wood);
            Box(site,stop,.98f,5.51f,2.96f,.34f,.11f,Wood);
            Box(site,stop,2.56f,5.32f,4.35f,.15f,1.27f,line);
            Box(site,stop,2.45f,5.32f,4.4f,.07f,1.31f,White);
            Box(site,stop+.97f,1.75f,5.54f,.9f,.9f,.055f,White);
            for (int i=0;i<3;++i) Box(site,stop+.97f,1.52f+i*.23f,5.5f,.66f,.08f,.033f,i?Slate:line);
        }
        const auto marker=stop+2.57f;
        Box(site,marker,1.29f,3.02f,.075f,2.39f,.075f,Ink);
        Box(site,marker,2.39f,3.02f,.6f,.62f,.12f,line);
        for (float s:{-1.f,1.f}) {
            for (float y:{-.09f,.09f}) Box(site,marker+(blue?y*s:0),2.39f+y,3.02f+.065f*s,
                                            .059f,.171f,.021f,White);
            if (blue) for (float y:{-.175f,0.f,.175f}) Box(site,marker,2.39f+y,3.02f+.065f*s,.23f,.044f,.021f,White);
        }
    }
};

// Recessed curtain wall and separate shop bays. Keep the upper sills at the
// original floor levels while giving each pane its own blind or transom.
inline void Storey(studio::Parts& p,const Approach& face,float w,float d,float y,int level,int style) {
    const int count=int(w/1.92f);
    const float bay=w/count;
    constexpr Color trim{.227f,.235f,.215f,1},shade{.58f,.497f,.367f,1};
    constexpr Color glazing[]={{.076f,.127f,.144f,1},{.122f,.179f,.203f,1},
                               {.064f,.104f,.129f,1},{.161f,.214f,.236f,1}};
    for (int i=0;i<count;++i) {
        const auto f=bay*(i+.5f)-w*.5f;
        const auto tint=(i*3+level*7+style)%4;
        const float width=bay-.087f,h=level?1.61f:2.46f;
        p.Box(face.Point(f,y,d),face.vertical?Vec3{.083f,h,width}:Vec3{width,h,.083f},
              glazing[tint],0,.23f,.19f);
        face.Box(p,f,y+.421f,d+.062f,width,.063f,.073f,trim);
        face.Box(p,f,y-h*.5f,d+.105f,width,.12f,.239f,Curb);
        if (level) {
            face.Box(p,f,y,d+.073f,.061f,h,.06f,trim);
            if (tint==1 || tint==2) {
                for (int k=0;k<(tint==1?3:6);++k)
                    face.Box(p,f,y+.73f-k*.09f,d+.056f,width-.061f,.074f,.021f,shade);
            }
        } else {
            face.Box(p,f,y-.966f,d+.076f,width,.398f,.091f,Slate);
            for (float side:{-1.f,1.f}) {
                face.Box(p,f+.069f*side,y-.327f,d+.112f,.034f,.51f,.052f,trim);
                face.Box(p,f+.5f*bay*side,y-.08f,d+.173f,.129f,2.696f,.27f,Curb);
            }
            face.Box(p,f,y+.684f,d+.127f,width-.036f,.234f,.173f,Ink);
            face.Box(p,f,y+.684f,d+.222f,width*.59f,.052f,.025f,shade);
        }
    }
    if (level) return;
    const auto canvas=style%2?Color{.042f,.24f,.193f,1}:Color{.378f,.059f,.031f,1};
    face.Box(p,0,y+.983f,d+.486f,w-.39f,.097f,1.15f,canvas);
    face.Box(p,0,y+.852f,d+1.033f,w-.39f,.23f,.068f,canvas);
    for (int i=0;i<count*3;++i) {
        const float f=(w-.39f)*((i+.5f)/(count*3)-.5f);
        face.Box(p,f,y+.852f,d+1.069f,.122f,.228f,.016f,Curb);
        face.Box(p,f,y+1.034f,d+.49f,.122f,.014f,1.16f,Curb);
    }
}

// A single window strip per floor with inset spandrels, storefront awnings,
// and set-back rooftop plant. Vary both height and finish across the blocks.
inline void Building(studio::Parts& p,float x,float z,float width,float depth,int style,bool detailed=false) {
    constexpr Color walls[]={{.73f,.54f,.36f,1},{.37f,.145f,.092f,1},{.8f,.78f,.68f,1},
                              {.42f,.54f,.52f,1},{.61f,.36f,.23f,1}};
    const auto wall=walls[style%5];
    const int floors=style==7?1:2+style%4;
    const float h=2.86f*floors;
    p.Box({x,.1f+.5f*h,z},{width,h,depth},wall);
    p.Box({x,h+.13f,z},{width+.36f,.26f,depth+.36f},Curb);
    p.Box({x,h+.27f,z},{width-.36f,.09f,depth-.36f},Slate);
    p.Box({x+width*.16f,h+.83f,z-depth*.18f},{width*.44f,1.14f,depth*.32f},wall);
    for (int i=0;i<3;++i) p.Box({x-width*.27f,h+.57f,z-depth*.18f+i*1.21f},{1.27f,.54f,.9f},Curb);
    for (bool vertical:{false,true}) for (float s:{-1.f,1.f}) {
        const Approach face{x,z,vertical,s};
        const float w=vertical?depth:width,d=(vertical?width:depth)*.5f;
        for (int level=0;level<floors;++level) {
            const float y=1.56f+2.86f*level;
            const auto glass=style%3?Glass:Color{.077f,.13f,.163f,1};
            if (detailed) Storey(p,face,w,d,y,level,style);
            else face.Box(p,0,y,d,w-.74f,level?1.61f:2.32f,.07f,level?glass:Ink);
            face.Box(p,0,y+.97f,d,w+.11f,.14f,.36f,Curb);
            if (!level && !detailed) {
                face.Box(p,0,y+.89f,d+.46f,w-.55f,.22f,1.11f,style%2?Teal:Coral);
                if (style==7) for (int i=-4;i<=4;++i)
                    face.Box(p,i*.74f,y+.9f,d+.49f,.35f,.227f,1.12f,Curb);
            }
            if (level && style%3==1) {
                face.Box(p,0,y-.91f,d+.3f,w-.83f,.14f,.77f,Curb);
                face.Box(p,0,y-.41f,d+.64f,w-.83f,.084f,.076f,Slate);
                for (int i=-2;i<=2;++i) face.Box(p,i*.19f*w,y-.64f,d+.64f,.056f,.5f,.054f,Slate);
            }
        }
        const int sections=int(w/1.92f);
        for (int i=1;i<sections;++i)
            face.Box(p,w*(float(i)/sections-.5f),.1f+h*.5f,d+.043f,
                     style%2?.25f:.11f,h,.14f,style%2?wall:Curb);
    }
}

// A brick clock tower, a stepped glass office and a low civic hall break up
// the roofline. Keep the innermost corners clear for the curb camera.
inline void ClockTower(studio::Parts& p,float x,float z) {
    const Color brick{.46f,.16f,.084f,1};
    p.Box({x,9.4f,z},{4.82f,18.65f,4.82f},brick);
    for (float h:{13.67f,18.87f}) p.Box({x,h,z},{5.43f,.36f,5.43f},Curb);
    for (bool vertical:{true,false}) for (float s:{-1.f,1.f}) {
        Approach face{x,z,vertical,s};
        const auto spin=studio::Rotate(vertical?Vec3{0,0,1}:Vec3{1,0,0},studio::Pi*.5f);
        p.Cylinder(face.Point(0,16.27f,2.43f),1.724f,.19f,Ink,0,.45f,spin);
        p.Cylinder(face.Point(0,16.27f,2.54f),1.533f,.064f,White,0,.45f,spin);
        face.Box(p,.46f,16.27f,2.61f,1.02f,.153f,.05f,Ink);
        face.Box(p,0,16.85f,2.61f,.124f,1.31f,.045f,Ink);
        for (int i=0;i<12;++i) {
            const auto a=i*studio::Pi/6;
            face.Box(p,1.32f*std::cos(a),16.27f+1.32f*std::sin(a),2.598f,.147f,.147f,.034f,Slate);
        }
    }
    for (int i=0;i<4;++i) p.Box({x,19.39f+i*.83f,z},{4.7f-i*.82f,.86f,4.7f-i*.82f},Glass);
    p.Box({x,23.18f,z},{.15f,2.36f,.15f},Yellow);
}

inline void Office(studio::Parts& p,float x,float z,float w,float d,bool tall,bool detailed=false) {
    const int floors=tall?7:4;
    for (int i=0;i<floors;++i) {
        const float h=1.48f+2.73f*i;
        const float inset=i>=floors-2?2.6f:0.f;
        const Vec3 dim{w-inset,2.71f,d-inset};
        if (detailed) {
            p.Box({x,h,z},dim,i?Glass:Ink,.68f,.23f,.19f);
            for (float s:{-1.f,1.f}) {
                p.Box({x,h+.684f,z+s*.5f*dim.Z},{dim.X-.92f,.077f,.083f},Slate);
                p.Box({x+s*.5f*dim.X,h+.684f,z},{.083f,.077f,dim.Z-.92f},Slate);
            }
        } else p.Box({x,h,z},dim,i?Glass:Ink,.68f);
        p.Box({x,h+1.33f,z},{dim.X+.47f,.32f,dim.Z+.47f},Curb,.14f);
        for (float s:{-1.f,1.f}) for (int j=-2;j<=2;++j) {
            p.Box({x+j*.153f*dim.X,h,z+s*.5f*dim.Z},{.084f,2.54f,.094f},Slate);
            p.Box({x+s*.5f*dim.X,h,z+j*.153f*dim.Z},{.094f,2.54f,.084f},Slate);
        }
    }
    for (int i=-1;i<=1;++i) p.Box({x+1.71f*i,floors*2.73f+.69f,z},{1.27f,1.06f,3.18f},Slate);
}

inline void Hall(studio::Parts& p,float x,float z,float w,float d) {
    p.Box({x,2.14f,z},{w-2.93f,4.03f,d-2.93f},Slate);
    p.Box({x,4.43f,z},{w,.61f,d},Curb);
    for (int i=0;i<3;++i) p.Box({x,4.96f+i*.48f,z},{w-1.61f*i,.51f,d-1.61f*i},Glass);
    for (float s:{-1.f,1.f}) for (int i=-3;i<=3;++i) {
        p.Box({x+i*.147f*w,2.19f,z+s*.45f*d},{.51f,4.22f,.51f},White);
        p.Box({x+s*.45f*w,2.19f,z+i*.119f*d},{.51f,4.22f,.51f},White);
    }
}

// Tapered branches and small intersecting sprays. Split the silhouette with
// real geometry so leaves cast shadows even without alpha-mask support.
inline void StreetTree(studio::Parts& p,float x,float z,int seed) {
    const float size=1.04f+.09f*(seed%4);
    const bool nearCentre=std::abs(x)<30 && std::abs(z)<30;
    const auto leaves=nearCentre?40:15;
    p.Box({x,.147f,z},{1.47f,.069f,1.47f},{.106f,.067f,.034f,1});
    for (float s:{-1.f,1.f}) {
        p.Box({x+.71f*s,.186f,z},{.069f,.036f,1.49f},Slate);
        p.Box({x,.186f,z+.71f*s},{1.49f,.036f,.069f},Slate);
    }
    auto& mesh=p.Batch({1,1,1,1},0,.45f);
    const auto branch=[&](Vec3 from,Vec3 to,float radius) {
        const auto base=std::uint32_t(mesh.Vertices.size());
        for (unsigned k=0;k<7;++k) {
            const float angle=k*(2*studio::Pi/7),dx=std::cos(angle),dz=-std::sin(angle);
            const auto color=Color{.141f+.013f*k,.082f+.009f*k,.046f,1};
            mesh.Vertices.push_back({{from.X+radius*dx,from.Y,from.Z+radius*dz},{dx,0,dz},color});
            mesh.Vertices.push_back({{to.X+.41f*radius*dx,to.Y,to.Z+.41f*radius*dz},{dx,0,dz},color});
            const auto i=base+2*k,j=base+2*((k+1)%7);
            mesh.Indices.insert(mesh.Indices.end(),{i,j,i+1,i+1,j,j+1});
        }
    };
    std::uint32_t state=std::uint32_t(seed+1)*9043u;
    const auto noise=[&]() {
        state=1664525u*state+1013904223u;
        return float(state>>8)/16777216.f;
    };
    const Vec3 trunk{x+.106f,1.574f,z+.068f};
    branch({x,.152f,z},trunk,.152f);
    branch(trunk,{x,3.79f,z},.096f);
    for (int i=0;i<10;++i) {
        const float angle=i*2.39996f+seed, r=size*(.57f+.31f*noise())*(1-.064f*i);
        const float y=2.39f+(i*.171f+.333f*noise())*size;
        const Vec3 tip{x+r*std::cos(angle),y,z+r*std::sin(angle)};
        branch({trunk.X,1.378f+i*.163f,trunk.Z},tip,.055f);
        for (int j=0;j<leaves;++j) {
            const float turn=6.283f*noise(),c=std::cos(turn),s=std::sin(turn);
            const float lean=.16f+.82f*noise(),up=std::sqrt(1-lean*lean);
            const float radius=size*(nearCentre?.172f:.218f)*(.71f+.77f*noise());
            const float a=tip.X+(noise()-.5f)*.964f,b=tip.Y+(noise()-.5f)*.932f;
            const float d=tip.Z+(noise()-.5f)*.964f;
            const float shade=(.38f+.79f*noise())*(.44f+.079f*i);
            const Color leaf{(.073f+.033f*(seed%4))*shade,.343f*shade,.037f*shade,1};
            const auto base=std::uint32_t(mesh.Vertices.size());
            for (float k:{-1.f,1.f}) {
                mesh.Vertices.push_back({{a+k*c*radius*up,b+k*lean*radius,d+k*s*radius*up},
                                         {-c*lean,up,-s*lean},leaf});
                mesh.Vertices.push_back({{a-k*s*radius*.68f,b,d+k*c*radius*.68f},
                                         {-c*lean,up,-s*lean},leaf});
            }
            mesh.Indices.insert(mesh.Indices.end(),{base,base+2,base+1,base,base+3,base+2,
                                                    base,base+1,base+2,base,base+2,base+3});
        }
    }
}

inline void Tree(studio::Parts& p,float x,float z,int seed,bool detailed) {
    if (detailed) return StreetTree(p,x,z,seed);
    p.Box({x,.15f,z},{1.51f,.1f,1.51f},Lawn);
    p.Box({x,1.09f,z},{.25f,1.95f,.25f},Wood);
    static const auto crown=MakeSphere(1,9,3);
    constexpr Color foliage[]={{.04f,.25f,.115f,1},{.19f,.45f,.12f,1},{.06f,.36f,.205f,1}};
    auto& mesh=p.Batch(foliage[seed%3],0,.45f);
    const auto base=std::uint32_t(mesh.Vertices.size());
    const float scale=1.09f+.12f*(seed%4);
    for (auto v:crown.Vertices) {
        const auto a=v.Position;
        v.Position={x+scale*a[0],2.93f+scale*1.22f*a[1],z+scale*a[2]};
        for (int i=0;i<3;++i) v.Color[i]=.85f+.34f*a[1];
        mesh.Vertices.push_back(v);
    }
    for (auto i:crown.Indices) mesh.Indices.push_back(base+i);
}

inline void Block(studio::Parts& p,int ix,int iz,StopLook look) {
    constexpr auto span=Boulevards::Block;
    const auto lo=[](int i){return i?float(i-2)*Boulevards::Block+(i==2?2.6f:3.25f):-Boulevards::Edge;};
    const auto x=(lo(ix)-lo(3-ix))*.5f,z=(lo(iz)-lo(3-iz))*.5f;
    const auto w=-lo(3-ix)-lo(ix),d=-lo(3-iz)-lo(iz);
    const int style=4*ix+iz;
    const bool detailed=look>=StopLook::C;
    const bool center=w>span*.66f && d>span*.66f;
    p.Box({x,.05f,z},{w,.12f,d},Curb);
    if (look==StopLook::A) p.Box({x,.092f,z},{w-.53f,.04f,d-.53f},{.46f,.46f,.421f,1});
    if (center) for (int i=-5;i<=5;++i) {
        const Color joint{.3f,.303f,.279f,1};
        p.Box({x+2.25f*i,.111f,z},{.028f,.007f,d-.52f},joint);
        p.Box({x,.111f,z+2.25f*i},{w-.52f,.007f,.028f},joint);
    }
    if (ix==2 && iz==2) {
        // Low park in the foreground keeps the transfers visible from above.
        for (float sx:{-1.f,1.f}) for (float sz:{-1.f,1.f}) {
            p.Box({x+sx*6,.17f,z+sz*6},{7.72f,.09f,7.72f},Lawn);
            p.Box({x+sx*5,.49f,z+sz*1.53f},{2.86f,.19f,.49f},Wood);
            for (float leg:{-1.f,1.f}) p.Box({x+sx*5+leg,.26f,z+sz*1.53f},{.1f,.33f,.42f},Ink);
            for (int i=0;i<3;++i) {
                if (sx<0 && sz<0 && i!=0) continue;
                Tree(p,x+sx*(8.5f-2.39f*i),z+sz*(i?8.5f:5.4f),style+i,detailed);
            }
        }
        p.Cylinder({x,.43f,z},3.45f,.51f,Curb,0,.45f,{},0,3.1f);
        p.Cylinder({x,.37f,z},3.12f,.36f,{.072f,.47f,.61f,1});
        p.Cylinder({x,.85f,z},.8f,.77f,Curb);
        p.Cylinder({x,1.28f,z},1.5f,.15f,Glass);
    } else {
        if (center) {
            const float sx=x<0?-1.f:1.f,sz=z<0?-1.f:1.f;
            if (ix==2) Office(p,x+sx*5.11f,z,8.78f,16.8f,false,detailed);
            else Building(p,x+sx*5.11f,z,8.78f,16.8f,style,detailed);
            if (ix==1 && iz==1) {
                Building(p,x-sx*4.36f,z+sz*4.65f,7.68f,8.94f,8,detailed);
                ClockTower(p,x-sx*4.36f,z+sz*4.65f);
            } else Building(p,x-sx*4.36f,z+sz*4.65f,7.68f,8.94f,style+3,detailed);
            Building(p,x-sx*4.36f,z-sz*4.17f,7.68f,7.64f,style+1,detailed);
        } else if (style==1 || style==8 || style==14) Office(p,x,z,w-6.3f,d-6.5f,true);
        else if (style==7 || style==0 || style==13) Hall(p,x,z,w-6.3f,d-6.5f);
        else Building(p,x,z,w-6.3f,d-6.5f,style+3);
        for (int i=0;i<4;++i) {
            Tree(p,x+w*(i-1.5f)*.22f,z+(z>0?1:-1)*(d*.5f-1.67f),style+i,detailed);
            Tree(p,x+(x>0?1:-1)*(w*.5f-1.65f),z+d*(i-1.5f)*.22f,style+i+2,detailed);
        }
    }
}

inline ObjectId Streets(Scene& scene,StopLook look=StopLook::A) {
    constexpr float edge=Boulevards::Edge,b=Boulevards::Block;
    studio::Parts ground;
    ground.Box({0,-.46f,0},{2*edge,.69f,2*edge},Ink);
    if (look==StopLook::A) ground.Box({0,-.07f,0},{2*edge,.13f,2*edge},{.079f,.091f,.106f,1});
    for (int i=-1;i<=1;++i) for (bool vertical:{false,true}) for (float s:{-1.f,1.f}) {
        const Approach a{vertical?i*b:0,vertical?0:i*b,vertical,s};
        const float curb=i?3.25f:2.6f;
        for (float t:{0.f,b}) {
            const float length=(t?edge-t:b-5.8f)-5.8f;
            const float f=t+5.8f+.5f*length;
            a.Box(ground,f,.01f,.095f,length,.01f,.079f,Yellow);
            if (i || t) a.Box(ground,f,.009f,curb-.22f,length,.012f,.074f,White);
            a.Arrow(ground,t+(t?12.5f:20.2f),curb*.5f);
            const float lamp=t+(t?12.5f:18.61f);
            a.Box(ground,lamp,2.38f,curb+.42f,.12f,4.53f,.12f,Slate);
            a.Box(ground,lamp,.49f,curb+.42f,.207f,.84f,.207f,Ink);
            a.Box(ground,lamp,4.63f,curb-.11f,.16f,.13f,1.174f,Slate);
            a.Box(ground,lamp,4.553f,curb-.91f,.41f,.167f,.77f,Ink);
            a.Box(ground,lamp,4.46f,curb-.91f,.35f,.061f,.62f,White);
        }
    }
    // Pair light blocks for culling. In the detailed scene group the four
    // glass-fronted blocks together and keep each outer side in one batch.
    const auto blocks=[&](int x,int z,int w,int d) {
        studio::Parts block;
        for (int ix=x;ix<x+w;++ix) for (int iz=z;iz<z+d;++iz) Block(block,ix,iz,look);
        block.BatchColors();
        block.Add(scene,"City block");
    };
    if (look>=StopLook::C) {
        blocks(1,1,2,2);
        for (int i:{0,3}) {
            blocks(i,0,1,4);
            blocks(1,i,2,1);
        }
    } else for (int ix=0;ix<4;++ix) for (int iz:{0,2}) blocks(ix,iz,1,2);
    ground.BatchColors();
    return ground.Add(scene,"Street network");
}

// Continue the two sight lines beyond the simulated district. This backdrop
// only appears at the curb, preserving the overhead map and its boundaries.
inline ObjectId Skyline(Scene& scene) {
    studio::Parts towers;
    constexpr Color stone{.56f,.58f,.567f,1},blue{.314f,.391f,.44f,1},glass{.245f,.339f,.385f,1};
    for (bool vertical:{false,true}) {
        const Approach a{0,0,vertical,vertical?-1.f:1.f};
        a.Box(towers,74,-.175f,0,40,.29f,108,Slate);
        for (int i=0;i<9;++i) {
            const float depth=66.f+(i*17)%21, r=(i-4)*11.5f;
            const int floors=2+(i*11+(vertical?7:2))%6;
            const float height=2.97f*floors;
            const auto cladding=i%3?stone:blue;
            a.Box(towers,depth,height*.5f,r,10.8f,height,11.56f,cladding);
            a.Box(towers,depth,height+.71f,r,6.2f,1.42f,5.41f,blue);
            for (int level=0;level<floors;++level)
                a.Box(towers,depth-5.42f,level*2.97f+1.59f,r,.09f,1.94f,10.62f,glass);
            for (int j=-2;j<=2;++j)
                a.Box(towers,depth-5.47f,height*.5f,r+1.82f*j,.12f,height,.237f,cladding);
        }
    }
    towers.BatchColors();
    return towers.Add(scene,"Curb skyline");
}

// The hand and the walking figure stay recognizable without red/green vision.
inline ModelHandle WalkIcon(bool go) {
    studio::Parts glyph;
    auto bar=[&](float x,float y,float w,float h,float tilt=0) {
        glyph.Box({x,y,0},{w,h,.024f},White,0,0,.45f,studio::Rotate({0,0,1},tilt));
    };
    if (go) {
        bar(.029f,.22f,.102f,.1f);
        bar(0,.056f,.088f,.2f,-.13f);
        bar(-.1f,.074f,.055f,.19f,-.99f);
        bar(.107f,.047f,.055f,.195f,.82f);
        bar(-.075f,-.136f,.069f,.27f,-.55f);
        bar(.072f,-.136f,.069f,.27f,.47f);
    } else {
        bar(0,-.065f,.28f,.245f);
        bar(0,-.213f,.174f,.084f);
        bar(.17f,-.05f,.075f,.209f,-.49f);
        for (int i=0;i<4;++i) bar(i*.074f-.111f,.122f,.054f,.19f+(2-std::abs(i-2))*.059f);
    }
    return Solid(std::move(glyph.Batch(White,0,.45f)),go?White:Coral,true);
}

enum class Aspect { Stop, Amber, Go };
inline Aspect Phase(LaneSignal light,std::uint64_t tick) {
    if (light.Allows(tick)) return Aspect::Go;
    const auto phase=tick%light.Period;
    const auto last=light.Start+light.Green;
    return phase>=last && phase<last+10?Aspect::Amber:Aspect::Stop;
}

struct Signals {
    // All lamps on a circuit change together. Keep the lenses and the two
    // pedestrian pictograms resident through every aspect change.
    struct Circuit {
        ObjectId lamps=NoObject;
        std::optional<Aspect> current;
    };
    struct PedestrianSignal {
        std::array<ObjectId,2> icons{};
        Vec3 face{},inside{};
        std::optional<bool> current;
    };
    std::array<Circuit,6> circuits{};
    std::array<PedestrianSignal,4> walkers{};
    static constexpr Color tints[]={{1,.012f,.006f,1},{1,.5f,.008f,1},{.015f,1,.26f,1}};
    unsigned headCount=0;
    ObjectId platforms=NoObject;
    void Build(Scene& scene,StopLook look=StopLook::A) {
        studio::Parts site,stops;
        const std::array icons{WalkIcon(false),WalkIcon(true)};
        const auto lens=MakeSphere(1,16,4);
        std::array<MeshData,6> batches;
        for (int ix=-1;ix<=1;++ix) for (int iz=-1;iz<=1;++iz)
            for (bool vertical:{false,true}) for (float s:{-1.f,1.f}) {
                const Approach a{ix*Boulevards::Block,iz*Boulevards::Block,vertical,s};
                const bool center=!ix && !iz;
                const float width=(vertical?ix:iz)?3.25f:2.6f;
                const float f=((vertical?iz:ix)?3.25f:2.6f)+.44f;
                const float lane=width*.5f,pole=width+.44f;
                a.Crossing(site,width);
                a.Box(site,f,2.45f,pole,.148f,4.9f,.148f,Slate);
                a.Box(site,f,.51f,pole,.23f,.79f,.23f,Ink);
                a.Box(site,f,4.85f,(pole+lane)*.5f,.13f,.13f,pole-lane+.19f,Slate);
                a.Box(site,f,4.05f,lane,.32f,1.84f,.78f,Yellow);
                a.Box(site,f-.09f,4.05f,lane,.31f,1.73f,.69f,Ink);
                a.Box(site,f+.17f,4.05f,lane,.073f,1.7f,.65f,Slate);
                a.Box(site,f+.21f,4.05f,lane,.075f,1.83f,.13f,Ink);
                const auto rotation=studio::Rotate(vertical?Vec3{1,0,0}:Vec3{0,0,1},studio::Pi*.5f);
                for (float h:{3.5f,4.05f,4.6f}) {
                    site.Cylinder(a.Point(f-.25f,h,lane),.236f,.039f,{.005f,.009f,.013f,1},0,.45f,rotation);
                    a.Box(site,f-.32f,h+.238f,lane,.192f,.034f,.52f,Ink);
                }
                auto& group=batches[(center?0:ix && iz?4:2)+int(vertical)];
                const auto offset=static_cast<std::uint32_t>(group.Vertices.size());
                const auto p=a.Point(f-.286f,4.05f,lane);
                for (auto v:lens.Vertices) {
                    v.Position={p.X+v.Position[0]*(vertical?.214f:.047f),p.Y+v.Position[1]*.214f,
                                p.Z+v.Position[2]*(vertical?.047f:.214f)};
                    group.Vertices.push_back(v);
                }
                for (auto index:lens.Indices) group.Indices.push_back(offset+index);
                ++headCount;
                if (!center) continue;
                if (s>0) for (float stop:{-9.f,9.f}) a.Station(stops,stop,look);
                // Pedestrians walk through the east and south crosswalks.
                const float r=vertical?-5.57f*s:5.57f*s;
                a.Box(site,3.12f,1.18f,r,.11f,2.14f,.11f,Ink);
                a.Box(site,3.12f,2.03f,r,.24f,.81f,.74f,Ink);
                a.Box(site,3.12f,2.45f,r,.38f,.048f,.76f,Yellow);
                const float yaw=vertical?(s>0?studio::Pi:0):-s*studio::Pi*.5f;
                auto& sign=walkers[(vertical?0:2)+(s>0?0:1)];
                sign.face=a.Point(2.98f,2.03f,r);
                sign.inside=a.Point(3.12f,2.03f,r);
                for (int j=0;j<2;++j)
                    sign.icons[j]=scene.AddModel(icons[j],{sign.inside,studio::Rotate({0,1,0},yaw)});
            }
        for (unsigned i=0;i<circuits.size();++i)
            circuits[i].lamps=scene.AddModel(Solid(std::move(batches[i]),tints[0],true));
        site.BatchColors();
        site.Add(scene,"Crosswalks and signal heads");
        stops.BatchColors();
        platforms=stops.Add(scene,"Four bus stops");
    }
    std::array<Aspect,2> main{};
    void Update(Scene& scene,const Transit& trip) {
        for (unsigned i=0;i<circuits.size();++i) {
            auto& group=circuits[i];
            const bool vertical=i%2!=0;
            const auto phase=i<2?(trip.Departed?Phase(vertical?Transit::South:Transit::East,
                trip.Roads.Tick()):Aspect::Stop):Phase(Boulevards::Signal(vertical,i>=4),trip.Outer.Roads.Tick());
            if (i<2) main[i]=phase;
            if (group.current==phase) continue;
            auto finish=scene.GetMaterial(group.lamps,0);
            finish.BaseColor=tints[unsigned(phase)];
            scene.SetMaterial(group.lamps,0,finish);
            scene.SetTransform(group.lamps,{{0,(1-int(phase))*.55f,0}});
            group.current=phase;
        }
        for (int i=0;i<4;++i) {
            auto& sign=walkers[i];
            const bool walk=trip.WalkLight(i/2+2);
            if (sign.current==walk) continue;
            for (int j=0;j<2;++j) {
                auto pose=scene.GetObject(sign.icons[j]).LocalTransform;
                pose.Position=j==int(walk)?sign.face:sign.inside;
                scene.SetTransform(sign.icons[j],pose);
            }
            sign.current=walk;
        }
    }
};
} // namespace street
} // namespace lab
