#include "PluginWorkspace.h"
#include <fstream>
#include <iostream>

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

static void CheckPluginFiles(const std::filesystem::path& root) {
    using namespace lv;
    using namespace lv::editor;
    EditorDocument document;
    PluginWorkspace host(document);
    PluginSettings draft;
    auto& bindings = draft.File(PluginInput::Bindings);
    auto& samples = draft.File(PluginInput::Samples);
    auto& script = draft.File(PluginInput::Script);
    const auto original = samples.Text;
    CHECK(!draft.HasUnsavedFiles());
    draft.ReplayId = "sensor";
    draft.Behavior = false;
    CHECK(!draft.HasUnsavedFiles());
    script.Text += "\n";
    samples.Text = R"([{"time":0,"level":4}])";
    CHECK(host.Configure(draft));
    CHECK(samples.Dirty() && script.Dirty() && !bindings.Dirty() && !document.IsDirty());
    const auto path = root / u8"편집 자료.json";
    CHECK(samples.Save(path) && !samples.Dirty() && samples.Path() == path);
    CHECK(script.Dirty() && draft.HasUnsavedFiles());
    const auto saved = samples.Text;
    samples.Text = "{";
    CHECK(!samples.Save(path) && samples.Dirty());
    CHECK(!host.Configure(draft) && host.Inspect().Value().at(0).Id == "sensor");
    CHECK(LoadDataRecording(path).Value().front().Values.at("level") == 4);
    samples.Text = original;
    CHECK(!samples.Save(root) && samples.Path() == path && samples.Dirty());
    CHECK(!samples.Open(root/"missing.json") && samples.Text == original && samples.Dirty());
    const auto broken = root/"broken.json";
    std::ofstream(broken) << R"({"time":0,"time":1})";
    CHECK(!samples.Open(broken) && samples.Text == original && samples.Path() == path);
    samples.Discard();
    CHECK(!samples.Dirty() && samples.Text == saved);
    samples.Text = original;
    CHECK(samples.Open(path) && !samples.Dirty() && samples.Path() == path);
    CHECK(script.Dirty());
    script.Text.pop_back();
    CHECK(!draft.HasUnsavedFiles());
    script.Text.assign(1024*1024 + 1, ' ');
    CHECK(!script.Save(path) && script.Dirty() && script.Path().empty());
    CHECK(LoadDataRecording(path).Value().front().Values.at("level") == 4);
    CHECK(host.Inspect().Value().size() == 1 && !document.IsDirty());
}

static void CheckRegistrationLimits() {
    using namespace lv;
    using namespace lv::editor;
    EditorDocument document;
    PluginWorkspace host(document);
    PluginSettings draft;
    const auto box = document.CreateObject("Box").Value();
    CHECK(document.SetUserKey(box, "target"));
    auto name = [](std::size_t bytes) { return std::string(bytes - 3, 'x') + "한"; };
    auto script = [&](std::size_t bytes) {
        return R"({"format":"MinvexBehavior","version":1,"steps":[{"id":")" + name(bytes) +
            R"(","at":1,"actions":[{"kind":"show","object":"target","visible":false}]}]})";
    };
    for (auto bytes : {127u, 128u}) {
        draft.ReplayId = name(bytes);
        draft.File(PluginInput::Script).Text = script(bytes);
        CHECK(host.Configure(draft) && host.Inspect().Value()[0].Id == name(bytes));
    }
    // Each failure must leave the previous *pair* of callbacks usable, even
    // when the new replay parsed successfully before the behavior failed.
    draft.ReplayId = name(129);
    CHECK(host.Configure(draft).Error().Code == ErrorCode::InvalidData);
    draft.ReplayId = "replacement";
    draft.File(PluginInput::Samples).Text = R"([{"time":0,"level":7}])";
    draft.File(PluginInput::Script).Text = script(129);
    CHECK(host.Configure(draft).Error().Code == ErrorCode::InvalidData);
    draft.File(PluginInput::Script).Text = script(128);
    draft.File(PluginInput::Bindings).Text =
        R"({"format":"MinvexDataBindings","version":1,"bindings":[{"channel":"level","object":")" +
        name(129) + R"(","property":"scale.y"}]})";
    CHECK(host.Configure(draft).Error().Code == ErrorCode::InvalidData);
    const auto entries = host.Inspect().Value();
    CHECK(entries.size() == 2 && entries[0].Id == name(128) && entries[1].Id == draft.BehaviorId);
    CHECK(host.Apply(1));
    const auto& object = document.GetScene().GetObject(box);
    CHECK(object.LocalTransform.Scale.Y == 2 && !object.Visible);
}

