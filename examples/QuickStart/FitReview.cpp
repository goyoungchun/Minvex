#include <minvex/Viewer.h>
#include <minvex/FitReview.h>
#include "NativeReadback.h"
#include "WardrobeScene.h"

#include <charconv>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace {
template<class T> T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message); }
    return std::move(result).Value();
}
struct Pose { std::string_view Name,File,Clip; double Time; };
constexpr std::array<Pose,3> Poses{{
    {"Standing","standing","",0},
    {"Seated","seated","Sitting",1.45},
    {"Stride","stride","Walking",.42}
}};
constexpr std::array<std::string_view,5> Sizes{"S","M","L","XL","XXL"};
constexpr std::array<std::string_view,2> Garments{"Wide-leg jeans","Hoodie"};

class ReviewScene {
public:
    ReviewScene(lv::Scene& scene,const std::filesystem::path& source,lv::HumanPreset preset,
                std::array<std::size_t,2> sizes,bool panel) : scene_(scene),sizes_(sizes) {
        auto body=lv::MakeHumanModel(preset);
        for (std::size_t i=0;i<rigs_.size();++i) {
            rigs_[i]=wardrobe::AddBody(scene,body,preset,i ? .70f : -.70f);
            for (std::size_t g=0;g<2;++g) {
                lv::GarmentSpec spec;
                spec.Style=g ? lv::GarmentStyle::Hoodie : lv::GarmentStyle::WideLegJeans;
                spec.ReferenceBody=preset;
                spec.Fit.Size=float(sizes[i])-1;
                spec.Fit.FollowBody=false;
                spec.Fit.SimulateCloth=false;
                if (!source.empty()) { spec.Source=assets_.LoadModel(source/lv::GarmentSourceFilename(spec.Style)); }
                outfits_[i][g]=scene.WearGarment(rigs_[i].Body,spec);
            }
        }
        scene_.SetEnvironmentLighting({.Studio=true});
        auto camera=wardrobe::Camera(false);
        if (panel) { camera.Target.X=camera.Position.X=.38f;camera.OrthographicHeight=2.5f; }
        scene_.MainCamera=camera;
    }
    void Apply(std::size_t pose) {
        const auto& selected=Poses.at(pose);
        for (std::size_t i=0;i<rigs_.size();++i) {
            const auto& rig=rigs_[i];
            const auto& clips=scene_.GetObject(rig.Body).Model->Animations;
            const auto clip=std::ranges::find(clips,selected.Clip,&lv::AnimationClip::Name);
            if (selected.Clip.empty() || clip==clips.end()) { wardrobe::ResetBody(scene_,rig); }
            else { wardrobe::SampleInPlace(scene_,rig,static_cast<std::size_t>(clip-clips.begin()),selected.Time); }
            reports_[i]=lv::ReviewOutfit(scene_,outfits_[i]);
        }
    }
    lv::DebugDraw Marks(bool enabled) const {
        lv::DebugDraw draw;
        if (enabled) { for (const auto& report:reports_) { lv::DrawFitReview(report,draw); } }
        return draw;
    }
    std::string Summary(std::size_t side) const {
        std::ostringstream out;
        out<<(side ? "Right  " : "Left  ")<<Sizes[sizes_[side]]<<'\n';
        const auto& report=reports_[side];
        for (std::size_t i=0;i<report.Garments.size();++i) {
            const auto& c=report.Garments[i].Contact;
            out<<Garments[i]<<": "<<c.Penetrations.size()<<"/"<<c.SampleCount<<"  |  "
                <<std::fixed<<std::setprecision(2)<<c.MaxDepth*1000<<" mm max\n";
        }
        out<<report.Layers.front().Contact.CrossingCount<<" layer crossings";
        return out.str();
    }
    void WriteMetrics(std::ostream& out,std::size_t pose) const {
        for (std::size_t i=0;i<reports_.size();++i) {
            const auto& report=reports_[i];
            for (std::size_t g=0;g<report.Garments.size();++g) {
                const auto& contact=report.Garments[g].Contact;
                out<<Poses[pose].File<<','<<(i ? "right" : "left")<<','<<Sizes[sizes_[i]]<<','<<Garments[g]<<','
                    <<contact.SampleCount<<','<<contact.Penetrations.size()<<','<<contact.MaxDepth*1000<<",\n";
            }
            out<<Poses[pose].File<<','<<(i ? "right" : "left")<<','<<Sizes[sizes_[i]]<<",Inter-garment,,,,"
                <<report.Layers.front().Contact.CrossingCount<<'\n';
        }
    }
private:
    lv::Scene& scene_;
    std::array<std::size_t,2> sizes_;
    lv::AssetRegistry assets_;
    std::array<wardrobe::BodyRig,2> rigs_{};
    std::array<std::array<lv::ObjectId,2>,2> outfits_{};
    std::array<lv::FitReview,2> reports_{};
};

