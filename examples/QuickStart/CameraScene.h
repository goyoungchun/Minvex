#pragma once
#include "Studio.h"

// Product viewer. All dimensions are in decimetres. Exploded distances are
// offsets along the optical axis, so orbiting the root keeps the lens aligned.
namespace product {
using namespace studio;

inline constexpr Color Aluminum{.68f,.68f,.61f,1}, Ink{.014f,.018f,.025f,1};
inline constexpr Color Rubber{.022f,.028f,.034f,1}, Steel{.22f,.25f,.28f,1};
inline constexpr Color Lagoon{.022f,.205f,.187f,1}, Ochre{.63f,.152f,.032f,1};
inline constexpr Color Orange{1,.135f,.023f,1};
inline constexpr float AxisX=-.14f, AxisY=.70f;
inline const auto Front=Rotate({1,0,0},Pi*.5f);

// The front element is a shallow spherical cap. The coating changes color
// toward its edge, while the reflections come from the studio lighting.
inline lv::ObjectId Optic(lv::Scene& scene,lv::ObjectId parent) {
    lv::MeshData glass;
    constexpr unsigned slices=96, rings=20;
    glass.Vertices.push_back({{0,0,0},{0,0,1},{.005f,.012f,.03f,1}});
    for (unsigned j=1;j<=rings;++j) {
        const float t=static_cast<float>(j)/rings;
        for (unsigned i=0;i<slices;++i) {
            const float a=2*Pi*static_cast<float>(i)/slices;
            const float x=t*std::cos(a),y=t*std::sin(a);
            glass.Vertices.push_back({{.312f*x,.312f*y,-.087f*t*t},
                {.54f*x,.54f*y,std::sqrt(1-.54f*.54f*t*t)},
                {.004f+.01f*t,.008f+.12f*t*t,.021f+.17f*t*t,1}});
            const auto v=1+(j-1)*slices+i, w=1+(j-1)*slices+(i+1)%slices;
            if (j==1) { glass.Indices.insert(glass.Indices.end(),{0,v,w}); }
            else { glass.Indices.insert(glass.Indices.end(),{v-slices,v,w,v-slices,w,w-slices}); }
        }
    }
    auto model=std::make_shared<lv::ModelAsset>();
    model->Format=lv::AssetFormat::Custom;
    model->Meshes.push_back({"Coated front lens",{{std::move(glass),0,false}}});
    model->Parts.push_back({0});
    auto& finish=model->Materials.emplace_back();
    finish.Shading=lv::ShadingModel::Pbr;
    finish.MetallicFactor=.62f;
    finish.RoughnessFactor=.095f;
    model->ModelBounds={{-.312f,-.312f,-.087f},{.312f,.312f,0}};
    lv::ValidateModel(*model);
    const auto object=scene.AddModel(model,{{0,0,1.025f}},parent);
    scene.SetName(object,"Coated front lens");
    scene.SetUserKey(object,"camera.glass");
    return object;
}

inline void Dial(Parts& top,float x,float z,float radius,float height,bool shutter) {
    top.Cylinder({x,1.445f,z},radius+.007f,.045f,Ink,.55f,.31f,{},.005f);
    top.Cylinder({x,1.46f+height*.5f,z},radius,height,Aluminum,.84f,.23f,{},.009f);
    for (int i=0;i<40;++i) {
        const auto a=static_cast<float>(i)*Pi/20;
        top.Box({x+radius*std::sin(a),1.46f+height*.5f,z+radius*std::cos(a)},
            {.009f,height*.73f,.007f},Steel,0,.7f,.33f,Rotate({0,1,0},a));
    }
    const float y=1.46f+height;
    top.Cylinder({x,y,z},radius*.82f,.012f,Ink,.44f,.28f,{},.003f);
    if (shutter) {
        top.Cylinder({x,y+.013f,z},radius*.65f,.034f,Orange,.45f,.255f,{},.009f);
    } else {
        for (int i=0;i<12;++i) {
            const auto a=static_cast<float>(i)*Pi/6;
            top.Box({x+radius*.63f*std::sin(a),y+.007f,z+radius*.63f*std::cos(a)},
                {.009f,.004f,.031f},i==0?Orange:Aluminum,0,.2f,.32f,Rotate({0,1,0},a));
        }
    }
}

class CameraScene {
    lv::ObjectId root_=0, finish_=0, barrel_=0, front_=0, top_=0;
    lv::Camera home_;
    double angle_=0;
    float open_=0;
    bool separating_=false, running_=true, amber_=false;