static void CheckRack(const std::filesystem::path& examples) {
    using namespace lv;
    using namespace lv::editor;
    EditorDocument document;
    const auto rack = document.CreateObject("Rack").Value();
    const auto warning = document.CreateObject("Warning").Value();
    CHECK(document.SetUserKey(rack, "rack") && document.SetUserKey(warning, "warning"));
    CHECK(document.SetVisible(warning, false));
    PluginWorkspace host(document);
    PluginSettings draft;
    CHECK(draft.File(PluginInput::Bindings).Open(examples / "rack.bindings.json"));
    CHECK(draft.File(PluginInput::Samples).Open(examples / "rack.json"));
    auto& script = draft.File(PluginInput::Script);
    CHECK(script.Open(examples / "rack.scene.behavior.json"));
    draft.BehaviorId = "scene";
    CHECK(host.Configure(draft));

    CHECK(script.Open(examples / "rack.behavior.json"));
    draft.BehaviorId = "layout";
    auto result = host.Configure(draft);
    CHECK(!result && result.Error().Code == ErrorCode::UnsupportedFeature);
    for (auto token : {"behavior", "layout", "ready", "text", "UiCanvas"})
        CHECK(result.Error().Message.find(token) != std::string::npos);
    const auto entries = host.Inspect().Value();
    CHECK(entries.size() == 2 && entries[1].Id == "scene" && !entries[0].Active);
    const auto& scene = document.GetScene();
    const auto before = scene.MainCamera.Position.Z;
    auto check = [&](double scale, bool visible) {
        CHECK(scene.GetObject(rack).LocalTransform.Scale.Y == scale);
        CHECK(scene.GetObject(warning).Visible == visible);
    };
    check(1, false);
    CHECK(host.Apply(1, {"pick", "rack", 1}));
    check(2.5, true);
    CHECK(scene.MainCamera.Position.Z == 6);
    CHECK(document.Undo() && scene.MainCamera.Position.Z == before);
    check(1, false);
}

static void CheckProjectSettings(const std::filesystem::path& folder) {
    using namespace lv::editor;
    namespace fs=std::filesystem;
    const auto root=folder/"project", moved=folder/"moved";
    const auto relative=fs::path("assets")/u8"표본.json";
    fs::create_directories(root/"assets");
    fs::create_directories(moved/"assets");
    PluginSettings draft;
    CHECK(!draft.LoadProject(root).Value());
    draft.ReplayId="sensors";
    draft.Behavior=false;
    draft.BehaviorId="actions";
    auto& samples=draft.File(PluginInput::Samples);
    samples.Text=R"([{"time":0,"level":4}])";
    CHECK(samples.Save(root/relative) && draft.SaveProject(root));
    const auto manifest=root/PluginSettings::Manifest;
    const auto movedManifest=moved/PluginSettings::Manifest;
    fs::copy_file(manifest,movedManifest,fs::copy_options::overwrite_existing);
    fs::copy_file(root/relative,moved/relative,fs::copy_options::overwrite_existing);
    PluginSettings restored;
    CHECK(restored.LoadProject(moved).Value() && restored.Managed && restored.Replay && !restored.Behavior);
    CHECK(restored.ReplayId=="sensors" && restored.BehaviorId=="actions");
    auto& copy=restored.File(PluginInput::Samples);
    CHECK(fs::equivalent(copy.Path(),moved/relative) && !copy.Dirty());
    lv::EditorDocument document;
    PluginWorkspace host(document);
    CHECK(!host.Apply(0) && !document.IsDirty());
    fs::remove(moved/relative);
    CHECK(restored.LoadProject(moved).Value() && copy.Missing()==relative && copy.Path().empty());
    CHECK(!host.Configure(restored) && !restored.SaveProject(moved));
    CHECK(copy.Open(root/relative) && !restored.SaveProject(moved));
    CHECK(copy.Save(moved/"new.json") && restored.SaveProject(moved) && host.Configure(restored));
    copy.Text+=" ";
    restored.ReplayId="unsaved";
    CHECK(!restored.SaveProject(moved) && restored.LoadProject(moved).Value() && restored.ReplayId=="sensors");
    CHECK(fs::equivalent(copy.Path(),moved/"new.json"));
    std::ifstream input(movedManifest);
    std::string bytes((std::istreambuf_iterator<char>(input)),{});
    input.close();
    bytes.replace(bytes.find("new.json"),8,"../outside.json");
    std::ofstream(movedManifest)<<bytes;
    CHECK(!restored.LoadProject(moved) && fs::equivalent(copy.Path(),moved/"new.json"));
    std::ofstream(movedManifest)<<"{}";
    CHECK(!restored.SaveProject(moved) && fs::file_size(movedManifest)==2);
    fs::remove(manifest);
    fs::remove(movedManifest);
}

