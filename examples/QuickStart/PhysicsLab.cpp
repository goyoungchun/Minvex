#include "PhysicsLab.h"

#include <charconv>
#include <cstdio>
#include <string_view>

namespace {
template<class T> T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message+"\n"+result.Error().Hint); }
    return std::move(result).Value();
}
void Check(bool ok,const char* message) {
    if (!ok) { throw std::runtime_error(message); }
}

using Key=lv::ViewerKey;
struct Command {
    Key KeyCode;
    const char* Text;
    float Width;
};
constexpr std::array Commands{
    Command{Key::Space,"Space   Run",118},Command{Key::N,"N   Tick",74},
    Command{Key::G,"G   1 g",78},Command{Key::T,"T   1x",76},Command{Key::R,"R   Reset",84},
    Command{Key::Digit1,"1   Drop",82},Command{Key::Digit2,"2   Impact",94},
    Command{Key::Digit3,"3   Friction",101},Command{Key::Home,"Home   All",98}
};

class Experiment {
    lv::Viewer& viewer_;
    physics_lab::Lab lab_;
    std::array<lv::UiId,Commands.size()> buttons_{};
    std::array<lv::UiId,5> readings_{};
    bool running_=false,slow_=false;
    using Color=lv::UiColor;
    static constexpr Color Background{.012f,.026f,.052f,.94f}, White{.90f,.94f,1,1};

    lv::UiId Add(bool button,float x,float width,const char* text,Color color,bool primary=false) {
        lv::UiElement item;
        item.Kind=button ? lv::UiKind::Button : lv::UiKind::Text;
        item.BlocksInput=button;
        item.Layout={x,button ? -14.f : 14.f,width,button ? 35.f : 39.f};
        item.Layout.AnchorX=.5f;
        if (button) { item.Layout.AnchorY=item.Layout.PivotY=1; }
        item.Text=text;
        item.Typography.Size=button ? 14.f : 15.f;
        item.Typography.Weight=600;
        item.Typography.Padding.fill(1);
        item.Typography.Wrap=false;
        item.Typography.Horizontal=lv::UiAlign::Center;
        item.Normal.Radius.fill(6);
        item.Normal.Fill.fill(primary ? Color{.43f,.94f,.86f,1} : Background);
        item.Normal.Text=primary ? Background : color;
        if (button) {
            item.Hover=item.Normal;
            item.Hover->Fill.fill(primary ? White : Color{.13f,.24f,.34f,1});
        }
        return Require(viewer_.GetUi().Add(item));
    }

    void Readout() {
        auto& ui=viewer_.GetUi();
        const auto m=lab_.Read();
        const auto label=[&](int i,const char* name,double value,const char* unit) {
            char text[64];
            if (value==0 && (i==1 || i==2)) { std::snprintf(text,sizeof text,"%s    --   s",name); }
            else { std::snprintf(text,sizeof text,"%s    %.3f %s",name,value,unit); }
            Require(ui.SetRuntimeText(readings_[i],text));
        };
        label(0,"TIME",lab_.Time(),"s");
        label(1,"DROP",m.DropTime,"s");
        label(2,"IMPACT",m.ImpactTime,"s");
        label(3,"0.10",m.SmoothTravel,"m");
        label(4,"0.50",m.RoughTravel,"m");
        const auto play=running_ ? "Space   Pause" : lab_.Time()>=physics_lab::Duration ? "Space   Replay" : "Space   Run";
        Require(ui.SetRuntimeText(buttons_[0],play));
        Require(ui.SetRuntimeText(buttons_[2],lab_.HalfGravity() ? "G   0.5 g" : "G   1 g"));
        Require(ui.SetRuntimeText(buttons_[3],slow_ ? "T   0.25x" : "T   1x"));
    }

    void Seek(double time,bool halfGravity) {
        lab_.Reset(viewer_.GetScene(),halfGravity);
        lab_.Advance(viewer_.GetScene(),time);
    }

    void CommandKey(Key key) {
        using namespace physics_lab;
        auto& scene=viewer_.GetScene();
        switch (key) {
        case Key::Space:
            if (lab_.Time()>=Duration) { lab_.Reset(scene,lab_.HalfGravity()); }
            running_=!running_;
            break;
        case Key::N:
            running_=false;
            lab_.Advance(scene,Tick);
            break;
        case Key::G: Seek(lab_.Time(),!lab_.HalfGravity()); break;
        case Key::T: slow_=!slow_; break;
        case Key::R:
            running_=slow_=false;
            lab_.Reset(scene);
            [[fallthrough]];
        case Key::Home: Require(viewer_.SetCamera(Camera())); break;
        case Key::Digit1: Require(viewer_.SetCamera(Camera(1))); break;
        case Key::Digit2: Require(viewer_.SetCamera(Camera(2))); break;
        case Key::Digit3: Require(viewer_.SetCamera(Camera(3))); break;
        default: break;
        }
        Readout();
    }

public:
    explicit Experiment(lv::Viewer& viewer) : viewer_(viewer) {
        lab_.Build(viewer_.GetScene());
        constexpr Color colors[]{White,{1,.68f,.24f,1},{1,.42f,.34f,1},{.26f,.83f,1,1},{.22f,1,.69f,1}};
        for (int i=0;i<5;++i) { readings_[i]=Add(false,-404.f+163.f*i,156,"",colors[i]); }
        float x=-426.5f;
        for (std::size_t i=0;i<Commands.size();++i) {
            const auto& c=Commands[i];
            buttons_[i]=Add(true,x,c.Width,c.Text,White,i==0);
            x+=c.Width+6;
        }
        Readout();
    }

