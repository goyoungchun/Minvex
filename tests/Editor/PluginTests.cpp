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

int main(int argc, char** argv) try {
    using namespace lv;
    CHECK(argc==2);
    const auto root = std::filesystem::path(argv[1]);
    std::filesystem::create_directories(root);
    CheckPluginFiles(root);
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
