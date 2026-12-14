#include <minvex/DataBinding.h>
#include <minvex/Scene.h>
#include <cmath>
#include <iostream>

namespace {
template<class T> T Require(lv::Result<T> result) {
    if (!result) throw std::runtime_error(result.Error().Message);
    return std::move(result).Value();
}
}

int main(int argc, char** argv) try {
    const bool live = argc == 3 && std::string_view(argv[2]) == "--stdin";
    if (argc != 2 && !live) throw std::invalid_argument("Usage: minvex_sdk_replay <folder> [--stdin]");
    const std::filesystem::path folder(argv[1]);
    const auto bindings = Require(lv::LoadDataBindings(folder / "rack.bindings.json"));
    lv::Scene scene;
    auto rack = scene.CreateObject(), warning = scene.CreateObject();
    scene.SetUserKey(rack, "rack");
    scene.SetUserKey(warning, "warning");
    if (live) {
        lv::DataInbox inbox;
        auto session = inbox.Open();
        char line[16386];
        while (std::cin.getline(line, sizeof(line))) {
            const auto length = std::cin.gcount() - (std::cin.eof() ? 0 : 1);
            if (length == 0) {
                session = inbox.Open();
                continue;
            }
            auto sample = Require(lv::ParseDataSample({line, static_cast<std::size_t>(length)}));
            const double now = sample.Time;
            Require(inbox.Push(session, std::move(sample)));
            auto batch = Require(inbox.Drain(session, now, 0));
            for (const auto& row : batch.Samples) {
                Require(lv::ApplyDataBindings(scene, bindings, row.Values));
                std::cout << "height=" << scene.GetObject(rack).LocalTransform.Scale.Y
                          << " warning=" << scene.GetObject(warning).Visible << std::endl;
            }
        }
        inbox.Close(session);
        if (!std::cin.eof()) throw std::runtime_error("Input read failed or sample too long.");
        return 0;
    }
    for (auto file : {"rack.csv", "rack.json"}) {
        lv::PluginRegistry plugins(scene);
        auto data = Require(lv::LoadDataRecording(folder / file));
        Require(plugins.Register(Require(lv::MakeDataReplay("power", bindings, std::move(data)))));
        auto check = [&](double height, bool visible) {
            const auto actual = scene.GetObject(rack).LocalTransform.Scale.Y;
            const auto alarm = scene.GetObject(warning).Visible;
            if (std::abs(actual - height) > 1e-5 || alarm != visible)
                throw std::runtime_error("Unexpected rack state.");
            std::cout << file << "  height=" << actual << "  warning=" << alarm << '\n';
        };
        Require(plugins.Start());
        check(1, false);
        Require(plugins.Tick(1.25));
        check(2.5, true);
        Require(plugins.Tick(1));
        check(1.8, false);
        Require(plugins.Post({"seek", "power", 1}));
        Require(plugins.Tick(0));
        check(2.5, true);
        Require(plugins.Stop());
    }
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
