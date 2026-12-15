#pragma once
#include <minvex/Viewer.h>
#include <algorithm>
#include <chrono>
#include <deque>
#include <numeric>
#include <stdexcept>

namespace studio {
// Shared controls for the frame monitor and temperature feed. Only the
// toolbar buttons consume pointer events. The plot itself passes them through.
class LiveGraph {
    struct Palette {
        const char* Name;
        lv::UiColor Background,Text,Trace,Average,Guide;
    };
    static constexpr Palette Themes[]{
        {"Mint",{.025f,.065f,.11f,.96f},{.94f,.97f,1,1},{.25f,.92f,.81f,1},{1,.8f,.36f,1},{1,.49f,.4f,.9f}},
        {"Iris",{.085f,.064f,.17f,.96f},{.98f,.96f,1,1},{.75f,.62f,1,1},{.35f,.87f,1,1},{1,.58f,.36f,.95f}},
        {"Paper",{.98f,.99f,1,.97f},{.08f,.14f,.23f,1},{.02f,.32f,.77f,1},{.62f,.19f,.54f,1},{.78f,.24f,.02f,.95f}}
    };
    using Kind=lv::UiGraphKind;
    struct Mode {Kind Type; const char* Label;};
    static constexpr Mode Modes[]{
        {Kind::Area,"Area"},{Kind::Curve,"Curve"},{Kind::CurveArea,"Curve+"},
        {Kind::Step,"Step"},{Kind::Bars,"Bars"},{Kind::Points,"Points"},{Kind::Line,"Line"}
    };
    static constexpr lv::ViewerKey Keys[]{lv::ViewerKey::T,lv::ViewerKey::W,lv::ViewerKey::A,lv::ViewerKey::P,lv::ViewerKey::S};
    lv::UiCanvas& ui_;
    lv::UiGraphOptions options_;
    lv::UiId panel_=lv::NoUi;
    std::array<lv::UiId,std::size(Keys)> buttons_{};
    std::size_t theme_=0;
    std::size_t averageCount_;
    bool subsecond_;
    std::deque<double> recent_;
    bool visible_=false;

