#pragma once
#include "Studio.h"
#include <minvex/Behavior.h>
#include <minvex/Interaction.h>
#include <minvex/Timeline.h>
#include <minvex/Visualization.h>

namespace datacenter {
template<class T> T Require(lv::Result<T> result) {
    if (!result) throw std::runtime_error(result.Error().Message);
    return std::move(result).Value();
}
inline constexpr lv::ColorScale Temperatures{20,42,{.015f,.30f,1,1},{.016f,.97f,.72f,1},{1,.055f,.009f,1}};
inline constexpr float Pitch=1.42f;
inline constexpr float FanY=1.332f, OutletY=1.373f;
inline std::string Name(std::size_t i) { return std::string(1,char('A'+i)); }

// Synthetic load trace in watts and degrees Celsius. E starts hottest, B peaks at 4 s.
inline constexpr double Power[][6]={{1200,1400,900,1150,1800,1050},
                                    {3100,4800,3800,2150,1500,3300},
                                    {1650,2000,1750,1250,1300,1800}};
inline lv::DataRecording Trace() {
    constexpr double temp[][6]={{21,22,20,22,25,21},{31,42,34,28,24,32},{24,26,25,23,22,24}};
    lv::DataRecording recording;
    for (int k=0;k<3;++k) {
        lv::DataSample sample{4.*k,{}};
        for (std::size_t i=0;i<6;++i) {
            sample.Values["power"+Name(i)]=Power[k][i];
            sample.Values["temp"+Name(i)]=temp[k][i];
        }
        recording.push_back(std::move(sample));
    }
    return recording;
}

// Integral of a linear power trace. Absolute sampling makes playback, pause
// and jumps to the same instant produce the same fan and exhaust orientation.
inline float FanPhase(std::size_t rack,double time) {
    double energy=0;
    for (int k=0;k<2;++k) {
        const auto dt=std::clamp(time-4*k,0.,4.);
        energy+=dt*std::lerp(Power[k][rack],Power[k+1][rack],dt/8);
    }
    return float(2*time+.002*energy);
}

// Shared fan-local spirals. The CPU never rebuilds or uploads points to seek.
// Only the height and the instance tint depend on the sampled temperature.
inline lv::ModelHandle Exhaust(std::size_t count) {
    std::vector<lv::CloudPoint> points;
    points.reserve(count);
    for (std::size_t i=0;i<count;++i) {
        const auto y=float(i)/float(count-1);
        const auto angle=2*studio::Pi*(float(i%7)/7+1.25f*y);
        const auto radius=(.135f+.24f*float(i*37%97)/96)*(1-.35f*y);
        points.push_back({{radius*std::cos(angle),y,radius*std::sin(angle)},y});
    }
    lv::ColorScale intensity{0,1,{1,1,1,1},{.83f,.83f,.83f,1},{.24f,.24f,.24f,1}};
    lv::MaterialAsset unlit;
    unlit.Shading=lv::ShadingModel::Unlit;
    return lv::MakeGeometryModel(lv::MakePointCloud(points,count<1000 ? .018f : .009f,intensity),unlit);
}

inline void RackLabel(lv::Scene& scene,lv::ObjectId id,std::size_t index) {
    // White stencil on the dark fascia. Labels belong to the pickable rack.
    constexpr unsigned rows[][7]={
        {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30}, {15,16,16,16,16,16,15},
        {30,17,17,17,17,17,30}, {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16}};
    studio::Parts face;
    for (int i=0;i<7;++i) for (int j=0;j<5;++j)
        if (rows[index][i] & (16u>>j))
            face.Box({-.453f+.022f*j,1.17f-.022f*i,.89f},{.022f,.022f,.018f},{1,1,1,1});
    auto label=face.Add(scene,"Rack ID",id);
    lv::MaterialAsset white;
    white.Shading=lv::ShadingModel::Unlit;
    scene.SetMaterial(label,0,white);
}

class Room {
    lv::Scene& scene_;
    lv::SceneSelection selection_;
    lv::PluginRegistry behaviors_;
    lv::TimelineBindings bindings_;
    std::array<lv::ObjectId,6> bands_{},fans_{};
    lv::ObjectId marker_{},alarm_{};

