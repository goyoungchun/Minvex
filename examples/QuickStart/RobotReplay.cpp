#include "../ExampleQuality.h"
#include <minvex/RobotReplay.h>
#include <minvex/Viewer.h>
#include "SkinningScene.h"
#include "../Equipment/EquipmentScene.h"
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <iomanip>
#include <sstream>

namespace {
template<class T> T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message); }
    return std::move(result).Value();
}
std::string Display(double value) {
    std::ostringstream out;
    out<<std::fixed<<std::setprecision(2)<<value;
    return out.str();
}

lv::ObjectId AddEquipment(lv::Scene& scene) {
    const auto id=skinning::AddArm(scene);
    auto arm=std::make_shared<lv::ModelAsset>(*scene.GetObject(id).Model);
    lv::MeshData links,hardware,base;
    equipment::Cube(links,{.51f,0,0},{.87f,.20f,.24f});
    equipment::Cube(links,{1.43f,0,0},{.76f,.16f,.19f},1);
    equipment::Cube(hardware,{0,0,0},{.27f,.27f,.32f});
    equipment::Cube(hardware,{1,0,0},{.25f,.25f,.29f},1);
    equipment::Cube(hardware,{1.84f,0,0},{.16f,.23f,.26f},1);
    equipment::Cube(hardware,{1.98f,-.075f,0},{.18f,.045f,.20f},1);
    equipment::Cube(hardware,{1.98f,.075f,0},{.18f,.045f,.20f},1);
    arm->ModelBounds={{-.135f,-.135f,-.16f},{2.07f,.135f,.16f}};
    arm->Meshes[0]={"Equipment links",{{std::move(links),0,true},{std::move(hardware),1,true}}};
    arm->Materials.resize(2);
    arm->Materials[0].Shading=arm->Materials[1].Shading=lv::ShadingModel::Pbr;
    arm->Materials[0].BaseColor={.85f,.29f,.05f,1};
    arm->Materials[0].MetallicFactor=.15f;
    arm->Materials[0].RoughnessFactor=.35f;
    arm->Materials[1].BaseColor={.10f,.13f,.17f,1};
    arm->Materials[1].MetallicFactor=.62f;
    arm->Materials[1].RoughnessFactor=.4f;
    lv::ValidateModel(*arm);
    scene.SetModel(id,std::move(arm));
    equipment::Cube(base,{0,-.24f,0},{.54f,.25f,.50f});
    scene.AddModel(equipment::Rigid("Equipment base",std::move(base),{.19f,.23f,.28f,1}));
    scene.SetEnvironmentLighting({.Studio=true});
    scene.MainCamera.Target={.65f,.65f,0};
    scene.MainCamera.Position={1.5f,1.15f,4};
    scene.MainCamera.OrthographicHeight=2.9f;
    return id;
}

