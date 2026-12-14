#include "../ExampleQuality.h"
#include "WardrobeScene.h"

#include <minvex/Terrain.h>
#include <minvex/Viewer.h>

#include <cstdio>
#include <string_view>

namespace {

template<class T> T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message); }
    return std::move(result).Value();
}

void AddFloor(lv::Scene& scene) {
    const auto id = scene.AddModel(lv::MakeTerrainModel(lv::TerrainGrid({2,2,4.4,3.5})),{{-2.2f,-.055f,-1.75f}});
    scene.SetName(id,"Studio floor");
    lv::MaterialAsset material;
    material.Shading = lv::ShadingModel::Pbr;
    material.BaseColor = {.16f,.20f,.23f,1};
    material.MetallicFactor = 0;
    material.RoughnessFactor = .9f;
    scene.SetMaterial(id,0,material);
}

lv::UiId Control(lv::UiCanvas& ui, lv::UiId parent, lv::UiKind kind,
                  std::string text, float height, float size) {
    lv::UiElement item;
    item.Parent = parent;
    item.Kind = kind;
    item.Text = std::move(text);
    item.Layout.Height = height;
    item.Layout.WidthSizing = lv::UiSizing::Fill;
    item.Typography.Size = size;
    item.Typography.Padding = {10,0,10,0};
    item.Normal.Text = {.9f,.94f,1,1};
    item.BlocksInput = kind != lv::UiKind::Text;
    if (kind == lv::UiKind::Button) {
        item.Normal.Fill.fill({.105f,.17f,.22f,1});
        item.Normal.Radius.fill(5);
        item.Hover = item.Normal;
        item.Hover->Fill.fill({.17f,.31f,.36f,1});
        item.Focused = item.Normal;
        item.Focused->Border = {.32f,.83f,.80f,1};
        item.Focused->BorderWidth = 1;
    }
    return Require(ui.Add(item));
}

class MotionScene {
public:
    MotionScene(lv::Viewer& viewer, const std::filesystem::path& sources)
        : viewer_(viewer), scene_(viewer.GetScene()), outfit_(scene_, sources) {
        const auto& avatars = outfit_.Avatars();
        models_ = {scene_.GetObject(avatars[0].Body).Model, scene_.GetObject(avatars[1].Body).Model};
        if (models_[0]->Animations.empty() || models_[1]->Animations.empty()) {
            const auto& warnings = models_[0]->Warnings;
            throw std::runtime_error(warnings.empty() ?
                "No human motions are installed. Set MINVEX_HUMAN_ANIMATION_DIR to the local FBX pack." : warnings.front());
        }
        scene_.SetName(avatars[0].Body,"Human (Male)");
        scene_.SetName(avatars[1].Body,"Human (Female)");
        scene_.SetEnvironmentLighting({.Studio=true});
        scene_.Sun = {{-.44f,-.79f,-.42f},{1,.94f,.88f},1.15f,.35f};
        AddFloor(scene_);
        auto camera = wardrobe::ThreeQuarterCamera(true);
        camera.Target = {-.59f,.89f,.10f};
        camera.Position = {.18f,1.22f,4.28f};
        camera.OrthographicHeight = 2.63f;
        Require(viewer_.SetCamera(camera));

        auto& ui = viewer_.GetUi();
        lv::UiElement panel;
        panel.Kind = lv::UiKind::Panel;
        panel.Layout = {18,18,322,634};
        panel.Normal.Fill.fill({.035f,.065f,.09f,.98f});
        panel.Normal.Radius.fill(9);
        panel.Container.Flow = lv::UiFlow::Column;
        panel.Container.Overflow = lv::UiOverflow::Scroll;
        panel.Container.Padding.fill(14);
        panel.Container.GapY = 4;
        const auto header = Require(ui.Add(panel));
        Control(ui,header,lv::UiKind::Text,"인체 애니메이션",40,24);
        Control(ui,header,lv::UiKind::Text,"남성 · 여성   /   제자리 재생",25,15);
        for (const auto& clip : models_[0]->Animations) {
            const auto other = std::ranges::find(models_[1]->Animations,clip.Name,&lv::AnimationClip::Name);
            if (other == models_[1]->Animations.end()) { continue; }
            std::string label = clip.Name;
            std::ranges::replace(label,'_',' ');
            label.erase(std::unique(label.begin(),label.end(),[](char a,char b) { return a==' ' && b==' '; }),label.end());
            const auto button = Control(ui,header,lv::UiKind::Button,label,37,15);
            entries_.push_back({button, {static_cast<std::size_t>(&clip-models_[0]->Animations.data()),
                static_cast<std::size_t>(other-models_[1]->Animations.begin())}});
        }
        if (entries_.empty()) { throw std::runtime_error("The two presets have no shared motion clips."); }
        status_ = Control(ui,header,lv::UiKind::Text,"",34,15);
        lv::UiElement row;
        row.Kind = lv::UiKind::Panel;
        row.Parent = header;
        row.Layout.Height = 37;
        row.Layout.WidthSizing = lv::UiSizing::Fill;
        row.Container.Flow = lv::UiFlow::Row;
        row.Container.GapX = 6;
        const auto controls = Require(ui.Add(row));
        play_ = Control(ui,controls,lv::UiKind::Button,"일시정지",37,15);
        restart_ = Control(ui,controls,lv::UiKind::Button,"처음부터",37,15);
        const auto walk = std::ranges::find_if(entries_,[&](const auto& entry) {
            return models_[0]->Animations[entry.Clips[0]].Name == "Walking";
        });
        Select(walk==entries_.end() ? 0 : static_cast<std::size_t>(walk-entries_.begin()));
    }