    void Build(bool dense) {
        using namespace lv;
        using studio::Color;
        studio::Lighting(scene_);
        scene_.MainCamera.Position={2.65f,4.42f,10.f};
        scene_.MainCamera.Target={0,.08f,.25f};
        scene_.MainCamera.VerticalFovRadians=.657f;
        scene_.PointLights.push_back({});
        studio::Backdrop(scene_,{0,-1.8f,0},15);
        constexpr Color navy{.014f,.026f,.048f,1}, shell{.08f,.13f,.20f,1},
            silver{.33f,.45f,.55f,1}, ice{.42f,.91f,1,1}, black{.004f,.008f,.018f,1};
        studio::Parts deck;
        deck.Box({0,-1.65f,0},{9.38f,.29f,3.46f},navy,.11f,.54f);
        deck.Box({0,-1.47f,0},{9.21f,.1f,3.3f},shell,.04f,.43f);
        deck.Box({0,-1.617f,1.734f},{8.87f,.019f,.019f},ice);
        for (int i=0;i<6;++i) {
            const auto x=Pitch*(i-2.5f);
            deck.Box({x,-1.36f,0},{1.34f,.12f,2.83f},black,.04f);
            for (int j=0;j<19;++j) {
                deck.Box({x+.058f*(j-9),-1.3f,1.167f},{.028f,.012f,.37f},shell);
                deck.Box({x+.058f*(j-9),-1.687f,1.732f},{.028f,.058f,.012f},black);
            }
            for (float side : {-1.f,1.f}) {
                deck.Box({x+side*.602f,-1.293f,1.172f},{.021f,.016f,.39f},ice);
                deck.Box({x+side*.58f,-1.673f,1.732f},{.046f,.039f,.016f},silver);
            }
        }
        deck.BatchColors();
        deck.Add(scene_,"Cold aisle");
        studio::Parts cabinet;
        cabinet.Box({},{1.21f,2.6f,1.59f},shell,.047f,.5f,.31f);
        cabinet.Box({0,0,.79f},{1.12f,2.43f,.095f},black,.024f);
        for (auto side : {-1.f,1.f}) {
            cabinet.Box({side*.558f,0,.862f},{.04f,2.42f,.07f},silver,.012f,.65f);
            for (int n=0;n<10;++n)
                cabinet.Box({side*.607f,.21f+n*.081f,0},{.018f,.034f,1.05f},navy);
        }
        for (int n=0;n<10;++n) {
            auto y=.86f-n*.208f;
            cabinet.Box({-.08f,y,.857f},{.865f,.177f,.062f},shell,.009f,.32f);
            for (int j=0;j<5;++j)
                cabinet.Box({-.313f+.116f*j,y,.894f},{.099f,.103f,.016f},black);
            cabinet.Box({-.438f,y,.896f},{.037f,.103f,.02f},silver);
            cabinet.Box({.264f,y,.896f},{.047f,.027f,.02f},ice);
            cabinet.Box({.264f,y+.045f,.896f},{.047f,.015f,.02f},
                        n%3 ? Color{.015f,.76f,.32f,1} : Color{1,.52f,.025f,1});
            cabinet.Box({.442f,y,.85f},{.13f,.012f,.024f},silver);
        }
        cabinet.Box({0,1.096f,.857f},{1.05f,.201f,.048f},navy);
        cabinet.Cylinder({0,1.303f,0},.477f,.018f,black);
        cabinet.Cylinder({0,1.323f,0},.48f,.035f,silver,.62f,.35f,{},.009f,.434f);
        cabinet.BatchColors();
        auto first=cabinet.Add(scene_,"Rack A",NoObject,{{-2.5f*Pitch,0,0}});
        racks={first};
        auto rest=AddModelArray(scene_,scene_.GetObject(first).Model,{{-1.5f*Pitch,0,0}},{5,1,1},{Pitch,0,0});
        racks.insert(racks.end(),rest.begin(),rest.end());

        studio::Parts rotor;
        rotor.Cylinder({},.12f,.043f,silver,.6f);
        for (int j=0;j<6;++j) {
            auto a=studio::Pi*j/3;
            rotor.Box({.248f*std::cos(a),0,-.248f*std::sin(a)},{.291f,.028f,.10f},shell,.012f,.5f,
                      .3f,studio::Rotate({0,1,0},a+.39f));
        }
        MaterialAsset lit;
        lit.Shading=ShadingModel::Unlit;
        auto band=MakeGeometryModel(MakeBox({.781f,.113f,.031f}),lit);
        // The dense benchmark distributes exactly 65,536 points across six outlets.
        const auto plume=Exhaust(dense ? MaxCloudPoints/6 : 336);
        const auto extra=dense ? Exhaust(MaxCloudPoints/6+1) : plume;
        const double sample[]={1};
        ColorScale white;
        white.High={1,1,1,1};
        auto bar=MakeGeometryModel(*MakeBarChart(sample,white,1,.05f,.11f),lit);
        for (std::size_t i=0;i<6;++i) {
            const auto key=Name(i);
            auto id=racks[i];
            scene_.SetUserKey(id,key);
            scene_.SetName(id,"Rack "+key);
            RackLabel(scene_,id,i);
            bands_[i]=scene_.AddModel(band,{{.11f,1.105f,.89f}},id);
            bars[i]=scene_.AddModel(bar,{{.385f,-1.115f,.896f}},id);
            scene_.SetUserKey(bars[i],"bar"+key);
            bindings_.Objects.push_back({"power"+key,{"bar"+key,SceneProperty::ScaleY},.00025});
            fans_[i]=i ? scene_.AddModel(scene_.GetObject(fans_[0]).Model,{},id) : rotor.Add(scene_,"Fan",id);
            outlets[i]=scene_.AddModel(i<MaxCloudPoints%6 ? extra : plume,{},fans_[i]);
            scene_.SetUserKey(outlets[i],"exhaust"+key);
        }
        lit.BaseColor={.87f,.99f,1,1};
        marker_=scene_.AddModel(MakeGeometryModel(MakeBox({1.08f,.025f,.13f}),lit),{{0,-1.408f,1.493f}},racks[1]);
        studio::Parts alert;
        for (const auto side : {-1.f,1.f}) {
            alert.Box({side*.584f,0,.911f},{.029f,2.454f,.025f},navy);
            alert.Box({0,side*1.227f,.911f},{1.196f,.035f,.025f},navy);
        }
        alarm_=alert.Add(scene_,"Overtemperature",racks[1]);
        lit.BaseColor=navy;
        scene_.SetMaterial(alarm_,0,lit);
        scene_.SetUserKey(alarm_,"alarm");
        // Keep the indicator resident through both states, including during telemetry sampling.
        const auto indicator=[](Color color) {
            return std::vector<PropertyWrite>{{{"alarm",SceneProperty::Red},color[0]},
                                              {{"alarm",SceneProperty::Green},color[1]},
                                              {{"alarm",SceneProperty::Blue},color[2]}};
        };
        Require(behaviors_.Register(Require(MakeEventBehavior("thermal",{
            {"normal",indicator(navy),{{"hot","alert"}}},
            {"alert",indicator(Temperatures.High),{{"cool","normal"}}}
        }))));
        Require(behaviors_.Start());
    }

public:
    lv::Timeline clock{Trace(),lv::TrackInterpolation::Linear};
    std::vector<lv::ObjectId> racks;
    std::array<lv::ObjectId,6> bars{},outlets{};
    std::size_t selected=1,hottest=0;
    double temperature=0,power=0,maximum=0;
    std::string label;
    bool Alert() const { return scene_.GetMaterial(alarm_,0).BaseColor==Temperatures.High; }
    float FanAngle() const {
        auto q=scene_.GetObject(fans_[1]).LocalTransform.Rotation;
        return 2*std::atan2(q.Y,q.W);
    }
    explicit Room(lv::Scene& scene,bool dense=false) : scene_(scene),selection_(scene),behaviors_(scene) {
        Build(dense);
        clock.AddTrack("cameraX",{{0,2.65},{4,-1.8},{8,2.6}},lv::TrackInterpolation::SmoothStep);
        bindings_.CameraPosition[0]="cameraX";
        bindings_.SampleSimulation=[this](double t) {
            // Absolute rotor phase avoids integrating through a seek.
            for (std::size_t i=0;i<6;++i)
                scene_.SetTransform(fans_[i],{{0,FanY,0},studio::Rotate({0,1,0},FanPhase(i,t))});
        };
        bindings_.UpdateUi=[this](const lv::TimelineFrame& f) {
            selected=1;
            if (auto it=f.Latest.find("pick");it!=f.Latest.end()) {
                for (std::size_t i=0;i<6;++i) if (it->second.ObjectKey==Name(i)) selected=i;
            }
            temperature=f.Values.at("temp"+Name(selected));
            power=f.Values.at("power"+Name(selected));
            label="RACK  "+Name(selected)+"     /     "+(temperature>=36 ? "ALERT" : "NORMAL")+
                  "\n"+lv::FormatDataLabel(temperature,"C")+"     "+lv::FormatDataLabel(power/1000,"kW",2);
        };
        Apply(clock.Sample());
    }
    void Apply(const lv::TimelineFrame& f) {
        Require(lv::ApplyTimelineFrame(scene_,f,bindings_));
        for (std::size_t i=0;i<6;++i) {
            const double sample=f.Values.at("temp"+Name(i));
            if (!i || sample>maximum) { hottest=i; maximum=sample; }
            const auto color=lv::MapColor(sample,Temperatures);
            const auto height=.16f+float(sample-Temperatures.Minimum)*.044f;
            scene_.SetTransform(outlets[i],{{0,OutletY-FanY,0},{},{1,height,1}});
            for (auto id:{bands_[i],bars[i],outlets[i]}) {
                auto finish=scene_.GetMaterial(id,0);
                if (finish.BaseColor==color) continue;
                finish.BaseColor=color;
                scene_.SetMaterial(id,0,finish);
            }
        }
        // Selection is independent of the thermal peak. Both follow their own
        // rack's transform even after a pick, edited layout or backward seek.
        if (scene_.GetObject(marker_).Parent!=racks[selected]) scene_.SetParent(marker_,racks[selected]);
        if (scene_.GetObject(alarm_).Parent!=racks[hottest]) scene_.SetParent(alarm_,racks[hottest]);
        const bool hot=maximum>=36;
        if (hot!=Alert()) Require(behaviors_.Post({hot?"hot":"cool",Name(hottest)}));
        Require(behaviors_.Tick(0));
        const auto origin=scene_.GetWorldTransform(outlets[hottest]).TransformPoint({});
        const auto color=scene_.GetMaterial(outlets[hottest],0).BaseColor;
        scene_.PointLights.back()={{origin.X,origin.Y+.26f,origin.Z},{color[0],color[1],color[2]},
                                  hot ? .7f : .13f,1.15f};
    }
    bool Pick(const lv::Ray& ray) {
        if (!selection_.Pick(ray) || selection_.Objects().empty()) return false;
        auto id=selection_.Objects().front();
        while (scene_.GetObject(id).Parent) id=scene_.GetObject(id).Parent;
        if (std::ranges::find(racks,id)==racks.end() || clock.Inputs().size()>=lv::MaxTimelineInputs) return false;
        clock.Record({"pick",scene_.GetObject(id).UserKey,1});
        Apply(clock.Sample());
        return true;
    }
};
} // namespace datacenter
