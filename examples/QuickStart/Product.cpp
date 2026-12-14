#include "../ExampleQuality.h"
#include <minvex/Inspection.h>
#include <minvex/ProductConfigurator.h>
#include <minvex/Viewer.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <ranges>

namespace {
template<class T>
T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message); }
    return std::move(result).Value();
}

constexpr int Width=1280,Height=720;
constexpr float Margin=14;

struct PlacedModel {
    lv::ObjectId Id;
    lv::ModelHandle Model;
    std::array<float,16> World;
    bool operator==(const PlacedModel&) const = default;
};

std::vector<PlacedModel> CaptureAssembly(const lv::Scene& scene, const lv::ProductConfigurator& product, lv::ObjectId root) {
    std::vector<PlacedModel> models;
    const auto append=[&](lv::ObjectId id) {
        const auto& object=scene.GetObject(id);
        if (!object.Model || object.Model->Parts.empty()) { throw std::runtime_error("An assembly model is missing."); }
        models.push_back({id,object.Model,scene.GetWorldTransform(id).Elements});
    };
    append(root);
    for (const auto& slot : product.Catalog().Slots) {
        if (const auto mounted=product.Mounted(slot.Id)) { append(mounted); }
    }
    return models;
}

std::vector<lv::AssemblyPartPair> MountedPairs(std::span<const PlacedModel> models) {
    std::vector<lv::AssemblyPartPair> pairs;
    for (std::size_t j=1;j<models.size();++j) {
        for (std::size_t i=0;i<j;++i) {
            const auto& first=models[i];
            const auto& second=models[j];
            for (std::size_t a=0;a<first.Model->Parts.size();++a) {
                for (std::size_t b=0;b<second.Model->Parts.size();++b) {
                    if (pairs.size()==lv::MaxAssemblyInspectionPairs) { throw std::length_error("Too many assembly part pairs."); }
                    pairs.push_back({{first.Id,a},{second.Id,b}});
                }
            }
        }
    }
    return pairs;
}

class ProductPanel {
public:
    ProductPanel(lv::Viewer& viewer,lv::ProductConfigurator& product,std::filesystem::path path,
                 lv::ObjectId root,bool inspect)
        : viewer_(viewer),product_(product),path_(std::move(path)),draft_(product.Selection()),root_(root),inspect_(inspect) {
        lv::UiElement panel;
        panel.Kind=lv::UiKind::Panel;
        panel.Layout.Width=320;
        panel.Layout.Height=PanelHeight();
        panel.Layout.AnchorX=panel.Layout.PivotX=1;
        panel.Layout.X=-Margin;
        panel.Layout.Y=Margin;
        panel.Container.Flow=lv::UiFlow::Column;
        panel.Container.Overflow=lv::UiOverflow::Scroll;
        panel.Container.Padding.fill(14);
        panel.Normal.Fill.fill({.055f,.075f,.10f,.97f});
        panel.Normal.Radius.fill(10);
        panel_=Require(viewer_.GetUi().Add(panel));
        Label(product_.Catalog().Name,22);
        if (inspect_) {
            inspectionStatus_=Label("Checking surfaces...");
            pairText_=Label("");
            auto row=Row();
            previousPair_=Button(row,"Previous pair");
            nextPair_=Button(row,"Next pair");
            row=Row();
            focus_=Button(row,"Focus crossing");
            section_=Button(row,"Section");
            auto debug=Require(viewer_.GetDebugOptions());
            debug.DepthTest=false;
            Require(viewer_.SetDebugOptions(debug));
        }
        finishText_=Label("");
        auto row=Row();
        previousFinish_=Button(row,"Previous finish");
        nextFinish_=Button(row,"Next finish");
        if (!product_.Catalog().Slots.empty()) {
            slotText_=Label("");
            row=Row();
            previousSlot_=Button(row,"Previous slot");
            nextSlot_=Button(row,"Next slot");
            partText_=Label("");
            row=Row();
            previousPart_=Button(row,"Previous part");
            nextPart_=Button(row,"Next part");
        }
        status_=Label("");
        apply_=Button(Row(),"Apply selection");
        row=Row();
        save_=Button(row,"Save selection");
        load_=Button(row,"Restore selection");
        applied_=Label("");
        feedback_=Label("");
        Refresh();
        RefreshInspection();
    }

