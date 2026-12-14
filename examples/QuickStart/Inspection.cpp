#include "../ExampleQuality.h"
#include <minvex/Inspection.h>
#include <minvex/Viewer.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <numeric>
#include <sstream>

namespace {

template<class T> T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message); }
    return std::move(result).Value();
}

constexpr int WindowWidth=1280,WindowHeight=720;
constexpr float Margin=12;
constexpr lv::Vec3 Axes[]={{1,0,0},{0,1,0},{0,0,1}};

std::string Number(double value) {
    std::ostringstream out;
    out<<std::setprecision(5)<<value;
    return out.str();
}

class Inspector {
public:
    Inspector(lv::Viewer& viewer,lv::ObjectId object,std::filesystem::path viewPath)
        : viewer_(viewer),inspection_(viewer.GetScene(),object),path_(std::move(viewPath)),
          bounds_(viewer.GetScene().GetObject(object).Model->ModelBounds) {
        SetAxis(0);
        BuildPanel();
        Resize(WindowWidth,WindowHeight);
        Refresh();
    }

    bool Input(const lv::ViewerInputEvent& input) {
        if (input.Type==lv::ViewerInputType::Resized) { Resize(input.Width,input.Height); }
        if (input.Type==lv::ViewerInputType::FocusLost) { click_.reset(); }
        if (input.Type==lv::ViewerInputType::MouseDown && input.Button==lv::ViewerMouseButton::Left) {
            click_=std::array{input.X,input.Y};
        }
        if (click_ && std::hypot(input.X-(*click_)[0],input.Y-(*click_)[1])>4 &&
            (input.Type==lv::ViewerInputType::MouseMove || input.Type==lv::ViewerInputType::MouseUp)) {
            click_.reset();
        }
        if (input.Type==lv::ViewerInputType::MouseUp && input.Button==lv::ViewerMouseButton::Left &&
            std::exchange(click_,std::nullopt)) {
            const auto ray=Require(viewer_.ScreenRay(input.X,input.Y));
            if (measuring_) {
                if (inspection_.Measure(ray)) { Status(inspection_.Distance() ? "Distance measured." : "Pick point B."); }
                else { Status("No visible surface at that point."); }
            } else if (const auto hit=inspection_.Pick(ray)) {
                Select(hit->Part);
            } else {
                Status("No visible part at that point.");
            }
            Refresh();
        }
        return false;
    }

    void Update() {
        for (const auto button : Require(viewer_.GetUi().PollActivations())) {
            if (button==previous_) { Select(selected_ ? selected_-1 : inspection_.PartCount()-1); }
            else if (button==next_) { Select((selected_+1)%inspection_.PartCount()); }
            else if (button==isolate_) {
                isolated_=!isolated_;
                inspection_.Isolate(isolated_ ? std::optional{selected_} : std::nullopt);
            } else if (button==cut_) {
                cutEnabled_=!cutEnabled_;
                PublishPlane();
            } else if (button==axes_[0]) { SetAxis(0); }
            else if (button==axes_[1]) { SetAxis(1); }
            else if (button==axes_[2]) { SetAxis(2); }
            else if (button==cutBack_) { MovePlane(-1); }
            else if (button==cutForward_) { MovePlane(1); }
            else if (button==flip_) {
                plane_.Normal={-plane_.Normal.X,-plane_.Normal.Y,-plane_.Normal.Z};
                plane_.Offset=-plane_.Offset;
                PublishPlane();
            } else if (button==measure_) {
                measuring_=!measuring_;
                Status(measuring_ ? "Click two visible surfaces." : "Click the model to select a part.");
            } else if (button==clear_) { inspection_.ClearMeasurement(); }
            else if (button==save_) {
                const auto result=inspection_.Save(path_);
                Status(result ? "Inspection view saved." : result.Error().Message);
            } else if (button==load_) {
                const auto result=Load();
                if (!result) { Status(result.Error().Message); }
            }
            Refresh();
        }
    }

    lv::Result<void> Load() {
        const auto result=inspection_.Load(path_);
        if (!result) { return result; }
        const auto view=inspection_.Capture();
        Require(viewer_.SetCamera(view.CameraPose));
        isolated_=view.IsolatedPart.has_value();
        if (view.IsolatedPart) { selected_=*view.IsolatedPart; }
        cutEnabled_=view.Section.has_value();
        if (view.Section) { plane_=*view.Section; }
        Status("Inspection view restored.");
        Refresh();
        return lv::Result<void>::Success();
    }

private:
    lv::UiId Label(std::string text,float size=15) {
        lv::UiElement item;
        item.Parent=panel_;
        item.Text=std::move(text);
        item.Layout.WidthSizing=lv::UiSizing::Fill;
        item.Layout.HeightSizing=lv::UiSizing::Hug;
        item.Typography.Size=size;
        item.Typography.Padding={2,2,2,2};
        item.BlocksInput=false;
        return Require(viewer_.GetUi().Add(item));
    }