class Panel {
public:
    Panel(lv::Viewer& viewer,ReviewScene& scene,std::size_t pose) : viewer_(viewer),scene_(scene),pose_(pose) {
        auto& ui=viewer_.GetUi();
        lv::UiElement panel;
        panel.Kind=lv::UiKind::Panel;
        panel.Layout.AnchorX=panel.Layout.PivotX=1;
        panel.Layout.X=-14;panel.Layout.Y=14;panel.Layout.Width=290;panel.Layout.Height=420;
        panel.Container.Flow=lv::UiFlow::Column;
        panel.Container.Overflow=lv::UiOverflow::Scroll;
        panel.Container.Padding.fill(12);
        panel.Normal.Fill.fill({.05f,.08f,.11f,.96f});
        root_=Require(ui.Add(panel));
        Label("Fit Review",21);
        for (std::size_t i=0;i<Poses.size();++i) { poseButtons_[i]=Button(std::string(Poses[i].Name)); }
        marks_=Button("Hide contact marks");
        title_=Label("");
        left_=Label("");
        right_=Label("");
        Label("Body samples deeper than 1 mm.\nOrange: body depth  |  Purple: layers",13);
        Refresh();
    }
    void Resize(int width,int height) {
        if (width<=0 || height<=0) { return; }
        auto& ui=viewer_.GetUi();
        auto panel=Require(ui.Get(root_));
        const float w=std::clamp(width*.30f,150.f,290.f),h=std::clamp(height-28.f,45.f,420.f);
        if (panel.Layout.Width!=w || panel.Layout.Height!=h) {
            panel.Layout.Width=w;panel.Layout.Height=h;
            Require(ui.Set(root_,panel));
        }
    }
    void Update() {
        for (const auto button:Require(viewer_.GetUi().PollActivations())) {
            if (button==marks_) { enabled_=!enabled_; }
            else {
                const auto found=std::ranges::find(poseButtons_,button);
                if (found==poseButtons_.end()) { continue; }
                const auto next=static_cast<std::size_t>(found-poseButtons_.begin());
                if (next!=pose_) { scene_.Apply(next);pose_=next; }
            }
            Refresh();
        }
    }
private:
    lv::UiElement Control(lv::UiKind kind,std::string text) {
        lv::UiElement item;
        item.Parent=root_;item.Kind=kind;item.Text=std::move(text);
        item.Layout.WidthSizing=lv::UiSizing::Fill;
        item.Typography.Padding={3,2,3,2};
        return item;
    }
    lv::UiId Label(std::string text,float size=14) {
        auto item=Control(lv::UiKind::Text,std::move(text));
        item.Layout.HeightSizing=lv::UiSizing::Hug;item.BlocksInput=false;item.Typography.Size=size;
        return Require(viewer_.GetUi().Add(item));
    }
    lv::UiId Button(std::string text) {
        auto item=Control(lv::UiKind::Button,std::move(text));
        item.Layout.Height=30;item.Typography.Size=14;
        item.Typography.Horizontal=lv::UiAlign::Center;
        item.Normal.Fill.fill({.12f,.26f,.36f,1});item.Normal.Radius.fill(5);
        return Require(viewer_.GetUi().Add(item));
    }
    void Refresh() {
        auto& ui=viewer_.GetUi();
        Require(ui.SetRuntimeText(title_,Poses[pose_].Name));
        Require(ui.SetRuntimeText(left_,scene_.Summary(0)));
        Require(ui.SetRuntimeText(right_,scene_.Summary(1)));
        Require(ui.SetRuntimeText(marks_,enabled_ ? "Hide contact marks" : "Show contact marks"));
        Require(viewer_.SetDebugDraw(scene_.Marks(enabled_)));
    }
    lv::Viewer& viewer_;
    ReviewScene& scene_;
    std::size_t pose_;
    bool enabled_=true;
    lv::UiId root_{},title_{},left_{},right_{},marks_{};
    std::array<lv::UiId,3> poseButtons_{};
};

