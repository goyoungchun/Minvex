#include "../ExampleQuality.h"
#include <minvex/ModelComparison.h>
#include <minvex/Viewer.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace {
template<class T>
T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message); }
    return std::move(result).Value();
}

constexpr int Width=1280,Height=720;
constexpr float Margin=14;
using lv::PartChange;

std::string Describe(PartChange changes) {
    if (changes==PartChange::None) { return "Unchanged"; }
    std::string text;
    const auto add=[&](PartChange flag,const char* label) {
        if (!lv::HasPartChange(changes,flag)) { return; }
        if (!text.empty()) { text+="  /  "; }
        text+=label;
    };
    add(PartChange::Added,"Added");
    add(PartChange::Removed,"Removed");
    add(PartChange::Moved,"Moved");
    add(PartChange::Mesh,"Mesh");
    add(PartChange::Material,"Material");
    add(PartChange::Unresolved,"Unresolved match");
    return text;
}

lv::DebugColor Color(PartChange change) {
    if (lv::HasPartChange(change,PartChange::Added)) { return {.24f,.95f,.55f,1}; }
    if (lv::HasPartChange(change,PartChange::Removed)) { return {1,.35f,.39f,1}; }
    if (lv::HasPartChange(change,PartChange::Moved)) { return {1,.68f,.18f,1}; }
    if (lv::HasPartChange(change,PartChange::Unresolved) || change==PartChange::None) { return {.72f,.79f,.85f,1}; }
    return {.63f,.55f,1,1};
}

std::string Filename(const lv::ModelAsset& model) {
    const auto name=model.SourcePath.filename().u8string();
    return std::string(name.begin(),name.end());
}

class ComparisonPanel {
public:
    ComparisonPanel(lv::Viewer& viewer,lv::ObjectId before,lv::ObjectId after,std::vector<lv::ModelPartComparison> rows)
        : viewer_(viewer),before_(before),after_(after),rows_(std::move(rows)) {
        Build();
        Filter();
        FrameBoth();
        Refresh();
    }

    bool Input(const lv::ViewerInputEvent& input) {
        if (input.Type==lv::ViewerInputType::Resized) { Resize(input.Width,input.Height); }
        if (input.Type==lv::ViewerInputType::KeyDown && !input.Repeat && input.Key==lv::ViewerKey::F) {
            FrameBoth();
            return true;
        }
        if (input.Type==lv::ViewerInputType::FocusLost) { click_.reset(); }
        if (input.Type==lv::ViewerInputType::MouseDown && input.Button==lv::ViewerMouseButton::Left) {
            click_=std::array{input.X,input.Y};
        }
        if (click_ && (input.Type==lv::ViewerInputType::MouseMove || input.Type==lv::ViewerInputType::MouseUp) &&
            std::hypot(input.X-(*click_)[0],input.Y-(*click_)[1])>4) { click_.reset(); }
        if (input.Type==lv::ViewerInputType::MouseUp && input.Button==lv::ViewerMouseButton::Left &&
            std::exchange(click_,std::nullopt)) {
            if (const auto hit=Require(viewer_.PickSurface(input.X,input.Y,showAfter_ ? after_ : before_))) {
                for (std::size_t i=0;i<rows_.size();++i) {
                    const auto& part=Current(rows_[i]);
                    if (part && part->Index==hit->Part) {
                        if (rows_[i].Changes==PartChange::None && !allParts_) { allParts_=true;Filter(); }
                        selected_=static_cast<std::size_t>(std::ranges::find(filtered_,i)-filtered_.begin());
                        Refresh();
                        break;
                    }
                }
            }
        }
        return false;
    }

    void Update() {
        for (const auto button : Require(viewer_.GetUi().PollActivations())) {
            if (button==beforeButton_) { showAfter_=false; }
            else if (button==afterButton_) { showAfter_=true; }
            else if (button==previous_ && !filtered_.empty()) {
                selected_=selected_ ? selected_-1 : filtered_.size()-1;
            } else if (button==next_ && !filtered_.empty()) {
                selected_=(selected_+1)%filtered_.size();
            } else if (button==filter_) { allParts_=!allParts_;Filter(); }
            else if (button==isolate_) { isolated_=!isolated_; }
            else if (button==highlights_) { highlightsEnabled_=!highlightsEnabled_; }
            else if (button==frame_) { FrameBoth(); }
            Refresh();
        }
    }

private:
    const std::optional<lv::ComparedPart>& Current(const lv::ModelPartComparison& row) const {
        return showAfter_ ? row.After : row.Before;
    }

    const lv::ModelPartComparison* Selected() const {
        return filtered_.empty() ? nullptr : &rows_.at(filtered_.at(selected_));
    }

    void Filter() {
        const auto old=filtered_.empty() ? rows_.size() : filtered_[selected_];
        filtered_.clear();
        for (std::size_t i=0;i<rows_.size();++i) {
            if (allParts_ || rows_[i].Changes!=PartChange::None) { filtered_.push_back(i); }
        }
        const auto found=std::ranges::find(filtered_,old);
        selected_=found!=filtered_.end() ? static_cast<std::size_t>(found-filtered_.begin()) : 0;
        if (filtered_.empty()) { isolated_=false; }
    }