class ReplayPanel {
public:
    ReplayPanel(lv::Viewer& viewer,lv::RobotReplay& replay) : viewer_(viewer),replay_(replay) {
        lv::UiElement panel;
        panel.Kind=lv::UiKind::Panel;
        panel.Layout.AnchorX=panel.Layout.PivotX=1;
        panel.Layout.X=-14;panel.Layout.Y=14;
        panel.Layout.Width=302;panel.Layout.Height=430;
        panel.Container.Flow=lv::UiFlow::Column;panel.Container.Overflow=lv::UiOverflow::Scroll;
        panel.Container.Padding.fill(12);
        panel.Normal.Fill.fill({.05f,.08f,.11f,.96f});
        panel_=Require(viewer_.GetUi().Add(panel));
        Label("Equipment Replay",22);
        clock_=Label("");
        auto row=Row();
        for (std::size_t i=0;i<ticks_.size();++i) { ticks_[i]=Button(row,std::to_string(i*25)+"%"); }
        row=Row();
        back_=Button(row,"-1 s");play_=Button(row,"Play");ahead_=Button(row,"+1 s");
        row=Row();
        auto time=Control(row,lv::UiKind::NumberInput,"Seconds");
        time.Number=lv::UiNumberInput{.InitialValue=0,.Minimum=0,.Maximum=replay_.Duration(),.Unit="s"};
        input_=Require(viewer_.GetUi().Add(time));
        seek_=Button(row,"Go to time");
        row=Row();
        previous_=Button(row,"Previous event");next_=Button(row,"Next event");
        event_=Label("");
        sensors_=Label("");
        UpdateText();
    }
    void Resize(int width,int height) {
        if (width<=0 || height<=0) { return; }
        auto& ui=viewer_.GetUi();
        auto panel=Require(ui.Get(panel_));
        const float w=std::clamp(width*.36f,165.f,302.f),h=std::clamp(height-28.f,50.f,430.f);
        if (panel.Layout.Width!=w || panel.Layout.Height!=h) {
            panel.Layout.Width=w;panel.Layout.Height=h;
            Require(ui.Set(panel_,panel));
        }
    }
    void Update(double delta) {
        for (const auto button:Require(viewer_.GetUi().PollActivations())) {
            if (button==play_) {
                if (!playing_ && replay_.Time()>=replay_.Duration()) { replay_.Seek(0); }
                playing_=!playing_;
                selectedEvent_.reset();
            } else if (button==back_ || button==ahead_) {
                Jump(replay_.Time()+(button==back_ ? -1 : 1));
            } else if (button==seek_) {
                if (const auto value=Require(viewer_.GetUi().GetNumberInput(input_)).Value) {
                    Jump(*value);
                }
            } else if (button==previous_ || button==next_) {
                MoveEvent(button==next_);
            } else if (const auto tick=std::ranges::find(ticks_,button);tick!=ticks_.end()) {
                Jump(replay_.Duration()*double(tick-ticks_.begin())/double(ticks_.size()-1));
            }
        }
        if (playing_) {
            replay_.Seek(replay_.Time()+delta);
            if (replay_.Time()>=replay_.Duration()) { playing_=false; }
        }
        UpdateText();
    }
private:
    void Jump(double time) {
        playing_=false;
        selectedEvent_.reset();
        replay_.Seek(time);
    }
    lv::UiElement Control(lv::UiId parent,lv::UiKind kind,std::string text) {
        lv::UiElement item;
        item.Kind=kind;item.Parent=parent;item.Text=std::move(text);
        item.Layout.WidthSizing=lv::UiSizing::Fill;
        item.Layout.HeightSizing=kind==lv::UiKind::Text ? lv::UiSizing::Hug : lv::UiSizing::Fill;
        item.Typography.Padding={4,3,4,3};item.Typography.Size=14;
        item.BlocksInput=kind!=lv::UiKind::Text;
        if (item.BlocksInput) {
            item.Normal.Fill.fill({.14f,.27f,.36f,1});item.Normal.Radius.fill(5);
        }
        return item;
    }
    lv::UiId Label(std::string text,float size=15) {
        auto item=Control(panel_,lv::UiKind::Text,std::move(text));
        item.Typography.Size=size;
        return Require(viewer_.GetUi().Add(item));
    }
    lv::UiId Row() {
        lv::UiElement row;
        row.Kind=lv::UiKind::Panel;row.Parent=panel_;row.Container.Flow=lv::UiFlow::Row;
        row.Layout.WidthSizing=lv::UiSizing::Fill;row.Layout.Height=35;
        return Require(viewer_.GetUi().Add(row));
    }
    lv::UiId Button(lv::UiId parent,std::string text) {
        auto item=Control(parent,lv::UiKind::Button,std::move(text));
        item.Typography.Horizontal=lv::UiAlign::Center;
        return Require(viewer_.GetUi().Add(item));
    }
    void MoveEvent(bool next) {
        const auto& list=replay_.Recording().Events;
        if (list.empty()) { return; }
        std::size_t index=0;
        if (selectedEvent_) {
            if (next && *selectedEvent_+1<list.size()) { index=*selectedEvent_+1; }
            else if (!next && *selectedEvent_>0) { index=*selectedEvent_-1; }
            else { return; }
        } else if (next) {
            const auto active=replay_.ActiveEvent();
            if (active && *active+1>=list.size()) { return; }
            index=active ? *active+1 : 0;
        } else {
            const auto found=std::ranges::lower_bound(list,replay_.Time(),{},&lv::ReplayEvent::Time);
            if (found==list.begin()) { return; }
            index=static_cast<std::size_t>(found-list.begin()-1);
        }
        playing_=false;
        const auto target=replay_.SeekEvent(index);
        selectedEvent_=index;
        if (target) { Require(viewer_.FrameObject(target)); }
    }
    void UpdateText() {
        auto& ui=viewer_.GetUi();
        Require(ui.SetRuntimeText(clock_,Display(replay_.Time())+" / "+Display(replay_.Duration())+" s"));
        Require(ui.SetRuntimeText(play_,playing_ ? "Pause" : "Play"));
        const auto event=selectedEvent_ ? selectedEvent_ : replay_.ActiveEvent();
        Require(ui.SetRuntimeText(event_,event ? replay_.Recording().Events[*event].Label : "No event at this time"));
        const auto& channels=replay_.Recording().Sensors;
        const auto values=replay_.Sensors();
        std::string text;
        for (std::size_t i=0;i<channels.size();++i) {
            text+=channels[i].Name+"  "+Display(values[i])+" "+channels[i].Unit+"\n";
            if (i==11 && channels.size()>12) { text+=std::to_string(channels.size()-12)+" more channels";break; }
        }
        Require(ui.SetRuntimeText(sensors_,text));
    }
    lv::Viewer& viewer_;
    lv::RobotReplay& replay_;
    bool playing_=false;
    std::optional<std::size_t> selectedEvent_;
    std::array<lv::UiId,5> ticks_{};
    lv::UiId panel_{},clock_{},input_{},event_{},sensors_{},seek_{},back_{},play_{},ahead_{},previous_{},next_{};
};

