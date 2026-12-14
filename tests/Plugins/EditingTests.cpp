#include <minvex/Behavior.h>
#include <minvex/Measurement.h>
#include <minvex/TransformGizmo.h>
#include <minvex/Ui.h>
#include <cmath>
#include <fstream>
#include <iostream>
#include <numbers>

namespace {
using namespace lv;
using Path = std::filesystem::path;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

template<class F> void Reject(F action) {
    try { action(); } catch (const std::logic_error&) { return; }
    throw std::runtime_error("Expected rejection.");
}
bool Near(double a, double b) { return std::abs(a-b) < 1e-5; }
void Write(const Path& path, std::string_view steps) {
    std::ofstream out(path);
    CHECK(out << R"({"format":"MinvexBehavior","version":1,"steps":[)" << steps << "]}");
}

void Scripts(const Path& dir, const Path& modelPath) {
    const auto path = dir/"actions.json";
    Scene scene;
    AssetRegistry assets;
    auto target = scene.AddModel(assets.LoadModel(modelPath));
    scene.SetUserKey(target, "x");
    auto panel = scene.CreateObject();
    scene.SetUserKey(panel, "panel");
    UiCanvas ui;
    UiElement element;
    element.BindingKey = "caption";
    auto label = ui.Add(element).Value();
    auto revision = ui.Revision();

    Write(path, R"(
        {"id":"hide","at":0,"actions":[{"kind":"show","object":"panel","visible":false}]},
        {"id":"start","event":"approach","object":"x","max":2,"next":"focus","actions":[
          {"kind":"move","object":"x","position":[2,0,0]},
          {"kind":"play","object":"x","clip":0},
          {"kind":"text","key":"caption","text":"Ready"}]},
        {"id":"focus","after":0.1,"next":"finish","actions":[
          {"kind":"camera","position":[2,1,6],"target":[2,0,0]}]},
        {"id":"finish","after":0.2,"actions":[{"kind":"show","object":"panel","visible":true}]},
        {"id":"contact","event":"collision","actions":[{"kind":"show","object":"panel","visible":false}]},
        {"id":"limit","event":"value","min":30,"actions":[{"kind":"show","object":"panel","visible":true}]}
    )");
    PluginRegistry host(scene);
    // Event-only and chained steps must be checked even before the first tick.
    auto noUi = LoadBehaviorScript("layout", path);
    CHECK(!noUi && noUi.Error().Code == ErrorCode::UnsupportedFeature && noUi.Error().SourcePath == path);
    CHECK(noUi.Error().Message.find("start") != std::string::npos && noUi.Error().Message.find("UiCanvas") != std::string::npos);
    auto restricted = [&](BehaviorHost capabilities, std::string_view step, std::string_view action) {
        auto result = LoadBehaviorScript("layout", path, capabilities);
        CHECK(!result && result.Error().Code == ErrorCode::UnsupportedFeature);
        const auto& message = result.Error().Message;
        CHECK(message.find("layout") != std::string::npos && message.find(step) != std::string::npos);
        CHECK(message.find(action) != std::string::npos);
    };
    restricted({.Ui=&ui, .Camera=false}, "focus", "camera");
    restricted({.Ui=&ui, .Move=false}, "start", "move");
    restricted({.Ui=&ui, .Play=false}, "start", "play");
    restricted({.Ui=&ui, .Show=false}, "hide", "show");
    CHECK(ui.Revision() == revision && scene.GetObject(panel).Visible);
    CHECK(host.Register(LoadBehaviorScript("actions",path,&ui).Value()));
    CHECK(host.Start() && host.Tick(0) && !scene.GetObject(panel).Visible);
    CHECK(host.Post({"approach","x",3}) && host.Tick(0) && ui.Revision() == revision);
    CHECK(host.Post({"approach","x",2}) && host.Post({"approach","x",1}) && host.Tick(.05));
    CHECK(scene.GetObject(target).LocalTransform.Position.X == 2 && ui.Revision() > revision);
    const auto ready = ui.Revision();
    CHECK(ui.SetRuntimeText(label, "Ready") && ui.Revision() == ready);
    CHECK(ui.Get(label).Value().Text.empty());
    CHECK(scene.GetAnimation(target).State() == PlaybackState::Playing);
    CHECK(scene.MainCamera.Position.Z != 6 && host.Tick(.05) && scene.MainCamera.Position.Z == 6);
    CHECK(!scene.GetObject(panel).Visible && host.Tick(.2) && scene.GetObject(panel).Visible);
    CHECK(host.Post({"collision","x",1}) && host.Tick(0) && !scene.GetObject(panel).Visible);
    CHECK(host.Post({"value","x",30}) && host.Tick(0) && scene.GetObject(panel).Visible);
    CHECK(host.Post({"approach","x",1}) && host.Tick(0) && host.Stop());
    CHECK(host.Start() && host.Tick(1) && !scene.GetObject(panel).Visible);
    CHECK(host.Post({"approach","x",1}) && host.Tick(1) && scene.GetObject(panel).Visible);
    CHECK(host.Post({"value","x",31}) && host.Post({"collision","x",0}));
    CHECK(!host.Tick(0) && scene.GetObject(panel).Visible);

    const std::string action = R"("actions":[{"kind":"show","object":"panel","visible":false}])";
    for (auto bad : {
        R"({"id":"a","at":0,"next":"a",)" + action + "}",
        R"({"id":"a","at":0,"next":"b",)" + action + "}",
        R"({"id":"a","at":0,"next":"b",)" + action + R"(},{"id":"b",)" + action + "}",
        R"({"id":"a","at":0,)" + action + R"(},{"id":"a","at":1,)" + action + "}",
        R"({"id":"a","at":0,"typo":1,)" + action + "}"}) {
        Write(path,bad);
        auto rejected = LoadBehaviorScript("bad",path);
        CHECK(!rejected && rejected.Error().Code == ErrorCode::InvalidData && rejected.Error().SourcePath == path);
    }
    Write(path, R"({"id":"bad","at":0,"actions":[{"kind":"show","object":"panel","visible":false},
                 {"kind":"play","object":"x","clip":9999}]})");
    PluginRegistry invalid(scene);
    CHECK(invalid.Register(LoadBehaviorScript("bad",path).Value()));
    CHECK(invalid.Start() && !invalid.Tick(0) && scene.GetObject(panel).Visible);
}