    void Visibility() {
        auto& scene=viewer_.GetScene();
        const auto* selected=Selected();
        const auto part=isolated_ && selected ? Current(*selected) : std::nullopt;
        scene.SetIsolatedPart(before_,!showAfter_ && part ? std::optional{part->Index} : std::nullopt);
        scene.SetIsolatedPart(after_,showAfter_ && part ? std::optional{part->Index} : std::nullopt);
        scene.SetVisible(before_,!showAfter_);
        scene.SetVisible(after_,showAfter_);
    }

    void FrameBoth() {
        auto& scene=viewer_.GetScene();
        scene.SetVisible(before_,true);
        scene.SetVisible(after_,true);
        const auto result=viewer_.FrameScene();
        Visibility();
        Require(result);
    }

    lv::UiId Label(std::string text,float size=16,std::vector<lv::UiTextRun> runs={}) {
        lv::UiElement item;
        item.Parent=panel_;
        item.Text=std::move(text);
        item.Runs=std::move(runs);
        item.Layout.WidthSizing=lv::UiSizing::Fill;
        item.Layout.HeightSizing=lv::UiSizing::Hug;
        item.Typography.Size=size;
        item.Typography.Padding={2,2,2,2};
        item.BlocksInput=false;
        return Require(viewer_.GetUi().Add(item));
    }

    lv::UiId Row() {
        lv::UiElement item;
        item.Parent=panel_;
        item.Kind=lv::UiKind::Panel;
        item.Layout.WidthSizing=lv::UiSizing::Fill;
        item.Layout.Height=36;
        item.Container.Flow=lv::UiFlow::Row;
        return Require(viewer_.GetUi().Add(item));
    }

    lv::UiId Button(lv::UiId parent,std::string text) {
        lv::UiElement item;
        item.Parent=parent;
        item.Kind=lv::UiKind::Button;
        item.Text=std::move(text);
        item.Layout.WidthSizing=item.Layout.HeightSizing=lv::UiSizing::Fill;
        item.Typography.Size=14;
        item.Typography.Horizontal=lv::UiAlign::Center;
        item.Typography.Padding={3,3,3,3};
        item.Normal.Fill.fill({.13f,.27f,.37f,1});
        item.Normal.Radius.fill(5);
        item.Hover=item.Normal;
        item.Hover->Fill.fill({.20f,.39f,.51f,1});
        item.Focused=item.Normal;
        item.Focused->Border={.45f,.77f,1,1};
        item.Focused->BorderWidth=2;
        return Require(viewer_.GetUi().Add(item));
    }

    void Build() {
        lv::UiElement panel;
        panel.Kind=lv::UiKind::Panel;
        panel.Layout.AnchorX=panel.Layout.PivotX=1;
        panel.Layout.X=-Margin;
        panel.Layout.Y=Margin;
        panel.Layout.Width=320;
        panel.Layout.Height=490;
        panel.Container.Flow=lv::UiFlow::Column;
        panel.Container.Overflow=lv::UiOverflow::Scroll;
        panel.Container.Padding.fill(13);
        panel.Normal.Fill.fill({.049f,.074f,.105f,.97f});
        panel.Normal.Radius.fill(10);
        panel_=Require(viewer_.GetUi().Add(panel));
        Label("Model Comparison",22);
        revision_=Label("");
        auto row=Row();
        beforeButton_=Button(row,"Before");
        afterButton_=Button(row,"After");
        const auto legend=[&](std::initializer_list<std::pair<PartChange,const char*>> entries) {
            std::vector<lv::UiTextRun> runs;
            for (const auto& [type,label] : entries) {
                const auto count=std::ranges::count_if(rows_,[&](const auto& item) { return lv::HasPartChange(item.Changes,type); });
                if (!runs.empty()) { runs.push_back({.Text="  |  "}); }
                runs.push_back({.Text=std::to_string(count)+" "+label,.Color=Color(type)});
            }
            Label("",14,std::move(runs));
        };
        legend({{PartChange::Added,"added"},{PartChange::Removed,"removed"},{PartChange::Moved,"moved"}});
        legend({{PartChange::Mesh,"mesh"},{PartChange::Material,"material"},{PartChange::Unresolved,"unresolved"}});
        current_=Label("");
        row=Row();
        previous_=Button(row,"Previous part");
        next_=Button(row,"Next part");
        row=Row();
        filter_=Button(row,"Show all parts");
        isolate_=Button(row,"Isolate part");
        row=Row();
        highlights_=Button(row,"Hide highlights");
        frame_=Button(row,"Frame both");
        Require(viewer_.SetDebugOptions({.DepthTest=false}));
    }

    void Resize(int width,int height) {
        if (width<=0 || height<=0) { return; }
        auto& ui=viewer_.GetUi();
        auto panel=Require(ui.Get(panel_));
        const float w=std::clamp(width*.35f,170.f,320.f), h=std::clamp(height-2*Margin,50.f,490.f);
        if (panel.Layout.Width==w && panel.Layout.Height==h) { return; }
        panel.Layout.Width=w;
        panel.Layout.Height=h;
        Require(ui.Set(panel_,panel));
    }

