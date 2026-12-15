#include "CameraScene.h"
#include "LiveGraph.h"

#include <charconv>
#include <cstdio>
#include <filesystem>
#include <numeric>

namespace {
template<class T> T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message + "\n" + result.Error().Hint); }
    return std::move(result).Value();
}

// An imported model keeps its own materials, scale and automatic framing.
void ShowModel(const std::filesystem::path& path,lv::ViewerRunOptions run) {
    auto options=studio::Options();
    options.Title="Minvex | Model viewer";
    options.AutoFrame=true;
    lv::Viewer viewer(options);
    const auto object=Require(viewer.AddModel(path));
    const auto [low,high]=viewer.GetScene().GetModelBounds(object);
    const lv::Vec3 pivot{std::midpoint(low.X,high.X),std::midpoint(low.Y,high.Y),std::midpoint(low.Z,high.Z)};
    bool moving=true;
    studio::FrameGraph graph(viewer);
    run.OnSubmitted=[&] {graph.Submitted();};
    run.OnInput=[&](lv::Viewer&,const lv::ViewerInputEvent& e) {
        if (e.Type!=lv::ViewerInputType::KeyDown || e.Repeat) { return false; }
        if (e.Key==lv::ViewerKey::G && !e.Shortcut) {graph.Toggle();return true;}
        if (!e.Shortcut&&graph.Key(e.Key)) return true;
        if (e.Key!=lv::ViewerKey::Space) {return false;}
        moving=!moving;
        return true;
    };
    run.OnFrame=[&,angle=0.0](lv::Viewer& v,const lv::ViewerFrameInfo& frame) mutable {
        for (auto id:Require(v.GetUi().PollActivations())) graph.Activate(id);
        if (!moving) { return; }
        angle=std::fmod(angle+frame.DeltaTimeSeconds*.28,2*std::numbers::pi);
        const auto yaw=studio::Rotate({0,1,0},static_cast<float>(angle));
        const auto p=lv::Mat4::Rotation(yaw).TransformPoint(pivot);
        Require(v.SetTransform(object,{{pivot.X-p.X,pivot.Y-p.Y,pivot.Z-p.Z},yaw}));
    };
    Require(viewer.Run(run));
}