struct Options {
    std::filesystem::path Output;
    std::array<std::size_t,2> Sizes{0,2};
    lv::HumanPreset Body=lv::HumanPreset::Male;
    std::optional<std::size_t> Pose;
    std::uint64_t Frames=0;
};

void SaveBitmap(const std::filesystem::path& path,std::span<const std::uint8_t> rgba) {
    constexpr int w=wardrobe::Width,h=wardrobe::Height;
    constexpr auto bytes=w*h*4; // BGRA8, top-down, no padding.
    if (rgba.size()!=bytes) { throw std::runtime_error("Unexpected capture size."); }
    std::ofstream out(path,std::ios::binary);
    const auto number=[&](std::uint32_t v,unsigned count) {
        for (unsigned i=0;i<count;++i) { out.put(static_cast<char>((v>>(8*i))&255)); }
    };
    out.write("BM",2);number(54+bytes,4);number(0,4);number(54,4);
    number(40,4);number(w,4);number(0u-h,4);number(1,2);number(32,2);
    number(0,4);number(bytes,4); for (int i=0;i<4;++i) { number(0,4); }
    std::array<std::uint8_t,256> srgb{};
    for (std::size_t i=0;i<srgb.size();++i) {
        const auto v=i/255.f;
        srgb[i]=static_cast<std::uint8_t>(std::lround(255*(v<=.0031308f ? 12.92f*v : 1.055f*std::pow(v,1/2.4f)-.055f)));
    }
    std::vector<std::uint8_t> pixels(bytes);
    for (std::size_t i=0;i<pixels.size();i+=4) {
        pixels[i]=srgb[rgba[i+2]];pixels[i+1]=srgb[rgba[i+1]];pixels[i+2]=srgb[rgba[i]];pixels[i+3]=255;
    }
    out.write(reinterpret_cast<const char*>(pixels.data()),static_cast<std::streamsize>(pixels.size()));
    out.close();
    if (!out) { throw std::runtime_error("Cannot save fit review bitmap."); }
}

void Capture(const Options& options,const std::filesystem::path& source) {
    std::filesystem::create_directories(options.Output);
    capture::NativeReadback target(wardrobe::Width,wardrobe::Height);
    lv::EmbeddedRenderer renderer;
    Require(renderer.Initialize(target.Context()));
    Require(renderer.SetDebugOptions({.DepthTest=false}));
    auto& ui=renderer.GetUi();
    const auto caption=[&](std::string text,float anchorX,bool bottom,float size) {
        lv::UiElement item;
        item.Text=std::move(text);
        item.Layout.AnchorX=anchorX;item.Layout.PivotX=.5f;item.Layout.X=0;
        item.Layout.AnchorY=item.Layout.PivotY=bottom ? 1.f : 0.f;
        item.Layout.Y=bottom ? -14.f : 14.f;
        item.Layout.Width=250;item.Layout.Height=36;
        item.Typography.Size=size;
        item.Typography.Horizontal=lv::UiAlign::Center;
        item.BlocksInput=false;
        return Require(ui.Add(item));
    };
    const auto title=caption("",.5f,false,21);
    caption("Left  |  Size "+std::string(Sizes[options.Sizes[0]]),.33f,true,17);
    caption("Right  |  Size "+std::string(Sizes[options.Sizes[1]]),.67f,true,17);
    lv::Scene scene;
    ReviewScene review(scene,source,options.Body,options.Sizes,false);
    std::ofstream out(options.Output/"fit-review.csv");
    out<<"pose,side,size,garment,samples,penetrations,max_depth_mm,layer_crossings\n";
    for (std::size_t i=0;i<Poses.size();++i) {
        if (options.Pose && *options.Pose!=i) { continue; }
        review.Apply(i);
        Require(ui.SetRuntimeText(title,"Fit Review  |  "+std::string(Poses[i].Name)));
        Require(renderer.SetDebugDraw(review.Marks(true)));
        lv::EmbeddedFrameOptions frame;
        frame.ClearColor=wardrobe::Backdrop;
        frame.ForceRedraw=true;
        if (!Require(renderer.Render(scene,target.Target(),frame)).Presented) { throw std::runtime_error("No fitting frame rendered."); }
        SaveBitmap(options.Output/(std::string(Poses[i].File)+".bmp"),target.Pixels(renderer));
        review.WriteMetrics(out,i);
    }
    out.close();
    if (!out) { throw std::runtime_error("Cannot save fitting review CSV."); }
    Require(renderer.Shutdown());
}

