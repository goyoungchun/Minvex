#include <minvex/SceneIO.h>
#include <minvex/Ui.h>
#include <minvex/Version.h>
#include <minvex/Quality.h>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace fs = std::filesystem;

namespace {
template<class T> T Require(lv::Result<T> result) {
    if (!result) throw std::runtime_error(result.Error().Message + " " + result.Error().Hint);
    return std::move(result).Value();
}

void Check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void WriteProject(const fs::path& dir) {
    auto profile=lv::MakeQualityProfile(lv::QualityPreset::High);
    profile.Overrides.TargetFps=60;
    profile.Overrides.Shadow=lv::ShadowMode::Pcss;
    Require(lv::SaveQuality(profile,dir/"display.mvxquality.json"));
    lv::AssetRegistry registry;
    lv::Scene scene;
    const auto parent = scene.CreateObject("Rack");
    const auto model = registry.LoadModel(dir/"assets"/"SharedBox.glb");
    const auto box = scene.AddModel(model, {}, parent);
    scene.AddModel(model);
    auto material = scene.GetMaterial(box, 0);
    material.Shading = lv::ShadingModel::Pbr;
    material.MetallicFactor = .75f;
    material.RoughnessFactor = .25f;
    scene.SetMaterial(box, 0, material);
    Require(lv::SaveScene(scene, dir/"base.mvxscene.json"));
    scene.SetUserKey(parent, "rack");
    scene.SetUserKey(box, "rack.sensor");
    Require(lv::SaveScene(scene, dir/"keyed.mvxscene.json"));

    lv::UiCanvas canvas;
    Require(canvas.SetFontDirectory(dir/"resources"/"Font", true));
    lv::UiElement panel;
    panel.Kind = lv::UiKind::Panel;
    panel.Container.Flow = lv::UiFlow::Column;
    lv::UiElement field;
    field.Parent = Require(canvas.Add(panel));
    field.Text = "Power";
    const auto id = Require(canvas.Add(field));
    Require(canvas.Save(dir/"layout.mvxui.json"));
    field.Kind = lv::UiKind::NumberInput;
    field.Number = lv::UiNumberInput{7.5, 0, 100, "kW"};
    Require(canvas.Set(id, field));
    Require(canvas.Save(dir/"number.mvxui.json"));
    field.BindingKey = "rack.power";
    Require(canvas.Set(id, field));
    Require(canvas.Save(dir/"bound.mvxui.json"));
}

void CheckProject(const fs::path& root, const fs::path& dir, const fs::path& output) {
    const auto profile=Require(lv::LoadQuality(dir/"display.mvxquality.json"));
    Check(profile.Base==lv::QualityPreset::High && profile.Overrides.TargetFps==60 &&
          profile.Overrides.Shadow==lv::ShadowMode::Pcss,"Quality settings changed");
    if (!output.empty()) Require(lv::SaveQuality(profile,output/"display.mvxquality.json"));
    for (const bool keyed : {false, true}) {
        const auto file = keyed ? "keyed.mvxscene.json" : "base.mvxscene.json";
        lv::AssetRegistry registry;
        auto archive = Require(lv::LoadScene(dir/file, registry));
        const auto& scene = archive.World;
        Check(scene.Size() == 3 && archive.Assets.size() == 1, "Scene lost a shared asset or object");
        Check(fs::equivalent(archive.Assets[0]->SourcePath, root/"assets"/"SharedBox.glb"), "Wrong model path");
        lv::ObjectId sensor = lv::NoObject, other = lv::NoObject;
        for (auto id : scene.ObjectIds()) {
            const auto& object = scene.GetObject(id);
            if (object.Parent) sensor = id;
            else if (object.Model) other = id;
            if (object.Model) Check(object.Model == archive.Assets[0], "Lost model sharing");
            if (!keyed) Check(object.UserKey.empty(), "Unexpected key in base scene");
        }
        Check(sensor != lv::NoObject && other != lv::NoObject, "Missing model instance");
        Check(scene.GetObject(other).MaterialOverrides.empty(), "Override leaked to another instance");
        const auto& child = scene.GetObject(sensor);
        Check(child.Model && scene.GetObject(child.Parent).Name == "Rack", "Scene hierarchy changed");
        if (keyed) {
            Check(scene.FindObjectByUserKey("rack.sensor") == sensor &&
                  scene.FindObjectByUserKey("rack") == child.Parent, "Scene user key changed");
        }
        const auto& material = scene.GetMaterial(sensor, 0);
        Check(material.Shading == lv::ShadingModel::Pbr && material.MetallicFactor == .75f &&
              material.RoughnessFactor == .25f, "Material override changed");
        if (!output.empty()) Require(lv::SaveScene(scene, output/file, archive.Assets));
    }
    for (const auto* file : {"layout.mvxui.json", "number.mvxui.json", "bound.mvxui.json"}) {
        lv::UiCanvas ui;
        Require(ui.Load(dir/file));
        const auto items = Require(ui.Elements());
        Check(items.size() == 2 && items[0].Kind == lv::UiKind::Panel &&
              items[0].Container.Flow == lv::UiFlow::Column && items[1].Parent == items[0].Id &&
              items[1].Text == "Power", "UI hierarchy or text changed");
        Check(fs::equivalent(Require(ui.FontDirectory()), root/"resources"/"Font"), "Wrong UI font path");
        const bool number = file != std::string_view("layout.mvxui.json");
        const bool bound = file == std::string_view("bound.mvxui.json");
        Check(items[1].Kind == (number ? lv::UiKind::NumberInput : lv::UiKind::Text) &&
              items[1].Number.has_value() == number, "UI field kind changed");
        if (number) Check(*items[1].Number == lv::UiNumberInput{7.5, 0, 100, "kW"}, "UI number changed");
        Check(items[1].BindingKey == (bound ? "rack.power" : "") &&
              Require(ui.FindByBindingKey("rack.power")) == (bound ? items[1].Id : lv::NoUi), "UI key changed");
        if (!output.empty()) Require(ui.Save(output/file));
    }

    // Also exercise shipped archives, including procedural assets.
    struct Example {
        const char* File;
        std::size_t Objects, Assets;
        const char* Key;
        const char* Parent;
    };
    constexpr Example examples[]{
        {"AlpineSurvey.mvxscene.json", 1, 1, "survey.terrain", ""},
        {"GearboxInterference.mvxscene.json", 4, 2, "sensor.clear", "gearbox.clear"},
        {"GearboxVariants.mvxscene.json", 2, 2, "item.2", ""},
        {"WardrobeFitting.mvxscene.json", 4, 7, "fitting.bottom", "fitting.wearer"},
        {"WardrobeReference.mvxscene.json", 24, 35, "wardrobe.street.white-hoodie.glb", "wardrobe.street"}
    };
    for (const auto& example : examples) {
        std::cout << "Checking " << example.File << '\n';
        lv::AssetRegistry registry;
        const auto source = output.empty() ? dir : root/"assets";
        auto archive = Require(lv::LoadScene(source/example.File, registry));
        const auto& scene = archive.World;
        Check(scene.Size() == example.Objects && archive.Assets.size() == example.Assets, "Archive size changed");
        const auto id = scene.FindObjectByUserKey(example.Key);
        Check(id != lv::NoObject, "Missing example key");
        const auto parent = scene.GetObject(id).Parent;
        Check(*example.Parent ? parent && scene.GetObject(parent).UserKey == example.Parent : !parent,
              "Example parent changed");
        if (!output.empty()) Require(lv::SaveScene(scene, output/example.File, archive.Assets));
    }
}
}

int main(int argc, char** argv) try {
    if (argc != 3) throw std::runtime_error("Usage: minvex_upgrade write|upgrade|reload project");
    const std::string_view mode = argv[1];
    const fs::path root = argv[2];
    const auto output = root/"export";
    Check(lv::Version == EXPECT_VERSION && lv::GetBuildInfo().Version == lv::Version, "Wrong SDK headers or runtime");
    if (mode == "write" && (lv::Version == "2.0.0" || lv::Version == "2.1.0")) {
        WriteProject(root);
    } else if (mode == "upgrade" && lv::Version == "2.2.2") {
        fs::create_directories(output);
        CheckProject(root, root, output);
    } else if (mode == "reload" && lv::Version == "2.2.2") {
        CheckProject(root, output, {});
    } else throw std::runtime_error("Mode does not match SDK");
    std::cout << "Minvex " << lv::Version << " " << mode << " passed\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
