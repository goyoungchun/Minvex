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
inline constexpr lv::ColorScale Temperatures{20,42};
inline constexpr float Pitch=1.42f;
inline std::string Name(std::size_t i) { return std::string(1,char('A'+i)); }

// Synthetic load trace in watts and degrees Celsius. B is the hottest rack.
inline lv::DataRecording Trace() {
    constexpr double watts[][6]={{1200,1400,900,1150,1800,1050},
                                  {3100,4800,3800,2150,1500,3300},
                                  {1650,2000,1750,1250,1300,1800}};
    constexpr double temp[][6]={{21,22,20,22,25,21},{31,42,34,28,24,32},{24,26,25,23,22,24}};
    lv::DataRecording recording;
    for (int k=0;k<3;++k) {
        lv::DataSample sample{4.*k,{}};
        for (std::size_t i=0;i<6;++i) {
            sample.Values["power"+Name(i)]=watts[k][i];
            sample.Values["temp"+Name(i)]=temp[k][i];
        }
        recording.push_back(std::move(sample));
    }
    return recording;
}

class Room {
    lv::Scene& scene_;
    lv::SceneSelection selection_;
    lv::PluginRegistry behaviors_;
    lv::TimelineBindings bindings_;
    std::array<lv::ObjectId,6> bands_{},fans_{};
    lv::ObjectId marker_{},alarm_{};

    void Build() {
        using namespace lv;
        using studio::Color;
        studio::Lighting(scene_);
        scene_.MainCamera.Position={3.8f,4.6f,10.6f};
        scene_.MainCamera.Target={0,-.05f,.25f};
        scene_.MainCamera.VerticalFovRadians=.61f;
        studio::Backdrop(scene_,{0,-1.8f,0},15);
        constexpr Color navy{.014f,.026f,.048f,1}, shell{.08f,.13f,.20f,1},
            silver{.33f,.45f,.55f,1}, ice{.42f,.91f,1,1}, black{.004f,.008f,.018f,1};
        studio::Parts deck;
        deck.Box({0,-1.65f,0},{9.38f,.29f,3.46f},navy,.11f,.54f);
        deck.Box({0,-1.47f,0},{9.21f,.1f,3.3f},shell,.04f,.43f);
        for (int i=0;i<6;++i) {
            const auto x=Pitch*(i-2.5f);
            deck.Box({x,-1.36f,0},{1.34f,.12f,2.83f},black,.04f);
            for (int j=0;j<=i;++j)
                deck.Box({x+.085f*(j-i*.5f),-1.635f,1.733f},{.045f,.065f,.012f},ice);
        }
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
            cabinet.Box({-.08f,y,.857f},{.865f,.177f,.062f},shell,.013f,.32f);
            for (int j=0;j<5;++j)
                cabinet.Box({-.313f+.116f*j,y,.894f},{.099f,.103f,.016f},black,.004f);
            cabinet.Box({-.438f,y,.896f},{.037f,.103f,.02f},silver,.006f);
            cabinet.Box({.264f,y,.896f},{.047f,.027f,.02f},ice);
            cabinet.Box({.442f,y,.85f},{.13f,.012f,.024f},silver);
        }
        cabinet.Cylinder({0,1.303f,0},.477f,.018f,black);
        cabinet.Cylinder({0,1.323f,0},.48f,.035f,silver,.62f,.35f,{},.009f,.434f);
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
        lit.Unlit=true;
        auto band=MakeGeometryModel(MakeBox({1.015f,.109f,.035f}),lit);
        const double sample[]={1};
        ColorScale white;
        white.High={1,1,1,1};
        auto bar=MakeGeometryModel(*MakeBarChart(sample,white,1,.05f,.11f),lit);
        for (std::size_t i=0;i<6;++i) {
            const auto key=Name(i);
            auto id=racks[i];
            scene_.SetUserKey(id,key);
            scene_.SetName(id,"Rack "+key);
            bands_[i]=scene_.AddModel(band,{{0,1.086f,.874f}},id);
            bars[i]=scene_.AddModel(bar,{{.385f,-1.115f,.896f}},id);
            scene_.SetUserKey(bars[i],"bar"+key);
            bindings_.Objects.push_back({"power"+key,{"bar"+key,SceneProperty::ScaleY},.00025});
            fans_[i]=i ? scene_.AddModel(scene_.GetObject(fans_[0]).Model,{},id) : rotor.Add(scene_,"Fan",id);
        }
        lit.BaseColor={.87f,.99f,1,1};
        marker_=scene_.AddModel(MakeGeometryModel(MakeBox({1.08f,.025f,.13f}),lit));
        lit.BaseColor=Temperatures.High;
        alarm_=scene_.AddModel(MakeGeometryModel(MakeBox({1.25f,.075f,.32f}),lit),{{0,-1.256f,1.157f}},racks[1]);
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
    std::array<lv::ObjectId,6> bars{};
    std::size_t selected=1;
    double temperature=0,power=0;
    std::string label;
    bool Alert() const { return scene_.GetMaterial(alarm_,0).BaseColor==Temperatures.High; }
    float FanAngle() const {
        auto q=scene_.GetObject(fans_[1]).LocalTransform.Rotation;
        return 2*std::atan2(q.Y,q.W);
    }
    explicit Room(lv::Scene& scene) : scene_(scene),selection_(scene),behaviors_(scene) {
        Build();
        clock.AddTrack("cameraX",{{0,3.8},{4,-1.8},{8,2.6}},lv::TrackInterpolation::SmoothStep);
        bindings_.CameraPosition[0]="cameraX";
        bindings_.SampleSimulation=[this](double t) {
            // Absolute rotor phase avoids integrating through a seek.
            for (std::size_t i=0;i<6;++i)
                scene_.SetTransform(fans_[i],{{0,1.332f,0},studio::Rotate({0,1,0},float((3.+.3*i)*t))});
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
            auto color=lv::MapColor(f.Values.at("temp"+Name(i)),Temperatures);
            for (auto id:{bands_[i],bars[i]}) {
                auto finish=scene_.GetMaterial(id,0);
                finish.BaseColor=color;
                scene_.SetMaterial(id,0,finish);
            }
        }
        const bool hot=f.Values.at("tempB")>=36;
        if (hot!=Alert()) Require(behaviors_.Post({hot?"hot":"cool","B"}));
        Require(behaviors_.Tick(0));
        scene_.SetTransform(marker_,{{(float(selected)-2.5f)*Pitch,-1.278f,1.53f}});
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
