#include "RouteScene.h"

#include <charconv>
#include <cstdio>

namespace {
template<class T> T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message); }
    return std::move(result).Value();
}
void Check(bool success,const char* message) {
    if (!success) { throw std::runtime_error(message); }
}

class Dispatch {
    lv::Viewer& viewer_;
    lv::Scene& scene_;
    route::RouteScene level_;
    lv::UiId status_{},play_{},gate_{},bypass_{},map_{},reset_{};
    bool moving_=false,top_=false,selecting_=false;
    float pressX_=0,pressY_=0;
    const char* notice_="";

    lv::UiId Widget(lv::UiLayout layout,const char* text,float size,bool button=false,bool accent=false) {
        lv::UiElement item;
        item.Kind=button ? lv::UiKind::Button : lv::UiKind::Text;
        item.Text=text;
        item.Layout=layout;
        item.Typography.Size=size;
        item.Typography.Weight=button ? 600 : 500;
        item.Typography.Padding={8,3,5,3};
        item.Normal.Radius.fill(7);
        item.BlocksInput=button;
        if (button) {
            item.Normal.Fill.fill({.031f,.066f,.103f,.97f});
            if (accent) { item.Normal.Fill.fill({.25f,.94f,.79f,1}); item.Normal.Text={.018f,.08f,.109f,1}; }
            item.Hover=item.Normal;
            item.Hover->Fill.fill(accent ? lv::UiColor{.54f,1,.91f,1} : lv::UiColor{.12f,.24f,.31f,1});
        }
        return Require(viewer_.GetUi().Add(item));
    }
    void Activate(lv::UiId id) {
        notice_="";
        if (id==play_) {
            if (level_.State().Status==lv::AgentStatus::Arrived) { level_.Restart(scene_); }
            moving_=!moving_;
        }
        if (id==gate_ || id==bypass_) {
            const auto index=id==gate_ ? 0u : 1u;
            if (!level_.SetGate(scene_,!level_.Closed(index),index)) { notice_="Gate occupied"; }
        }
        if (id==map_) { top_=!top_; Require(viewer_.SetCamera(route::Camera(top_))); }
        if (id==reset_) {
            moving_=top_=false;
            Require(viewer_.SetCamera(route::Camera()));
            level_.Reset(scene_);
        }
    }
    void Tick(double seconds) {
        if (moving_) {
            level_.Advance(scene_,seconds);
            if (level_.State().Status==lv::AgentStatus::Arrived) { moving_=false; }
        }
    }
    void Readout() {
        auto& ui=viewer_.GetUi();
        const auto state=level_.State();
        const bool done=state.Status==lv::AgentStatus::Arrived;
        const auto caption=done ? "Arrived" : level_.Path().empty() ? "No route" : moving_ ? "In transit" : "Ready";
        char label[150];
        if (!done && level_.Path().empty()) {
            std::snprintf(label,sizeof(label),"%s\nOpen a gate or\nchange the goal",*notice_ ? notice_ : caption);
        } else {
            std::snprintf(label,sizeof(label),"%s\n%.2f m left\n%.1f m/s",*notice_ ? notice_ : caption,
                          level_.Distance(),moving_ ? state.Speed : 0.f);
        }
        Require(ui.SetRuntimeText(status_,label));
        Require(ui.SetRuntimeText(play_,done ? "Space   Replay" : moving_ ? "Space   Pause" : "Space   Dispatch"));
        Require(ui.SetRuntimeText(gate_,level_.Closed() ? "G   Open gate" : "G   Close gate"));
        Require(ui.SetRuntimeText(bypass_,level_.Closed(1) ? "B   Open bypass" : "B   Close bypass"));
        Require(ui.SetRuntimeText(map_,top_ ? "O   Port view" : "O   Top view"));
    }

public:
    explicit Dispatch(lv::Viewer& viewer) : viewer_(viewer),scene_(viewer.GetScene()) {
        level_.Build(scene_);
        Widget({14,12,215,32},"PORT   /   A*",18);
        status_=Widget({14,47,160,82},"",16);
        play_=Widget({16,153,148,39},"",14,true,true);
        gate_=Widget({16,200,148,39},"",14,true);
        bypass_=Widget({16,247,148,39},"",14,true);
        map_=Widget({16,294,148,39},"",14,true);
        reset_=Widget({16,341,148,39},"R   Reset",14,true);
        Widget({14,400,177,67},"Click   Destination\nShift+click   Start",14);
        Readout();
    }
    bool Input(const lv::ViewerInputEvent& e) {
        using enum lv::ViewerInputType;
        using enum lv::ViewerKey;
        if (e.Type==KeyDown && !e.Repeat && !e.Shortcut) {
            switch (e.Key) {
                case Space: Activate(play_); return true;
                case G: Activate(gate_); return true;
                case B: Activate(bypass_); return true;
                case O: Activate(map_); return true;
                case R: Activate(reset_); return true;
                default: break;
            }
        }
        if (e.Type==FocusLost) { selecting_=false; }
        if (e.Button!=lv::ViewerMouseButton::Left) { return false; }
        if (e.Type==MouseDown && Require(viewer_.PickSurface(e.X,e.Y,level_.Floor()))) {
            Require(viewer_.CapturePointer(e.Button));
            selecting_=true;
            pressX_=e.X;
            pressY_=e.Y;
            return true;
        }
        if (e.Type==MouseUp && selecting_) {
            selecting_=false;
            if (std::hypot(pressX_-e.X,pressY_-e.Y)<=5) {
                const auto hit=Require(viewer_.PickSurface(e.X,e.Y,level_.Floor()));
                if (hit) { notice_=level_.Select(scene_,hit->Position,e.Shift) ? "" : "Cell occupied"; }
            }
            return true;
        }
        return false;
    }
    void Frame(const lv::ViewerFrameInfo& frame,bool exercise) {
        for (auto id:Require(viewer_.GetUi().PollActivations())) { Activate(id); }
        if (exercise) { Exercise(frame.FrameNumber); }
        else { Tick(std::min(.2,frame.DeltaTimeSeconds)); }
        Readout();
    }

private:
    void Exercise(std::uint64_t frame) {
        using enum lv::ViewerKey;
        const auto key=[&](lv::ViewerKey code) {
            lv::ViewerInputEvent e;
            e.Type=lv::ViewerInputType::KeyDown;
            e.Key=code;
            Require(viewer_.ProcessInput(e));
            e.Type=lv::ViewerInputType::KeyUp;
            Require(viewer_.ProcessInput(e));
        };
        const auto click=[&](lv::Vec3 location,bool shift) {
            const auto pixel=Require(viewer_.WorldToScreen(location));
            lv::ViewerInputEvent e;
            e.Type=lv::ViewerInputType::MouseDown;
            e.Button=lv::ViewerMouseButton::Left;
            e.X=pixel.X;
            e.Y=pixel.Y;
            e.Shift=shift;
            Require(viewer_.ProcessInput(e));
            e.Type=lv::ViewerInputType::MouseUp;
            Require(viewer_.ProcessInput(e));
        };
        switch (frame) {
        case 0:
            Check(std::abs(level_.Distance()-17.65685)<.001,"Unexpected initial route.");
            key(Space);
            Tick(1);
            Check(std::abs(level_.State().Position.X+5)<.001,"Expected three metres in one second.");
            break;
        case 1: {
            const auto old=level_.State().Position;
            key(G);
            Tick(1./60);
            const auto now=level_.State();
            Check(now.LastPlanReason==lv::AgentReason::SolidBlocked && old.X==now.Position.X && old.Z==now.Position.Z,
                  "Closing the gate must hold the carrier while it replans.");
            auto p=now.Position;
            for (const auto q:level_.Path()) {
                Check(!level_.Grid().Trace(p,q,route::Radius),"The detour intersects freight.");
                p=q;
            }
            Check(std::abs(level_.Distance()-18.07107)<.002,"Unexpected detour length.");
            break;
        }
        case 2:
            key(B);
            Tick(.2);
            Check(level_.State().Status==lv::AgentStatus::Unreachable && level_.Path().empty(),
                  "Both barriers must prevent delivery.");
            break;
        case 3:
            key(B);
            Tick(8);
            Check(level_.State().Status==lv::AgentStatus::Arrived && !moving_,"Opening the bypass must resume delivery.");
            break;
        case 4:
            key(O);
            click({-7,0,0},true);
            click({6,0,-1},false);
            Check(top_ && level_.State().Position.X==-7 && level_.State().Goal && level_.State().Goal->X==6,
                  "Screen picks must set both endpoints.");
            click({0,0,2},false);
            Check(level_.State().Goal && level_.State().Goal->X==6 && *notice_,"An occupied cell must not replace a valid destination.");
            break;
        case 5: {
            key(R);
            const auto info=Require(viewer_.GetRenderDebugInfo());
            Check(!top_ && !moving_ && !level_.Closed() && !level_.Closed(1) &&
                  std::abs(level_.Distance()-17.65685)<.001,"Reset did not restore the original route.");
            for (const auto name:{"Scene","UI overlay"}) {
                Check(std::ranges::any_of(info.Passes,[&](const auto& pass){return pass.Name==name && pass.DrawCalls>0;}),
                      "Missing route scene or UI draw calls.");
            }
            break;
        }
        }
    }
};
} // namespace