    const Mode* CurrentMode() const {
        const auto mode=std::ranges::find(Modes,options_.Kind,&Mode::Type);
        if (mode==std::end(Modes)) throw std::invalid_argument("Unknown graph mode.");
        return mode;
    }
    bool Curved() const {return options_.Kind==Kind::Curve||options_.Kind==Kind::CurveArea;}
    void Style() {
        const auto& colors=Themes[theme_];
        options_.Line=colors.Trace;
        options_.Overlays.front().Color=colors.Average;
        if (options_.Reference) options_.Reference->Color=colors.Guide;
        auto panel=ui_.Get(panel_).Value();
        panel.Normal.Fill.fill(colors.Background);
        panel.Normal.Text=colors.Text;
        ui_.Set(panel_,panel).Value();
        constexpr float widths[]{80,58,69,65,60};
        float x=0;
        for (std::size_t i=0;i<buttons_.size();++i) {
            const bool active=i==2&&options_.Overlays.front().Visible;
            auto b=ui_.Get(buttons_[i]).Value();
            b.Visible=Keys[i]!=lv::ViewerKey::S||Curved();
            b.Layout={x,168,Curved()?widths[i]:82.f,32};
            x+=b.Layout.Width+(Curved()?5.f:8.f);
            b.Typography.Size=Curved()?12.f:13.f;
            b.Normal.Fill.fill(active?colors.Average:colors.Background);
            b.Normal.Text=active?colors.Background:colors.Text;
            b.Hover=b.Normal;
            b.Hover->Border=colors.Trace;
            b.Hover->BorderWidth=2;
            b.Focused=b.Hover;
            b.Pressed=b.Normal;
            b.Pressed->Fill.fill(colors.Trace);
            b.Pressed->Text=colors.Background;
            ui_.Set(buttons_[i],b).Value();
        }
    }
    void Labels() {
        ui_.SetRuntimeText(buttons_[0],std::string("T  ")+CurrentMode()->Label).Value();
        const auto seconds=options_.WindowSeconds==.5?"0.5":std::to_string(int(options_.WindowSeconds));
        ui_.SetRuntimeText(buttons_[1],"W  "+seconds+" s").Value();
        ui_.SetRuntimeText(buttons_[2],"A  Avg "+std::to_string(averageCount_)).Value();
        ui_.SetRuntimeText(buttons_[3],std::string("P  ")+Themes[theme_].Name).Value();
        if (Curved()) ui_.SetRuntimeText(buttons_[4],"S  "+std::to_string(int(options_.CurveStrength*100))+"%").Value();
    }
public:
    LiveGraph(lv::UiCanvas& ui,lv::UiGraphOptions options,std::size_t averageCount,bool subsecond=false)
        :ui_(ui),options_(std::move(options)),averageCount_(averageCount),subsecond_(subsecond) {
        options_.Overlays={{"Avg "+std::to_string(averageCount),{},Curved()?Kind::Curve:Kind::Line,false}};
    }
    lv::UiId Panel() const {return panel_;}
    bool Visible() const {return visible_;}
    const lv::UiGraphOptions& Options() const {return options_;}
    void Open() {
        lv::UiElement panel;
        panel.Kind=lv::UiKind::Panel;
        panel.Layout={-20,20,352,162,1,0,1,0};
        panel.Normal.Radius.fill(12);
        panel.BlocksInput=false;
        panel_=ui_.Add(panel).Value();
        for (std::size_t i=0;i<buttons_.size();++i) {
            lv::UiElement b;
            b.Kind=lv::UiKind::Button;
            b.Parent=panel_;
            b.Typography.Padding.fill(1);
            b.Typography.Horizontal=lv::UiAlign::Center;
            b.Typography.Weight=600;
            b.Normal.Radius.fill(8);
            buttons_[i]=ui_.Add(b).Value();
        }
        visible_=true;
        Style();
        Labels();
        Reset();
    }
    void Reset() {
        recent_.clear();
        ui_.SetRuntimeGraph(panel_,options_).Value();
    }
    void Close() {
        ui_.Remove(panel_).Value();
        panel_=lv::NoUi;
        visible_=false;
    }
    void ToggleVisibility() {
        auto panel=ui_.Get(panel_).Value();
        panel.Visible=!visible_;
        ui_.Set(panel_,panel).Value();
        visible_=panel.Visible;
    }
    bool Key(lv::ViewerKey key) {
        if (!visible_) return false;
        using enum lv::ViewerKey;
        if (key==T) {
            const auto next=CurrentMode()+1;
            options_.Kind=next==std::end(Modes)?Modes[0].Type:next->Type;
            options_.Overlays.front().Kind=Curved()?Kind::Curve:Kind::Line;
            Style();
        } else if (key==S&&Curved()) {
            options_.CurveStrength=options_.CurveStrength>.25f?options_.CurveStrength-.25f:1.f;
        } else if (key==W) {
            auto& seconds=options_.WindowSeconds;
            if (seconds==10) seconds=30;
            else if (seconds==30) seconds=5;
            else if (seconds==5&&subsecond_) seconds=.5;
            else seconds=10;
        } else if (key==A) {
            auto& avg=options_.Overlays.front();
            avg.Visible=!avg.Visible;
            Style();
        } else if (key==P) {
            theme_=(theme_+1)%std::size(Themes);
            Style();
        } else return false;
        Labels();
        ui_.UpdateGraphOptions(panel_,options_).Value();
        return true;
    }
    bool Activate(lv::UiId id) {
        const auto it=std::find(buttons_.begin(),buttons_.end(),id);
        return it!=buttons_.end()&&Key(Keys[it-buttons_.begin()]);
    }
    void Push(double time,double value,bool gap=false) {
        if (gap) recent_.clear();
        recent_.push_back(value);
        if (recent_.size()>averageCount_) recent_.pop_front();
        const double mean=std::accumulate(recent_.begin(),recent_.end(),0.)/recent_.size();
        ui_.PushGraphSamples(panel_,time,std::array{value,mean},gap).Value();
    }
};

// Measure actual submission intervals, including pacing. Without the graph,
// a stationary model can keep using the viewer's on-demand rendering.
class FrameGraph : public LiveGraph {
    using Clock=std::chrono::steady_clock;
    lv::Viewer& viewer_;
    std::optional<Clock::time_point> last_;
    Clock::time_point start_{};
public:
    explicit FrameGraph(lv::Viewer& viewer):LiveGraph(viewer.GetUi(),{"Frame interval","ms"},12,true),viewer_(viewer) {}
    void Toggle() {
        if (Visible()) {
            Close();
        } else {
            Open();
            last_.reset();
        }
    }
    void Submitted() {
        if (!Visible()) return;
        const auto now=Clock::now();
        if (!last_) {
            start_=now;
            viewer_.RequestRedraw().Value();
        } else {
            const double seconds=std::chrono::duration<double>(now-start_).count();
            const double ms=std::chrono::duration<double,std::milli>(now-*last_).count();
            Push(seconds,ms);
        }
        last_=now;
    }
};
} // namespace studio
