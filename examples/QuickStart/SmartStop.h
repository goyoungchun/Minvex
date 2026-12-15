#pragma once
#include "LabScene.h"
#include "LiveGraph.h"
#include "TemperatureFeed.h"
#include <minvex/Rules.h>
#include <optional>

namespace stop {
template<class T> T Require(lv::Result<T> result) {
    if (!result) throw std::runtime_error(result.Error().Message);
    return std::move(result).Value();
}

// The housing faces the curb camera. One shared segment mesh keeps the GPU
// allocation stable even as the displayed number and the warning change.
class Display {
    lv::ObjectId lamp_{};
    lv::ObjectId alert_{};
    std::array<lv::ObjectId,22> segments_{};
    static void Light(lv::Scene& scene, lv::ObjectId id, lv::Vec3 color, float strength) {
        auto material = scene.GetMaterial(id,0);
        material.EmissiveFactor = color;
        material.EmissiveStrength = strength;
        scene.SetMaterial(id,0,material);
    }
public:
    void Build(lv::Scene& scene) {
        using namespace studio;
        const Color dark{.009f,.015f,.024f,1};
        const Color rim{.095f,.126f,.16f,1};
        Parts panel;
        panel.Box({0,0,0},{1.44f,.56f,.155f},rim,.04f,.7f);
        panel.Box({0,0,.079f},{1.36f,.486f,.025f},dark,.011f);
        for (float x : {-.10f,.46f}) panel.Box({x,-.315f,0},{.079f,.143f,.083f},rim,.012f,.65f);
        // A degree mark and an open C.
        const Color white{.81f,.93f,1,1};
        for (float y : {-.147f,.147f}) panel.Box({.489f,y,.097f},{.145f,.033f,.011f},white);
        panel.Box({.43f,0,.097f},{.03f,.29f,.011f},white);
        for (float offset : {-.03f,.03f}) {
            panel.Box({.333f,.12f+offset,.097f},{.076f,.016f,.011f},white);
            panel.Box({.333f+offset,.12f,.097f},{.016f,.062f,.011f},white);
        }
        const auto body=panel.Add(scene,"Platform thermometer",lv::NoObject,
            {{-10.91f,2.99f,4.84f},Rotate({0,1,0},-Pi/2)});
        scene.SetUserKey(body,"stop.temperature");
        // Keep a second, non-colour cue in the scene even when the HUD is hidden.
        Parts alert;
        alert.Box({0,0,0},{1.44f,.37f,.13f},rim,.032f,.7f);
        alert.Box({0,0,.069f},{1.36f,.31f,.022f},{.6f,.006f,.008f,1},.01f);
        auto stroke=[&](float x,float y,float w,float h) {
            alert.Box({x,y,.085f},{w,h,.01f},white);
        };
        stroke(-.534f,.04f,.056f,.145f);
        stroke(-.534f,-.086f,.056f,.05f);
        for (float x : {-.264f,.495f}) {
            for (float dx : {-.078f,.078f}) stroke(x+dx,0,.04f,.22f);
            stroke(x,0,.12f,.04f);
        }
        stroke(-.039f,0,.04f,.22f);
        for (float y : {-.09f,.09f}) {
            stroke(-.039f,y,.12f,.04f);
            stroke(.2f,y,.18f,.04f);
        }
        stroke(.11f,0,.04f,.22f);
        stroke(.28f,-.047f,.04f,.126f);
        stroke(.234f,0,.092f,.04f);
        alert_=alert.Add(scene,"High temperature alert",body,{{0,.462f,.025f}});
        scene.SetUserKey(alert_,"stop.high");
        for (int i : {1,2}) {
            auto m=scene.GetMaterial(alert_,i);
            m.EmissiveFactor=i==1?lv::Vec3{1,.005f,.006f}:lv::Vec3{1,1,1};
            m.EmissiveStrength=i==1?1.05f:2.6f;
            scene.SetMaterial(alert_,i,m);
        }
        scene.SetVisible(alert_,false);
        Parts segment;
        segment.Box({},{1,1,1},dark,.1f);
        lamp_=segment.Add(scene,"Heat warning",body,{{-.538f,0,.105f},{},{.112f,.33f,.025f}});
        scene.SetUserKey(lamp_,"stop.warning");
        const auto mesh=scene.GetObject(lamp_).Model;
        for (int i=0;i<3;++i) {
            const float x=-.305f+.206f*i+(i==2?.043f:0);
            const float a=.073f;
            const lv::Vec3 positions[]={{x,2*a,0},{x+a,a,0},{x+a,-a,0},{x,-2*a,0},
                                        {x-a,-a,0},{x-a,a,0},{x,0,0}};
            for (int j=0;j<7;++j) {
                const bool horizontal=j==0 || j==3 || j==6;
                auto p=positions[j];
                p.Z=.106f;
                segments_[7*i+j]=scene.AddModel(mesh,{p,{},horizontal?
                    lv::Vec3{.131f,.029f,.016f}:lv::Vec3{.029f,.122f,.016f}},body);
            }
        }
        segments_.back()=scene.AddModel(mesh,{{.027f,-.145f,.106f},{},{.032f,.032f,.016f}},body);
    }
    void Show(lv::Scene& scene, lv::RuleState state, double temp) const {
        const bool stale=state==lv::RuleState::Unknown, hot=state==lv::RuleState::Warning;
        const lv::Vec3 color=stale?lv::Vec3{1,.48f,.035f}:hot?lv::Vec3{1,.075f,.019f}:lv::Vec3{.05f,1,.78f};
        Light(scene,lamp_,color,hot?3.f:stale?1.1f:0.f);
        scene.SetVisible(alert_,hot);
        // Three digits at the stop. The UI retains the full signed measurement.
        constexpr int masks[]{63,6,91,79,102,109,125,7,127,111};
        const int value=int(std::round(temp*10));
        const bool fits=!stale && value>=-99 && value<=999;
        for (int i=0;i<3;++i) {
            const int digit=std::abs(value)/(i==0?100:i==1?10:1)%10;
            const int mask=!fits?64:i==0 && value<0?64:i==0 && value<100?0:masks[digit];
            for (int j=0;j<7;++j)
                Light(scene,segments_[7*i+j],color,(mask&(1<<j))?1.7f:0.f);
        }
        Light(scene,segments_.back(),color,fits?1.7f:0.f);
    }
};

class Station {
    lv::Scene& scene_;
    Display display_;
    Feed feed_;
    lv::DataInbox inbox_;
    lv::DataInbox::Session session_{};
    lv::ThresholdRule rule_{{{"tempC",lv::SignalUnit::Celsius,30,30}},0,"temperature","stop.warning"};
    lv::PluginRegistry registry_;
    double evaluated_=0;
    bool live_=false;