    void Place(lv::Scene& scene) const {
        const float t=open_*open_*(3-2*open_);
        const auto yaw=Rotate({0,1,0},static_cast<float>(angle_));
        scene.SetTransform(root_,{lv::Mat4::Rotation(yaw).TransformPoint({0,0,-.68f*t}),yaw});
        scene.SetTransform(barrel_,{{AxisX,AxisY,.63f*t}});
        scene.SetTransform(front_,{{AxisX,AxisY,1.22f*t}});
        scene.SetTransform(top_,{{0,.32f*t,0}});
    }
public:
    void Build(lv::Scene& scene) {
        Lighting(scene);
        scene.RectLights.push_back({{-1.4f,2.5f,3.7f},{.4f,-.5f,-1},{0,1,0},{.72f,.93f,1},8,2.5f,.85f,10});
        scene.PointLights.push_back({{1,1.9f,3.2f},{.85f,.93f,1},5.5f,7});
        Floor(scene,0,2.05f);
        root_=scene.CreateObject("35 mm rangefinder");
        scene.SetUserKey(root_,"camera.root");
        Parts body;
        body.Box({0,.72f,0},{2.35f,1.39f,.71f},Ink,.126f,.56f,.34f);
        body.Box({0,.093f,0},{2.39f,.185f,.755f},Aluminum,.052f,.83f,.31f);
        body.Box({0,.181f,0},{2.385f,.043f,.74f},Ink,.013f,.58f);
        body.Box({0,1.103f,0},{2.375f,.055f,.74f},Ink,.016f,.52f);
        body.Box({0,1.25f,0},{2.21f,.31f,.60f},Rubber,.06f,.25f);
        // Rear film door, thumb pad and a finder eyecup remain visible on orbit.
        body.Box({-.085f,.64f,-.36f},{1.91f,.816f,.063f},Rubber,.026f,.18f);
        body.Box({-.09f,.64f,-.405f},{1.08f,.68f,.042f},Steel,.019f,.63f);
        body.Box({-.09f,.64f,-.426f},{1.034f,.634f,.02f},Ink,.009f,.16f,.17f);
        for (const float y : {.39f,.57f,.75f}) {
            body.Cylinder({.76f,y,-.411f},.063f,.065f,Aluminum,.7f,.28f,Front,.009f);
        }
        for (const float x : {-1.186f,1.186f}) {
            body.Box({x,1.01f,0},{.16f,.13f,.163f},Aluminum,.036f,.87f,.23f);
            body.Cylinder({x*1.037f,1.01f,0},.032f,.166f,Ink,.38f,.33f,Front);
        }
        body.Cylinder({AxisX,AxisY,.409f},.562f,.15f,Steel,.8f,.32f,Front,.015f);
        body.Cylinder({AxisX,AxisY,.492f},.525f,.04f,Aluminum,.93f,.21f,Front,.009f);
        body.Cylinder({AxisX,AxisY,.517f},.42f,.02f,Ink,.48f,.36f,Front);
        body.Cylinder({AxisX,AxisY,.532f},.29f,.016f,{.029f,.068f,.127f,1},.74f,.18f,Front);
        body.Cylinder({.504f,.454f,.417f},.066f,.058f,Aluminum,.89f,.22f,Front,.01f);
        body.Cylinder({.504f,.454f,.451f},.047f,.014f,Ink,.4f,.4f,Front,.005f);
        body.Add(scene,"Chassis and bayonet",root_);

        Parts leather;
        leather.Box({0,.646f,0},{2.394f,.892f,.773f},Lagoon,.075f,.12f,.62f);
        leather.Box({.882f,.646f,.357f},{.542f,.899f,.353f},Lagoon,.108f,.12f,.62f);
        finish_=leather.Add(scene,"Enamel jacket",root_);
        scene.SetUserKey(finish_,"camera.jacket");
        Parts grip;
        for (int i=-7;i<=7;++i) {
            grip.Box({.882f+.023f*i,.646f,.532f},{.011f,.738f,.014f},Rubber,.004f,.14f,.52f);
        }
        grip.Box({-.894f,.636f,.39f},{.287f,.213f,.023f},Ink,.01f,.34f);
        for (int i=0;i<3;++i) {
            grip.Box({-.964f+.07f*i,.636f,.405f},{.04f,.122f,.01f},i==0?Orange:Aluminum,0,.56f,.26f,Rotate({0,0,1},-.32f));
        }
        grip.Add(scene,"Grip and maker mark",root_);

        Parts top;
        top.Box({0,1.286f,0},{2.40f,.34f,.76f},Aluminum,.061f,.83f,.27f);
        top.Box({-.851f,1.286f,.381f},{.43f,.225f,.036f},Steel,.017f,.8f,.29f);
        top.Box({-.851f,1.286f,.397f},{.375f,.187f,.041f},Ink,.017f,.33f,.22f);
        top.Box({-.851f,1.286f,.416f},{.283f,.14f,.014f},{.048f,.119f,.152f,1},.006f,.78f,.16f);
        top.Box({-.443f,1.286f,.38f},{.181f,.18f,.028f},Ink,.012f,.55f);
        top.Box({-.443f,1.286f,.396f},{.126f,.126f,.012f},Steel,.005f,.78f,.17f);
        top.Box({-.851f,1.286f,-.4f},{.43f,.25f,.137f},Rubber,.041f,.13f);
        top.Box({-.851f,1.286f,-.47f},{.296f,.16f,.018f},Ink,.008f,.54f,.12f);
        top.Cylinder({.498f,1.286f,.387f},.07f,.037f,Orange,.38f,.226f,Front,.009f);
        for (int i=-3;i<=3;++i) {
            top.Box({.86f+i*.04f,1.286f,.38f},{.017f,.138f,.014f},Steel,.005f,.41f);
        }
        top.Box({-.085f,1.47f,-.10f},{.374f,.06f,.37f},Ink,.018f,.7f);
        for (const float x : {-.251f,.081f}) {
            top.Box({x,1.51f,-.10f},{.065f,.039f,.337f},Aluminum,.01f,.88f,.25f);
        }
        Dial(top,-.849f,-.042f,.213f,.123f,false);
        Dial(top,.51f,-.089f,.225f,.144f,false);
        Dial(top,.933f,.129f,.132f,.083f,true);
        top_=top.Add(scene,"Top plate and controls",root_);

        Parts barrel;
        barrel.Cylinder({0,0,.565f},.494f,.12f,Ink,.64f,.35f,Front,.011f,.344f);
        barrel.Cylinder({0,0,.632f},.495f,.028f,Orange,.62f,.29f,Front,.005f,.344f);
        barrel.Cylinder({0,0,.713f},.477f,.166f,Steel,.82f,.29f,Front,.008f,.344f);
        barrel.Cylinder({0,0,.755f},.486f,.08f,Ink,.59f,.32f,Front,.007f,.344f);
        for (int i=0;i<60;++i) {
            const auto a=2*Pi*static_cast<float>(i)/60;
            const float x=std::sin(a),y=std::cos(a);
            barrel.Box({x*.478f,y*.478f,.677f},{.012f,.008f,i%5==0?.053f:.024f},
                i==0?Orange:Aluminum,0,.36f,.41f,Rotate({0,0,1},-a));
        }
        barrel_=barrel.Add(scene,"Aperture ring",root_);
        scene.SetUserKey(barrel_,"camera.aperture");

        Parts ring;
        ring.Cylinder({0,0,.883f},.506f,.176f,Rubber,.24f,.46f,Front,.014f,.337f);
        for (int i=0;i<96;++i) {
            const auto a=2*Pi*static_cast<float>(i)/96;
            ring.Box({std::sin(a)*.508f,std::cos(a)*.508f,.884f},{.017f,.022f,.139f},
                      Ink,0,.46f,.4f,Rotate({0,0,1},-a));
        }
        ring.Cylinder({0,0,.976f},.492f,.029f,Aluminum,.88f,.25f,Front,.006f,.338f);
        ring.Cylinder({0,0,.996f},.477f,.046f,Ink,.5f,.29f,Front,.008f,.329f);
        for (int i=0;i<4;++i) {
            const float r=.336f+i*.019f;
            ring.Cylinder({0,0,.983f+i*.009f},r,.014f,Steel,.8f,.38f,Front,.002f,r-.012f);
        }
        ring.Cylinder({0,0,.945f},.343f,.062f,Ink,.33f,.43f,Front,.005f,.299f);
        for (int i=0;i<3;++i) {
            const float a=2*Pi*static_cast<float>(i)/3;
            ring.Cylinder({.429f*std::sin(a),.429f*std::cos(a),1.02f},.014f,.006f,Aluminum,.92f,.3f,Front);
        }
        front_=ring.Add(scene,"Focusing ring",root_);
        scene.SetUserKey(front_,"camera.focus");
        Optic(scene,front_);
        home_.Position={4.02f,2.4f,6.45f};
        home_.Target={0,.71f,.15f};
        home_.VerticalFovRadians=.326f;
        scene.MainCamera=home_;
        Place(scene);
    }

