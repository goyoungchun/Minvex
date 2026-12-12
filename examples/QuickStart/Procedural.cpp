#include "ProceduralScene.h"
#include <minvex/Viewer.h>

#include <charconv>
#include <cstdio>
#include <numbers>
#include <string>
#include <string_view>

namespace {
template<class T>
T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message + "\n" + result.Error().Hint); }
    return std::move(result).Value();
}

void SetupControls(lv::UiCanvas& ui) {
    lv::UiElement text;
    text.BlocksInput = false;
    text.Layout = {24,22,236,36};
    text.Typography.Padding.fill(0);
    text.Typography.Size = 22;
    text.Typography.Weight = 650;
    text.Text = "Rotary pick & place";
    Require(ui.Add(text));

    text.Layout = {24,59,244,26};
    text.Typography.Size = 15;
    text.Typography.Weight = 500;
    text.Normal.Text = {.77f,.84f,.92f,1};
    text.Text = "Left / Right    Turn";
    Require(ui.Add(text));
    text.Layout.Y = 83;
    text.Text = "Home    Reset view";
    Require(ui.Add(text));
}
} // namespace

int main(int argc, char* argv[]) {
    try {
        lv::ViewerRunOptions run;
        const bool exercise=argc==2 && std::string_view(argv[1])=="--exercise";
        if (exercise) { run.FrameLimit=4; }
        else if (argc == 3 && std::string_view(argv[1]) == "--frames") {
            const std::string_view count(argv[2]);
            const auto [end, error] = std::from_chars(count.data(), count.data() + count.size(), run.FrameLimit);
            if (error != std::errc{} || end != count.data() + count.size() || run.FrameLimit==0) { return 2; }
        } else if (argc != 1) {
            std::fputs("Usage: minvex_quickstart_procedural [--frames N | --exercise]\n", stderr);
            return 2;
        }

        auto options = studio::Options();
        options.Title = "Minvex | Rotary pick & place";
        lv::Viewer viewer(options);
        ProceduralScene arm;
        arm.Initialize(viewer.GetScene());

        auto& ui = viewer.GetUi();
        SetupControls(ui);
        lv::UiElement button;
        button.Kind = lv::UiKind::Button;
        button.Layout = {24,126,200,42};
        button.Typography.Horizontal = lv::UiAlign::Center;
        button.Typography.Size = 16;
        button.Typography.Weight = 650;
        button.Normal.Text = {.08f,.09f,.13f,1};
        button.Normal.Fill.fill({1,.59f,.28f,1});
        button.Normal.Radius.fill(7);
        button.Hover = button.Normal;
        button.Hover->Fill.fill({1,.73f,.46f,1});
        button.Text = "G    Transfer A to B";
        const auto transfer = Require(ui.Add(button));

        lv::UiElement status;
        status.Layout = {24,177,225,32};
        status.Typography.Padding.fill(0);
        status.Typography.Weight = 600;
        status.Typography.Size = 15;
        status.BlocksInput = false;
        const auto readout = Require(ui.Add(status));

        run.OnInput = [&](lv::Viewer& active, const lv::ViewerInputEvent& event) {
            if (event.Type != lv::ViewerInputType::KeyDown || event.Repeat) { return false; }
            switch (event.Key) {
                case lv::ViewerKey::Left: arm.Turn(-1); break;
                case lv::ViewerKey::Right: arm.Turn(1); break;
                case lv::ViewerKey::Space: arm.Turn(event.Shift ? -1.f : 1.f); break;
                case lv::ViewerKey::G: arm.Transfer(); break;
                case lv::ViewerKey::Home: Require(active.SetCamera(arm.Camera())); break;
                default: return false;
            }
            return true;
        };
        run.OnFrame = [&](lv::Viewer& active, const lv::ViewerFrameInfo& frame) {
            for (const auto id : Require(ui.PollActivations())) {
                if (id == transfer) { arm.Transfer(); }
            }
            if (exercise) {
                if (frame.FrameNumber%2==0) {
                    lv::ViewerInputEvent event;
                    event.Type=lv::ViewerInputType::KeyDown;
                    event.Key=lv::ViewerKey::G;
                    Require(active.ProcessInput(event));
                }
                arm.Update(active.GetScene(),2);
                if (arm.Transferring()!=(frame.FrameNumber%2==0) ||
                    arm.Station()!=(frame.FrameNumber==1 || frame.FrameNumber==2 ? 1 : 0)) {
                    throw std::runtime_error("Unexpected transfer state.");
                }
            } else { arm.Update(active.GetScene(), frame.DeltaTimeSeconds); }
            const auto action = arm.Transferring() ? "Transferring..." :
                                arm.Station()==0 ? "G    Transfer A to B" : "G    Transfer B to A";
            Require(ui.SetRuntimeText(transfer,action));
            char text[64];
            std::snprintf(text,sizeof(text),"Yaw  %.1f\xC2\xB0    Gap  %.0f mm",
                          arm.Angle()*180/std::numbers::pi_v<float>,arm.Gap()*1000);
            Require(ui.SetRuntimeText(readout,text));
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