    lv::UiId Row() {
        lv::UiElement row;
        row.Parent=panel_;
        row.Kind=lv::UiKind::Panel;
        row.Container.Flow=lv::UiFlow::Row;
        row.Layout.WidthSizing=lv::UiSizing::Fill;
        row.Layout.Height=35;
        return Require(viewer_.GetUi().Add(row));
    }

    lv::UiId Button(lv::UiId row,std::string text) {
        lv::UiElement button;
        button.Parent=row;
        button.Kind=lv::UiKind::Button;
        button.Text=std::move(text);
        button.Layout.WidthSizing=button.Layout.HeightSizing=lv::UiSizing::Fill;
        button.Typography.Size=14;
        button.Typography.Horizontal=lv::UiAlign::Center;
        button.Typography.Padding={2,2,2,2};
        button.Normal.Fill.fill({.13f,.25f,.35f,1});
        button.Normal.Radius.fill(5);
        button.Hover=button.Normal;
        button.Hover->Fill.fill({.18f,.36f,.48f,1});
        button.Focused=button.Normal;
        button.Focused->Border={.45f,.77f,1,1};
        button.Focused->BorderWidth=2;
        return Require(viewer_.GetUi().Add(button));
    }

    void BuildPanel() {
        lv::UiElement panel;
        panel.Kind=lv::UiKind::Panel;
        panel.Layout.AnchorX=panel.Layout.PivotX=1;
        panel.Layout.X=-Margin;
        panel.Layout.Y=Margin;
        panel.Container.Flow=lv::UiFlow::Column;
        panel.Container.Overflow=lv::UiOverflow::Scroll;
        panel.Container.GapY=7;
        panel.Container.Padding.fill(12);
        panel.Normal.Fill.fill({.045f,.075f,.105f,.97f});
        panel.Normal.Radius.fill(10);
        panel_=Require(viewer_.GetUi().Add(panel));
        Label("Assembly Inspection",22);
        partText_=Label("");
        auto row=Row();
        previous_=Button(row,"Previous");
        next_=Button(row,"Next");
        isolate_=Button(Row(),"Isolate part");
        Label("Section plane",17);
        row=Row();
        cut_=Button(row,"Enable");
        flip_=Button(row,"Flip");
        row=Row();
        axes_={Button(row,"X"),Button(row,"Y"),Button(row,"Z")};
        row=Row();
        cutBack_=Button(row,"Move -");
        cutForward_=Button(row,"Move +");
        planeText_=Label("");
        Label("Measurement",17);
        row=Row();
        measure_=Button(row,"Measure");
        clear_=Button(row,"Clear points");
        distanceText_=Label("");
        row=Row();
        save_=Button(row,"Save view");
        load_=Button(row,"Restore view");
        const auto filename=path_.filename().u8string();
        Label("View file  "+std::string(filename.begin(),filename.end()),14);
        status_=Label("Click the model to select a part.",14);
    }

    void Resize(int width,int height) {
        if (width<=0 || height<=0) { return; }
        auto& ui=viewer_.GetUi();
        auto panel=Require(ui.Get(panel_));
        const auto targetWidth=std::clamp(width*.32f,160.f,320.f);
        const auto targetHeight=std::clamp(height-2*Margin,40.f,600.f);
        if (panel.Layout.Width==targetWidth && panel.Layout.Height==targetHeight) { return; }
        panel.Layout.Width=targetWidth;
        panel.Layout.Height=targetHeight;
        Require(ui.Set(panel_,panel));
    }

    void Text(lv::UiId id,std::string value) { Require(viewer_.GetUi().SetRuntimeText(id,value)); }
    void Status(const std::string& value) {
        if (!viewer_.GetUi().SetRuntimeText(status_,value)) { Text(status_,"The operation could not be completed."); }
    }

    void Select(std::size_t part) {
        selected_=part;
        if (isolated_) { inspection_.Isolate(selected_); }
    }

    void PublishPlane() { inspection_.SetSection(cutEnabled_ ? std::optional{plane_} : std::nullopt); }

    void SetAxis(std::size_t axis) {
        const auto low=std::array{bounds_.Min.X,bounds_.Min.Y,bounds_.Min.Z};
        const auto high=std::array{bounds_.Max.X,bounds_.Max.Y,bounds_.Max.Z};
        plane_={Axes[axis],std::midpoint(low[axis],high[axis])};
        if (cutEnabled_) { PublishPlane(); }
    }

    void MovePlane(float direction) {
        const auto n=plane_.Normal;
        const auto low=bounds_.Min,high=bounds_.Max;
        const auto minimum=n.X*(n.X<0 ? high.X:low.X)+n.Y*(n.Y<0 ? high.Y:low.Y)+n.Z*(n.Z<0 ? high.Z:low.Z);
        const auto maximum=n.X*(n.X<0 ? low.X:high.X)+n.Y*(n.Y<0 ? low.Y:high.Y)+n.Z*(n.Z<0 ? low.Z:high.Z);
        plane_.Offset=std::clamp(plane_.Offset+direction*(maximum-minimum)*.025f,minimum,maximum);
        cutEnabled_=true;
        PublishPlane();
    }