int Run(std::span<const std::filesystem::path> args) {
    std::filesystem::path file,model;
    lv::ViewerRunOptions run;
    run.AdvanceAnimations=false;
    for (std::size_t i=0;i<args.size();++i) {
        if (args[i]=="--help") { std::puts("Usage: minvex_robot_replay recording.mvxreplay.json [--model arm.glb] [--frames N]");return 0; }
        if (args[i]=="--model" && i+1<args.size()) { model=args[++i]; }
        else if (args[i]=="--frames" && i+1<args.size()) {
            const auto number=args[++i].string();
            const auto [end,error]=std::from_chars(number.data(),number.data()+number.size(),run.FrameLimit);
            if (error!=std::errc{} || end!=number.data()+number.size()) { throw std::invalid_argument("Invalid frame limit."); }
        } else if (file.empty() && !args[i].native().starts_with(std::filesystem::path("--").native())) { file=args[i]; }
        else { throw std::invalid_argument("Unknown argument. See --help."); }
    }
    if (file.empty()) { throw std::invalid_argument("Provide a replay recording."); }
    auto recording=Require(lv::LoadRobotRecording(file));
    lv::ViewerOptions options;
    options.Title="Minvex Equipment Replay";
    options.Quality=minvex_examples::Quality(lv::QualityPreset::Low);
    lv::Viewer viewer(options);
    auto& scene=viewer.GetScene();
    const auto arm=model.empty() ? AddEquipment(scene) : Require(viewer.AddModel(model));
    scene.SetUserKey(arm,"arm");
    lv::RobotReplay replay(scene,std::move(recording));
    if (!model.empty()) { Require(viewer.FrameScene()); }
    ReplayPanel panel(viewer,replay);
    run.OnFrame=[&](lv::Viewer&,const lv::ViewerFrameInfo& frame){panel.Update(frame.DeltaTimeSeconds);};
    run.OnInput=[&](lv::Viewer&,const lv::ViewerInputEvent& input){
        if (input.Type==lv::ViewerInputType::Resized) { panel.Resize(input.Width,input.Height); }
        return false;
    };
    Require(viewer.Run(run));
    return 0;
}
}
#if defined(_WIN32)
int wmain(int argc,wchar_t** argv) {
#else
int main(int argc,char** argv) {
#endif
    try { return Run(std::vector<std::filesystem::path>(argv+1,argv+argc)); }
    catch (const std::exception& error) { std::fprintf(stderr,"%s\n",error.what());return 1; }
}
