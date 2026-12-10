#include <minvex/ProductConfigurator.h>
#include <minvex/Viewer.h>

#include <algorithm>
#include <charconv>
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

class ProductPanel {
public:
    ProductPanel(lv::Viewer& viewer,lv::ProductConfigurator& product,std::filesystem::path path)
        : viewer_(viewer),product_(product),path_(std::move(path)),draft_(product.Selection()) {
        lv::UiElement panel;
        panel.Kind=lv::UiKind::Panel;
        panel.Layout.Width=320;
        panel.Layout.Height=590;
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
    }

    void Resize(int width,int height) {
        if (width<=0 || height<=0) { return; }
        auto& ui=viewer_.GetUi();
        auto panel=Require(ui.Get(panel_));
        const auto w=std::clamp(width*.35f,170.f,320.f);
        const auto h=std::clamp(height-2*Margin,50.f,590.f);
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
            Refresh();
        }
    }

private:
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
    std::size_t slot_=0;
    lv::UiId panel_{},finishText_{},slotText_{},partText_{},status_{},applied_{},feedback_{};
    lv::UiId previousFinish_{},nextFinish_{},previousSlot_{},nextSlot_{},previousPart_{},nextPart_{},apply_{},save_{},load_{};
};

int Run(std::span<const std::filesystem::path> args) {
    std::filesystem::path path,selectionPath;
    lv::ViewerRunOptions run;
    bool restore=false;
    for (std::size_t i=0;i<args.size();++i) {
        if (args[i]=="--help") {
            std::puts("Usage: minvex_product_viewer catalog.mvxcatalog.json [--selection path] [--restore] [--frames N]");
            return 0;
        }
        if (args[i]=="--selection" && i+1<args.size()) { selectionPath=args[++i]; }
        else if (args[i]=="--restore") { restore=true; }
        else if (args[i]=="--frames" && i+1<args.size()) {
            const auto value=args[++i].string();
            const auto [end,error]=std::from_chars(value.data(),value.data()+value.size(),run.FrameLimit);
            if (error!=std::errc{} || end!=value.data()+value.size()) { throw std::invalid_argument("Invalid frame limit."); }
        } else if (path.empty() && !args[i].native().starts_with(std::filesystem::path("--").native())) {
            path=args[i];
        } else { throw std::invalid_argument("Unknown argument. Use --help for usage."); }
    }
    if (path.empty()) { throw std::invalid_argument("Provide a product catalog. Use --help for usage."); }
    if (selectionPath.empty()) { selectionPath=path;selectionPath+=".mvxproduct.json"; }
    auto catalog=Require(lv::LoadProductCatalog(path));
    lv::ViewerOptions options;
    options.Width=Width;
    options.Height=Height;
    options.Title="Minvex Product Configurator";
    lv::Viewer viewer(options);
    const auto object=Require(viewer.AddModel(catalog.Model));
    lv::AssetRegistry accessories;
    lv::ProductConfigurator product(viewer.GetScene(),object,accessories,std::move(catalog));
    if (restore) {
        Require(product.Load(selectionPath));
        Require(viewer.FrameScene());
    }
    ProductPanel panel(viewer,product,std::move(selectionPath));
    run.OnFrame=[&](lv::Viewer&,const lv::ViewerFrameInfo&) { panel.Update(); };
    run.OnInput=[&](lv::Viewer&,const lv::ViewerInputEvent& input) {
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
    try {
        const std::vector<std::filesystem::path> args(argv+1,argv+argc);
        return Run(args);
    } catch (const std::exception& error) {
        std::fprintf(stderr,"%s\n",error.what());
        return 1;
    }
}