    void Evaluate(double at) {
        evaluated_=std::max(evaluated_,at);
        const std::array signals{lv::Signal{"tempC","stop.temperature",lv::SignalUnit::Celsius,
                                            sample.TempC,sample.Time,3}};
        const auto decision=Require(rule_.Evaluate(signals,evaluated_,&registry_));
        if (decision.Changed) {
            Require(registry_.Tick(0));
            if (state!=decision.State) throw std::runtime_error("Temperature event not delivered.");
        }
    }
public:
    std::optional<lab::Junction> city;
    Reading sample{};
    lv::RuleState state=lv::RuleState::Unknown;
    std::size_t transitions=0;
    bool updated=false;
    // A single frame may consume several readings during replay or catch-up.
    std::function<void(const Reading&,bool)> OnReading;
    explicit Station(lv::Scene& scene) : scene_(scene), registry_(scene) {
        lv::Plugin sink;
        sink.Id="stop.display";
        sink.OnTick=[this](lv::Scene&,const lv::PluginFrame& frame) {
            for (auto& event:frame.Events) {
                state=static_cast<lv::RuleState>(int(event.Value));
                ++transitions;
            }
            return lv::Result<void>::Success();
        };
        Require(registry_.Register(std::move(sink)));
        Require(registry_.Start());
    }
    void Appearance(lab::StopLook look,const std::filesystem::path& pack) {
        const auto time=city?city->tick*.1+city->elapsed:0.;
        city.reset();
        scene_=lv::Scene{};
        city.emplace(scene_,look,pack);
        city->SetView(scene_,lab::Junction::View::Curb);
        city->Advance(scene_,time);
        display_.Build(scene_);
        display_.Show(scene_,state,sample.TempC);
    }
    void Open(const std::filesystem::path& path,bool live) {
        Feed next;
        next.Open(path,live);
        feed_=std::move(next);
        live_=live;
        rule_.Reset();
        session_=inbox_.Open();
        sample={};
        transitions=0;
        state=lv::RuleState::Unknown;
        evaluated_=0;
        updated=false;
        display_.Show(scene_,state,0);
    }
    double Now() const { return feed_.Now(); }
    double Age() const { return Now()-sample.Time; }
    void Poll(double elapsed) {
        const auto before=state;
        updated=false;
        const auto rows=feed_.Poll(elapsed);
        for (const auto& row : rows) {
            // Joining a live run must never play old boot sessions into the scene.
            if (live_ && !sample.Session && &row!=&rows.back()) continue;
            if (sample.Session && row.Time>=sample.Time+3) Evaluate(sample.Time+3);
            if (row.Session!=sample.Session) session_=inbox_.Open();
            Require(inbox_.Push(session_,{row.Time,{{"tempC",row.TempC}}}));
            auto batch=Require(inbox_.Drain(session_,row.Time,3));
            if (batch.Samples.size()!=1) throw std::runtime_error("Temperature inbox lost a sample.");
            const bool gap=row.Session!=sample.Session || row.Time>=sample.Time+3;
            sample=row;
            sample.TempC=batch.Samples.front().Values.at("tempC");
            updated=true;
            Evaluate(row.Time);
            if (OnReading) OnReading(sample,gap);
        }
        if (sample.Session && state!=lv::RuleState::Unknown && Age()>=3) Evaluate(Now());
        if (before!=state || updated) display_.Show(scene_,state,sample.TempC);
    }
};

inline lv::UiGraphOptions TemperatureGraphOptions() {
    lv::UiGraphOptions options{"Temperature","\xc2\xb0" "C"};
    options.MarkerRadius=2.6f;
    options.FillOpacity=.36f;
    options.BarBaseline=30;
    options.Reference=lv::UiGraphReference{30};
    options.Decimals=1;
    return options;
}
inline void BindTemperatureGraph(Station& station,studio::LiveGraph& graph) {
    graph.Open();
    station.OnReading=[&graph](const Reading& reading,bool gap) {
        graph.Push(reading.Time,reading.TempC,gap);
    };
}
} // namespace stop