    void ToggleMotion() { running_=!running_; }
    bool Running() const { return running_; }
    bool Exploded() const { return separating_; }
    void Explode() { separating_=!separating_; running_=false; }
    void Finish(lv::Scene& scene) {
        amber_=!amber_;
        if (!amber_) { scene.ResetMaterial(finish_,0); return; }
        auto material=scene.GetMaterial(finish_,0);
        material.BaseColor=Ochre;
        scene.SetMaterial(finish_,0,material);
    }
    void Reset(lv::Scene& scene) {
        if (amber_) { Finish(scene); }
        separating_=false; running_=true; angle_=0; open_=0;
        scene.MainCamera=home_;
        Place(scene);
    }
    void Update(lv::Scene& scene,double dt) {
        if (running_) { angle_=std::fmod(angle_+dt*.28,2*std::numbers::pi); }
        const float step=static_cast<float>(dt*1.25);
        const float next=std::clamp(open_+(separating_?step:-step),0.f,1.f);
        if (open_!=next) {
            // Ease the field of view out with the front group, preserving any
            // orbit the user has chosen while the product is being inspected.
            scene.MainCamera.VerticalFovRadians=home_.VerticalFovRadians+.094f*next;
        }
        if (running_ || open_!=next) { open_=next; Place(scene); }
    }
};
} // namespace product