    void Text(lv::UiId id,const std::string& text) {
        if (!viewer_.GetUi().SetRuntimeText(id,text)) { Require(viewer_.GetUi().SetRuntimeText(id,"Part name unavailable")); }
    }

    void Refresh() {
        Visibility();
        const auto& model=viewer_.GetScene().GetObject(showAfter_ ? after_ : before_).Model;
        Text(revision_,std::string(showAfter_ ? "After  " : "Before  ")+Filename(*model));
        Text(filter_,allParts_ ? "Show changes" : "Show all parts");
        Text(isolate_,isolated_ ? "End isolation" : "Isolate part");
        Text(highlights_,highlightsEnabled_ ? "Hide highlights" : "Show highlights");
        const auto* selected=Selected();
        if (selected) {
            Text(current_,std::to_string(selected_+1)+" / "+std::to_string(filtered_.size())+"   "+selected->Name+
                "\n"+Describe(selected->Changes)+(Current(*selected) ? "" : "\nAbsent in this revision"));
        } else { Text(current_,"No part changes found."); }

        lv::DebugDraw draw;
        if (highlightsEnabled_) {
            for (const auto& row : rows_) {
                if (&row==selected || (isolated_ && selected) || row.Changes==PartChange::None) { continue; }
                if (draw.Lines().size()+32>=lv::MaxDebugLines) { break; }
                if (const auto& part=Current(row)) {
                    auto color=Color(row.Changes);
                    color[3]=.58f;
                    draw.DrawBox(part->MeshBounds,color,part->Transform);
                }
            }
            if (selected) {
                const auto& displayed=Current(*selected);
                const auto& other=showAfter_ ? selected->Before : selected->After;
                if (const auto& part=displayed ? displayed : other) {
                    auto color=Color(selected->Changes);
                    if (!displayed) { color[3]=.45f; }
                    draw.DrawBox(part->MeshBounds,color,part->Transform);
                }
                if (selected->Before && selected->After && lv::HasPartChange(selected->Changes,PartChange::Moved)) {
                    const auto a=selected->Before->Transform.TransformPoint({}),b=selected->After->Transform.TransformPoint({});
                    if (std::hypot(double(b.X)-a.X,double(b.Y)-a.Y,double(b.Z)-a.Z)>1e-6) { draw.DrawArrow(a,b,Color(PartChange::Moved)); }
                }
            }
        }
        Require(viewer_.SetDebugDraw(draw));
    }

    lv::Viewer& viewer_;
    lv::ObjectId before_,after_;
    std::vector<lv::ModelPartComparison> rows_;
    std::vector<std::size_t> filtered_;
    std::size_t selected_=0;
    bool showAfter_=true,allParts_=false,isolated_=false,highlightsEnabled_=true;
    std::optional<std::array<float,2>> click_;
    lv::UiId panel_{},revision_{},current_{},beforeButton_{},afterButton_{},previous_{},next_{},filter_{},isolate_{},highlights_{},frame_{};
};

int Run(std::span<const std::filesystem::path> args) {
    std::vector<std::filesystem::path> models;
    lv::ViewerRunOptions run;
    run.AdvanceAnimations=false;
    for (std::size_t i=0;i<args.size();++i) {
        if (args[i]=="--help") {
            std::puts("Usage: minvex_comparison_viewer before.glb after.glb [--frames N]");
            return 0;
        }
        if (args[i]=="--frames" && i+1<args.size()) {
            const auto value=args[++i].string();
            const auto [end,error]=std::from_chars(value.data(),value.data()+value.size(),run.FrameLimit);
            if (error!=std::errc{} || end!=value.data()+value.size()) { throw std::invalid_argument("Invalid frame limit."); }
        } else if (models.size()<2 && !args[i].native().starts_with(std::filesystem::path("--").native())) {
            models.push_back(args[i]);
        } else { throw std::invalid_argument("Unknown argument. Use --help for usage."); }
    }
    if (models.size()!=2) { throw std::invalid_argument("Provide the two model revisions. Use --help for usage."); }
    lv::ViewerOptions options;
    options.Width=Width;
    options.Height=Height;
    options.Title="Minvex Model Comparison";
    options.Quality=minvex_examples::Quality(lv::QualityPreset::Low);
    options.AutoFrame=false;
    lv::Viewer viewer(options);
    const auto before=Require(viewer.AddModel(models[0])),after=Require(viewer.AddModel(models[1]));
    const auto& scene=viewer.GetScene();
    auto rows=Require(lv::CompareModelVersions(*scene.GetObject(before).Model,*scene.GetObject(after).Model));
    ComparisonPanel panel(viewer,before,after,std::move(rows));
    run.OnFrame=[&](lv::Viewer&,const lv::ViewerFrameInfo&) { panel.Update(); };
    run.OnInput=[&](lv::Viewer&,const lv::ViewerInputEvent& input) { return panel.Input(input); };
    Require(viewer.Run(run));
    return 0;
}
}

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
