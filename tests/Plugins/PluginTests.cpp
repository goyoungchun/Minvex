#include <minvex/Behavior.h>
#include <minvex/Plugin.h>
#include <minvex/Properties.h>
#include <minvex/Scene.h>
#include <cmath>
#include <iostream>

namespace {
using namespace lv;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

Plugin Named(std::string id, std::vector<std::string> deps = {}) {
    Plugin p;
    p.Id = std::move(id);
    p.Dependencies = std::move(deps);
    return p;
}

void Lifecycle(Scene& scene) {
    std::string log;
    PluginRegistry host(scene);
    auto a = Named("a"), b = Named("b", {"a"});
    b.Module = "sample";
    auto badModule = Named("bad");
    badModule.Module.assign(MaxPluginNameBytes+1,'x');
    CHECK(!host.Register(badModule));
    CHECK(!host.Register(Named("")));
    CHECK(!host.Register(Named("a", {"a"})));
    CHECK(!host.Register(Named("a", {"b","b"})));
    a.ApiVersion++;
    CHECK(host.Register(a).Error().Code == ErrorCode::UnsupportedFeature);
    a.ApiVersion--;
    a.OnStart = [&](Scene&) { log += 'A'; return Result<void>::Success(); };
    b.OnStart = [&](Scene&) { log += 'B'; return Result<void>::Success(); };
    a.OnStop = [&](Scene&) { log += 'a'; };
    b.OnStop = [&](Scene&) { log += 'b'; throw std::runtime_error("cleanup"); };
    CHECK(host.Register(b));
    auto snapshot = host.Inspect().Value();
    CHECK(snapshot.size()==1 && snapshot[0].Id=="b" && snapshot[0].Module=="sample" &&
          snapshot[0].Dependencies==b.Dependencies && !snapshot[0].Active);
    CHECK(!host.Start() && log.empty());
    CHECK(host.Register(a));
    CHECK(!host.Register(a));
    CHECK(host.Start() && log == "AB");
    auto active = host.Inspect().Value();
    CHECK(active.size()==2 && active[0].Id=="b" && active[0].Active &&
          active[1].Id=="a" && active[1].Active && active[1].ApiVersion==PluginApiVersion);
    CHECK(!host.Clear() && !snapshot[0].Active);
    CHECK(!host.Start() && !host.Register(Named("c")));
    CHECK(host.Stop().Error().Code == ErrorCode::CallbackFailure && log == "ABba");
    CHECK(host.Stop());

    PluginRegistry cyclic(scene);
    CHECK(cyclic.Register(a));
    CHECK(cyclic.Register(Named("x", {"y"})));
    CHECK(cyclic.Register(Named("y", {"x"})));
    CHECK(!cyclic.Start() && log == "ABba");

    auto c = Named("c", {"b"});
    c.OnStart = [](Scene&) { return Result<void>::Failure({ErrorCode::InvalidHandle,"missing",{}, {}}); };
    CHECK(host.Register(c));
    auto failed = host.Start();
    CHECK(!failed && failed.Error().Code == ErrorCode::InvalidHandle && log == "ABbaABba");
    CHECK(!host.Inspect().Value()[1].Active && host.Clear() && host.Inspect().Value().empty());
    CHECK(snapshot[0].Id=="b" && host.Register(Named("a")));

    PluginRegistry full(scene);
    for (std::size_t i = 0; i < MaxPlugins; ++i) CHECK(full.Register(Named(std::to_string(i))));
    CHECK(full.Register(Named("last")).Error().Code == ErrorCode::InsufficientResource);
    CHECK(full.Start() && full.Tick(0) && full.Stop());
}

void Events(Scene& scene) {
    int calls = 0, stopped = 0;
    std::vector<std::string> received;
    PluginRegistry host(scene);
    auto p = Named("source");
    p.OnTick = [&](Scene&, const PluginFrame& frame) {
        CHECK(!host.Tick(0) && !host.Stop() && !host.Start());
        if (++calls == 1) CHECK(host.Post({"second", "x", 2}));
        if (calls == 3) throw 17;
        CHECK(frame.DeltaSeconds == .25);
        for (const auto& e : frame.Events) received.push_back(e.Name);
        return Result<void>::Success();
    };
    p.OnStop = [&](Scene&) { ++stopped; };
    auto other = Named("observer", {"source"});
    other.OnTick = [&](Scene&, const PluginFrame& frame) {
        for (const auto& e : frame.Events) received.push_back(e.Name);
        return Result<void>::Success();
    };
    CHECK(host.Register(other) && host.Register(p) && host.Start());
    bool blocked = false;
    std::thread worker([&] {
        blocked = host.Tick(0).Error().Code == ErrorCode::WrongThread &&
                  host.Inspect().Error().Code == ErrorCode::WrongThread &&
                  host.Clear().Error().Code == ErrorCode::WrongThread &&
                  host.Post({"bad",{},0}).Error().Code == ErrorCode::WrongThread &&
                  host.Stop().Error().Code == ErrorCode::WrongThread;
    });
    worker.join();
    CHECK(blocked);
    CHECK(!host.Post({"",{},0}) && !host.Post({"bad",{},NAN}));
    CHECK(host.Post({"first",{},1}) && !host.Tick(-1) && !host.Tick(NAN));
    CHECK(host.Tick(.25) && host.Tick(.25));
    CHECK((received == std::vector<std::string>{"first","first","second","second"}));
    CHECK(host.Tick(.25).Error().Code == ErrorCode::CallbackFailure && stopped == 1);
    CHECK(!host.Tick(0) && !host.Post({"x",{},1}));
    CHECK(host.Start());
    for (std::size_t i = 0; i < MaxPluginEvents; ++i) CHECK(host.Post({"x",{},1}));
    CHECK(host.Post({"x",{},1}).Error().Code == ErrorCode::InsufficientResource);
    CHECK(host.Stop() && host.Start() && host.Tick(.25) && received.size() == 4);
}

void TickFailure() {
    Scene scene;
    const auto id = scene.CreateObject();
    std::string stopped;
    PluginRegistry host(scene);
    auto writer = Named("writer");
    writer.OnTick = [id](Scene& world, const PluginFrame&) {
        world.SetVisible(id, false);
        return Result<void>::Success();
    };
    writer.OnStop = [&](Scene&) { stopped += "W"; };
    auto failing = Named("failing", {"writer"});
    failing.OnTick = [](Scene&, const PluginFrame&) -> Result<void> { throw std::runtime_error("late failure"); };
    failing.OnStop = [&](Scene&) { stopped += "F"; };
    CHECK(host.Register(writer) && host.Register(failing) && host.Start());
    auto result = host.Tick(1);
    CHECK(!result && result.Error().Code == ErrorCode::CallbackFailure);
    CHECK(result.Error().Message.find("failing") != std::string::npos);
    CHECK(stopped == "FW" && !scene.GetObject(id).Visible && !host.Tick(0));
    CHECK(host.Clear());
}

void Behavior(Scene& scene) {
    auto id = scene.CreateObject();
    scene.SetUserKey(id,"indicator");
    PropertyTarget x{"indicator", SceneProperty::PositionX};
    std::vector<BehaviorState> states{
        {"off", {{x,0}}, {{"level","on","a",2,5}, {"level","bad","a",5,10}}},
        {"on", {{x,1}}, {{"reset","off",{}}, {"fail","bad",{}}}},
        {"bad", {{x,2}, {{"missing",SceneProperty::Visible},1}}, {}}
    };
    PluginRegistry host(scene);
    CHECK(host.Register(MakeEventBehavior("lamp",states).Value()));
    for (int i = 0; i < 2; ++i) {
        CHECK(host.Start());
        CHECK(host.Post({"level","a",1}) && host.Post({"level","b",3}) && host.Tick(0));
        CHECK(scene.GetObject(id).LocalTransform.Position.X == 0);
        CHECK(host.Post({"level","a",5}) && host.Post({"reset",{},0}) && host.Tick(0));
        CHECK(scene.GetObject(id).LocalTransform.Position.X == 1);
        CHECK(host.Post({"fail",{},0}) && host.Tick(0).Error().Code == ErrorCode::InvalidHandle);
        CHECK(scene.GetObject(id).LocalTransform.Position.X == 1);
    }
    states[0].Transitions[0].Next = "missing";
    CHECK(!MakeEventBehavior("lamp",states));
    states[0] = states[1];
    CHECK(!MakeEventBehavior("lamp",states));
}

void Properties(Scene& scene, const char* path) {
    using enum SceneProperty;
    AssetRegistry assets;
    auto model = assets.LoadModel(path);
    auto a = scene.AddModel(model), b = scene.AddModel(model);
    scene.SetUserKey(a, "a");
    scene.SetUserKey(b, "b");
    auto original = scene.GetMaterial(b, 0).BaseColor;
    std::vector<PropertyWrite> writes = {
        {{"a", PositionX}, 2}, {{"a", RotationZ}, 1}, {{"a", Visible}, 0},
        {{"a", Red}, .25}, {{"a", Blue}, .5}, {{"b", ScaleY}, 0}};
    CHECK(!ApplyProperties(scene, writes));
    CHECK(scene.GetObject(a).Visible && scene.GetObject(a).LocalTransform.Position.X == 0);
    CHECK(scene.GetObject(a).MaterialOverrides.empty());
    writes.back().Value = 2;
    CHECK(ApplyProperties(scene, writes));
    CHECK(!scene.GetObject(a).Visible && scene.GetObject(a).LocalTransform.Position.X == 2);
    CHECK(std::abs(scene.GetObject(a).LocalTransform.Rotation.Z - std::sin(.5f)) < 1e-6f);
    CHECK(scene.GetObject(b).LocalTransform.Scale.Y == 2);
    CHECK(scene.GetMaterial(a,0).BaseColor[0] == .25 && scene.GetMaterial(a,0).BaseColor[2] == .5);
    CHECK(scene.GetMaterial(b,0).BaseColor == original);
    writes.back() = {{"a", RotationY}, 0};
    CHECK(!ApplyProperties(scene, writes));
    writes.back() = {{"a", Green, 9999}, 1};
    CHECK(!ApplyProperties(scene, writes));
    writes.back() = {{"a", Green}, 1.5};
    CHECK(!ApplyProperties(scene, writes));
    scene.RemoveObject(a);
    CHECK(ApplyProperties(scene, writes).Error().Code == ErrorCode::InvalidHandle);
}
}

int main(int argc, char** argv) try {
    CHECK(argc == 2);
    lv::Scene scene;
    Lifecycle(scene);
    Events(scene);
    TickFailure();
    Behavior(scene);
    Properties(scene, argv[1]);
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