    void Resize(int width,int height) {
        if (width<=0 || height<=0) { return; }
        width_=width;
        height_=height;
        auto& ui=viewer_.GetUi();
        auto panel=Require(ui.Get(panel_));
        const auto w=std::clamp(width*.35f,170.f,320.f);
        const auto h=std::clamp(height-2*Margin,50.f,PanelHeight());
        if (panel.Layout.Width==w && panel.Layout.Height==h) { return; }
        panel.Layout.Width=w;
        panel.Layout.Height=h;
        Require(ui.Set(panel_,panel));
    }

    void Update() {
        for (const auto button : Require(viewer_.GetUi().PollActivations())) {
            if (button==previousFinish_) { MoveFinish(-1); }
            else if (button==nextFinish_) { MoveFinish(1); }
            else if (button==previousSlot_) { slot_=Move(slot_,product_.Catalog().Slots.size(),-1); }
            else if (button==nextSlot_) { slot_=Move(slot_,product_.Catalog().Slots.size(),1); }
            else if (button==previousPart_) { MovePart(-1); }
            else if (button==nextPart_) { MovePart(1); }
            else if (button==apply_) { Report(product_.Apply(draft_),"Selection applied."); }
            else if (button==save_) { Report(product_.Save(path_),"Applied selection saved."); }
            else if (button==load_) {
                auto result=product_.Load(path_);
                if (result) { draft_=product_.Selection(); }
                Report(result,"Selection restored.");
            }
            else if (!crossings_.empty()) {
                if (button==previousPair_ || button==nextPair_) {
                    pair_=Move(pair_,crossings_.size(),button==nextPair_ ? 1 : -1);
                    ShowCrossing();
                } else if (button==focus_) { FocusCrossing(); }
                else if (button==section_) {
                    cut_=!cut_;
                    ShowCrossing();
                }
            }
            Refresh();
        }
        RefreshInspection();
    }

    void Exercise(std::uint64_t frame) {
        const auto check=[](bool condition,const char* message) {
            if (!condition) { throw std::runtime_error(message); }
        };
        if (frame==0) {
            check(crossings_.empty() && inspectionMessage_=="No surface crossings","The exercise requires the clear sensor option at startup.");
            Click(nextPart_);
            Click(apply_);
            Update();
            check(crossings_.size()==1,"Applying the crossing sensor should expose one pair.");
        } else if (frame==1) {
            check(Require(viewer_.GetRenderDebugInfo()).LineCount>=4,"Crossing marks should reach the renderer.");
            const auto camera=viewer_.GetScene().MainCamera.ViewProjection(1).Elements;
            Click(section_);
            Click(focus_);
            Click(save_);
            Update();
            check(viewer_.GetScene().GetSectionPlane().has_value() && camera!=viewer_.GetScene().MainCamera.ViewProjection(1).Elements,
                "Section and focus should reveal the selected crossing.");
        } else if (frame==2) {
            Click(previousPart_);
            Click(apply_);
            Update();
            check(crossings_.empty() && !viewer_.GetScene().GetSectionPlane(),"The clear option should reset the markers and section.");
        } else if (frame==3) {
            check(Require(viewer_.GetRenderDebugInfo()).LineCount==0,"The clear option should submit no crossing marks.");
            Click(load_);
            Update();
            check(crossings_.size()==1,"Restoring a selection should recalculate the crossing.");
        } else if (frame==4) {
            check(Require(viewer_.GetRenderDebugInfo()).LineCount>=4,"Restoring a selection should redraw its crossing marks.");
            exercised_=true;
        }
    }

    bool Exercised() const noexcept { return exercised_; }

private:
    float PanelHeight() const { return inspect_ ? 692.f : 590.f; }

    void Click(lv::UiId id) {
        const auto boxes=Require(viewer_.GetUi().ResolveLayout(static_cast<float>(width_),static_cast<float>(height_)));
        const auto box=std::ranges::find(boxes,id,&lv::UiLayoutBox::Id);
        if (box==boxes.end() || !box->Enabled || !box->Visible) { throw std::runtime_error("The exercise button is unavailable."); }
        lv::ViewerInputEvent event;
        event.Type=lv::ViewerInputType::MouseDown;
        event.Button=lv::ViewerMouseButton::Left;
        event.X=box->Transform[4]+box->Width*.5f;
        event.Y=box->Transform[5]+box->Height*.5f;
        Require(viewer_.ProcessInput(event));
        event.Type=lv::ViewerInputType::MouseUp;
        Require(viewer_.ProcessInput(event));
    }

    static std::size_t Move(std::size_t index,std::size_t count,int step) {
        return step>0 ? (index+1)%count : (index ? index-1 : count-1);
    }

