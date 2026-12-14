#include <minvex/Behavior.h>
#include <minvex/Interaction.h>
#include <minvex/Measurement.h>
#include <minvex/TransformGizmo.h>
#include <minvex/Ui.h>
#include <iostream>

namespace {
using namespace lv;

void Check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

ModelHandle Box() {
    auto model = std::make_shared<ModelAsset>();
    MeshPrimitive primitive;
    primitive.Geometry = MakeCube();
    model->Meshes.push_back({"Box", {std::move(primitive)}});
    model->Materials.emplace_back();
    model->Parts.emplace_back();
    model->ModelBounds = {{-.5f,-.5f,-.5f},{.5f,.5f,.5f}};
    return model;
}
}

int main(int argc, char** argv) try {
    using namespace lv;
    Scene scene;
    const auto box = Box();
    const auto rear = scene.AddModel(box);
    const auto front = scene.AddModel(box, Transform{{0,0,2}});
    const auto panel = scene.CreateObject();
    scene.SetUserKey(rear, "rear");
    scene.SetUserKey(front, "rack");
    scene.SetUserKey(panel, "panel");

    // A positive pick on the front rack opens the panel. Empty space closes it.
    const PropertyTarget visible{"panel", SceneProperty::Visible};
    auto behavior = MakeEventBehavior("details", {
        {"closed", {{visible, 0}}, {{"pick","open","rack",1,1}}},
        {"open", {{visible, 1}}, {{"clear","closed",{}}}}
    });
    PluginRegistry host(scene);
    host.Register(std::move(behavior).Value()).Value();
    host.Start().Value();
    SceneSelection selection(scene);
    const Ray center{{0,0,5}}, empty{{2,0,5}};
    auto click = [&](const Ray& ray, SelectMode mode = SelectMode::Replace) {
        auto event = selection.Pick(ray, mode);
        if (event) host.Post(*event).Value();
        host.Tick(0).Value();
    };
    Check(!scene.GetObject(panel).Visible, "Initial state");
    Check(!selection.Pick(center, SelectMode::Replace, true) && selection.Objects().empty(), "UI consumed input");
    click(center);
    Check(selection.Objects().size() == 1 && selection.Objects()[0] == front, "Closest surface");
    Check(scene.GetObject(panel).Visible, "Open panel");
    scene.SetVisible(front, false);
    click(center, SelectMode::Add);
    Check(selection.Objects().size() == 2 && selection.Objects()[1] == rear, "Add rear object");
    click(center, SelectMode::Toggle);
    Check(selection.Objects().size() == 1, "Toggle rear object");
    scene.RemoveObject(front);
    Check(selection.Objects().empty(), "Remove stale selection");
    click(empty);
    Check(!scene.GetObject(panel).Visible, "Close panel");
    click(center);
    Check(!scene.GetObject(panel).Visible, "Ignore other object keys");
    host.Stop().Value();
    std::cout << "Rack selection opens and closes its details panel.\n";
    if (argc == 3) {
        // Rebind the persistent rack key after replacing the original model.
        scene.SetUserKey(rear, "rack");
        UiCanvas ui;
        UiElement status;
        status.BindingKey = "status";
        ui.Add(status).Value();
        PluginRegistry actions(scene);
        actions.Register(LoadBehaviorScript("layout",argv[1],&ui).Value()).Value();
        actions.Start().Value();
        actions.Tick(0).Value();
        actions.Post(selection.Pick(center).value()).Value();
        actions.Tick(.75).Value();
        Check(scene.MainCamera.Position.Z == 6, "Inspect camera");
        TransformGizmo tool(scene);
        tool.Begin(rear,GizmoMode::Translate,GizmoAxis::X);
        tool.Drag(1.47f,.1f);
        tool.Commit();
        const auto point = scene.GetWorldTransform(rear).TransformPoint({});
        const std::array records{Measurement{MeasurementKind::Distance,{{},point},"Rack travel"}};
        SaveMeasurements(argv[2],records).Value();
        const auto saved = LoadMeasurements(argv[2]).Value();
        Check(saved.size() == 1 && Measure(saved.front(),LengthUnit::Millimeter) == 1500, "Travel archive");
        std::cout << "Rack travel reloaded at 1500 mm.\n";
    } else if (argc != 1) throw std::invalid_argument("Expected [behavior.json measurements.json].");
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