    void Frame(const lv::ViewerFrameInfo& frame) {
        for (const auto id : Require(viewer_.GetUi().PollActivations())) {
            if (id == play_) {
                playing_ = !playing_;
                Require(viewer_.GetUi().SetRuntimeText(play_,playing_ ? "일시정지" : "재생"));
            } else if (id == restart_) {
                Sample(0);
            } else if (const auto entry = std::ranges::find(entries_,id,&Entry::Button); entry != entries_.end()) {
                Select(static_cast<std::size_t>(entry-entries_.begin()));
            }
        }
        if (playing_) { Sample(std::fmod(time_+frame.DeltaTimeSeconds,Duration())); }
        if (frame.FrameNumber%4 == 0) { UpdateClock(); }
    }

    void Save(const std::filesystem::path& path) {
        Sample(Duration()*.35);
        Require(viewer_.SaveScene(path));
        Sample(0);
    }

    void Exercise() {
        const auto original = selected_;
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            Select(i);
            const auto& avatars = outfit_.Avatars();
            const std::array initial{scene_.EvaluatePose(avatars[0].Body).Global,scene_.EvaluatePose(avatars[1].Body).Global};
            Sample(Duration()*.42);
            for (std::size_t side = 0; side < avatars.size(); ++side) {
                const auto moved = scene_.EvaluatePose(avatars[side].Body).Global;
                if (std::ranges::equal(initial[side],moved,{},&lv::Mat4::Elements,&lv::Mat4::Elements)) {
                    throw std::runtime_error("A preview clip did not move both characters: " +
                        models_[side]->Animations[entries_[i].Clips[side]].Name);
                }
            }
            std::printf("%s | %.3f s | both characters animated\n",
                models_[0]->Animations[entries_[i].Clips[0]].Name.c_str(),Duration());
        }
        Select(original);
    }

private:
    struct Entry { lv::UiId Button; std::array<std::size_t,2> Clips; };

    double Duration() const { return models_[0]->Animations[entries_[selected_].Clips[0]].Duration; }

    void Sample(double seconds) {
        time_ = seconds;
        for (std::size_t side = 0; side < models_.size(); ++side) {
            wardrobe::SampleInPlace(scene_,outfit_.Avatars()[side],entries_[selected_].Clips[side],time_);
        }
    }

    void Select(std::size_t index) {
        auto& ui = viewer_.GetUi();
        const auto mark = [&](std::size_t entry, bool selected) {
            auto button = Require(ui.Get(entries_[entry].Button));
            button.Normal.Fill.fill(selected ? lv::UiColor{.15f,.42f,.40f,1} : lv::UiColor{.105f,.17f,.22f,1});
            Require(ui.Set(entries_[entry].Button,button));
        };
        mark(selected_,false);
        selected_ = index;
        mark(selected_,true);
        Sample(0);
        UpdateClock();
    }

    void UpdateClock() {
        char clock[48];
        std::snprintf(clock,sizeof(clock),"%.2f / %.2f s",time_,Duration());
        Require(viewer_.GetUi().SetRuntimeText(status_,clock));
    }

    lv::Viewer& viewer_;
    lv::Scene& scene_;
    wardrobe::Wardrobe outfit_;
    std::array<lv::ModelHandle,2> models_;
    std::vector<Entry> entries_;
    lv::UiId status_{}, play_{}, restart_{};
    std::size_t selected_ = 0;
    bool playing_ = true;
    double time_ = 0;
};

} // namespace

int main(int argc, char* argv[]) {
    try {
        bool exercise = false;
        std::filesystem::path save;
        for (int i = 1; i < argc; ++i) {
            const std::string_view arg = argv[i];
            if (arg == "--exercise") { exercise = true; }
            else if (arg == "--save" && i+1 < argc) { save = argv[++i]; }
            else {
                std::fputs("Usage: minvex_human_motion [--save scene.mvxscene.json] [--exercise]\n",stderr);
                return 2;
            }
        }
        const auto garments = wardrobe::SourceDirectory(argv[0]);
        if (garments.empty()) { throw std::runtime_error("The supplied garment catalog could not be found."); }
        lv::ViewerOptions options;
        options.Title = "Minvex | Human Motion";
        options.HighDpi = false;
        options.AutoFrame = false;
        options.ClearColor = {.048f,.075f,.10f,1};
        options.Quality = minvex_examples::Quality(lv::QualityPreset::Medium);
        options.Quality.AllowFallback = true;
        lv::Viewer viewer(options);
        MotionScene scene(viewer,garments);
        if (!save.empty()) { scene.Save(save); }
        if (exercise) { scene.Exercise(); }
        lv::ViewerRunOptions run;
        run.AdvanceAnimations = run.AdvanceCloth = false;
        run.FrameLimit = exercise ? 8 : 0;
        run.OnFrame = [&](lv::Viewer&, const lv::ViewerFrameInfo& frame) {
            scene.Frame(frame);
            if (exercise && frame.FrameNumber == 7 && Require(viewer.GetRenderDebugInfo()).RenderedFrames < 6) {
                throw std::runtime_error("The preview did not render.");
            }
        };
        Require(viewer.Run(run));
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr,"%s\n",error.what());
        return 1;
    }
}