int main(int argc,char** argv) try {
    lv::ViewerRunOptions run;
    const bool exercise=argc==2 && std::string_view(argv[1])=="--exercise";
    if (exercise) { run.FrameLimit=6; }
    else if (argc==3 && std::string_view(argv[1])=="--frames") {
        const std::string_view count(argv[2]);
        const auto [end,error]=std::from_chars(count.data(),count.data()+count.size(),run.FrameLimit);
        Check(error==std::errc{} && end==count.data()+count.size() && run.FrameLimit>0,"Invalid frame count.");
    } else if (argc!=1) { throw std::invalid_argument("Usage: minvex_route [--frames N | --exercise]"); }
    lv::Viewer viewer(route::Options());
    Dispatch port(viewer);
    std::uint64_t frames=0;
    run.OnInput=[&](lv::Viewer&,const lv::ViewerInputEvent& e){return port.Input(e);};
    run.OnFrame=[&](lv::Viewer&,const lv::ViewerFrameInfo& frame){port.Frame(frame,exercise); ++frames;};
    Require(viewer.Run(run));
    if (exercise) {
        Check(frames==run.FrameLimit,"Route exercise ended prematurely.");
        std::puts("Verified 17.657 m route, detour, blocked state, arrival, endpoint selection and reset.");
    }
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 1;
}