void Transforms() {
    using enum GizmoAxis;
    using enum GizmoMode;
    Scene scene;
    const auto parent = scene.CreateObject(), part = scene.CreateObject({}, parent);
    scene.SetTransform(parent, {{3,1,0},{0,0,.70710678f,.70710678f},{2,3,1}});
    auto world = [&] { return scene.GetWorldTransform(part).TransformPoint({}); };
    TransformGizmo tool(scene);
    CHECK(!tool.Active() && !tool.Undo());
    auto handles = GizmoHandles(scene, part, Translate, 2);
    CHECK(Near(handles[0].End.X,5) && Near(handles[1].End.Y,3));
    tool.Begin(part,Translate,X);
    tool.Drag(.61f,.25f);
    CHECK(Near(world().X,3.5) && Near(world().Y,1));
    tool.Drag(1.12f);
    CHECK(Near(world().X,4.12));
    tool.SnapToGrid(.5f);
    CHECK(Near(world().X,4));
    tool.Commit();
    CHECK(tool.Undo() && Near(world().X,3) && tool.Redo() && Near(world().X,4));
    tool.Begin(part,Rotate,Z);
    tool.Drag(std::numbers::pi_v<float>*.5f);
    CHECK(Near(scene.GetObject(part).LocalTransform.Rotation.Z,.70710678));
    tool.Cancel();
    CHECK(scene.GetObject(part).LocalTransform.Rotation.Z == 0);
    tool.Begin(part,Scale,Y);
    tool.Drag(.5f);
    Reject([&] { tool.Drag(-1); });
    CHECK(Near(scene.GetObject(part).LocalTransform.Scale.Y,1.5));
    tool.Commit();
    CHECK(tool.Undo());
    tool.Begin(part,Translate,Y);
    tool.SnapToPoint({1,2,3},{1,0,0});
    auto anchor = scene.GetWorldTransform(part).TransformPoint({1,0,0});
    CHECK(Near(anchor.X,1) && Near(anchor.Y,2) && Near(anchor.Z,3));

    auto model = std::make_shared<ModelAsset>();
    MeshPrimitive cube;
    cube.Geometry = MakeCube();
    model->Meshes.push_back({"Box",{std::move(cube)}});
    model->Materials.emplace_back();
    model->Parts.emplace_back();
    model->ModelBounds = {{-.5f,-.5f,-.5f},{.5f,.5f,.5f}};
    auto surface = scene.AddModel(model);
    CHECK(!tool.SnapToSurface({{2,0,5}},surface));
    CHECK(tool.SnapToSurface({{0,0,5}},surface) && Near(world().Z,.5));
    Reject([&] { tool.SnapToSurface({{0,0,5}},part); });
    tool.Commit();
    CHECK(!tool.Redo());
    scene.SetTransform(part,{{1,2,3}});
    Reject([&] { tool.Undo(); });
    CHECK(scene.GetObject(part).LocalTransform.Position.X == 1);
    tool.Reset();
    tool.Begin(part,Scale,X);
    scene.RemoveObject(part);
    Reject([&] { tool.Commit(); });
    tool.Reset();
    CHECK(!tool.Active() && !tool.Undo());
}

void Measurements(const Path& dir) {
    using enum MeasurementKind;
    using enum LengthUnit;
    std::vector<Measurement> items{
        {Distance,{{0,0,0},{3,4,0}},"거리"},
        {Angle,{{1,0,0},{0,0,0},{0,0,1}},"angle"},
        {Area,{{0,0,0},{0,2,0},{0,2,1},{0,1,1},{0,1,2},{0,0,2}},"L"},
        {Area,{{0,0,0},{1,1,0},{0,0,2}},"slope"}};
    CHECK(Measure(items[0],Millimeter) == 5000 && Near(Measure(items[1]),90));
    CHECK(Near(Measure(items[2],Centimeter),30000) && Near(Measure(items[3]),std::sqrt(2.)));
    const auto path = dir/"measurements.json";
    CHECK(SaveMeasurements(path,items));
    items.back().Points.clear();
    CHECK(!SaveMeasurements(path,items));
    auto saved = LoadMeasurements(path).Value();
    CHECK(saved.size() == 4 && saved[0].Label == "거리" && Near(Measure(saved[2]),3));
    Reject([] { Measure({Distance,{{},{}},{}}); });
    Reject([] { Measure({Angle,{{},{},{1,0,0}},{}}); });
    Reject([] { Measure({Area,{{},{1,0,0},{2,0,0}},{}}); });
    Reject([] { Measure({Area,{{},{1,0,0},{1,1,1},{0,1,0}},{}}); });
    Reject([] { Measure({Area,{{},{3,2,0},{0,2,0},{2,0,0}},{}}); });
    std::ofstream(path) << R"({"format":"MinvexMeasurements","version":2,"items":[]})";
    CHECK(!LoadMeasurements(path));
}
}

int main(int argc, char** argv) try {
    CHECK(argc == 3);
    std::filesystem::create_directories(argv[1]);
    Scripts(argv[1],argv[2]);
    Transforms();
    Measurements(argv[1]);
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