    void Refresh() {
        const auto part=std::to_string(selected_+1)+" / "+std::to_string(inspection_.PartCount());
        auto& ui=viewer_.GetUi();
        if (!ui.SetRuntimeText(partText_,part+"  "+inspection_.PartName(selected_))) { Text(partText_,part); }
        Text(isolate_,isolated_ ? "Show all parts" : "Isolate part");
        Text(cut_,cutEnabled_ ? "Disable" : "Enable");
        Text(measure_,measuring_ ? "Stop measuring" : "Measure");
        const auto n=plane_.Normal;
        const std::array normal{n.X,n.Y,n.Z};
        const auto component=std::ranges::max_element(normal,{},[](float v) { return std::abs(v); });
        const auto axis="XYZ"[component-normal.begin()];
        Text(planeText_,std::string(*component<0 ? "-" : "+")+axis+"  |  Offset "+Number(plane_.Offset));
        const auto points=inspection_.Points();
        const auto distance=inspection_.Distance();
        Text(distanceText_,distance ? "Distance  "+Number(*distance)+" m" :
            points.empty() ? "Pick two points to measure." : "Point A set. Pick point B.");

        lv::DebugDraw draw;
        const float size=std::max(.0001f,std::max({bounds_.Max.X-bounds_.Min.X,
            bounds_.Max.Y-bounds_.Min.Y,bounds_.Max.Z-bounds_.Min.Z})*.012f);
        const lv::DebugColor color{1,.69f,.15f,1};
        for (const auto p : points) {
            for (const auto direction : Axes) {
                draw.DrawLine({p.X-direction.X*size,p.Y-direction.Y*size,p.Z-direction.Z*size},
                    {p.X+direction.X*size,p.Y+direction.Y*size,p.Z+direction.Z*size},color);
            }
        }
        if (distance && *distance>0) { draw.DrawLine(points[0],points[1],color); }
        Require(viewer_.SetDebugDraw(draw));
    }

    lv::Viewer& viewer_;
    lv::AssemblyInspection inspection_;
    std::filesystem::path path_;
    lv::Bounds bounds_;
    lv::SectionPlane plane_;
    std::size_t selected_=0;
    bool isolated_=false,cutEnabled_=false,measuring_=false;
    std::optional<std::array<float,2>> click_;
    lv::UiId panel_{},partText_{},planeText_{},distanceText_{},status_{};
    lv::UiId previous_{},next_{},isolate_{},cut_{},flip_{},cutBack_{},cutForward_{},measure_{},clear_{},save_{},load_{};
    std::array<lv::UiId,3> axes_{};
};

int Run(std::span<const std::filesystem::path> args) {
    std::filesystem::path model,viewPath;
    lv::ViewerRunOptions run;
    bool restore=false;
    for (std::size_t i=0;i<args.size();++i) {
        if (args[i]=="--help") {
            std::puts("Usage: minvex_inspection_viewer model.glb [--view path] [--restore] [--frames N]");
            return 0;
        }
        if (args[i]=="--view" && i+1<args.size()) { viewPath=args[++i]; }
        else if (args[i]=="--restore") { restore=true; }
        else if (args[i]=="--frames" && i+1<args.size()) {
            const auto value=args[++i].string();
            const auto [end,error]=std::from_chars(value.data(),value.data()+value.size(),run.FrameLimit);
            if (error!=std::errc{} || end!=value.data()+value.size()) { throw std::invalid_argument("Invalid frame limit."); }
        } else if (model.empty() && !args[i].native().starts_with(std::filesystem::path("--").native())) {
            model=args[i];
        } else { throw std::invalid_argument("Unknown argument. Use --help for usage."); }
    }
    if (model.empty()) { throw std::invalid_argument("Provide a GLB or glTF model. Use --help for usage."); }
    if (viewPath.empty()) { viewPath=model;viewPath+=".mvxinspection.json"; }
    lv::ViewerOptions options;
    options.Width=WindowWidth;
    options.Height=WindowHeight;
    options.Title="Minvex Assembly Inspection";
    options.Quality=minvex_examples::Quality(lv::QualityPreset::Low);
    lv::Viewer viewer(options);
    const auto object=Require(viewer.AddModel(model));
    Inspector inspector(viewer,object,std::move(viewPath));
    if (restore) { Require(inspector.Load()); }
    run.OnFrame=[&](lv::Viewer&,const lv::ViewerFrameInfo&) { inspector.Update(); };
    run.OnInput=[&](lv::Viewer&,const lv::ViewerInputEvent& input) { return inspector.Input(input); };
    Require(viewer.Run(run));
    return 0;
}

} // namespace

#if defined(_WIN32)
int wmain(int argc,wchar_t** argv) {
#else
int main(int argc,char** argv) {
#endif
    try {
        const std::vector<std::filesystem::path> args(argv+1,argv+argc);
        return Run(args);
    } catch (const std::exception& error) {
        std::fprintf(stderr,"%s\n",error.what());
        return 1;
    }
}