int Run(const std::filesystem::path& executable,std::span<const std::filesystem::path> args) {
    Options options;
    for (std::size_t i=0;i<args.size();++i) {
        if (args[i]=="--help") {
            std::puts("Usage: minvex_fit_review [--sizes S L] [--body male|female] [--pose standing|seated|stride] [--output dir] [--frames N]");
            return 0;
        }
        if (args[i]=="--sizes" && i+2<args.size()) {
            for (auto& index:options.Sizes) {
                const auto size=args[++i].string();
                const auto found=std::ranges::find(Sizes,size);
                if (found==Sizes.end()) { throw std::invalid_argument("Choose a size from S, M, L, XL, XXL."); }
                index=static_cast<std::size_t>(found-Sizes.begin());
            }
        } else if (args[i]=="--body" && i+1<args.size()) {
            const auto value=args[++i];
            if (value!="male" && value!="female") { throw std::invalid_argument("Choose male or female."); }
            options.Body=value=="male" ? lv::HumanPreset::Male : lv::HumanPreset::Female;
        } else if (args[i]=="--pose" && i+1<args.size()) {
            const auto selected=args[++i].string();
            const auto found=std::ranges::find(Poses,selected,&Pose::File);
            if (found==Poses.end()) { throw std::invalid_argument("Choose standing, seated, or stride."); }
            options.Pose=static_cast<std::size_t>(found-Poses.begin());
        } else if (args[i]=="--output" && i+1<args.size()) { options.Output=args[++i]; }
        else if (args[i]=="--frames" && i+1<args.size()) {
            const auto number=args[++i].string();
            const auto [end,error]=std::from_chars(number.data(),number.data()+number.size(),options.Frames);
            if (error!=std::errc{} || end!=number.data()+number.size()) { throw std::invalid_argument("Invalid frame limit."); }
        } else { throw std::invalid_argument("Unknown fitting review argument."); }
    }
    const auto source=wardrobe::SourceDirectory(executable);
    if (!options.Output.empty()) { capture::GraphicsScope([&]{Capture(options,source);});return 0; }
    lv::ViewerOptions config;
    config.Title="Minvex Fit Review";
    config.AutoFrame=false;
    config.ClearColor=wardrobe::Backdrop;
    lv::Viewer viewer(config);
    Require(viewer.SetDebugOptions({.DepthTest=false}));
    ReviewScene review(viewer.GetScene(),source,options.Body,options.Sizes,true);
    const auto pose=options.Pose.value_or(0);
    review.Apply(pose);
    Panel panel(viewer,review,pose);
    lv::ViewerRunOptions run;
    run.FrameLimit=options.Frames;
    run.AdvanceCloth=false;
    run.AdvanceAnimations=false;
    run.OnFrame=[&](lv::Viewer&,const lv::ViewerFrameInfo&){panel.Update();};
    run.OnInput=[&](lv::Viewer&,const lv::ViewerInputEvent& event){
        if (event.Type==lv::ViewerInputType::Resized) { panel.Resize(event.Width,event.Height); }
        return false;
    };
    Require(viewer.Run(run));
    return 0;
}
} // namespace

#if defined(_WIN32)
int wmain(int argc,wchar_t** argv) {
#else
int main(int argc,char** argv) {
#endif
    try { return Run(argv[0],std::vector<std::filesystem::path>(argv+1,argv+argc)); }
    catch (const std::exception& error) { std::fprintf(stderr,"%s\n",error.what());return 1; }
}