    bool Input(const lv::ViewerInputEvent& e) {
        if (e.Type!=lv::ViewerInputType::KeyDown || e.Shortcut || (e.Repeat && e.Key!=Key::N)) { return false; }
        for (const auto& c:Commands) {
            if (e.Key==c.KeyCode) { CommandKey(e.Key); return true; }
        }
        return false;
    }
    void Frame(double delta) {
        for (const auto id:Require(viewer_.GetUi().PollActivations())) {
            for (std::size_t i=0;i<buttons_.size();++i) {
                if (id==buttons_[i]) { CommandKey(Commands[i].KeyCode); }
            }
        }
        if (!running_) { return; }
        lab_.Advance(viewer_.GetScene(),delta*(slow_ ? .25 : 1.));
        if (lab_.Time()>=physics_lab::Duration) { running_=false; }
        Readout();
    }

    void Exercise(std::uint64_t frame) {
        const auto key=[&](Key code) {
            lv::ViewerInputEvent e;
            e.Type=lv::ViewerInputType::KeyDown;
            e.Key=code;
            Require(viewer_.ProcessInput(e));
        };
        auto& scene=viewer_.GetScene();
        const auto dropY=[&] { return scene.GetObject(scene.FindObjectByUserKey("lab.drop")).LocalTransform.Position.Y; };
        const auto checkResults=[&](bool half) {
            const auto m=lab_.Read();
            const auto theory=std::sqrt(2*1.25/(physics_lab::Gravity*(half ? .5 : 1.)));
            Check(std::abs(m.DropTime-theory)<.007 && std::abs(dropY()-.24)<.003,"Drop height or contact time is incorrect.");
            Check(std::abs(m.ImpactTime-.58)<.01 && m.MomentumError<.0001,"Inelastic impact failed to conserve X momentum.");
            Check(std::abs(m.SmoothTravel-(half ? 3.51 : 2.62))<.07 &&
                  std::abs(m.RoughTravel-(half ? 1.09 : .55))<.06,"Sliding distances are outside their expected ranges.");
            std::printf("%.1f g: drop %.4f s, impact %.4f s, momentum error %.7g kg m/s, slide %.4f / %.4f m\n",
                        half ? .5 : 1.,m.DropTime,m.ImpactTime,m.MomentumError,m.SmoothTravel,m.RoughTravel);
        };
        switch (frame) {
        case 0:
            key(Key::Space);
            Frame(.25);
            Check(dropY()>1.17 && dropY()<1.20 && !lab_.Read().DropTime,"Expected a free fall above the pad.");
            break;
        case 1:
            key(Key::Digit1);
            key(Key::N);
            Frame(.2);
            Check(std::abs(lab_.Time()-.25-physics_lab::Tick)<1e-8,"Single-step must pause at the next fixed tick.");
            break;
        case 2:
            key(Key::Space);
            Frame(.28);
            Check(lab_.Read().DropTime && !lab_.Read().ImpactTime,"Drop and collision must occur in sequence.");
            break;
        case 3:
            key(Key::Digit2);
            key(Key::T);
            Frame(.4);
            Check(lab_.Time()<.64 && lab_.Read().ImpactTime>0,"Quarter-speed or impact failed.");
            break;
        case 4:
            key(Key::Digit3);
            key(Key::T);
            Frame(1.5);
            checkResults(false);
            break;
        case 5:
            key(Key::G);
            Check(lab_.HalfGravity() && lab_.Time()==physics_lab::Duration,"Gravity comparison changed the time.");
            checkResults(true);
            break;
        case 6:
            key(Key::Home);
            key(Key::G);
            checkResults(false);
            break;
        case 7:
            key(Key::R);
            Check(!lab_.Time() && dropY()>1.48 && !lab_.Read().ImpactTime,"Reset failed.");
            break;
        }
    }
};
} // namespace

int main(int argc,char** argv) try {
    lv::ViewerRunOptions run;
    const bool exercise=argc==2 && std::string_view(argv[1])=="--exercise";
    if (exercise) { run.FrameLimit=8; }
    else if (argc==3 && std::string_view(argv[1])=="--frames") {
        const std::string_view count(argv[2]);
        const auto [end,error]=std::from_chars(count.data(),count.data()+count.size(),run.FrameLimit);
        if (error!=std::errc{} || end!=count.data()+count.size() || !run.FrameLimit) { return 2; }
    } else if (argc!=1) {
        std::puts("Usage: minvex_physics_lab [--frames N | --exercise]\n"
                  "Space run/pause/replay, N one tick, G compare gravity, T slow motion, R reset, 1/2/3 focus, Home overview.");
        return argc==2 && std::string_view(argv[1])=="--help" ? 0 : 2;
    }
    lv::Viewer viewer(physics_lab::Options());
    Experiment experiment(viewer);
    run.OnInput=[&](lv::Viewer&,const lv::ViewerInputEvent& e){ return experiment.Input(e); };
    run.OnFrame=[&](lv::Viewer&,const lv::ViewerFrameInfo& frame) {
        if (exercise) { experiment.Exercise(frame.FrameNumber); }
        else { experiment.Frame(frame.DeltaTimeSeconds); }
    };
    Require(viewer.Run(run));
    return 0;
} catch(const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 1;
}