void ShowCamera(lv::ViewerRunOptions run,bool exercise) {
    auto options=studio::Options();
    options.Title="Minvex | M35 rangefinder";
    lv::Viewer viewer(options);
    auto& scene=viewer.GetScene();
    product::CameraScene camera;
    camera.Build(scene);
    auto& ui=viewer.GetUi();

    lv::UiElement title;
    title.Text="M35   /   RANGEFINDER";
    title.Layout={24,22,248,30};
    title.Typography.Padding.fill(0);
    title.Typography.Size=14;
    title.Typography.LetterSpacing=1.4f;
    title.Typography.Weight=650;
    title.BlocksInput=false;
    Require(ui.Add(title));
    const auto button=[&](float offset,float width,const char* text,bool accent=false) {
        lv::UiElement b;
        b.Kind=lv::UiKind::Button;
        b.Text=text;
        b.Layout={offset,-22,width,38};
        b.Layout.AnchorX=.5f;
        b.Layout.AnchorY=b.Layout.PivotY=1;
        b.Typography.Horizontal=lv::UiAlign::Center;
        b.Typography.Padding.fill(2);
        b.Typography.Size=14;
        b.Typography.Weight=600;
        b.Normal.Radius.fill(7);
        b.Normal.Fill.fill({.033f,.064f,.105f,.96f});
        if (accent) { b.Normal.Fill.fill({.33f,.91f,.84f,1}); b.Normal.Text={.03f,.12f,.15f,1}; }
        b.Hover=b.Normal;
        b.Hover->Fill.fill(accent ? lv::UiColor{.65f,1,.94f,1} : lv::UiColor{.12f,.27f,.32f,1});
        return Require(ui.Add(b));
    };
    studio::FrameGraph graph(viewer);
    run.OnSubmitted=[&] {graph.Submitted();};
    const auto spin=button(-282,126,"Space   Pause");
    const auto explode=button(-148,123,"E   Explode",true);
    const auto finish=button(-17,96,"C   Finish");
    const auto reset=button(87,87,"R   Reset");
    const auto chart=button(182,100,"G   Graph");
    const auto activate=[&](lv::UiId id) {
        if (graph.Activate(id)) return;
        if (id==spin) { camera.ToggleMotion(); }
        if (id==explode) { camera.Explode(); }
        if (id==finish) { camera.Finish(scene); }
        if (id==reset) { camera.Reset(scene); }
        if (id==chart) {
            graph.Toggle();
            Require(ui.SetRuntimeText(chart,graph.Visible()?"G   Hide":"G   Graph"));
        }
        Require(ui.SetRuntimeText(spin,camera.Running()?"Space   Pause":"Space   Spin"));
        Require(ui.SetRuntimeText(explode,camera.Exploded()?"E   Assemble":"E   Explode"));
    };
    run.OnInput=[&](lv::Viewer&,const lv::ViewerInputEvent& e) {
        if (e.Type!=lv::ViewerInputType::KeyDown || e.Repeat) { return false; }
        switch (e.Key) {
            case lv::ViewerKey::Space: activate(spin); break;
            case lv::ViewerKey::E: activate(explode); break;
            case lv::ViewerKey::C: activate(finish); break;
            case lv::ViewerKey::R: activate(reset); break;
            case lv::ViewerKey::G: if (e.Shortcut) return false; activate(chart); break;
            default: return !e.Shortcut&&graph.Key(e.Key);
        }
        return true;
    };
    run.OnFrame=[&](lv::Viewer& active,const lv::ViewerFrameInfo& frame) {
        for (auto id : Require(ui.PollActivations())) { activate(id); }
        if (exercise) {
            constexpr lv::ViewerKey keys[]{lv::ViewerKey::Space,lv::ViewerKey::E,lv::ViewerKey::C,lv::ViewerKey::R};
            lv::ViewerInputEvent event;
            event.Type=lv::ViewerInputType::KeyDown;
            if (frame.FrameNumber==0 || frame.FrameNumber==3) {
                event.Key=lv::ViewerKey::G;
                Require(active.ProcessInput(event));
            }
            if (frame.FrameNumber==1) {
                event.Key=lv::ViewerKey::T;
                Require(active.ProcessInput(event));
                Require(active.ProcessInput(event));
                event.Key=lv::ViewerKey::W;
                for (int i=0;i<3;++i) Require(active.ProcessInput(event));
                if (graph.Options().Kind!=lv::UiGraphKind::CurveArea||graph.Options().WindowSeconds!=.5)
                    throw std::runtime_error("Expected a half-second view of the filled frame curve.");
            }
            event.Key=keys[frame.FrameNumber];
            Require(active.ProcessInput(event));
            const bool amber=scene.GetMaterial(scene.FindObjectByUserKey("camera.jacket"),0).BaseColor==product::Ochre;
            if (graph.Visible()!=(frame.FrameNumber!=3) ||
                camera.Running()!=(frame.FrameNumber==3) || amber!=(frame.FrameNumber==2) ||
                camera.Exploded()!=(frame.FrameNumber==1 || frame.FrameNumber==2)) {
                throw std::runtime_error("Unexpected product control state.");
            }
        }
        camera.Update(scene,exercise ? 1.0 : frame.DeltaTimeSeconds);
    };
    Require(viewer.Run(run));
}
} // namespace

#ifdef _WIN32
int wmain(int argc,wchar_t** argv) {
#else
int main(int argc,char** argv) {
#endif
    try {
        lv::ViewerRunOptions run;
        const bool exercise=argc==2 && std::filesystem::path(argv[1])=="--exercise";
        if (exercise) { run.FrameLimit=4; ShowCamera(run,true); return 0; }
        if (argc>=3 && std::filesystem::path(argv[argc-2])=="--frames") {
            const auto count=std::filesystem::path(argv[argc-1]).string();
            const auto [end,ec]=std::from_chars(count.data(),count.data()+count.size(),run.FrameLimit);
            if (ec!=std::errc{} || end!=count.data()+count.size() || run.FrameLimit==0) { return 2; }
            argc-=2;
        }
        if (argc==1) { ShowCamera(run,false); }
        else if (argc==2 && !std::filesystem::path(argv[1]).native().starts_with(std::filesystem::path("--").native())) {
            ShowModel(argv[1],run);
        } else {
            std::fputs("Usage: minvex_quickstart [model-file] [--frames N] | --exercise\n",stderr);
            return 2;
        }
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr,"%s\n",e.what());
        return 1;
    }
}