    std::string FinishName(std::string_view id) const {
        const auto& finishes=product_.Catalog().Finishes;
        const auto found=std::ranges::find(finishes,id,&lv::ProductFinish::Id);
        return found==finishes.end() ? "Original" : found->Name;
    }

    void MoveFinish(int step) {
        const auto& finishes=product_.Catalog().Finishes;
        const auto found=std::ranges::find(finishes,draft_.Finish,&lv::ProductFinish::Id);
        const auto index=found==finishes.end() ? 0 : std::size_t(found-finishes.begin())+1;
        const auto next=Move(index,finishes.size()+1,step);
        draft_.Finish=next ? finishes[next-1].Id : "original";
        Text(feedback_,"");
    }

    void MovePart(int step) {
        const auto& slot=product_.Catalog().Slots[slot_];
        const auto choice=draft_.Parts.find(slot.Id);
        const auto found=choice==draft_.Parts.end() ? slot.Options.end() :
            std::ranges::find(slot.Options,choice->second,&lv::ProductPartOption::Id);
        const auto index=found==slot.Options.end() ? 0 : std::size_t(found-slot.Options.begin())+1;
        const auto next=Move(index,slot.Options.size()+1,step);
        if (next) { draft_.Parts[slot.Id]=slot.Options[next-1].Id; }
        else { draft_.Parts.erase(slot.Id); }
        Text(feedback_,"");
    }

    lv::UiId Label(std::string text,float size=16) {
        lv::UiElement item;
        item.Parent=panel_;
        item.Text=std::move(text);
        item.Layout.WidthSizing=lv::UiSizing::Fill;
        item.Layout.HeightSizing=lv::UiSizing::Hug;
        item.Typography.Size=size;
        item.Typography.Padding={2,3,2,3};
        item.BlocksInput=false;
        return Require(viewer_.GetUi().Add(item));
    }

    lv::UiId Row() {
        lv::UiElement item;
        item.Kind=lv::UiKind::Panel;
        item.Parent=panel_;
        item.Layout.WidthSizing=lv::UiSizing::Fill;
        item.Layout.Height=36;
        item.Container.Flow=lv::UiFlow::Row;
        return Require(viewer_.GetUi().Add(item));
    }

