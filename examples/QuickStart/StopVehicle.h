#pragma once
#include "TransitStreet.h"

namespace lab::coach {
constexpr Color Rubber{.016f,.019f,.022f,1}, Alloy{.62f,.65f,.69f,1}, Charcoal{.041f,.053f,.068f,1};

// Original 5x7 route lettering. The LED faces stay legible in shade.
inline ModelHandle Destination(int route) {
    constexpr unsigned park[][7]={{14,17,17,17,17,17,14},{4,12,4,4,4,4,14},
        {30,17,17,30,16,16,16},{14,17,17,31,17,17,17},{30,17,17,30,20,18,17},{17,18,20,24,20,18,17}};
    constexpr unsigned city[][7]={{14,17,17,17,17,17,14},{14,17,1,2,4,8,31},
        {14,17,16,16,16,17,14},{31,4,4,4,4,4,31},{31,4,4,4,4,4,4},{17,17,10,4,4,4,4}};
    MeshData mesh;
    for (float s:{-1.f,1.f}) for (int i=0;i<6;++i) for (int j=0;j<7;++j) {
        const auto row=route?city[i][j]:park[i][j];
        for (int k=0;k<5;++k) if (row&(16u>>k)) {
            const auto offset=std::uint32_t(mesh.Vertices.size());
            const float x=(6*i+k-18+(i>=2?2:0))*.04f;
            const auto led=i<2?Color{1,.41f,.023f,1}:Color{1,.697f,.176f,1};
            for (float v:{-.017f,.017f}) for (float u:{-.018f,.018f})
                mesh.Vertices.push_back({{s*2.143f,2.18f+(3-j)*.037f+v,-s*(x+u)},{s,0,0},led});
            mesh.Indices.insert(mesh.Indices.end(),{offset,offset+1,offset+3,offset,offset+3,offset+2});
        }
    }
    return Solid(std::move(mesh),{1,1,1,1},true);
}

inline void Wheel(studio::Parts& bus,float x,float side) {
    const auto axle=studio::Rotate({1,0,0},studio::Pi*.5f);
    bus.Cylinder({x,.35f,side*.86f},.36f,.21f,Rubber,0,.45f,axle,.029f);
    bus.Cylinder({x,.35f,side*.965f},.228f,.019f,Alloy,.78f,.26f,axle,.007f,.193f);
    bus.Cylinder({x,.35f,side*.96f},.193f,.018f,Charcoal,.78f,.26f,axle);
    bus.Cylinder({x,.35f,side*.976f},.108f,.022f,Alloy,.78f,.26f,axle,.009f);
    for (int i=0;i<8;++i) {
        const float angle=i*studio::Pi*.25f,dx=std::cos(angle),dy=std::sin(angle);
        bus.Box({x+.147f*dx,.35f+.147f*dy,side*.972f},{.106f,.039f,.015f},Alloy,0,.78f,.26f,
                studio::Rotate({0,0,1},angle));
        bus.Box({x+.076f*dx,.35f+.076f*dy,side*.99f},{.02f,.02f,.01f},Charcoal);
    }
}

inline void Body(studio::Parts& bus,Color paint) {
    // Matte seals and wheel arches sit outside the enamel panels. Preserve
    // the original door tracks at z=.968 m and the two seat centres.
    bus.Box({0,.37f,0},{4.28f,.43f,1.86f},paint,.14f,.18f,.24f);
    bus.Box({-1.9f,.82f,0},{.409f,.73f,1.79f},paint,.092f,.18f,.24f);
    bus.Box({-2.102f,.783f,0},{.055f,.743f,1.71f},paint,.024f,.18f,.24f);
    bus.Box({-2.119f,1.11f,0},{.047f,.083f,1.73f},Rubber,.021f);
    bus.Box({-2.143f,.334f,0},{.032f,.162f,1.73f},Charcoal,.015f);
    bus.Box({-2.135f,.57f,0},{.04f,.197f,.566f},Rubber,.016f);
    bus.Box({-2.156f,.57f,0},{.014f,.14f,.494f},White);
    for (int k=-3;k<=3;++k)
        bus.Box({-2.165f,.57f,.055f*k},{.008f,.071f,.018f},k==-2?Lake:Charcoal);
    for (int i=0;i<4;++i)
        bus.Box({-2.133f,.729f+i*.052f,0},{.014f,.027f,.78f},Charcoal);
    // Skylight gasket, rooftop cooling intake and rear brake strip.
    bus.Box({-.24f,2.404f,0},{.073f,.067f,1.62f},Charcoal);
    bus.Box({1.61f,2.511f,0},{.74f,.113f,1.49f},White,.05f,.18f,.24f);
    for (int i=0;i<9;++i) bus.Box({1.34f+i*.067f,2.57f,0},{.039f,.015f,1.21f},Charcoal);
    bus.Box({-2.13f,2.369f,0},{.037f,.036f,.96f},Coral);
    for (float s:{-1.f,1.f}) {
        bus.Box({s*2.09f,2.18f,0},{.1f,.36f,1.7f},Rubber,.044f,.18f,.24f);
        for (float x:{-1.48f,1.48f}) Wheel(bus,x,s);
        bus.Box({-2.114f,1.56f,.835f*s},{.064f,.992f,.098f},Charcoal,.026f);
        bus.Box({-2.132f,.797f,.68f*s},{.05f,.524f,.241f},Charcoal,.023f);
        for (int i=0;i<4;++i)
            bus.Box({-2.156f,.62f+i*.118f,.68f*s},{.023f,.08f,.166f},
                    i==3?street::Yellow:i==1?White:Coral,.011f,.18f,.24f);
        bus.Box({-2.163f,.332f,.625f*s},{.01f,.051f,.227f},Coral);
        bus.Box({.02f,2.36f,.938f*s},{3.92f,.046f,.023f},White);
        bus.Box({1.755f,1.801f,.998f*s},{.079f,.053f,.244f},Rubber);
        bus.Box({1.746f,1.693f,1.117f*s},{.111f,.257f,.139f},Charcoal,.047f);
        bus.Box({1.689f,1.7f,1.117f*s},{.014f,.179f,.097f},Alloy,0,.78f,.26f);
        bus.Cylinder({1.169f*s,1.434f,.714f},.023f,1.724f,street::Yellow);
        bus.Box({.71f*s,1.612f,-.47f},{.45f,.243f,.138f},Blue,.066f);
        bus.Box({.71f*s,.381f,1.048f},{.817f,.019f,.093f},street::Yellow);
    }
}

inline void DoorTrim(studio::Parts& frame) {
    for (float side:{-1.f,1.f}) {
        frame.Box({side*.437f,1.45f,.018f},{.022f,1.74f,.037f},Alloy);
        frame.Box({side*.325f,1.183f,.052f},{.024f,.412f,.034f},street::Yellow);
        frame.Box({side*.33f,2.209f,.034f},{.108f,.041f,.02f},street::Yellow);
    }
    frame.Box({0,.677f,.032f},{.942f,.121f,.027f},Charcoal);
    frame.Box({0,1.06f,.035f},{.844f,.025f,.009f},White);
}

// A sweep of offset elliptical rings lets shoes, trousers, coat and hair
// carry their details as vertex colours, sharing one finish per rigid part.
struct Ring { float y,x,z,depth,width; };
inline void Profile(MeshData& mesh,Color color,std::initializer_list<Ring> profile) {
    constexpr unsigned segments=12;
    const auto base=std::uint32_t(mesh.Vertices.size());
    for (auto it=profile.begin();it!=profile.end();++it) {
        const auto& p=*it;
        const auto& a=it==profile.begin()?p:it[-1];
        const auto& b=it+1==profile.end()?p:it[1];
        const auto row=std::uint32_t(mesh.Vertices.size());
        for (unsigned j=0;j<segments;++j) {
            const float angle=studio::Pi*2*j/segments;
            const float x=std::cos(angle),z=-std::sin(angle);
            const float dx=b.x-a.x+(b.depth-a.depth)*x;
            const float dz=b.z-a.z+(b.width-a.width)*z;
            const float nx=x*p.width*(b.y-a.y),nz=z*p.depth*(b.y-a.y);
            const float ny=-x*p.width*dx-z*p.depth*dz;
            const float norm=std::hypot(nx,ny,nz);
            mesh.Vertices.push_back({{p.x+p.depth*x,p.y,p.z+p.width*z},{nx/norm,ny/norm,nz/norm},color});
            if (row!=base) {
                const auto u=row+j,v=row+(j+1)%segments;
                mesh.Indices.insert(mesh.Indices.end(),{u-segments,v-segments,u,v-segments,v,u});
            }
        }
    }
}

inline ModelHandle TrouserSection() {
    MeshData mesh;
    // Unit length from the lower to the upper joint. The two narrow caps
    // tuck inside the adjacent section as the knee flexes.
    Profile(mesh,{.035f,.046f,.069f,1},{{-.139f,0,0,.012f,.012f},{-.072f,0,0,.057f,.055f},
        {.03f,0,0,.061f,.056f},{.157f,0,0,.062f,.06f},{.51f,-.007f,0,.076f,.065f},
        {.81f,-.004f,0,.071f,.067f},{1,0,0,.074f,.069f},{1.123f,0,0,.04f,.04f}});
    Profile(mesh,Ink,{{.02f,0,0,.062f,.057f},{.096f,0,0,.063f,.059f}});
    return Solid(std::move(mesh),{1,1,1,1});
}

inline ModelHandle Shoe() {
    MeshData mesh;
    Profile(mesh,White,{{0,.034f,0,.001f,.001f},{.001f,.034f,0,.139f,.061f},
        {.022f,.034f,0,.143f,.063f}});
    Profile(mesh,Charcoal,{{.021f,.034f,0,.143f,.063f},{.048f,.032f,0,.14f,.063f},
        {.077f,-.007f,0,.093f,.065f},{.115f,-.015f,0,.07f,.06f}});
    Profile(mesh,{.41f,.249f,.11f,1},{{.053f,.048f,0,.075f,.048f},{.078f,.032f,0,.059f,.042f}});
    return Solid(std::move(mesh),{1,1,1,1});
}

inline ModelHandle Sleeve() {
    MeshData mesh;
    Profile(mesh,{.078f,.093f,.109f,1},{{-.511f,.081f,0,.04f,.041f},{-.47f,.075f,0,.054f,.05f},
        {-.286f,-.035f,0,.065f,.059f},{-.237f,-.042f,0,.064f,.057f},
        {-.081f,-.02f,0,.076f,.067f},{.017f,0,0,.076f,.067f},{.054f,0,0,.04f,.052f},
        {.066f,0,0,.001f,.001f}});
    Profile(mesh,Ink,{{-.533f,.097f,0,.039f,.04f},{-.482f,.072f,0,.055f,.051f}});
    Profile(mesh,Alloy,{{-.496f,.078f,0,.055f,.052f},{-.483f,.072f,0,.056f,.052f}});
    Profile(mesh,{.255f,.119f,.053f,1},{{-.627f,.141f,0,.005f,.005f},{-.603f,.134f,0,.037f,.026f},
        {-.556f,.122f,0,.042f,.033f},{-.514f,.094f,0,.032f,.03f}});
    return Solid(std::move(mesh),{1,1,1,1});
}

struct Outfit {
    ModelHandle trousers=TrouserSection(),shoe=Shoe(),sleeve=Sleeve();
};

struct Gait {
    ObjectId torso{},arms[2]{},thighs[2]{},shins[2]{},shoes[2]{};
    void Attach(Scene& scene,ObjectId root,const ModelHandle& coat,const Outfit& parts) {
        torso=scene.AddModel(coat,{},root);
        for (int i=0;i<2;++i) {
            arms[i]=scene.AddModel(parts.sleeve,{},torso);
            thighs[i]=scene.AddModel(parts.trousers,{},root);
            shins[i]=scene.AddModel(parts.trousers,{},root);
            shoes[i]=scene.AddModel(parts.shoe,{},root);
        }
    }
    void Pose(Scene& scene,float phase,bool moving,bool seated) const {
        const float swing=moving&&!seated?std::sin(phase):0;
        const float hip=seated?.527f:.78f-.054f*swing*swing;
        // Lower the visual torso onto the cushion. The passenger root stays
        // exactly on the logical seat or walking path in every appearance.
        scene.SetTransform(torso,{{0,seated?-.205f:hip-.78f,0}});
        for (int i=0;i<2;++i) {
            const auto side=i?1.f:-1.f;
            const auto arm=seated?.54f:-side*.36f*swing;
            scene.SetTransform(arms[i],{{0,1.217f,side*.214f},studio::Rotate({0,0,1},arm)});
            // phase advances by 5.4 radians per metre. During the stance
            // half-cycle the foot travels backwards at the root's speed.
            const auto advancing=moving&&!seated && side*std::cos(phase)>0;
            const float heel=seated?.365f:side*(advancing?.291f*swing:std::asin(swing)/5.4f);
            const float lift=seated?.053f:advancing?.081f*(1-swing*swing):0;
            scene.SetTransform(shoes[i],{{heel,lift,side*.101f}});
            const float ankle=lift+.09f,dy=hip-ankle,d=std::hypot(heel,dy);
            const float bend=std::sqrt(std::max(0.f,.35f*.35f-.25f*d*d))/d;
            const float kneeX=seated?.331f:heel*.5f+dy*bend;
            const float kneeY=seated?.487f:(hip+ankle)*.5f+heel*bend;
            const auto link=[&](ObjectId part,float x,float y,float endX,float endY,float width) {
                const float dx=endX-x,h=endY-y;
                scene.SetTransform(part,{{x,y,side*.101f},studio::Rotate({0,0,1},std::atan2(-dx,h)),
                                         {width,std::hypot(dx,h),width}});
            };
            link(shins[i],heel,ankle,kneeX,kneeY,1);
            link(thighs[i],kneeX,kneeY,0,hip,1.27f);
        }
    }
};

inline void Head(MeshData& mesh,Color skin,Color hair,int style) {
    Profile(mesh,skin,{{1.252f,0,0,.054f,.056f},{1.361f,0,0,.056f,.057f},
        {1.369f,.05f,0,.075f,.059f},{1.414f,.027f,0,.099f,.089f},
        {1.459f,.021f,0,.105f,.097f},{1.535f,.017f,0,.104f,.096f},
        {1.595f,.008f,0,.087f,.083f},{1.621f,0,0,.001f,.001f}});
    Profile(mesh,skin,{{1.422f,.123f,0,.007f,.009f},{1.434f,.127f,0,.027f,.016f},
        {1.476f,.122f,0,.009f,.012f}});
    Profile(mesh,{.206f,.053f,.029f,1},{{1.397f,.125f,0,.003f,.023f},{1.404f,.124f,0,.005f,.026f}});
    for (float s:{-1.f,1.f}) {
        Profile(mesh,skin,{{1.409f,.002f,.091f*s,.008f,.009f},{1.444f,.001f,.097f*s,.019f,.014f},
            {1.472f,-.005f,.092f*s,.013f,.011f}});
        Profile(mesh,Ink,{{1.459f,.114f,.041f*s,.007f,.012f},{1.468f,.114f,.041f*s,.008f,.013f}});
        Profile(mesh,hair,{{1.477f,.108f,.043f*s,.01f,.021f},{1.485f,.108f,.043f*s,.011f,.021f}});
        Profile(mesh,hair,{{1.445f,.03f,.091f*s,.016f,.011f},{1.535f,.037f,.085f*s,.035f,.019f}});
    }
    Profile(mesh,hair,{{1.383f,-.055f,0,.023f,.04f},{1.429f,-.054f,0,.055f,.084f},
        {1.507f,-.034f,0,.094f,.109f},{1.549f,-.009f,0,.135f,.111f},
        {1.601f,.005f,0,.104f,.102f},{1.638f,.013f,0,.061f,.063f},{1.645f,.012f,0,.001f,.001f}});
    if (style==1 || style==2) {
        Profile(mesh,hair,{{1.234f,-.141f,0,.021f,.018f},{1.329f,-.181f,0,.051f,.044f},
            {1.481f,-.151f,0,.054f,.062f},{1.552f,-.095f,0,.048f,.041f}});
        Profile(mesh,Ink,{{1.488f,-.132f,0,.055f,.059f},{1.509f,-.126f,0,.054f,.054f}});
    }
    if (style==2) {
        Profile(mesh,{.73f,.586f,.358f,1},{{1.524f,0,0,.138f,.121f},{1.579f,0,0,.144f,.122f},
            {1.655f,-.017f,0,.117f,.105f},{1.7f,-.039f,0,.037f,.049f},{1.702f,-.046f,0,.003f,.003f}});
        Profile(mesh,{.47f,.335f,.151f,1},{{1.525f,0,0,.14f,.123f},{1.561f,0,0,.147f,.127f}});
    } else if (!style) {
        Profile(mesh,hair,{{1.532f,.059f,.046f,.073f,.052f},{1.592f,.066f,.011f,.087f,.082f},
            {1.627f,.059f,-.017f,.069f,.071f},{1.652f,.052f,-.023f,.004f,.005f}});
    }
}

inline ModelHandle Passenger(Color coat,Color skin,Color hair,int style) {
    MeshData mesh;
    for (int i=0;i<3;++i) coat[i]*=.71f;
    const auto bag=style==1 || style==2?Color{.174f,.077f,.035f,1}:Ink;
    Profile(mesh,coat,{{.648f,0,0,.116f,.158f},{.659f,0,0,.149f,.199f},{.84f,0,0,.145f,.184f},
        {.927f,0,0,.128f,.165f},{1.103f,0,0,.147f,.197f},{1.238f,0,0,.13f,.221f},
        {1.281f,0,0,.094f,.175f},{1.305f,0,0,.071f,.081f}});
    Profile(mesh,Ink,{{.645f,0,0,.148f,.194f},{.692f,0,0,.152f,.202f}});
    Profile(mesh,Charcoal,{{.665f,.145f,0,.011f,.012f},{.831f,.144f,0,.011f,.012f},
        {.93f,.129f,0,.011f,.012f},{1.103f,.147f,0,.011f,.012f},{1.25f,.128f,0,.011f,.012f}});
    Profile(mesh,style==2?Saffron:White,{{1.241f,0,0,.13f,.137f},{1.272f,0,0,.146f,.136f},
        {1.299f,0,0,.123f,.123f},{1.327f,.008f,0,.114f,.112f},{1.348f,0,0,.069f,.072f}});
    Head(mesh,skin,hair,style);
    if (style==2 || style==3) {
        // A sling bag runs diagonally from the shoulder to one hip.
        Profile(mesh,bag,{{.726f,-.124f,.102f,.058f,.112f},{.879f,-.132f,.103f,.071f,.132f},
            {.926f,-.136f,.09f,.057f,.106f}});
        Profile(mesh,bag,{{.863f,-.154f,.137f,.018f,.021f},{1.054f,-.144f,.008f,.022f,.029f},
            {1.23f,-.101f,-.107f,.023f,.024f},{1.299f,0,-.124f,.039f,.024f}});
        Profile(mesh,bag,{{.828f,.03f,.168f,.019f,.023f},{1.037f,.151f,.042f,.018f,.024f},
            {1.235f,.099f,-.102f,.022f,.025f},{1.299f,0,-.124f,.039f,.024f}});
    } else {
        Profile(mesh,bag,{{.765f,-.201f,0,.031f,.104f},{.819f,-.193f,0,.087f,.152f},
            {1.089f,-.185f,0,.074f,.148f},{1.183f,-.149f,0,.068f,.123f},{1.207f,-.112f,0,.033f,.084f}});
        Profile(mesh,Alloy,{{.942f,-.199f,0,.081f,.153f},{.965f,-.199f,0,.081f,.153f}});
        Profile(mesh,Charcoal,{{.819f,-.247f,0,.041f,.111f},{.927f,-.251f,0,.048f,.116f}});
    }
    for (float s:{-1.f,1.f}) {
        if (style<2) Profile(mesh,bag,{{.89f,.03f,.169f*s,.018f,.021f},{1.054f,.099f,.134f*s,.022f,.023f},
            {1.23f,.097f,.117f*s,.021f,.024f},{1.299f,0,.121f*s,.039f,.024f}});
        Profile(mesh,Ink,{{.743f,.092f,.151f*s,.015f,.011f},{.87f,.128f,.081f*s,.018f,.012f}});
    }
    return Solid(std::move(mesh),{1,1,1,1});
}
} // namespace lab::coach
