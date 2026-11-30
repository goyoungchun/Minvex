#include "NativeReadback.h"
#include <minvex/SceneIO.h>
#include <minvex/Viewer.h>

#include <charconv>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <thread>

namespace {
constexpr auto ModelKey = "observatory.spare";
constexpr auto ReadingKey = "sensor.reading";
constexpr auto ToggleKey = "sensor.toggle";
constexpr int Width = 640, Height = 360;

template<class T>
T Require(lv::Result<T> result) {
    if (!result) { throw std::runtime_error(result.Error().Message + "\n" + result.Error().Hint); }
    return std::move(result).Value();
}

lv::ObjectId FindSpare(const lv::Scene& scene) {
    const auto id = scene.FindObjectByUserKey(ModelKey);
    if (!id || !scene.GetObject(id).Model) { throw std::runtime_error("The scene needs its keyed spare part."); }
    return id;
}

void Create(const std::filesystem::path& model, const std::filesystem::path& directory) {
    std::filesystem::create_directories(directory);
    lv::Viewer viewer;
    const auto job = Require(viewer.AddModelAsync(model));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (std::chrono::steady_clock::now() < deadline) {
        const auto load = Require(viewer.GetAssetLoad(job));
        if (load.Failure) { throw std::runtime_error(load.Failure->Message); }
        if (load.State == lv::AssetLoadState::Ready) { break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    const auto spare = Require(viewer.CommitModelLoad(job));
    viewer.GetScene().SetUserKey(spare, ModelKey);
    viewer.GetScene().SetUserMetadata(spare, ReadingKey, "23.5 C");
    Require(viewer.ReimportModel(spare));
    const auto file = directory/"recovery.mvxscene.json";
    Require(viewer.SaveScene(file));
    Require(viewer.OpenScene(file));
    Require(viewer.ReimportModel(FindSpare(viewer.GetScene())));

    auto& ui = viewer.GetUi();
    Require(ui.SetFontDirectory(directory/"Font", true));
    lv::UiElement sensor;
    sensor.BindingKey = ReadingKey;
    sensor.Name = "Sensor";
    sensor.Text = "Sensor reading";
    sensor.BlocksInput = false;
    sensor.Layout = {20,20,260,48};
    sensor.Normal.Fill.fill({.07f,.12f,.18f,1});
    Require(ui.Add(sensor));
    auto toggle = sensor;
    toggle.Kind = lv::UiKind::Button;
    toggle.Name = toggle.Text = "Toggle spare";
    toggle.BindingKey = ToggleKey;
    toggle.BlocksInput = true;
    toggle.Layout.Y = 76;
    toggle.Hover = toggle.Normal;
    toggle.Hover->Fill.fill({.12f,.25f,.4f,1});
    Require(ui.Add(toggle));
    Require(ui.Save(directory/"screen.mvxui.json"));
}

struct Controls {
    lv::UiId Reading, Toggle;
    explicit Controls(lv::UiCanvas& ui, const std::filesystem::path& directory) {
        Require(ui.Load(directory/"screen.mvxui.json"));
        Reading = Require(ui.FindByBindingKey(ReadingKey));
        Toggle = Require(ui.FindByBindingKey(ToggleKey));
        if (!Reading || !Toggle || Require(ui.Get(Reading)).Kind != lv::UiKind::Text ||
            Require(ui.Get(Toggle)).Kind != lv::UiKind::Button) {
            throw std::runtime_error("Keep the sensor text and button binding keys when editing the UI.");
        }
    }
    void Update(lv::UiCanvas& ui, lv::Scene& scene, lv::ObjectId object) const {
        for (const auto event : Require(ui.PollActivations())) {
            if (event == Toggle) { scene.SetVisible(object, !scene.GetObject(object).Visible); }
        }
        const auto& item = scene.GetObject(object);
        Require(ui.SetRuntimeText(Reading, item.Visible ? item.UserMetadata.at(ReadingKey) : "Spare hidden"));
    }
};

void Standalone(const std::filesystem::path& directory, std::uint64_t frames) {
    lv::ViewerOptions options;
    options.Width = Width;
    options.Height = Height;
    lv::Viewer viewer(options);
    Require(viewer.OpenScene(directory/"recovery.mvxscene.json"));
    const auto spare = FindSpare(viewer.GetScene());
    Require(viewer.ReimportModel(spare));
    const Controls controls(viewer.GetUi(), directory);
    lv::ViewerRunOptions run;
    run.FrameLimit = frames;
    run.OnFrame = [&](lv::Viewer& app, const lv::ViewerFrameInfo&) {
        controls.Update(app.GetUi(), app.GetScene(), spare);
    };
    Require(viewer.Run(run));
}

void Embedded(const std::filesystem::path& directory, const std::filesystem::path& output) {
    lv::AssetRegistry assets;
    auto archive = Require(lv::LoadScene(directory/"recovery.mvxscene.json", assets));
    capture::NativeReadback host(Width, Height, true);
    lv::EmbeddedRenderer renderer;
    Require(renderer.Initialize(host.Context()));
    const Controls controls(renderer.GetUi(), directory);
    controls.Update(renderer.GetUi(), archive.World, FindSpare(archive.World));
    const auto frame = Require(renderer.Render(archive.World, host.Target()));
    if (!frame.Presented) { throw std::runtime_error("No frame reached the Host texture."); }
    const auto rgba = host.Pixels(renderer);
    Require(renderer.Shutdown());
    std::ofstream file(output, std::ios::binary);
    file << "P6\n" << Width << ' ' << Height << "\n255\n";
    for (std::size_t i=0; i<rgba.size(); i+=4) { file.write(reinterpret_cast<const char*>(rgba.data()+i), 3); }
    file.close();
    if (!file) { throw std::runtime_error("Cannot write the Host capture."); }
}

template<class Character>
int Run(int argc, Character** argv) {
    return capture::GraphicsScope([&] {
        try {
            const auto mode = argc > 1 ? std::filesystem::path(argv[1]) : std::filesystem::path{};
            if (mode == "create" && argc == 4) { Create(argv[2], argv[3]); }
            else if (mode == "view" && (argc == 3 || argc == 4)) {
                std::uint64_t frames = 0;
                if (argc == 4) {
                    const auto count = std::filesystem::path(argv[3]).string();
                    const auto last = count.data()+count.size();
                    const auto [end,error] = std::from_chars(count.data(),last,frames);
                    if (error != std::errc{} || end != last || !frames) {
                        throw std::invalid_argument("Frame count must be a positive integer.");
                    }
                }
                Standalone(argv[2], frames);
            } else if (mode == "capture" && argc == 4) { Embedded(argv[2], argv[3]); }
            else {
                std::fprintf(stderr, "Usage: minvex_scene_handoff create MODEL DIRECTORY | view DIRECTORY [FRAMES] | capture DIRECTORY OUTPUT.ppm\n");
                return 2;
            }
            return 0;
        } catch (const std::exception& error) {
            std::fprintf(stderr, "%s\n", error.what());
            return 1;
        }
    });
}
}

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) { return Run(argc, argv); }
#else
int main(int argc, char** argv) { return Run(argc, argv); }
#endif
