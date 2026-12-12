#include "SkinningScene.h"
#include <minvex/Viewer.h>

#include <charconv>
#include <cstdio>
#include <string>
#include <string_view>

namespace {
template<class T> T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message + "\n" + result.Error().Hint); }
    return std::move(result).Value();
}

lv::UiId Button(lv::UiCanvas& ui, lv::UiId panel, float x, float y, float width, const char* text) {
    lv::UiElement item;
    item.Kind = lv::UiKind::Button;
    item.Parent = panel;
    item.Layout = {x,y,width,32};
    item.Text = text;
    item.Typography.Size = 14;
    item.Typography.Weight = 600;
    item.Typography.Padding.fill(2);
    item.Typography.Horizontal = lv::UiAlign::Center;
    item.Normal.Fill.fill({.075f,.119f,.153f,1});
    item.Normal.Radius.fill(5);
    item.Hover = item.Normal;
    item.Hover->Fill.fill({.047f,.263f,.271f,1});
    return Require(ui.Add(item));
}
} // namespace

int main(int argc, char* argv[]) {
    try {
        lv::ViewerRunOptions run;
        const bool exercise = argc == 2 && std::string_view(argv[1]) == "--exercise";
        if (exercise) { run.FrameLimit = 7; }
        else if (argc == 3 && std::string_view(argv[1]) == "--frames") {
            const std::string_view count(argv[2]);
            const auto [end, error] = std::from_chars(count.data(), count.data() + count.size(), run.FrameLimit);
            if (error != std::errc{} || end != count.data() + count.size() || !run.FrameLimit) { return 2; }
        } else if (argc != 1) {
            std::fputs("Usage: minvex_quickstart_skinning [--frames N | --exercise]\n", stderr);
            return 2;
        }

        auto options = studio::Options();
        options.Title = "Minvex | Flex coupling";
        lv::Viewer viewer(options);
        const auto arm = skinning::Build(viewer.GetScene());
        auto& player = viewer.GetScene().GetAnimation(arm);
        player.Play(0);

        auto& ui = viewer.GetUi();
        lv::UiElement panel;
        panel.Kind = lv::UiKind::Panel;
        panel.Layout = {20,20,244,134};
        panel.Normal.Fill.fill({.012f,.022f,.035f,.94f});
        panel.Normal.Radius.fill(10);
        const auto controls = Require(ui.Add(panel));
        lv::UiElement label;
        label.Parent = controls;
        label.Layout = {14,6,216,36};
        label.Typography.Padding.fill(0);
        label.Typography.Weight = 600;
        label.Normal.Text = {.35f,.92f,.86f,1};
        label.BlocksInput = false;
        const auto readout = Require(ui.Add(label));
        const auto play = Button(ui,controls,14,47,104,"Pause");
        const auto weights = Button(ui,controls,126,47,104,"Weights");
        const auto flat = Button(ui,controls,14,87,68,"0\xC2\xB0");
        const auto half = Button(ui,controls,88,87,68,"45\xC2\xB0");
        const auto full = Button(ui,controls,162,87,68,"90\xC2\xB0");

        const auto activate = [&](lv::UiId id) {
            if (id == play) {
                if (player.State() == lv::PlaybackState::Playing) { player.Pause(); }
                else { player.Resume(); }
            } else if (id == weights) {
                auto debug = Require(viewer.GetDebugOptions());
                debug.WeightJoint = 1; // Slot 1 of this skin maps to skeleton node 2.
                debug.View = debug.View == lv::DebugView::Lit ? lv::DebugView::BoneWeight : lv::DebugView::Lit;
                Require(viewer.SetDebugOptions(debug));
                Require(ui.SetRuntimeText(weights,debug.View == lv::DebugView::Lit ? "Weights" : "Materials"));
            } else {
                player.Pause();
                player.Seek(id==flat ? 0 : id==half ? .5 : 1);
            }
        };
        run.OnInput = [&](lv::Viewer&, const lv::ViewerInputEvent& event) {
            if (event.Type != lv::ViewerInputType::KeyDown || event.Repeat) { return false; }
            switch (event.Key) {
            case lv::ViewerKey::Space: if (event.Shift) { player.Stop(); } else { activate(play); } break;
            case lv::ViewerKey::Digit0: activate(flat); break;
            case lv::ViewerKey::Digit1: activate(half); break;
            case lv::ViewerKey::Digit2: activate(full); break;
            case lv::ViewerKey::W: activate(weights); break;
            default: return false;
            }
            return true;
        };
        // Viewer advances the clip before this callback. Read the actual bone
        // transform so the display also follows seeks and pause/resume.
        run.OnFrame = [&](lv::Viewer&, const lv::ViewerFrameInfo& frame) {
            for (auto id : Require(ui.PollActivations())) { activate(id); }
            if (exercise) {
                using Key = lv::ViewerKey;
                constexpr Key keys[]{Key::Digit0,Key::Digit1,Key::Digit2,Key::W,Key::W,Key::Space,Key::Space};
                lv::ViewerInputEvent event;
                event.Type = lv::ViewerInputType::KeyDown;
                event.Key = keys[frame.FrameNumber];
                event.Shift = frame.FrameNumber==6;
                Require(viewer.ProcessInput(event));
            }
            const auto tip = player.Evaluate().Global.at(2).TransformPoint({1,0,0});
            const auto degrees = std::lround(std::atan2(tip.Y,tip.X-1)*180/studio::Pi);
            const bool playing = player.State()==lv::PlaybackState::Playing;
            Require(ui.SetRuntimeText(readout,"Elbow    "+std::to_string(degrees)+"\xC2\xB0"));
            Require(ui.SetRuntimeText(play,playing ? "Pause" : "Play"));
            if (exercise) {
                const auto i = frame.FrameNumber;
                constexpr long expected[]{0,45,90,90,90,90,0};
                const auto debug = Require(viewer.GetDebugOptions());
                if (degrees != expected[i] || playing != (i==5) ||
                    debug.View != (i==3 ? lv::DebugView::BoneWeight : lv::DebugView::Lit) ||
                    (i==3 && debug.WeightJoint!=1)) {
                    throw std::runtime_error("Unexpected coupling pose, playback or weight view.");
                }
            }
        };

        const auto result = viewer.Run(run);
        if (!result) {
            std::fprintf(stderr, "%s\n%s\n", result.Error().Message.c_str(), result.Error().Hint.c_str());
            return 1;
        }
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