    lv::UiId Button(lv::UiId row,std::string text) {
        lv::UiElement item;
        item.Kind=lv::UiKind::Button;
        item.Parent=row;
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

    void Text(lv::UiId id,const std::string& value) { Require(viewer_.GetUi().SetRuntimeText(id,value)); }

    void Report(const lv::Result<void>& result,const char* success) {
        Text(feedback_,result ? success : result.Error().Message);
    }

    void RefreshInspection() {
        if (!inspect_) { return; }
        std::string status;
        try {
            auto placed=CaptureAssembly(viewer_.GetScene(),product_,root_);
            if (placed==placed_) { return; }
            placed_=std::move(placed);
            const auto pairs=MountedPairs(placed_);
            auto report=Require(lv::InspectAssemblyInterference(viewer_.GetScene(),pairs));
            crossings_=std::move(report);
            status=pairs.empty() ? "Mount a part to inspect surfaces." : crossings_.empty() ? "No surface crossings" :
                std::to_string(crossings_.size())+(crossings_.size()==1 ? " crossing pair" : " crossing pairs");
        } catch (const std::exception& error) {
            crossings_.clear();
            status=std::string("Inspection incomplete. ")+error.what();
            if (status==inspectionMessage_) { return; }
        }
        inspectionMessage_=std::move(status);
        Text(inspectionStatus_,inspectionMessage_);
        pair_=0;
        if (crossings_.empty()) { cut_=false; }
        ShowCrossing();
    }

    std::string PartName(lv::AssemblyPartRef part) const {
        const auto name=lv::AssemblyInspection(viewer_.GetScene(),part.Object).PartName(part.Part);
        if (part.Object==root_) { return name; }
        const auto& object=viewer_.GetScene().GetObject(part.Object);
        return object.Model->Parts.size()==1 ? object.Name : object.Name+" / "+name;
    }

    lv::Bounds CrossingBounds() const {
        const auto& segments=crossings_[pair_].Crossings;
        lv::Bounds bounds{segments.front().Start,segments.front().Start};
        for (const auto& segment : segments) {
            for (const auto p : {segment.Start,segment.End}) {
                bounds.Min={std::min(bounds.Min.X,p.X),std::min(bounds.Min.Y,p.Y),std::min(bounds.Min.Z,p.Z)};
                bounds.Max={std::max(bounds.Max.X,p.X),std::max(bounds.Max.Y,p.Y),std::max(bounds.Max.Z,p.Z)};
            }
        }
        return bounds;
    }

    void FocusCrossing() {
        const auto [lo,hi]=CrossingBounds();
        auto camera=viewer_.GetScene().MainCamera;
        const auto from=camera.Position,to=camera.Target;
        const lv::Vec3 heading{from.X-to.X,from.Y-to.Y,from.Z-to.Z};
        const auto distance=std::hypot(heading.X,heading.Y,heading.Z);
        const auto size=std::max({hi.X-lo.X,hi.Y-lo.Y,hi.Z-lo.Z,.04f});
        const auto ratio=std::clamp(size*4/distance,.08f,1.f);
        camera.Target={(lo.X+hi.X)*.5f,(lo.Y+hi.Y)*.5f,(lo.Z+hi.Z)*.5f};
        camera.Position={camera.Target.X+heading.X*ratio,camera.Target.Y+heading.Y*ratio,camera.Target.Z+heading.Z*ratio};
        camera.NearPlane=std::min(camera.NearPlane,distance*ratio*.05f);
        camera.OrthographicHeight=size*3;
        Require(viewer_.SetCamera(camera));
    }

    void ShowCrossing() {
        lv::DebugDraw marks;
        auto& scene=viewer_.GetScene();
        std::optional<lv::SectionPlane> plane;
        std::string label;
        if (!crossings_.empty()) {
            const auto& crossing=crossings_[pair_];
            const auto [lo,hi]=CrossingBounds();
            const lv::Vec3 center{(lo.X+hi.X)*.5f,(lo.Y+hi.Y)*.5f,(lo.Z+hi.Z)*.5f};
            const auto size=std::max({hi.X-lo.X,hi.Y-lo.Y,hi.Z-lo.Z,.04f})*.10f;
            const lv::DebugColor color{1,.055f,.10f,1};
            for (const auto& segment : crossing.Crossings) { marks.DrawLine(segment.Start,segment.End,color); }
            marks.DrawLine({center.X-size,center.Y,center.Z},{center.X+size,center.Y,center.Z},color);
            marks.DrawLine({center.X,center.Y-size,center.Z},{center.X,center.Y+size,center.Z},color);
            marks.DrawLine({center.X,center.Y,center.Z-size},{center.X,center.Y,center.Z+size},color);
            if (cut_) { plane=lv::SectionPlane{{0,0,-1},-center.Z-size}; }
            label=std::to_string(pair_+1)+" / "+std::to_string(crossings_.size())+"  "+
                PartName(crossing.Parts.First)+" x "+PartName(crossing.Parts.Second);
            if (crossing.MoreCrossings) { label+=" (sampled)"; }
        }
        scene.SetSectionPlane(plane);
        Require(viewer_.SetDebugDraw(marks));
        Text(pairText_,label);
        Text(section_,cut_ ? "Close section" : "Section");
        for (const auto [id,enabled] : {std::pair{previousPair_,crossings_.size()>1},std::pair{nextPair_,crossings_.size()>1},
                                      std::pair{focus_,!crossings_.empty()},std::pair{section_,!crossings_.empty()}}) {
            auto item=Require(viewer_.GetUi().Get(id));
            item.Enabled=enabled;
            Require(viewer_.GetUi().Set(id,item));
        }
    }

    void Refresh() {
        Text(finishText_,"Finish  "+FinishName(draft_.Finish));
        if (slotText_) {
            const auto& slot=product_.Catalog().Slots[slot_];
            Text(slotText_,"Slot  "+slot.Name);
            const auto entry=draft_.Parts.find(slot.Id);
            const auto option=entry==draft_.Parts.end() ? slot.Options.end() :
                std::ranges::find(slot.Options,entry->second,&lv::ProductPartOption::Id);
            Text(partText_,option==slot.Options.end() ? "Part  Empty" : "Part  "+option->Name);
        }
        const auto check=product_.Check(draft_);
        Text(status_,check ? (draft_==product_.Selection() ? "Selection is applied." : "Compatible. Apply to preview.")
            : check.Error().Message);
        const auto& selection=product_.Selection();
        Text(applied_,"Showing  "+FinishName(selection.Finish)+"  |  "+std::to_string(selection.Parts.size())+" fitted");
    }

    lv::Viewer& viewer_;
    lv::ProductConfigurator& product_;
    std::filesystem::path path_;
    lv::ProductSelection draft_;
    lv::ObjectId root_;
    bool inspect_,cut_=false,exercised_=false;
    int width_=Width,height_=Height;
    std::vector<PlacedModel> placed_;
    std::vector<lv::AssemblyInterference> crossings_;
    std::string inspectionMessage_;
    std::size_t pair_=0;
    std::size_t slot_=0;
    lv::UiId panel_{},finishText_{},slotText_{},partText_{},status_{},applied_{},feedback_{};
    lv::UiId previousFinish_{},nextFinish_{},previousSlot_{},nextSlot_{},previousPart_{},nextPart_{},apply_{},save_{},load_{};
    lv::UiId inspectionStatus_{},pairText_{},previousPair_{},nextPair_{},focus_{},section_{};
};

int Run(std::span<const std::filesystem::path> args) {
    std::filesystem::path path,selectionPath;
    lv::ViewerRunOptions run;
    bool restore=false,inspect=false,exercise=false;
    lv::ProductSelection initial;
    for (std::size_t i=0;i<args.size();++i) {
        if (args[i]=="--help") {
            std::puts("Usage: minvex_product_viewer catalog.mvxcatalog.json [--inspect] [--part SLOT OPTION] [--selection path] [--restore] [--frames N]");
            return 0;
        }
        if (args[i]=="--selection" && i+1<args.size()) { selectionPath=args[++i]; }
        else if (args[i]=="--restore") { restore=true; }
        else if (args[i]=="--inspect") { inspect=true; }
        else if (args[i]=="--exercise") { exercise=true; }
        else if (args[i]=="--part" && i+2<args.size()) {
            const auto slot=args[++i].string();
            if (!initial.Parts.emplace(slot,args[++i].string()).second) { throw std::invalid_argument("Duplicate initial slot."); }
        }
        else if (args[i]=="--frames" && i+1<args.size()) {
            const auto value=args[++i].string();
            const auto [end,error]=std::from_chars(value.data(),value.data()+value.size(),run.FrameLimit);
            if (error!=std::errc{} || end!=value.data()+value.size()) { throw std::invalid_argument("Invalid frame limit."); }
        } else if (path.empty() && !args[i].native().starts_with(std::filesystem::path("--").native())) {
            path=args[i];
        } else { throw std::invalid_argument("Unknown argument. Use --help for usage."); }
    }
    if (path.empty()) { throw std::invalid_argument("Provide a product catalog. Use --help for usage."); }
    if (restore && !initial.Parts.empty()) { throw std::invalid_argument("Choose either --restore or --part."); }
    if (exercise && (!inspect || selectionPath.empty() || initial.Parts.empty())) {
        throw std::invalid_argument("The inspection exercise requires --inspect, an initial clear part, and a selection output path.");
    }
    if (selectionPath.empty()) { selectionPath=path;selectionPath+=".mvxproduct.json"; }
    auto catalog=Require(lv::LoadProductCatalog(path));
    lv::ViewerOptions options;
    options.Width=Width;
    options.Height=Height;
    options.Title="Minvex Product Configurator";
    if (inspect) { options.Quality=minvex_examples::Quality(lv::QualityPreset::Low); }
    lv::Viewer viewer(options);
    const auto object=Require(viewer.AddModel(catalog.Model));
    lv::AssetRegistry accessories;
    lv::ProductConfigurator product(viewer.GetScene(),object,accessories,std::move(catalog));
    if (restore) {
        Require(product.Load(selectionPath));
        Require(viewer.FrameScene());
    } else if (!initial.Parts.empty()) {
        Require(product.Apply(std::move(initial)));
        Require(viewer.FrameScene());
    }
    ProductPanel panel(viewer,product,std::move(selectionPath),object,inspect);
    if (exercise) { run.FrameLimit=5; }
    run.OnFrame=[&](lv::Viewer&,const lv::ViewerFrameInfo& info) {
        if (exercise) { panel.Exercise(info.FrameNumber); }
        else { panel.Update(); }
    };
    run.OnInput=[&](lv::Viewer&,const lv::ViewerInputEvent& input) {
        if (input.Type==lv::ViewerInputType::Resized) { panel.Resize(input.Width,input.Height); }
        return false;
    };
    Require(viewer.Run(run));
    if (exercise && !panel.Exercised()) { throw std::runtime_error("The inspection exercise ended early."); }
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
