#include "PluginWorkspace.h"
#include <iostream>

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

int main(int argc, char** argv) try {
    using namespace lv;
    CHECK(argc==2);
    const auto root = std::filesystem::path(argv[1]);
    std::filesystem::create_directories(root);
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
    CHECK(host.Apply(0,{"show","target",1}) && object().Visible && object().LocalTransform.Scale.Y==1);
    CHECK(document.Open(path));
    const auto loaded = document.GetScene().FindObjectByUserKey("target");
    CHECK(loaded);
    draft.Script = R"({"format":"MinvexBehavior","version":1,"steps":[{"id":"bad","at":0,
        "actions":[{"kind":"show","object":"missing","visible":false}]}]})";
    CHECK(host.Configure(draft));
    CHECK(!host.Apply(1) && !document.IsEditing() && !document.IsDirty() && !document.CanUndo());
    CHECK(document.GetScene().GetObject(loaded).LocalTransform.Scale.Y==1);
    CHECK(!host.Inspect().Value()[0].Active);
    draft.Behavior = false;
    draft.Samples = R"([{"time":0,"level":3}])";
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
