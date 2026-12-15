#include "ProjectPower.h"
#include <minvex/Behavior.h>
#include <minvex/DataBinding.h>
#include <iostream>

namespace {
using namespace lv;
namespace fs = std::filesystem;

template<class T> T Require(Result<T> result) {
    if (!result) {
        const auto& error = result.Error();
        std::cerr << error.SourcePath << " " << error.Hint << '\n';
        throw std::runtime_error(error.Message);
    }
    return std::move(result).Value();
}

void Check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

Result<Plugin> Replay(const Scene&, const ProjectInstance& instance) {
    auto bindings = LoadDataBindings(instance.Settings);
    if (!bindings) return Result<Plugin>::Failure(bindings.Error());
    const auto same = [](const DataBinding& binding, const PropertyTarget& target) {
        return binding.Target.ObjectKey == target.ObjectKey && binding.Target.Property == target.Property &&
               binding.Target.Material == target.Material;
    };
    if (!std::ranges::equal(bindings.Value(), instance.Writes, same))
        return Result<Plugin>::Failure({ErrorCode::InvalidData, "Binding destinations differ from declared writes.",
                                        "Declare all targets in binding order.", instance.Settings});
    auto recording = LoadDataRecording(instance.Input);
    if (!recording) return Result<Plugin>::Failure(recording.Error());
    return MakeDataReplay(instance.Id, std::move(bindings).Value(), std::move(recording).Value());
}

ProjectFactories::SceneFactory Objects(std::vector<std::string> keys) {
    return [keys = std::move(keys)](Scene& scene) {
        for (const auto& key : keys) {
            const auto id = scene.CreateObject(key);
            scene.SetUserKey(id, key);
            if (key == "label" || key == "crossing") scene.SetVisible(id, false);
        }
        return Result<void>::Success();
    };
}

ProjectFactories RegisterApp() {
    ProjectFactories app;
    app.Scenes["server-room"] = Objects({"rack", "warning"});
    app.Scenes["gallery"] = Objects({"exhibit", "label", "battery", "load-warning"});
    app.Scenes["shuttle-stop"] = Objects({"temperature", "crossing"});
    app.Components["data_binding"]["replay"] = Replay;
    app.Components["behavior"]["script"] = [](const Scene&, const ProjectInstance& instance) {
        return LoadBehaviorScript(instance.Id, instance.Settings);
    };
    app.Components.try_emplace("signals");
    app.Components.try_emplace("rules");
    app.Components["building"]["microgrid"] = building::MakePower;
    return app;
}

void Open(ProjectSession& session, const ProjectFactories& app, const fs::path& profile) {
    Require(session.Prepare(profile, app));
    Require(session.Start());
    Require(session.Tick(0));
    std::cout << session.Current()->SceneFactory << " started\n";
    for (const auto& notice : session.Warnings()) std::cout << "  " << notice << '\n';
}

void Demo(ProjectSession& session, const ProjectFactories& app, const fs::path& root) {
    auto object = [&](const char* key) -> const SceneObject& {
        auto& scene = *session.World();
        return scene.GetObject(scene.FindObjectByUserKey(key));
    };
    Open(session, app, root / "rack/minvex.profile.json");
    Check(!object("warning").Visible, "Rack failed to initialize.");
    Require(session.Tick(1));
    Check(object("rack").LocalTransform.Scale.Y == 2.5f && object("warning").Visible, "Rack replay failed.");
    std::cout << "  rack 2.5 kW, warning on\n";

    Open(session, app, root / "gallery/minvex.profile.json");
    Check(!session.World()->FindObjectByUserKey("rack") && !object("label").Visible, "Unexpected gallery state.");
    Check(!object("load-warning").Visible && object("battery").LocalTransform.Scale.Y == .25f,
          "Expected a low load and 2 kWh in storage.");
    Require(session.Post({"pick", "exhibit", 1}));
    Require(session.Post({"charge", "pavilion", 1}));
    Require(session.Tick(60));
    const auto fraction = object("battery").LocalTransform.Scale.Y;
    Check(object("label").Visible && object("load-warning").Visible, "Expected exhibit label and high load.");
    Check(std::abs(fraction - 1.95 / 8.) < 1e-6, "One-minute battery dispatch mismatch.");
    Require(session.Post({"charge", "pavilion", 0}));
    Require(session.Tick(0));
    Check(!object("load-warning").Visible, "Load warning failed to release.");
    std::cout << "  exhibit selected, battery " << fraction * 8 << " kWh, warning cleared\n";

    Open(session, app, root / "stop/minvex.profile.json");
    Check(session.Current()->Appearance == "A", "Expected stop appearance A.");
    Check(!session.World()->FindObjectByUserKey("battery"), "Gallery object survived project switch.");
    Require(session.Post({"walk", "crossing", 1}));
    std::cout << "  temperature lamp";
    for (int i = 0; i < 4; ++i) {
        Require(session.Tick(i == 0 ? 0. : 1.));
        const auto lit = object("temperature").Visible;
        Check(lit == (i == 1 || i == 2) && object("crossing").Visible, "Stop indicator mismatch.");
        std::cout << (lit ? " on" : " off");
    }
    std::cout << '\n';
}
} // namespace

int main(int argc, char** argv) try {
    if (argc < 2) throw std::invalid_argument("Usage: minvex_sdk_profiles <Profiles folder> | <profile.json> ...");
    const auto app = RegisterApp();
    lv::ProjectSession session;
    if (argc == 2 && std::filesystem::is_directory(argv[1])) Demo(session, app, argv[1]);
    else for (int i = 1; i < argc; ++i) Open(session, app, argv[i]);
    Require(session.Stop());
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