int main(int argc, char** argv) try {
    using namespace lv;
    CHECK(argc==3);
    const auto root = std::filesystem::path(argv[1]);
    std::filesystem::create_directories(root);
    CheckPluginFiles(root);
    CheckProjectSettings(root);
    CheckRegistrationLimits();
    CheckRack(argv[2]);
    EditorDocument document;
    editor::PluginWorkspace host(document);
    editor::PluginSettings draft;
    CHECK(!host.Apply(0) && host.Inspect().Value().empty());
    const auto box = document.CreateObject("Box").Value();
    const auto other = document.CreateObject("Other").Value();
    CHECK(document.SetUserKey(box,"target"));
    CHECK(!document.SetUserKey(other,"target"));
    CHECK(document.Undo() && !document.GetScene().FindObjectByUserKey("target"));
    CHECK(document.Redo() && document.GetScene().FindObjectByUserKey("target")==box);
    const auto path = root / "key.mvxscene.json";
    CHECK(document.Save(path));
    CHECK(host.Configure(draft));
    draft.File(editor::PluginInput::Samples).Text += "\n";
    CHECK(host.Configure(draft) && draft.HasUnsavedFiles());
    const auto rows = host.Inspect().Value();
    CHECK(rows.size()==2 && rows[0].Module=="data_binding" && rows[1].Module=="behavior");
    draft.BehaviorId = draft.ReplayId;
    CHECK(!host.Configure(draft) && host.Inspect().Value()[1].Id=="visibility");
    draft.BehaviorId="visibility";
    CHECK(!host.Apply(-1) && !document.IsDirty());
    CHECK(host.Apply(1,{"hide","target",1}));
    auto object = [&]() -> const SceneObject& { return document.GetScene().GetObject(box); };
    CHECK(!object().Visible && object().LocalTransform.Scale.Y==2 && document.IsDirty());
    CHECK(document.Undo() && object().Visible && object().LocalTransform.Scale.Y==1 && !document.IsDirty());
    CHECK(document.Redo() && !object().Visible && object().LocalTransform.Scale.Y==2);
    CHECK(draft.HasUnsavedFiles());
    CHECK(host.Apply(0,{"show","target",1}) && object().Visible && object().LocalTransform.Scale.Y==1);
    CHECK(document.Open(path));
    const auto loaded = document.GetScene().FindObjectByUserKey("target");
    CHECK(loaded);
    draft.File(editor::PluginInput::Script).Text = R"({"format":"MinvexBehavior","version":1,"steps":[{"id":"bad","at":0,
        "actions":[{"kind":"show","object":"missing","visible":false}]}]})";
    CHECK(host.Configure(draft));
    CHECK(!host.Apply(1) && !document.IsEditing() && !document.IsDirty() && !document.CanUndo());
    CHECK(document.GetScene().GetObject(loaded).LocalTransform.Scale.Y==1);
    CHECK(!host.Inspect().Value()[0].Active);
    draft.Behavior = false;
    draft.File(editor::PluginInput::Samples).Text = R"([{"time":0,"level":3}])";
    CHECK(host.Configure(draft) && host.Inspect().Value().size()==1);
    CHECK(document.BeginEdit() && !host.Apply(1) && document.IsEditing() && document.CancelEdit());
    CHECK(host.Apply(0) && document.GetScene().GetObject(loaded).LocalTransform.Scale.Y==3);
    CHECK(host.Clear() && !host.Apply(1));
    draft.Replay = false;
    CHECK(host.Configure(draft) && host.Inspect().Value().empty());
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
