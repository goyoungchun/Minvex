#include "EditorUI.h"
#include "EditorWidgets.h"
#include "ProjectTemplates.h"
#include "core/Utf8Path.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <sokol_app.h>
#include <util/sokol_imgui.h>

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <numbers>
#include <unordered_map>
#include <unordered_set>
#include <ImGuizmo.h>

namespace lv::editor {
using namespace widgets;
namespace {
std::string Text(const std::filesystem::path& path) { const auto s = path.generic_u8string(); return {s.begin(),s.end()}; }
bool ModelFile(const std::filesystem::path& path) {
    auto ext = path.extension().string();
    std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext == ".gltf" || ext == ".glb" || ext == ".obj" || ext == ".fbx";
}
void Id(ObjectId id) { ImGui::PushID(reinterpret_cast<void*>(static_cast<std::uintptr_t>(id))); }
bool ContainsText(std::string_view text, std::string_view filter) {
    return filter.empty() || std::ranges::search(text,filter,[](unsigned char a, unsigned char b) {
        return std::tolower(a) == std::tolower(b);
    }).begin() != text.end();
}
bool VecInput(const char* label, Vec3& value, float speed = 0.05f) {
    float xyz[]{value.X,value.Y,value.Z};
    if (!ImGui::DragFloat3(label,xyz,speed)) { return false; } value = {xyz[0],xyz[1],xyz[2]}; return true;
}
// Use one hidden widget ID as the source for both the label and the control.
const char* Property(const char* id,float trailing=0,float labelWidth=0) {
    IM_ASSERT(id[0]=='#' && id[1]=='#');
    const float width=ImGui::GetContentRegionAvail().x;
    if (width<220) {
        ImGui::TextDisabled("%s",id+2);
    } else {
        ClippedText(id+2,labelWidth>0 ? labelWidth : std::floor(width*.40f),Muted);
        ImGui::SameLine();
    }
    ImGui::SetNextItemWidth(std::max(30.f,ImGui::GetContentRegionAvail().x-trailing));
    return id;
}

void RevealSection(std::string_view target,const char* title) {
    if (target!=title) {return;}
    ImGui::SetScrollY(ImGui::GetCursorPosY());
    ImGui::SetNextItemOpen(true);
}

bool Section(std::string_view target,const char* title,ImGuiTreeNodeFlags flags=0) {
    RevealSection(target,title);
    return ImGui::CollapsingHeader(title,flags);
}

bool Axes(const char* label,float* values,float speed,float reset=0) {
    constexpr ImU32 colors[]{Rose,IM_COL32(114,224,163,255),Sky};
    constexpr const char* axes[]{"X","Y","Z"};
    ImGui::PushID(label);
    const float width=ImGui::GetContentRegionAvail().x;
    const float h=ImGui::GetFrameHeight();
    const float axisWidth=std::ceil(ImGui::GetFontSize()+4);
    const float labelWidth=std::ceil(ImGui::CalcTextSize("Rotation °").x)+8;
    const float spacing=5;
    const float controls=3*(axisWidth+1)+2*spacing+h+4;
    const bool inlineLabel=width>=labelWidth+controls+3*46;
    const bool stacked=width<controls+3*38;
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s",label);
    if (inlineLabel) {ImGui::SameLine(labelWidth);}
    bool changed=false;
    const auto resetRow=[&] {
        ImGui::SameLine(0,2);
        if (Button(Icon::Reload,nullptr,"Reset this row",Tone::Quiet,Muted) &&
            (values[0]!=reset || values[1]!=reset || values[2]!=reset)) {
            std::fill_n(values,3,reset);
            changed=true;
        }
    };
    if (stacked) {resetRow();}
    const float field=stacked ? std::max(36.f,width-axisWidth-1) :
        std::floor((ImGui::GetContentRegionAvail().x-controls)/3);
    for (int i=0;i<3;++i) {
        if (i && !stacked) {ImGui::SameLine(0,spacing);}
        ImGui::PushID(i);
        ImGui::PushStyleColor(ImGuiCol_Text,colors[i]);
        ImGui::PushStyleColor(ImGuiCol_Button,ImGui::GetColorU32(colors[i],.12f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,ImGui::GetColorU32(colors[i],.25f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,ImGui::GetColorU32(colors[i],.36f));
        if (ImGui::Button(axes[i],{axisWidth,h}) && values[i]!=reset) {
            values[i]=reset;
            changed=true;
        }
        ImGui::PopStyleColor(4);
        ImGui::SetItemTooltip("Reset %s %s to %g",label,axes[i],reset);
        ImGui::SameLine(0,1);
        ImGui::SetNextItemWidth(field);
        changed=ImGui::DragFloat("##axis",&values[i],speed,0,0,"%.2f") || changed;
        ImGui::SetItemTooltip("%s %s  •  Drag or Ctrl+click to type",label,axes[i]);
        ImGui::PopID();
    }
    if (!stacked) {resetRow();}
    ImGui::PopID();
    return changed;
}
bool TransformFields(Transform& t) {
    float position[]{t.Position.X,t.Position.Y,t.Position.Z};
    float scale[]{t.Scale.X,t.Scale.Y,t.Scale.Z};
    bool changed=Axes("Position",position,.05f);
    if (changed) {t.Position={position[0],position[1],position[2]};}
    auto& value=t.Rotation;
    const auto length = std::hypot(std::hypot(double(value.X),double(value.Y)),std::hypot(double(value.Z),double(value.W)));
    const double x = value.X/length, y = value.Y/length, z = value.Z/length, w = value.W/length;
    constexpr double degrees = 180/std::numbers::pi;
    float angles[]{static_cast<float>(std::atan2(2*(w*x+y*z),1-2*(x*x+y*y))*degrees),
        static_cast<float>(std::asin(std::clamp(2*(w*y-z*x),-1.0,1.0))*degrees),
        static_cast<float>(std::atan2(2*(w*z+x*y),1-2*(y*y+z*z))*degrees)};
    const bool rotated=Axes("Rotation °",angles,1);
    if (Axes("Scale",scale,.01f,1)) {t.Scale={scale[0],scale[1],scale[2]};changed=true;}
    if (!rotated) {return changed;}
    const double ax = angles[0]/degrees/2, ay = angles[1]/degrees/2, az = angles[2]/degrees/2;
    const auto cx = std::cos(ax), cy = std::cos(ay), cz = std::cos(az), sx = std::sin(ax), sy = std::sin(ay), sz = std::sin(az);
    value = {static_cast<float>(sx*cy*cz-cx*sy*sz),static_cast<float>(cx*sy*cz+sx*cy*sz),
        static_cast<float>(cx*cy*sz-sx*sy*cz),static_cast<float>(cx*cy*cz+sx*sy*sz)};
    return true;
}
}
void EditorUI::Record(ConsoleLevel level,std::string message,std::filesystem::path source,ObjectId object) {
    if (message.size() > 8192) {std::size_t end=8192;while (end && (static_cast<unsigned char>(message[end])&0xC0) == 0x80) {--end;}message.resize(end);}
    if (consoleEntries_.size() == 256) {consoleEntries_.erase(consoleEntries_.begin());}
    consoleEntries_.push_back({level,detail::RenderClockSeconds(),std::move(message),std::move(source),object});
}
void EditorUI::ShowError(const Error& error,ObjectId object) { error_ = error.Message + "\n" + error.Hint + (error.SourcePath.empty() ? "" : "\n"+Text(error.SourcePath));Record(ConsoleLevel::Error,error.Message+"\n"+error.Hint,error.SourcePath,object); }
void EditorUI::InitializeSession(std::filesystem::path preferences,std::filesystem::path sample,std::filesystem::path documentation,bool persist) {
    preferencesPath_=std::move(preferences);samplePath_=std::move(sample);documentationPath_=std::move(documentation);persistPreferences_=persist;
    if (persist) {auto loaded=preferences_.Load(preferencesPath_);if (!loaded) {Record(ConsoleLevel::Warning,loaded.Error().Message,preferencesPath_);}else {std::error_code ec;if (std::filesystem::is_directory(preferences_.Directory,ec)) {directory_=preferences_.Directory;}}}
}
void EditorUI::PersistPreferences() {
    if (!persistPreferences_) {return;}preferences_.Directory=directory_;const auto saved=preferences_.Save(preferencesPath_);if (!saved) {Record(ConsoleLevel::Warning,saved.Error().Message,preferencesPath_);}
}
void EditorUI::Remember(const std::filesystem::path& path,RecentKind kind) {try {preferences_.Touch(path,kind);directory_=preferences_.Directory;PersistPreferences();}catch (const std::exception& e) {Record(ConsoleLevel::Warning,e.what(),preferencesPath_);}}
void EditorUI::Shutdown() noexcept {try {PersistPreferences();CancelImportPreview();loader_.reset();reloads_.clear();watcher_.Clear();}catch (...) {}ClearThumbnails();Viewport.Clear();}
void EditorUI::Import(const std::filesystem::path& path, bool place) {
    if (importQueue_.size()>=32) {ShowError({ErrorCode::InsufficientResource,"At most 32 files can be queued for Import Preview.","Finish or cancel the current import first.",path});return;}
    importQueue_.push_back({path,place});if (importQueue_.size() == 1) {importSettings_={};copyImport_=!projectRoot_.empty();RefreshImportPreview(importSettings_);}
}
void EditorUI::RefreshImportPreview(const ImportSettings& settings) {
    if (importQueue_.empty()) {return;}
    CancelPreviewJob();importSettings_=settings;importCandidate_.reset();importError_.reset();
    if (backgroundImport_) {
        if (!loader_) loader_=std::make_unique<AssetLoader>();
        auto job=loader_->Submit(importQueue_.front().Path,settings);
        if (job) previewJob_=job.Value();
        else {
            importError_=job.Error();
            Record(ConsoleLevel::Error,importError_->Message,importError_->SourcePath);
        }
        return;
    }
    auto candidate=Document.PreviewModel(importQueue_.front().Path,settings);
    if (candidate) {importCandidate_=candidate.Value();}else {importError_=candidate.Error();Record(ConsoleLevel::Error,candidate.Error().Message,candidate.Error().SourcePath);}
}
void EditorUI::CancelPreviewJob() {if (previewJob_ && loader_) {(void)loader_->Cancel(*previewJob_);(void)loader_->Forget(*previewJob_);}previewJob_.reset();}
void EditorUI::AdvanceImportPreview() {CancelPreviewJob();importCandidate_.reset();importError_.reset();if (!importQueue_.empty()) {importQueue_.erase(importQueue_.begin());}if (!importQueue_.empty()) {RefreshImportPreview(importSettings_);}}
void EditorUI::CancelImportPreview() {CancelPreviewJob();importQueue_.clear();importCandidate_.reset();importError_.reset();status_="Import cancelled; Scene and assets retained.";}
bool EditorUI::ConfirmImportPreview() {
    if (!importCandidate_ || importError_ || previewJob_ || importQueue_.empty() || Document.IsEditing()) {return false;}
    auto model=importCandidate_;
    if (copyImport_ && !projectRoot_.empty()) {
        try {model=CopyModelToProject(model,projectRoot_/"assets");}
        catch (const std::exception& e) {importError_=Error{ErrorCode::AssetLoad,e.what(),"Refresh the preview, fix dependencies, or choose external references.",importQueue_.front().Path};Record(ConsoleLevel::Error,e.what(),importQueue_.front().Path);return false;}
    }
    const bool place=importQueue_.front().Place;
    if (place && !Report(Document.BeginEdit())) {return false;}
    auto committed=Document.CommitImport(model,place);
    if (!committed) {importError_=committed.Error();Record(ConsoleLevel::Error,committed.Error().Message,model->SourcePath);return false;}
    if (place && !FinishPlacement()) {return false;}
    selectedAsset_=committed.Value();assetInspector_=true;welcome_=false;
    status_="Imported "+Text(model->SourcePath.filename());Remember(model->SourcePath,RecentKind::Model);Record(ConsoleLevel::Info,status_,model->SourcePath,place ? Document.Selection():NoObject);
    for (const auto& warning:model->Warnings) {Record(ConsoleLevel::Warning,warning,model->SourcePath);}
    AdvanceImportPreview();return true;
}
void EditorUI::PlaceAsset(AssetId asset) {
    if (!Report(Document.BeginEdit())) {return;}
    if (Report(Document.PlaceModel(asset))) {FinishPlacement();}
}
bool EditorUI::FinishPlacement() {
    // Placement, selection and automatic framing are one user action. Change()
    // rolls back failed mutations, but camera fitting can also throw before SetCamera.
    if (FrameScene()) {return Report(Document.CommitEdit());}
    if (Document.IsEditing()) {Report(Document.CancelEdit());}
    return false;
}
bool EditorUI::FrameScene(bool selected) {
    if (Document.GetScene().Size() == 0) { status_ = "Add a model to frame the scene."; return false; }
    try {
        const float aspect = Viewport.Aspect();
        const auto object = selected ? Document.Selection() : NoObject;
        return Report(Document.SetCamera(detail::FitSceneCamera(Document.GetScene(),aspect,object)),object);
    } catch (const std::exception& e) { ShowError({ErrorCode::InvalidState,e.what(),"Place a visible model in the Scene first.",{}}); }
    return false;
}
void EditorUI::ReimportAsset(AssetId asset) {
    if (!Report(Document.ReimportModel(asset))) {return;}
    for (const auto& model:Document.Assets()) {if (model->Id == asset) {status_="Reimported "+Text(model->SourcePath.filename());Record(ConsoleLevel::Info,status_,model->SourcePath);for (const auto& warning:model->Warnings) {Record(ConsoleLevel::Warning,warning,model->SourcePath);}}}
}
void EditorUI::Ask(Action action, const std::filesystem::path& path, std::string_view key) {
    if (pending_ != Action::None || HasPendingUi()) return;
    if (HasImportPreview() || Document.IsEditing()) {
        Record(ConsoleLevel::Warning,"Finish or cancel the current edit or preview before changing the document.");
        return;
    }
    if (action == Action::Quit && !uiAllowQuit_) {
        FinishUiEdit();
        if (Viewport.Ui.History().Value().Dirty) {
            uiPending_ = UiPending::Quit;
            const auto savePath = uiSavedPath_.empty() ? std::filesystem::path("screen.mvxui.json") : uiSavedPath_;
            const auto text = savePath.u8string();
            uiSavePath_ = {text.begin(),text.end()};
            return;
        }
    }
    openPath_ = path;
    exampleKey_ = key;
    pending_ = action;
    if (action == Action::OpenPlugin || !Document.IsDirty()) ApplyPending();
}
void EditorUI::RequestOpen(const std::filesystem::path& path) { Ask(Action::Open,path); }
void EditorUI::RequestQuickOpen(const std::filesystem::path& path) { Ask(Action::QuickOpen,path); }
void EditorUI::RequestNew() { Ask(Action::New); }
void EditorUI::RequestQuit() { Ask(Action::Quit); }
void EditorUI::ApplyPending() {
#if MINVEX_EDITOR_PLUGINS
    // Scene confirmation is complete. Opening a single JSON only replaces that input.
    pluginPrompt_ = std::ranges::any_of(PendingPluginFiles(), &PluginFile::Dirty);
    if (pluginPrompt_) return;
#endif
    ExecutePending();
}
void EditorUI::ExecutePending() {
    switch (pending_) {
#if MINVEX_EDITOR_PLUGINS
    case Action::OpenPlugin:
        if (Report(pluginDraft_.File(pluginInput_).Open(openPath_))) {
            pluginNeedsRegistration_ = true;
            directory_ = openPath_.parent_path();
            status_ = "Loaded plugin draft.";
        }
        break;
#endif
    case Action::New: Document.New(); ResetProjectState(); status_ = "New Scene"; break;
    case Action::Open: OpenProjectScene(openPath_); break;
    case Action::Example:
        try {
            OpenProjectScene(CreateProject(exampleKey_,openPath_,defaultGarments_));
        } catch (const std::exception& e) {
            ShowError({ErrorCode::SceneIo,e.what(),"Choose a writable parent folder with space for a new project.",openPath_});
        }
        break;
    case Action::QuickOpen: {
        if (!ModelFile(openPath_)) {ShowError({ErrorCode::UnsupportedFeature,"Choose a supported glTF, GLB, OBJ or FBX model.","Check the file extension.",openPath_});break;}
        const auto opened=Document.OpenModel(openPath_,{},Viewport.Aspect());
        if (Report(opened)) {projectRoot_.clear();ResetProjectState();selectedAsset_=Document.GetScene().GetObject(opened.Value()).Model->Id;status_="Quick Open: "+Text(openPath_.filename());Remember(openPath_,RecentKind::Model);Record(ConsoleLevel::Info,status_,openPath_,opened.Value());for (const auto& warning:Document.Assets().front()->Warnings) {Record(ConsoleLevel::Warning,warning,openPath_);}}
        break;
    }
    case Action::Project: {
        std::filesystem::path root,assets;
        try {
            root=std::filesystem::absolute(openPath_).lexically_normal();assets=root/"assets";
            if (!std::filesystem::is_directory(root)) {throw std::invalid_argument("Choose an existing workspace folder.");}
            std::filesystem::create_directories(assets);std::filesystem::create_directories(root/"scenes");
        } catch (const std::exception& e) {
            ShowError({ErrorCode::SceneIo,e.what(),"Choose a writable project folder; the previous Scene was retained.",openPath_});break;
        }
        Document.New();projectRoot_=std::move(root);ResetProjectState();directory_=std::move(assets);PersistPreferences();
        status_="Workspace: "+Text(projectRoot_);Record(ConsoleLevel::Info,status_,projectRoot_);
        break;
    }
    case Action::Quit: quit_ = true; break;
    default: break;
    }
    pending_ = Action::None;
}
void EditorUI::FileDialog(Dialog type,std::string_view key) {
    controls_.Reset();cameraDrag_=false;dialog_=type;
    FilePickerRequest request;request.Directory=directory_;
    request.Title=type == Dialog::QuickOpen ? "Open Model":type == Dialog::Import ? "Import Assets":type == Dialog::Open ? "Open Scene":type == Dialog::Save ? "Save Scene As":type == Dialog::Project ? "Choose a project workspace folder":"Minvex";
    if (!key.empty()) {
        request.Title="Choose a parent folder for the new "+std::string(key)+" project";
        if (!projectRoot_.empty()) { request.Directory=projectRoot_.parent_path(); }
    }
    const bool save=type == Dialog::Save || type == Dialog::PoseFull || type == Dialog::PosePartial || type == Dialog::QualitySave || type == Dialog::TelemetryJson || type == Dialog::TelemetryCsv;
    request.Mode=save ? FilePickerMode::Save:type == Dialog::Import ? FilePickerMode::Multiple:type == Dialog::Project ? FilePickerMode::Folder:FilePickerMode::Open;
    request.Filter=(type == Dialog::QuickOpen || type == Dialog::Import) ? FilePickerFilter::Model:type == Dialog::Open || type == Dialog::Save ? FilePickerFilter::Scene:type == Dialog::PoseFull || type == Dialog::PosePartial || type == Dialog::PoseLoad ? FilePickerFilter::Pose:type == Dialog::QualitySave || type == Dialog::QualityLoad ? FilePickerFilter::Quality:type == Dialog::TelemetryCsv ? FilePickerFilter::Csv:FilePickerFilter::Json;
    request.Name=type == Dialog::Save ? (Document.Path().empty() ? "Scene.mvxscene.json":Text(Document.Path().filename())):type == Dialog::QualitySave ? "Profile.mvxquality.json":type == Dialog::TelemetryCsv ? "Telemetry.csv":type == Dialog::TelemetryJson ? "Telemetry.json":"Pose.mvxpose.json";
    if (type == Dialog::Save && !Document.Path().empty()) {request.Directory=Document.Path().parent_path();}
    else if (type == Dialog::Save && !projectRoot_.empty()) {request.Directory=projectRoot_/"scenes";}
    if (type == Dialog::PoseFull || type == Dialog::PosePartial || type == Dialog::PoseLoad) {poseObject_=Document.Selection();}
    const auto selected=picker_ ? picker_(request):nativeFiles_.Choose(request);dialog_=Dialog::None;controls_.Reset();
    if (!Report(selected) || !selected.Value() || selected.Value()->empty()) {
        if (type == Dialog::Save) pending_ = Action::None;
        return;
    }
    const auto& paths = *selected.Value();
    if (save) {if (SaveDialog(type,paths.front()) && type != Dialog::Save) {directory_=paths.front().parent_path();PersistPreferences();}return;}
    if (type == Dialog::QuickOpen) {RequestQuickOpen(paths.front());}
    else if (type == Dialog::Open) {RequestOpen(paths.front());}
    else if (type == Dialog::Project) {Ask(key.empty()?Action::Project:Action::Example,paths.front(),key);}
    else if (type == Dialog::PoseLoad) {Report(Document.LoadPoseFile(poseObject_,paths.front()),poseObject_);}
    else if (type == Dialog::QualityLoad) {LoadQualityProfile(paths.front());}
    else {for (const auto& path:paths) {Import(path,false);}}
}
void EditorUI::ChooseFiles(EditorFileAction action) {FileDialog(action == EditorFileAction::OpenModel ? Dialog::QuickOpen:action == EditorFileAction::OpenScene ? Dialog::Open:action == EditorFileAction::ImportAssets ? Dialog::Import:action == EditorFileAction::NewProject ? Dialog::Project:Dialog::Save);}
void EditorUI::ResolvePending(UnsavedChoice choice) {
    if (pending_ == Action::None) return;
#if MINVEX_EDITOR_PLUGINS
    if (pluginPrompt_) {
        pluginPrompt_ = false;
        if (choice == UnsavedChoice::Save) {
            for (auto& file : PendingPluginFiles()) {
                if (file.Dirty() && !SavePluginFile(file, false)) {
                    pending_ = Action::None;
                    return;
                }
            }
        }
        // Discard takes effect only once the replacement has actually succeeded.
        if (choice == UnsavedChoice::Cancel) pending_ = Action::None;
        else ExecutePending();
        return;
    }
#endif
    if (choice == UnsavedChoice::Cancel) pending_ = Action::None;
    else if (choice == UnsavedChoice::Discard) ApplyPending();
    else if (Document.Path().empty()) FileDialog(Dialog::Save);
    else Save(Document.Path());
}
bool EditorUI::SaveDialog(Dialog type, const std::filesystem::path& path) {
    if (type == Dialog::Save) { return Save(path); }
    if (type == Dialog::QualitySave) {return Report(SaveQuality(qualityDraft_,path));}
    if (type == Dialog::TelemetryJson || type == Dialog::TelemetryCsv) {return Report(SaveTelemetry(Viewport.Telemetry(),path,type == Dialog::TelemetryJson ? TelemetryFormat::Json:TelemetryFormat::Csv));}
    if (!Report(Document.SavePoseFile(poseObject_,path,type == Dialog::PosePartial))) { return false; }
    status_ = "Saved Pose " + Text(path); return true;
}
void EditorUI::LoadQualityProfile(const std::filesystem::path& path) {
    auto profile=LoadQuality(path);if (Report(profile)) {qualityDraft_=std::move(profile).Value();ShowPanel(Panel::Quality);status_="Loaded quality profile; Apply to use it.";}
}
Result<void> EditorUI::ApplyQualityProfile(const QualityProfile& profile) {
    auto result=Viewport.SetQuality(profile,Document.GetScene());if (result) {qualityDraft_=profile;}return result;
}
bool EditorUI::Save(const std::filesystem::path& path) {
    if (!Report(Document.Save(path))) { pending_ = Action::None; return false; }
    status_ = "Saved " + Text(Document.Path());
    Remember(Document.Path(),RecentKind::Scene);Record(ConsoleLevel::Info,status_,Document.Path());
    if (pending_ != Action::None) { ApplyPending(); }
    return true;
}
void EditorUI::SceneHistory(bool redo) {
    if ((redo ? Document.CanRedo() : Document.CanUndo()) && Report(redo ? Document.Redo() : Document.Undo())) {
        status_ = redo ? "Redid scene edit." : "Undid scene edit.";
    }
}
namespace {
struct ObjectKind {const char* Name; Icon Symbol; ImU32 Color;};
ObjectKind DescribeObject(const Scene& scene,ObjectId id,bool hasChildren) {
    const auto& model=scene.GetObject(id).Model;
    if (model && model->Human) {return {"Human",Icon::Person,Iris};}
    if (model && model->Garment) {return {"Garment",Icon::Layers,Iris};}
    if (model && model->Terrain) {return {"Terrain",Icon::Terrain,Aqua};}
    if (scene.GetParticleEffect(id)) {return {"Particles",Icon::Particles,Iris};}
    if (model && !model->Animations.empty()) {return {"Animated",Icon::Animation,Iris};}
    if (model) {return {"Model",Icon::Cube,Sky};}
    if (hasChildren) {return {"Group",Icon::Layers,Aqua};}
    return {"Empty",Icon::Layers,Muted};
}
}

void EditorUI::BeginRename(ObjectId id) {
    if (!id || Document.IsEditing()) {return;}
    renameDraft_=Document.GetScene().GetObject(id).Name;
    renameTarget_=id;
    renameFocus_=true;
}

void EditorUI::Hierarchy() {
    if (!hierarchy_) {renameTarget_=NoObject;return;}
    if (!ImGui::Begin("Hierarchy",&hierarchy_)) {ImGui::End();return;}
    const auto& scene=Document.GetScene();
    const auto& io=ImGui::GetIO();
    const float width=ImGui::GetContentRegionAvail().x;
    const float buttons=2*(ButtonWidth()+ImGui::GetStyle().ItemSpacing.x);
    Search("objects","Search name or type",hierarchyFilter_,std::max(32.f,width-buttons));
    ImGui::SameLine();
    ImGui::BeginDisabled(Document.IsEditing());
    if (Button(Icon::Plus,nullptr,"Add to scene",Tone::Normal,Sky)) {ImGui::OpenPopup("add");}
    if (BeginButtonPopup("add",238)) {AddMenu();ImGui::EndPopup();}
    ImGui::EndDisabled();
    ImGui::SameLine();
    const auto selection=Document.Selection();
    const auto rootDrop=[&]() -> ObjectId {
        ObjectId child=NoObject;
        if (!Document.IsEditing() && ImGui::BeginDragDropTarget()) {
            if (const auto* p=ImGui::AcceptDragDropPayload("MVX_OBJECT")) {
                const auto id=*static_cast<const ObjectId*>(p->Data);
                if (scene.Contains(id) && scene.GetObject(id).Parent) {child=id;}
            }
            ImGui::EndDragDropTarget();
        }
        return child;
    };
    const auto* payload=ImGui::GetDragDropPayload();
    const bool dragging=payload && payload->IsDataType("MVX_OBJECT");
    if (Button(dragging ? Icon::Up:Icon::More,nullptr,"Hierarchy options or drop here to move to root",
               dragging ? Tone::Selected:Tone::Quiet)) {ImGui::OpenPopup("tree-options");}
    auto detach=rootDrop();
    std::optional<bool> unfold;
    if (BeginButtonPopup("tree-options")) {
        ImGui::TextDisabled("%zu objects",scene.Size());
        ImGui::Separator();
        if (ImGui::MenuItem("Expand all",nullptr,false,hierarchyFilter_.empty())) {unfold=true;}
        if (ImGui::MenuItem("Collapse all",nullptr,false,hierarchyFilter_.empty())) {unfold=false;}
        ImGui::Separator();
        if (MenuItem(Icon::Rename,"Rename","F2",false,selection && !Document.IsEditing())) {BeginRename(selection);}
        if (MenuItem(Icon::Up,"Move to root",nullptr,false,selection && scene.GetObject(selection).Parent && !Document.IsEditing())) {detach=selection;}
        ImGui::EndPopup();
    }
    if (renameTarget_!=selection || Document.IsEditing() || io.AppFocusLost) {renameTarget_=NoObject;}
    if (!renameTarget_ && ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && AllowShortcuts()) {
        if (ImGui::IsKeyPressed(ImGuiKey_F2,false)) {BeginRename(selection);}
        if (selection && ImGui::IsKeyPressed(ImGuiKey_Delete,false)) {deleteObject_=selection;}
        if (ImGui::IsKeyPressed(ImGuiKey_F,false) && !io.KeyCtrl && !io.KeySuper) {FrameScene(!io.KeyShift);}
    }
    const bool reveal=selection && (selection!=lastTreeSelection_ || (renameTarget_ && renameFocus_));
    lastTreeSelection_=selection;

    std::unordered_map<ObjectId,std::vector<ObjectId>> children;
    std::unordered_set<ObjectId> expand,matched;
    const auto includeParents=[&](auto& set,ObjectId id) {
        while (id && set.insert(id).second) {id=scene.GetObject(id).Parent;}
    };
    if (reveal) {includeParents(expand,scene.GetObject(selection).Parent);}
    for (auto id:scene.ObjectIds()) {children[scene.GetObject(id).Parent].push_back(id);}
    if (!hierarchyFilter_.empty()) {
        for (auto id:scene.ObjectIds()) {
            if (ContainsText(scene.GetObject(id).Name,hierarchyFilter_) ||
                ContainsText(DescribeObject(scene,id,children.contains(id)).Name,hierarchyFilter_)) {includeParents(matched,id);}
        }
    }
    if (renameTarget_ && !matched.contains(renameTarget_)) {hierarchyFilter_.clear();}
    const bool filtered=!hierarchyFilter_.empty();
    bool renameVisible=false;
    std::optional<std::pair<ObjectId,ObjectId>> reparent;
    std::optional<std::pair<AssetId,ObjectId>> place;
    ObjectId createChild=NoObject,toggleVisibility=NoObject,rename=NoObject;
    if (!scene.Size()) {
        EmptyState(Icon::Layers,"Empty scene","Add an object or drag a model into the viewport.");
    } else if (filtered && matched.empty()) {
        EmptyState(Icon::Search,"No matching objects","Try a name or type such as Model or Terrain.");
    } else {
        const bool types=width>=285;
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding,{4,1});
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{4,1});
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{4,3});
        ImGui::PushStyleColor(ImGuiCol_ChildBg,IM_COL32(25,30,37,255));
        // Let deeply nested rows scroll horizontally instead of clipping their name and rename field.
        auto* storage=ImGui::GetStateStorage();
        const auto depthId=ImGui::GetID("##visible-depth");
        const auto depth=std::max(storage->GetInt(depthId),static_cast<int>(expand.size()));
        const float minimum=(types ? 235.f : 151.f)+depth*ImGui::GetStyle().IndentSpacing;
        const bool wide=minimum>width;
        auto flags=ImGuiTableFlags_ScrollY|ImGuiTableFlags_RowBg|ImGuiTableFlags_BordersInnerV|
                   ImGuiTableFlags_Resizable|ImGuiTableFlags_PadOuterX|ImGuiTableFlags_NoSavedSettings;
        if (wide) {flags|=ImGuiTableFlags_ScrollX;}
        if (ImGui::BeginTable("##tree",types ? 2:1,flags,{0,0},wide ? minimum:0)) {
            int level=0,deepest=0;
            ImGui::TableSetupScrollFreeze(0,1);
            ImGui::TableSetupColumn("Object",ImGuiTableColumnFlags_WidthStretch);
            if (types) {ImGui::TableSetupColumn("Type",ImGuiTableColumnFlags_WidthFixed,78);}
            ImGui::TableHeadersRow();
            // Searches expand their own copy of the tree without changing the user's branches.
            ImGui::PushID(filtered ? "matches":"objects");
            std::vector<ObjectId> stack;
            const auto drawRow=[&](ObjectId id) {
                deepest=std::max(deepest,level);
                const auto& object=scene.GetObject(id);
                const auto branch=children.find(id);
                const bool hasChildren=branch!=children.end();
                const auto kind=DescribeObject(scene,id,hasChildren);
                ImGui::TableNextRow();
                Id(id);
                if (id==selection) {ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1,IM_COL32(36,79,122,255));}
                if (types && ImGui::TableSetColumnIndex(1)) {
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(object.Visible ? kind.Color : Muted),"%s",kind.Name);
                    if (ImGui::IsItemClicked() && !Document.IsEditing()) {Report(Document.Select(id));inspectingWorld_=false;}
                }
                ImGui::TableSetColumnIndex(0);
                ImGui::BeginDisabled(Document.IsEditing());
                if (Button(object.Visible ? Icon::Eye:Icon::Hidden,nullptr,object.Visible ? "Hide object":"Show object",
                           Tone::Quiet,object.Visible ? Muted:Amber)) {toggleVisibility=id;}
                ImGui::EndDisabled();
                ImGui::SameLine();
                bool open=false;
                if (renameTarget_==id) {
                    renameVisible=true;
                    if (renameFocus_) {ImGui::SetKeyboardFocusHere();renameFocus_=false;}
                    ImGui::SetNextItemWidth(-1);
                    const bool accept=ImGui::InputText("##rename",&renameDraft_,ImGuiInputTextFlags_EnterReturnsTrue|ImGuiInputTextFlags_AutoSelectAll);
                    const bool cancel=ImGui::IsKeyPressed(ImGuiKey_Escape,false);
                    if (accept || cancel || ImGui::IsItemDeactivated()) {
                        if (!cancel && !renameDraft_.empty() && renameDraft_!=object.Name) {rename=id;}
                        renameTarget_=NoObject;
                    }
                    if (hasChildren) {ImGui::TreePush("node");open=true;}
                } else {
                    auto treeFlags=ImGuiTreeNodeFlags_OpenOnArrow|ImGuiTreeNodeFlags_SpanAvailWidth|ImGuiTreeNodeFlags_FramePadding;
                    if (!hasChildren) {treeFlags|=ImGuiTreeNodeFlags_Leaf|ImGuiTreeNodeFlags_NoTreePushOnOpen;}
                    if (filtered || expand.contains(id)) {ImGui::SetNextItemOpen(true);}
                    else if (unfold) {ImGui::SetNextItemOpen(*unfold);}
                    const char* label=object.Name.empty() ? "Object" : object.Name.c_str();
                    const auto a=ImGui::GetCursorScreenPos();
                    if (!object.Visible) {ImGui::PushStyleColor(ImGuiCol_Text,Muted);}
                    open=ImGui::TreeNodeEx("node",treeFlags,"     %s",label) && hasChildren;
                    if (!object.Visible) {ImGui::PopStyleColor();}
                    if (ImGui::IsItemVisible()) {
                        DrawIcon(kind.Symbol,{a.x+ImGui::GetTreeNodeToLabelSpacing()+7,a.y+ImGui::GetFrameHeight()*.5f},
                                 object.Visible ? kind.Color:Muted,16);
                    }
                    if (!Document.IsEditing() && ((ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) ||
                        ImGui::IsItemClicked(ImGuiMouseButton_Right))) {
                        Report(Document.Select(id));
                        inspectingWorld_=false;
                        if (ImGui::IsMouseDoubleClicked(0)) {FrameScene();}
                    }
                    ImGui::SetItemTooltip("%s  /  %s\nDouble-click to frame. F2 to rename.",label,kind.Name);
                    if (ImGui::BeginPopupContextItem()) {
                        ImGui::BeginDisabled(Document.IsEditing());
                        if (MenuItem(Icon::Tune,"Inspect")) {Report(Document.Select(id));inspectingWorld_=false;ShowPanel(Panel::Inspector);}
                        if (MenuItem(Icon::Focus,"Select and frame","F")) {Report(Document.Select(id));FrameScene();}
                        if (MenuItem(Icon::Rename,"Rename","F2")) {Report(Document.Select(id));BeginRename(id);}
                        if (MenuItem(Icon::Plus,"Add empty child")) {createChild=id;}
                        if (MenuItem(Icon::Up,"Move to root",nullptr,false,object.Parent!=NoObject)) {detach=id;}
                        ImGui::Separator();
                        if (MenuItem(Icon::Trash,"Delete subtree...","Del",false,true,Rose)) {deleteObject_=id;}
                        ImGui::EndDisabled();
                        ImGui::EndPopup();
                    }
                    if (!Document.IsEditing() && ImGui::BeginDragDropSource()) {
                        ImGui::SetDragDropPayload("MVX_OBJECT",&id,sizeof(id));ImGui::TextUnformatted(label);ImGui::EndDragDropSource();
                    }
                    if (!Document.IsEditing() && ImGui::BeginDragDropTarget()) {
                        if (const auto* p=ImGui::AcceptDragDropPayload("MVX_OBJECT")) {
                            const auto child=*static_cast<const ObjectId*>(p->Data);
                            if (child!=id && scene.Contains(child) && scene.GetObject(child).Parent!=id) {reparent={{child,id}};}
                        }
                        ImGui::EndDragDropTarget();
                    }
                    if (BrowserDrop(false)) {place={{pressedAsset_,id}};}
                }
                if (reveal && id==selection) {
                    if (!ImGui::IsItemVisible()) {ImGui::SetScrollHereY(.5f);}
                    if (wide) {ImGui::SetScrollHereX(.5f);}
                }
                if (open) {
                    ++level;
                    stack.push_back(NoObject);
                    stack.insert(stack.end(),branch->second.rbegin(),branch->second.rend());
                } else {ImGui::PopID();}
            };
            auto& roots=children[NoObject];
            if (children.size()==1) {
                // A flat list has uniform rows. Also submit off-screen rows
                // that must receive focus or be scrolled into view.
                if (filtered) {std::erase_if(roots,[&](ObjectId id){return !matched.contains(id);});}
                ImGuiListClipper clip;
                clip.Begin(static_cast<int>(roots.size()));
                if (reveal || renameTarget_) {
                    const auto it=std::find(roots.begin(),roots.end(),selection);
                    if (it!=roots.end()) {clip.IncludeItemByIndex(static_cast<int>(it-roots.begin()));}
                }
                while (clip.Step()) {
                    for (int i=clip.DisplayStart;i<clip.DisplayEnd;++i) {drawRow(roots[i]);}
                }
            } else {
                stack.assign(roots.rbegin(),roots.rend());
                while (!stack.empty()) {
                    const auto id=stack.back();stack.pop_back();
                    if (!id) {ImGui::TreePop();ImGui::PopID();--level;continue;}
                    if (!filtered || matched.contains(id)) {drawRow(id);}
                }
            }
            ImGui::PopID();
            if (dragging) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::Selectable("Drop to move to root",false,ImGuiSelectableFlags_SpanAllColumns,
                                  {0,std::max(ImGui::GetFrameHeight(),ImGui::GetContentRegionAvail().y-2)});
                if (auto id=rootDrop()) {detach=id;}
            }
            ImGui::EndTable();
            storage->SetInt(depthId,deepest);
        }
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(3);
    }
    ImGui::End();
    if (!renameVisible && !renameFocus_) {renameTarget_=NoObject;}
    if (rename) {Report(Document.RenameObject(rename,renameDraft_),rename);}
    if (toggleVisibility) {Report(Document.SetVisible(toggleVisibility,!scene.GetObject(toggleVisibility).Visible));}
    if (detach) {Report(Document.SetParent(detach,NoObject),detach);}
    if (reparent) {Report(Document.SetParent(reparent->first,reparent->second),reparent->first);}
    if (place) {Report(Document.PlaceModel(place->first,{},place->second),place->second);}
    if (createChild) {Report(Document.CreateObject("Object",createChild),createChild);}
}
void EditorUI::Inspector() {
    const bool submitted=inspector_;
    if (submitted && ImGui::Begin("Inspector",&inspector_)) {
        const auto id=Document.Selection();
        const bool changed=id!=lastInspected_;
        if (changed && id) {inspectingWorld_=false;}
        lastInspected_=id;
        const float width=ImGui::GetContentRegionAvail().x;
        const bool compact=width<316;
        const float menuWidth=compact ? 48.f : 112.f;
        const float half=std::floor((width-menuWidth-2*ImGui::GetStyle().ItemSpacing.x)*.5f);
        if (Button(Icon::Cube,half>=90 ? "Object" : nullptr,"Selected object properties",inspectingWorld_ ? Tone::Quiet:Tone::Selected,Sky,half)) {
            inspectingWorld_=false;
        }
        ImGui::SameLine();
        if (Button(Icon::Globe,half>=90 ? "World" : nullptr,"Camera, lighting, sky and water",inspectingWorld_ ? Tone::Selected:Tone::Quiet,Aqua,half)) {
            inspectingWorld_=true;
        }
        ImGui::SameLine();
        inspectorJump_={};
        if (Button(Icon::Layers,compact ? nullptr : "Sections","Jump to an inspector section",Tone::Normal,Muted,menuWidth,true)) {
            ImGui::OpenPopup("sections");
        }
        if (BeginButtonPopup("sections",257)) {
            const auto jump=[&](Icon icon,const char* title,bool world=false) {
                if (MenuItem(icon,title,nullptr,false,true,world ? Aqua : Sky)) {
                    inspectingWorld_=world;
                    inspectorJump_=title;
                }
            };
            if (id && Document.GetScene().Contains(id)) {
                const auto& model=Document.GetScene().GetObject(id).Model;
                ImGui::SeparatorText("Object");
                jump(Icon::Cube,"Name, parent and model");
                jump(Icon::Move,"Transform");
                if (model && model->Human) {jump(Icon::Person,"Body measurements");}
                if (model && model->Garment) {jump(Icon::Tune,"Garment fitting");}
                else {jump(Icon::Person,"Skeleton / Equipment");}
                if (model && !model->Materials.empty()) {jump(Icon::Sun,"Materials");}
                if (model) {jump(Icon::Tune,"Morph Targets");}
            }
            ImGui::SeparatorText("World");
            jump(Icon::Camera,"Camera",true);
            jump(Icon::Sun,"Directional Light",true);
            jump(Icon::Sun,"Ambient Light",true);
            jump(Icon::Globe,"Atmosphere Sky",true);
            jump(Icon::Layers,"Water Surface",true);
            jump(Icon::Globe,"Environment Lighting",true);
            jump(Icon::Sun,"Point / Spot / Rect Lights",true);
            ImGui::EndPopup();
        }
        ImGui::Spacing();
        if (ImGui::BeginChild(inspectingWorld_ ? "##world":"##object",{0,0},0,ImGuiWindowFlags_NoBackground)) {
            ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x*.55f);
            if (inspectingWorld_) {WorldSettings();}
            else if (id && Document.GetScene().Contains(id)) {
                if (changed || inspectorJump_=="Name, parent and model") {ImGui::SetScrollY(0);}
                ObjectDetails(id);
            } else {
                EmptyState(Icon::Focus,"No selection","Select an object in the viewport or hierarchy to edit its properties.");
                if (Button(Icon::Globe,"World settings","Edit camera, lighting and environment",Tone::Quiet,Aqua)) {inspectingWorld_=true;}
            }
            ImGui::PopItemWidth();
        }
        ImGui::EndChild();
    }
    if (submitted) {ImGui::End();}
    if (inspectorEdit_) {
        const bool cancel=ImGui::GetIO().AppFocusLost || ImGui::IsKeyPressed(ImGuiKey_Escape,false);
        if (cancel || !inspector_ || inspectorEdit_!=ImGui::GetActiveID() || !Document.IsEditing()) {
            if (Document.IsEditing()) {Report(cancel ? Document.CancelEdit() : Document.CommitEdit());}
            if (cancel && inspectorEdit_==ImGui::GetActiveID()) {ImGui::ClearActiveID();}
            inspectorEdit_=0;
        }
    }
}
void EditorUI::ObjectDetails(ObjectId id) {
    const auto object=Document.GetScene().GetObject(id);
    auto objectName=object.Name;
    const float width=ImGui::GetContentRegionAvail().x;
    const float actionWidth=ButtonWidth()+ImGui::GetStyle().ItemSpacing.x;
    const float labelWidth=std::ceil(ImGui::CalcTextSize("Rotation °").x)+8-ImGui::GetStyle().ItemSpacing.x;
    ImGui::SetNextItemWidth(std::max(45.f,width-3*actionWidth));
    const auto beginEdit=[&]() {
        if (!Document.IsEditing() && ImGui::GetActiveID() && Report(Document.BeginEdit())) {
            inspectorEdit_=ImGui::GetActiveID();
        }
    };
    if (ImGui::InputTextWithHint("##name","Object name",&objectName)) {
        beginEdit();
        Report(Document.RenameObject(id,std::move(objectName)));
    }
    ImGui::SetItemTooltip("Rename object");
    ImGui::SameLine();
    if (Button(object.Visible ? Icon::Eye:Icon::Hidden,nullptr,object.Visible ? "Hide object":"Show object",Tone::Quiet,
               object.Visible ? Sky:Amber)) {Report(Document.SetVisible(id,!object.Visible));}
    ImGui::SameLine();
    if (Button(Icon::Focus,nullptr,"Frame selection  (F)",Tone::Quiet)) {FrameScene();}
    ImGui::SameLine();
    if (Button(Icon::More,nullptr,"Object actions",Tone::Quiet)) {ImGui::OpenPopup("actions");}
    if (BeginButtonPopup("actions",230)) {
        if (MenuItem(Icon::Plus,"Add child")) {Report(Document.CreateObject("Object",id));}
        if (MenuItem(Icon::Particles,"Particle settings",nullptr,false,true,Iris)) {ShowParticleEditor();}
        if (MenuItem(Icon::Animation,"Animation controls",nullptr,false,object.Model!=nullptr,Iris)) {ShowPanel(Panel::Animation);}
        if (MenuItem(Icon::Person,"Bone inspector",nullptr,false,object.Model!=nullptr,Iris)) {ShowPanel(Panel::Bones);}
        ImGui::Separator();
        if (MenuItem(Icon::Trash,"Delete subtree...","Del",false,true,Rose)) {deleteObject_=id;}
        ImGui::EndPopup();
    }
    if (ImGui::BeginCombo(Property("##Parent",actionWidth,labelWidth),object.Parent ? Document.GetScene().GetObject(object.Parent).Name.c_str() : "<root>")) {
        if (ImGui::Selectable("<root>",!object.Parent) && object.Parent) { Report(Document.SetParent(id,NoObject)); }
        for (auto parent : Document.GetScene().ObjectIds()) {
            auto ancestor = parent;
            while (ancestor && ancestor != id) { ancestor = Document.GetScene().GetObject(ancestor).Parent; }
            if (ancestor == id) { continue; }
            Id(parent);
            if (ImGui::Selectable(Document.GetScene().GetObject(parent).Name.c_str(),object.Parent == parent) && object.Parent != parent) { Report(Document.SetParent(id,parent)); }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!object.Parent || Document.IsEditing());
    if (Button(Icon::Up,nullptr,"Select parent in hierarchy",Tone::Quiet,Sky)) {Report(Document.Select(object.Parent));}
    ImGui::EndDisabled();
    auto modelName = object.Model ? Text(object.Model->SourcePath.filename()) : "<empty>";
    if (object.Model && object.Model->Terrain) { modelName = "Terrain"; }
    if (object.Model && object.Model->Human) { modelName = lv::HumanModelName(object.Model->Human->Preset); }
    if (object.Model && object.Model->Garment) { modelName = lv::GarmentName(object.Model->Garment->Spec.Style); }
    // Copy handles so a transactional edit cannot invalidate the list being drawn.
    ImGui::BeginDisabled(Document.IsEditing());
    if (ImGui::BeginCombo(Property("##Model",actionWidth,labelWidth),modelName.c_str())) {
        const auto library = Document.Assets();
        if (ImGui::Selectable("<empty>",!object.Model) && object.Model) { Report(Document.SetModel(id),id); }
        for (const auto& asset : library) {
            Id(asset->Id);
            if (ImGui::Selectable(Text(asset->SourcePath.filename()).c_str(),asset == object.Model) && asset != object.Model) {
                if (Report(Document.SetModel(id,asset->Id),id)) { selectedAsset_ = asset->Id; }
            }
            ImGui::SetItemTooltip("%s",Text(asset->SourcePath).c_str());
            ImGui::PopID();
        }
        if (library.empty()) { ImGui::TextDisabled("Import a model to assign it here."); }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("Replace or detach the mesh on this object. The hierarchy and transform stay in place. Model animation and material overrides reset.");
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (object.Model) {
        if (Button(Icon::Search,nullptr,"Inspect model data",Tone::Quiet,Sky)) {
            selectedAsset_=object.Model->Id;
            ShowPanel(Panel::AssetInspector);
        }
    } else if (Button(Icon::Folder,nullptr,"Open the Asset Browser",Tone::Quiet,Amber)) {
        ShowPanel(Panel::Assets);
    }
    if (Section(inspectorJump_,"Transform",ImGuiTreeNodeFlags_DefaultOpen)) {
        auto t=object.LocalTransform;
        if (TransformFields(t)) {
            beginEdit();
            Report(Document.SetTransform(id,t));
        }
    }
    const float right=ImGui::GetCursorScreenPos().x+width;
    bool firstTool=true;
    const auto tool=[&](Icon icon,const char* name,const char* hint,Panel panel,ImU32 color) {
        const float buttonWidth=ButtonWidth(name);
        if (!firstTool && ImGui::GetItemRectMax().x+ImGui::GetStyle().ItemSpacing.x+buttonWidth<=right) {
            ImGui::SameLine();
        }
        if (Button(icon,name,hint,Tone::Normal,color)) {ShowPanel(panel);}
        firstTool=false;
    };
    if (Document.GetScene().GetParticleEffect(id)) {tool(Icon::Particles,"Particles","Open particle settings",Panel::Particles,Iris);}
    if (object.Model && object.Model->Terrain) {tool(Icon::Terrain,"Terrain","Open terrain tools",Panel::Terrain,Aqua);}
    if (object.Model && !object.Model->Animations.empty()) {tool(Icon::Animation,"Animation","Open animation controls",Panel::Animation,Iris);}
    if (object.Model && !object.Model->Skins.empty()) {tool(Icon::Person,"Bones","Open bone inspector",Panel::Bones,Iris);}
    if (object.Model && CanFitGarments(*object.Model) && object.Model == Document.GetScene().GetObject(id).Model) {
        GarmentMenu(id);
        if (object.Model->Human) {
            RevealSection(inspectorJump_,"Body measurements");
            HumanControls(id,object.Model);
        }
    }
    if (object.Model && object.Model->Garment && object.Model == Document.GetScene().GetObject(id).Model) {
        RevealSection(inspectorJump_,"Garment fitting");
        GarmentControls(id,object.Model);
    }
    if (!object.Model || !object.Model->Garment) {
        RevealSection(inspectorJump_,"Skeleton / Equipment");
        EquipmentControls(id);
    }
    if (object.Model && !object.Model->Materials.empty() && object.Model == Document.GetScene().GetObject(id).Model && Section(inspectorJump_,"Materials")) {
        ImGui::TextWrapped("PBR uses Advanced lighting and the PBR quality setting.");
        for (std::size_t index=0;index<object.Model->Materials.size();++index) {
            ImGui::PushID(static_cast<int>(index));
            auto material=Document.GetScene().GetMaterial(id,index);
            const auto label=material.Name.empty() ? "Material "+std::to_string(index):material.Name;
            const bool overridden=object.MaterialOverrides.contains(index);
            if (ImGui::TreeNode("Material","%zu: %s%s",index,label.c_str(),overridden ? "  (edited)" : "")) {
                bool materialChanged=false;int shading=material.Unlit ? 1:static_cast<int>(material.Shading);
                if (ImGui::Combo(Property("##Shading"),&shading,"Basic\0Unlit\0PBR\0")) {material.Shading=static_cast<ShadingModel>(shading);material.Unlit=shading == 1;materialChanged=true;}
                materialChanged=ImGui::ColorEdit4(Property("##Base color"),material.BaseColor.data()) || materialChanged;
                int alphaMode = material.AlphaBlend ? 2 : material.AlphaCutoff >= 0 ? 1 : 0;
                if (ImGui::Combo(Property("##Alpha mode"),&alphaMode,"Opaque\0Mask\0Blend\0")) {
                    material.AlphaBlend = alphaMode == 2;
                    material.AlphaCutoff = alphaMode == 1 ? 0.5f : -1.0f;
                    materialChanged = true;
                }
                if (alphaMode == 1) { materialChanged = ImGui::SliderFloat(Property("##Alpha cutoff"),&material.AlphaCutoff,0,1,"%.3f",ImGuiSliderFlags_AlwaysClamp) || materialChanged; }
                materialChanged=ImGui::SliderFloat(Property("##Metallic"),&material.MetallicFactor,0,1) || materialChanged;
                materialChanged=ImGui::SliderFloat(Property("##Roughness"),&material.RoughnessFactor,0,1) || materialChanged;
                materialChanged=ImGui::SliderFloat(Property("##Normal scale"),&material.NormalScale,-16,16) || materialChanged;
                materialChanged=ImGui::Checkbox("Double sided",&material.DoubleSided) || materialChanged;
                const auto texture=[&](const char* name,std::optional<std::size_t>& slot) {
                    const auto preview=slot ? std::to_string(*slot):"<none>";
                    if (!ImGui::BeginCombo(Property(name),preview.c_str())) {return;}
                    if (ImGui::Selectable("<none>",!slot) && slot) {slot.reset();materialChanged=true;}
                    for (std::size_t i=0;i<object.Model->Textures.size();++i) {
                        const auto image=object.Model->Textures[i].ImageIndex;
                        if (image>=object.Model->Images.size() || object.Model->Images[image].Rgba.empty()) {continue;}
                        const auto& pixels=object.Model->Images[image];
                        const auto entry=std::to_string(i)+"   "+std::to_string(pixels.Width)+" x "+std::to_string(pixels.Height);
                        if (ImGui::Selectable(entry.c_str(),slot==i) && slot!=i) {slot=i;materialChanged=true;}
                    }
                    ImGui::EndCombo();
                };
                texture("##Base texture",material.BaseColorTexture);
                texture("##Metallic/Roughness texture",material.MetallicRoughnessTexture);
                texture("##Normal texture",material.NormalTexture);
                if (shading == static_cast<int>(ShadingModel::Pbr)) {
                    float emissive[]{material.EmissiveFactor.X,material.EmissiveFactor.Y,material.EmissiveFactor.Z};
                    if (ImGui::ColorEdit3(Property("##Emissive color"),emissive,ImGuiColorEditFlags_Float)) {
                        material.EmissiveFactor={emissive[0],emissive[1],emissive[2]};
                        materialChanged=true;
                    }
                    if (ImGui::DragFloat(Property("##Emissive strength"),&material.EmissiveStrength,.05f,0,FLT_MAX,"%.3f",ImGuiSliderFlags_AlwaysClamp)) {materialChanged=true;}
                    texture("##Emissive texture",material.EmissiveTexture);
                    texture("##Ambient occlusion texture",material.OcclusionTexture);
                    if (material.OcclusionTexture) {
                        materialChanged=ImGui::SliderFloat(Property("##Occlusion strength"),&material.OcclusionStrength,0,1,"%.3f",ImGuiSliderFlags_AlwaysClamp) || materialChanged;
                    }
                }
                if (materialChanged) {Report(Document.SetMaterial(id,index,material));}
                ImGui::BeginDisabled(!overridden);
                if (Button(Icon::Reload,"Reset material","Restore the model's source material for this instance",Tone::Quiet,Muted)) {
                    Report(Document.ResetMaterial(id,index));
                }
                ImGui::EndDisabled();
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }
    if (!Document.GetScene().Contains(id)) {return;}
    const auto model=Document.GetScene().GetObject(id).Model;
    if (model && Section(inspectorJump_,"Morph Targets")) {
        bool found=false;
        for (std::size_t i=0;i<model->Nodes.size();++i) {
            const auto& node=model->Nodes[i];
            if (!node.MeshIndex || model->Meshes[*node.MeshIndex].MorphWeights.empty()) {continue;}
            found=true;
            const auto joint=static_cast<JointId>(i);
            auto weights=Document.GetScene().GetObject(id).Animation.EvaluateMorphWeights(joint);
            ImGui::PushID(static_cast<int>(i));
            ImGui::TextWrapped("Node %zu: %s",i,node.Name.c_str());
            bool edited=false;
            for (std::size_t t=0;t<weights.size();++t) {
                ImGui::PushID(static_cast<int>(t));
                const auto& name=model->Meshes[*node.MeshIndex].Primitives[0].MorphTargets[t].Name;
                const auto label=name.empty() ? "##Target "+std::to_string(t+1) : "##"+name;
                edited=ImGui::DragFloat(Property(label.c_str()),&weights[t],.01f,-100,100,"%.3f",ImGuiSliderFlags_AlwaysClamp) || edited;
                ImGui::PopID();
            }
            if (edited) {Report(Document.SetMorphWeights(id,joint,weights));}
            if (Button(Icon::Reload,"Reset morph override","Resume animated or default weights",Tone::Quiet,Muted)) {
                Report(Document.ClearMorphWeights(id,joint));
            }
            ImGui::PopID();
        }
        ImGui::TextWrapped("%s",found ? "Overrides apply after animation. Reset resumes animated/default weights." : "This model has no morph targets.");
    }
}
void EditorUI::WorldSettings() {
    if (Section(inspectorJump_,"Camera")) {
        auto camera = Document.GetScene().MainCamera;
        bool changed = VecInput(Property("##Eye"),camera.Position);
        changed = VecInput(Property("##Target"),camera.Target) || changed;
        int projection=static_cast<int>(camera.Projection);
        if (ImGui::Combo(Property("##Projection"),&projection,"Perspective\0Orthographic\0")) {
            camera.Projection=static_cast<CameraProjection>(projection);
            changed=true;
        }
        if (camera.Projection == CameraProjection::Orthographic) {changed=ImGui::DragFloat(Property("##Orthographic height"),&camera.OrthographicHeight,.05f,.0001f,1e8f) || changed;}
        changed = VecInput(Property("##Up"),camera.Up) || changed;
        float fov = camera.VerticalFovRadians*180/std::numbers::pi_v<float>;
        if (ImGui::DragFloat(Property("##FOV (deg)"),&fov,0.2f,1,175)) { camera.VerticalFovRadians = fov*std::numbers::pi_v<float>/180; changed = true; }
        changed = ImGui::DragFloat(Property("##Near"),&camera.NearPlane,0.01f) || changed;
        changed = ImGui::DragFloat(Property("##Far"),&camera.FarPlane,1) || changed;
        if (ImGui::TreeNode("Cinematic")) {
            auto& lens = camera.Cinematic;
            auto slider = [&](const char* label, float& value, float low, float high, const char* format = "%.2f",
                              ImGuiSliderFlags flags = ImGuiSliderFlags_None) {
                changed = ImGui::SliderFloat(Property(label), &value, low, high, format, flags | ImGuiSliderFlags_AlwaysClamp) || changed;
            };
            int focus = static_cast<int>(lens.FocusMode);
            if (ImGui::Combo(Property("##Depth of field"), &focus, "Off\0Manual\0Auto\0")) {
                lens.FocusMode = static_cast<DepthOfFieldMode>(focus);
                changed = true;
            }
            if (lens.FocusMode != DepthOfFieldMode::Off) {
                slider(lens.FocusMode == DepthOfFieldMode::Auto ? "##Fallback distance (m)" : "##Focus distance (m)",
                       lens.FocusDistance, .001f, 1e6f, "%.3f", ImGuiSliderFlags_Logarithmic);
                slider("##Max blur at 720p (px)", lens.MaxBlurPixels, 0, 16);
                if (camera.Projection == CameraProjection::Orthographic) {
                    ImGui::TextWrapped("Depth blur requires a perspective camera.");
                }
            }
            slider("##Aperture (f-stop)", lens.Aperture, .7f, 64, "%.2f", ImGuiSliderFlags_Logarithmic);
            if (lens.FocusMode == DepthOfFieldMode::Manual) {
                changed = ImGui::Checkbox("Apply manual exposure", &lens.ApplyManualExposure) || changed;
                slider("##Shutter (s)", lens.ShutterSeconds, 1.f/32000, 60, "%.5f", ImGuiSliderFlags_Logarithmic);
                slider("##ISO", lens.ISO, 1, 204800, "%.0f", ImGuiSliderFlags_Logarithmic);
                if (lens.ApplyManualExposure) { slider("##Exposure compensation (EV)", lens.ExposureCompensation, -10, 10); }
                ImGui::Text("EV100 %.2f", lens.EV100());
            }
            slider("##Vignette", lens.Vignette, 0, 1);
            bool letterbox = lens.LetterboxAspect > 0;
            if (ImGui::Checkbox("Letterbox", &letterbox)) {
                lens.LetterboxAspect = letterbox ? 2.39f : 0;
                changed = true;
            }
            if (letterbox) { slider("##Letterbox aspect", lens.LetterboxAspect, 1, 4); }
            slider("##Lens flare", lens.LensFlare, 0, 1);
            if (lens.LensFlare > 0) { slider("##Flare threshold", lens.FlareThreshold, 0, 64); }
            ImGui::TreePop();
        }
        if (changed) { Report(Document.SetCamera(camera)); }
        ImGui::BeginDisabled(!Document.Selection());
        if (Button(Icon::Focus,"Frame selection","Frame selection  (F)",Tone::Normal,Sky)) { FrameScene(); }
        ImGui::EndDisabled();
    }
    if (Section(inspectorJump_,"Directional Light")) {
        auto light = Document.GetScene().Sun;
        bool changed = VecInput(Property("##Direction"),light.Direction);
        float color[]{light.Color.X,light.Color.Y,light.Color.Z};
        if (ImGui::ColorEdit3(Property("##Color"),color)) { light.Color = {color[0],color[1],color[2]}; changed = true; }
        changed = ImGui::DragFloat(Property("##Intensity"),&light.Intensity,0.01f,0,10) || changed;
        changed = ImGui::DragFloat(Property("##Ambient"),&light.Ambient,0.01f,0,10) || changed;
        if (changed) { Report(Document.SetLight(light)); }
    }
    if (Section(inspectorJump_,"Ambient Light")) {
        auto light=Document.GetScene().Ambient;
        float color[]{light.Color.X,light.Color.Y,light.Color.Z};
        bool changed=ImGui::ColorEdit3(Property("##Ambient color"),color);
        light.Color={color[0],color[1],color[2]};
        changed=ImGui::DragFloat(Property("##Ambient intensity"),&light.Intensity,.01f,0,10)||changed;
        if (changed) {Report(Document.SetAmbientLight(light));}
    }
    if (Section(inspectorJump_,"Atmosphere Sky")) {
        ImGui::PushID("atmosphere");
        auto sky = Document.GetScene().GetAtmosphereSky();
        bool enabled = sky.has_value();
        if (ImGui::Checkbox("Enable atmosphere", &enabled)) {
            sky = enabled ? std::optional<AtmosphereSky>{AtmosphereSky{}} : std::nullopt;
            Report(Document.SetAtmosphereSky(sky));
        }
        if (ImGui::Button("Day")) { Report(Document.SetAtmospherePreset(AtmospherePreset::Day)); }
        ImGui::SameLine();
        if (ImGui::Button("Golden hour")) { Report(Document.SetAtmospherePreset(AtmospherePreset::GoldenHour)); }
        ImGui::SameLine();
        if (ImGui::Button("Night")) { Report(Document.SetAtmospherePreset(AtmospherePreset::Night)); }
        sky = Document.GetScene().GetAtmosphereSky();
        if (sky) {
            bool changed = false;
            const auto drag = [&](const char* label, float& value, float speed, float low, float high,
                                  const char* format = "%.2f") {
                changed = ImGui::DragFloat(Property(label),&value,speed,low,high,format,ImGuiSliderFlags_AlwaysClamp) || changed;
            };
            ImGui::TextWrapped("Sun position follows Directional Light. Presets also set directional and ambient lighting.");
            changed = ImGui::Checkbox("Sun disc", &sky->SunVisible) || changed;
            drag("##Haze",sky->Haze,.005f,0,1);
            drag("##Sky exposure",sky->Exposure,.01f,.05f,8);
            drag("##Sky reflections",sky->ReflectionIntensity,.01f,0,4);
            drag("##Ground level (m)",sky->GroundLevelMeters,1,-1e6f,1e6f,"%.0f");
            if (ImGui::TreeNode("Moon and stars")) {
                changed = ImGui::Checkbox("Moon disc", &sky->MoonVisible) || changed;
                if (sky->MoonVisible) {
                    changed = VecInput(Property("##Moon direction"), sky->MoonDirection, .01f) || changed;
                    drag("##Diameter (degrees)",sky->MoonAngularDiameterDegrees,.01f,.1f,6);
                    drag("##Illuminated fraction",sky->MoonPhase,.01f,0,1);
                }
                drag("##Stars",sky->StarsIntensity,.01f,0,2);
                ImGui::TreePop();
            }
            if (ImGui::TreeNode("Volumetric clouds")) {
                auto& clouds = sky->Clouds;
                int mode = static_cast<int>(clouds.Mode);
                if (ImGui::Combo(Property("##Render mode"), &mode, "Auto\0Skybox\0Volumetric\0")) {
                    clouds.Mode = static_cast<CloudRenderMode>(mode);
                    changed = true;
                }
                changed = ImGui::Checkbox("Animate wind", &clouds.Animate) || changed;
                drag("##Ground shadow",clouds.ShadowStrength,.01f,0,1);
                drag("##Coverage",clouds.Coverage,.005f,0,1);
                drag("##Density",clouds.Density,.01f,0,3);
                drag("##Base height (m)",clouds.BaseHeightMeters,10,40,15000,"%.0f");
                drag("##Thickness (m)",clouds.ThicknessMeters,10,100,8000,"%.0f");
                drag("##Feature scale (m)",clouds.ScaleMeters,10,50,20000,"%.0f");
                changed = ImGui::DragFloat2(Property("##Wind X/Z (m/s)"),clouds.WindMetersPerSecond.data(),.1f,-60,60,
                    "%.1f",ImGuiSliderFlags_AlwaysClamp) || changed;
                drag("##Cloud time (s)",clouds.TimeSeconds,1,0,86400,"%.0f");
                ImGui::TreePop();
            }
            if (changed) { Report(Document.SetAtmosphereSky(sky)); }
        }
        ImGui::PopID();
    }
    if (Section(inspectorJump_,"Water Surface")) {
        auto water=Document.GetScene().GetWaterSurface();
        bool enabled=water.has_value();
        bool changed=ImGui::Checkbox("Enable water",&enabled);
        if (changed) { water=enabled ? std::optional<WaterSurface>{WaterSurface{}} : std::nullopt; }
        if (water) {
            changed=VecInput(Property("##Water center"),water->Center) || changed;
            const auto drag=[&](const char* label,float& value,float speed,float low,float high) {
                changed=ImGui::DragFloat(Property(label),&value,speed,low,high,"%.2f",ImGuiSliderFlags_AlwaysClamp) || changed;
            };
            drag("##Half width (m)",water->HalfSizeMeters[0],.25f,.1f,10000);
            drag("##Half length (m)",water->HalfSizeMeters[1],.25f,.1f,10000);
            drag("##Clarity (m)",water->ClarityMeters,.03f,.1f,100);
            drag("##Ripple strength",water->RippleStrength,.01f,0,1);
            changed=ImGui::Checkbox("Animate ripples",&water->Animate) || changed;
            const auto color=[&](const char* label,Vec3& value) {
                float rgb[]{value.X,value.Y,value.Z};
                if (ImGui::ColorEdit3(Property(label),rgb)) { value={rgb[0],rgb[1],rgb[2]};changed=true; }
            };
            color("##Shallow color",water->ShallowColor);
            color("##Deep color",water->DeepColor);
        }
        if (changed) { Report(Document.SetWaterSurface(water)); }
    }
    if (Section(inspectorJump_,"Environment Lighting")) {
        auto light = Document.GetScene().GetEnvironmentLighting();
        bool changed = ImGui::Checkbox("Studio", &light.Studio);
        if (changed && light.Studio) { light.Map.reset(); }
        if (light.Studio || light.Map) {
            changed = ImGui::SliderAngle(Property("##Rotation"), &light.RotationRadians, -180, 180) || changed;
            changed = ImGui::DragFloat(Property("##Environment intensity"), &light.Intensity, .02f, 0, 16, "%.2f", ImGuiSliderFlags_AlwaysClamp) || changed;
        }
        if (changed) { Report(Document.SetEnvironmentLighting(std::move(light))); }
    }
    if (Section(inspectorJump_,"Point / Spot / Rect Lights")) {
        auto points=Document.GetScene().PointLights;auto spots=Document.GetScene().SpotLights;auto rects=Document.GetScene().RectLights;bool changed=false;
        if (points.size()+spots.size()+rects.size() < MaxLocalLights) {if (ImGui::Button("+ Point")) {points.push_back({});changed=true;}ImGui::SameLine();if (ImGui::Button("+ Spot")) {spots.push_back({});changed=true;}if(rects.size()<MaxRectLights){ImGui::SameLine();if(ImGui::Button("+ Rect")){rects.push_back({});changed=true;}}}
        int resolution=0;for(int n=Document.GetScene().LocalShadowResolution;n>128;n/=2){++resolution;}if(ImGui::Combo(Property("##Local shadow face size"),&resolution,"128\0" "256\0" "512\0" "1024\0")){Report(Document.SetLocalShadowResolution(128<<resolution));}
        const auto editShadow=[&](LocalShadowSettings& s){bool c=ImGui::Checkbox("Cast shadow",&s.Enabled);if(s.Enabled){int filter=static_cast<int>(s.Filter);if(ImGui::Combo(Property("##Shadow filter"),&filter,"Hard\0PCF\0")){s.Filter=static_cast<LocalShadowFilter>(filter);c=true;}c=ImGui::DragFloat(Property("##Shadow near"),&s.NearPlane,.005f,.001f,100)||c;c=ImGui::DragFloat(Property("##Depth bias (world)"),&s.DepthBias,.001f,0,10)||c;c=ImGui::DragFloat(Property("##Slope bias (world)"),&s.SlopeBias,.001f,0,10)||c;}return c;};
        const auto edit=[&](auto& l) {bool c=VecInput(Property("##Position"),l.Position);float color[]{l.Color.X,l.Color.Y,l.Color.Z};if (ImGui::ColorEdit3(Property("##Color"),color)) {l.Color={color[0],color[1],color[2]};c=true;}c=ImGui::DragFloat(Property("##Intensity"),&l.Intensity,.05f,0,100) || c;c=ImGui::DragFloat(Property("##Range"),&l.Range,.1f,.01f,10000) || c;return c;};
        for (std::size_t i=0;i<points.size();++i) {ImGui::PushID(static_cast<int>(i));if (ImGui::TreeNode("Point","Point %zu",i)) {changed=edit(points[i]) || changed;if (ImGui::Button("Remove")) {points.erase(points.begin()+static_cast<std::ptrdiff_t>(i));changed=true;ImGui::TreePop();ImGui::PopID();break;}ImGui::TreePop();}ImGui::PopID();}
        for (std::size_t i=0;i<spots.size();++i) {ImGui::PushID(static_cast<int>(i)+100);if (ImGui::TreeNode("Spot","Spot %zu",i)) {changed=edit(spots[i]) || changed;changed=VecInput(Property("##Direction"),spots[i].Direction) || changed;changed=ImGui::SliderFloat(Property("##Inner cone"),&spots[i].InnerConeRadians,0,1.55f) || changed;changed=ImGui::SliderFloat(Property("##Outer cone"),&spots[i].OuterConeRadians,.01f,1.56f) || changed;if (ImGui::Button("Remove")) {spots.erase(spots.begin()+static_cast<std::ptrdiff_t>(i));changed=true;ImGui::TreePop();ImGui::PopID();break;}ImGui::TreePop();}ImGui::PopID();}
        for(std::size_t i=0;i<points.size();++i){ImGui::PushID(static_cast<int>(i)+200);if(ImGui::TreeNode("Point shadows","Point %zu shadows",i)){changed=editShadow(points[i].Shadow)||changed;ImGui::TreePop();}ImGui::PopID();}
        for(std::size_t i=0;i<spots.size();++i){ImGui::PushID(static_cast<int>(i)+300);if(ImGui::TreeNode("Spot shadows","Spot %zu shadows",i)){changed=editShadow(spots[i].Shadow)||changed;ImGui::TreePop();}ImGui::PopID();}
        for(std::size_t i=0;i<rects.size();++i){ImGui::PushID(static_cast<int>(i)+400);if(ImGui::TreeNode("Rect","Rect %zu",i)){auto& l=rects[i];changed=edit(l)||changed;changed=VecInput(Property("##Emission direction"),l.Direction)||changed;changed=VecInput(Property("##Up"),l.Up)||changed;changed=ImGui::DragFloat(Property("##Width"),&l.Width,.05f,.001f,10000)||changed;changed=ImGui::DragFloat(Property("##Height"),&l.Height,.05f,.001f,10000)||changed;changed=ImGui::Checkbox("Two sided",&l.TwoSided)||changed;if(ImGui::Button("Remove")){rects.erase(rects.begin()+static_cast<std::ptrdiff_t>(i));changed=true;ImGui::TreePop();ImGui::PopID();break;}ImGui::TreePop();}ImGui::PopID();}
        if (changed) {Report(Document.SetLocalLights(std::move(points),std::move(spots),std::move(rects)));}
    }
}
void EditorUI::BoneInspector() {
    if (!bones_) { return; }
    if (ImGui::Begin("Bone Inspector",&bones_)) {
        const auto object = Document.Selection();
        if (!object || !Document.GetScene().GetObject(object).Model) { ImGui::TextUnformatted("Select a model instance in Hierarchy."); }
        else {
            const auto& instance = Document.GetScene().GetObject(object); const auto& skeleton = instance.Model->Skeleton;
            if (boneObject_ != object) { boneObject_ = object; bone_ = NoJoint; }
            if (bone_ >= skeleton.Joints.size()) {
                for (std::size_t i=0;i<skeleton.Joints.size();++i) { if (skeleton.Joints[i].IsJoint) { bone_ = static_cast<JointId>(i); break; } }
                if (bone_ == NoJoint && !skeleton.Joints.empty()) { bone_ = 0; }
            }
            ImGui::Text("%zu skins | %zu transform nodes",instance.Model->Skins.size(),skeleton.Joints.size());
            if (instance.LeaderPose) { ImGui::TextWrapped("Following Leader Pose. Bone edits affect the dormant independent player; edit the leader for the displayed pose."); }
            if (bone_ != NoJoint && ImGui::BeginCombo("Joint / Node",skeleton.Joints[bone_].Name.c_str())) {
                for (std::size_t i=0;i<skeleton.Joints.size();++i) { ImGui::PushID(static_cast<int>(i));
                    const auto& joint = skeleton.Joints[i]; const auto label = (joint.IsJoint ? "[bone] " : "[node] ") + (joint.Name.empty() ? std::to_string(i) : joint.Name);
                    if (ImGui::Selectable(label.c_str(),bone_ == i)) { bone_ = static_cast<JointId>(i); } ImGui::PopID(); }
                ImGui::EndCombo();
            }
            if (bone_ != NoJoint) {
                const auto& joint = skeleton.Joints[bone_];
                ImGui::Text("Joint ID: %u",bone_);
                ImGui::TextWrapped("Parent: %s",joint.Parent == NoJoint ? "<root>" : skeleton.Joints[joint.Parent].Name.c_str());
                if (!joint.Editable) { ImGui::TextWrapped("Matrix contains shear; TRS editing is unavailable."); }
                else {
                    const auto pose = instance.Animation.CapturePose();
                    auto local = std::find_if(pose.Joints.begin(),pose.Joints.end(),[&](const auto& p) { return p.Joint == bone_; })->Local;
                    ImGui::TextWrapped("Local TRS overrides replace animation on this node.");
                    if (TransformFields(local)) { Report(Document.SetJointPose(object,bone_,local)); }
                    const auto& overrides = instance.Animation.Overrides().Joints;
                    ImGui::Text("Override: %s",std::any_of(overrides.begin(),overrides.end(),[&](const auto& p) { return p.Joint == bone_; }) ? "enabled" : "none");
                    if (ImGui::Button("Clear joint override")) { Report(Document.ClearJointPose(object,bone_)); }
                }
            }
            if (ImGui::Button("Clear all overrides")) { Report(Document.ClearPoseOverrides(object)); }
            if (ImGui::Button("Reference Pose")) { Report(Document.ResetPose(object)); }
            ImGui::Separator();
            if (ImGui::Button("Save full Pose...")) { FileDialog(Dialog::PoseFull); }
            if (ImGui::Button("Save overrides...")) { FileDialog(Dialog::PosePartial); }
            if (ImGui::Button("Load Pose...")) { FileDialog(Dialog::PoseLoad); }
        }
    } ImGui::End();
}
void EditorUI::AnimationControls() {
    if (!animation_) { return; }
    if (ImGui::Begin("Animation Controls",&animation_)) {
        const auto object = Document.Selection();
        if (!object || !Document.GetScene().GetObject(object).Model) { ImGui::TextUnformatted("Select a model instance in Hierarchy."); }
        else {
            // Failed Document edits restore snapshots, invalidating Scene references.
            const auto model=Document.GetScene().GetObject(object).Model;const auto& clips=model->Animations;
            const auto& player=Document.GetScene().GetObject(object).Animation;
            const auto clip=player.Clip();const auto layer=player.Additive();const auto playback=layer && layer->State==PlaybackState::Playing ? PlaybackState::Playing:player.State()==PlaybackState::Stopped && layer ? layer->State:player.State();const auto overrides=player.Overrides().Joints.size();
            const auto tree=player.Tree();
            double time=player.Time();float speed=static_cast<float>(player.Speed());bool loop=player.Loop();
            const auto blending=player.Blend().has_value();const auto weight=player.BlendWeight();const auto elapsed=blending ? player.Blend()->Elapsed:0,durationBlend=blending ? player.Blend()->Duration:0;
            if (clips.empty()) { ImGui::TextUnformatted("This model has no animation clips. Pose editing remains available."); }
            else {
                ImGui::SliderFloat("Cross-fade (s)",&crossFadeSeconds_,0,2,"%.2f");
                if (ImGui::BeginCombo("Clip",clip ? clips[*clip].Name.c_str() : tree ? "<Blend Tree>":"<none>")) {
                    for (std::size_t i=0;i<clips.size();++i) { ImGui::PushID(static_cast<int>(i));
                        if (ImGui::Selectable(clips[i].Name.c_str(),clip == i)) { Report(Document.CrossFadeAnimation(object,i,crossFadeSeconds_)); } ImGui::PopID(); }
                    ImGui::EndCombo();
                }
                if (ImGui::Button("Play / Restart")) {if (tree) {Report(Document.PlayBlendTree(object,tree->Tree));}else { Report(Document.PlayAnimation(object,clip.value_or(0))); }}
                ImGui::SameLine(); if (ImGui::Button(playback == PlaybackState::Playing ? "Pause" : "Resume")) {
                    if (playback == PlaybackState::Playing) { Report(Document.PauseAnimation(object)); }
                    else if (clip || tree || layer) { Report(Document.ResumeAnimation(object)); } else { Report(Document.PlayAnimation(object,0)); }
                }
                ImGui::SameLine(); if (ImGui::Button("Stop")) { Report(Document.StopAnimation(object)); }
                if (clip) {
                    double zero = 0, duration = clips[*clip].Duration;
                    if (ImGui::SliderScalar("Time",ImGuiDataType_Double,&time,&zero,&duration,"%.3f s")) { Report(Document.SeekAnimation(object,time)); }
                }
                if (tree) {double phase=tree->Phase,zero=0,one=1;if (ImGui::SliderScalar("Tree phase",ImGuiDataType_Double,&phase,&zero,&one,"%.3f")) {Report(Document.SeekBlendTree(object,phase));}}
                if (ImGui::DragFloat("Speed",&speed,0.05f,-100,100)) { Report(Document.SetAnimationSpeed(object,speed)); }
                if (ImGui::Checkbox("Loop",&loop)) { Report(Document.SetAnimationLoop(object,loop)); }
                ImGui::Text("%s | %zu joint overrides",playback == PlaybackState::Playing ? "Playing" : playback == PlaybackState::Paused ? "Paused" : "Stopped",overrides);
                if (blending) {ImGui::ProgressBar(weight);ImGui::Text("Cross-fade: %.2f / %.2f s",elapsed,durationBlend);}
                BlendTreeControls(object,model);
                AdditiveControls(object,model);
                EventControls(object,model);
            }
        }
    } ImGui::End();
}
void EditorUI::BlendTreeControls(ObjectId object,ModelHandle model) {
    if (!ImGui::CollapsingHeader("Blend Tree")) {return;}const auto active=Document.GetScene().GetObject(object).Animation.Tree();const auto source=active ? active->Tree:BlendTreeHandle{};
    if (treeObject_!=object || treeModel_!=model || treeDraftSource_!=source) {treeObject_=object;treeModel_=model;treeDraftSource_=source;treeDraft_=source ? source->Description():BlendTreeDesc{};if (!source) {for (std::size_t i=0;i<std::min<std::size_t>(model->Animations.size(),2);++i) {treeDraft_.Samples.push_back({i,static_cast<float>(i),0});}}}
    const auto text=[](const char* label,std::string& value) {char buffer[257]{};std::copy_n(value.c_str(),std::min<std::size_t>(value.size(),256),buffer);if (ImGui::InputText(label,buffer,sizeof(buffer))) {value=buffer;}};
    text("Tree name",treeDraft_.Name);int kind=treeDraft_.Kind==BlendTreeKind::Blend1D ? 0:1;
    if (ImGui::Combo("Tree type",&kind,"Blend1D\0Blend2D\0")) {treeDraft_.Kind=kind==0 ? BlendTreeKind::Blend1D:BlendTreeKind::Blend2D;treeDraft_.Samples.clear();for (std::size_t i=0;i<(kind==0 ? 2u:3u);++i) {treeDraft_.Samples.push_back({std::min(i,model->Animations.size()-1),i==1 ? 1.0f:0.0f,i==2 ? 1.0f:0.0f});}}
    text("Parameter X",treeDraft_.ParameterX);const bool two=treeDraft_.Kind==BlendTreeKind::Blend2D;if (two) {text("Parameter Y",treeDraft_.ParameterY);}
    std::optional<std::size_t> remove;
    for (std::size_t i=0;i<treeDraft_.Samples.size();++i) {auto& sample=treeDraft_.Samples[i];ImGui::PushID(static_cast<int>(i));ImGui::Text("Sample %zu",i);
        if (ImGui::BeginCombo("Animation",model->Animations.at(sample.Clip).Name.c_str())) {for (std::size_t clip=0;clip<model->Animations.size();++clip) {ImGui::PushID(static_cast<int>(clip));if (ImGui::Selectable(model->Animations[clip].Name.c_str(),sample.Clip==clip)) {sample.Clip=clip;}ImGui::PopID();}ImGui::EndCombo();}
        ImGui::DragFloat(two ? "X":"Threshold",&sample.X,.02f);if (two) {ImGui::DragFloat("Y",&sample.Y,.02f);}if (treeDraft_.Samples.size()>(two ? 3u:1u) && ImGui::Button("Remove sample")) {remove=i;}ImGui::PopID();
    }
    if (remove) {treeDraft_.Samples.erase(treeDraft_.Samples.begin()+static_cast<std::ptrdiff_t>(*remove));}
    if (treeDraft_.Samples.size()<MaxBlendSamples && ImGui::Button("Add sample")) {const auto x=treeDraft_.Samples.back().X+1;treeDraft_.Samples.push_back({0,x,two ? .5f:0.0f});}
    if (ImGui::Button("Apply / Play tree")) {try {auto tree=CreateBlendTree(*model,treeDraft_);Report(Document.PlayBlendTree(object,std::move(tree)));}catch (const std::exception& e) {Record(ConsoleLevel::Error,e.what());}}
    if (!active) {return;}const auto& desc=active->Tree->Description();float x=active->X,y=active->Y;
    ImGui::PushID("Tree parameters");if (ImGui::DragFloat(desc.ParameterX.c_str(),&x,.02f)) {Report(Document.SetBlendParameter(object,desc.ParameterX,x));}if (desc.Kind==BlendTreeKind::Blend2D && ImGui::DragFloat(desc.ParameterY.c_str(),&y,.02f)) {Report(Document.SetBlendParameter(object,desc.ParameterY,y));}ImGui::PopID();
    const auto weights=EvaluateBlendWeights(*active->Tree,active->X,active->Y);ImGui::TextUnformatted("Active sample weights");
    for (std::size_t i=0;i<weights.size();++i) {ImGui::Text("%zu: %s  %.3f",i,model->Animations[desc.Samples[i].Clip].Name.c_str(),weights[i]);}
    if (desc.Kind!=BlendTreeKind::Blend2D) {return;}
    const auto origin=ImGui::GetCursorScreenPos();const ImVec2 size{std::max(120.0f,ImGui::GetContentRegionAvail().x),170};ImGui::InvisibleButton("Triangulation",size);auto* draw=ImGui::GetWindowDrawList();draw->AddRectFilled(origin,{origin.x+size.x,origin.y+size.y},IM_COL32(25,29,35,255));
    double minX=desc.Samples[0].X,maxX=minX,minY=desc.Samples[0].Y,maxY=minY;for (const auto& s:desc.Samples) {minX=std::min(minX,double(s.X));maxX=std::max(maxX,double(s.X));minY=std::min(minY,double(s.Y));maxY=std::max(maxY,double(s.Y));}
    const auto point=[&](float px,float py){return ImVec2{origin.x+10+static_cast<float>(std::clamp((double(px)-minX)/(maxX-minX),0.0,1.0))*(size.x-20),origin.y+size.y-10-static_cast<float>(std::clamp((double(py)-minY)/(maxY-minY),0.0,1.0))*(size.y-20)};};
    for (const auto& t:active->Tree->Triangles()) {for (int k=0;k<3;++k) {const auto& a=desc.Samples[t[k]];const auto& b=desc.Samples[t[(k+1)%3]];draw->AddLine(point(a.X,a.Y),point(b.X,b.Y),IM_COL32(130,145,160,255));}}
    for (std::size_t i=0;i<desc.Samples.size();++i) {const auto p=point(desc.Samples[i].X,desc.Samples[i].Y);draw->AddCircleFilled(p,3+weights[i]*4,IM_COL32(90,180,240,255));draw->AddText(p,IM_COL32_WHITE,std::to_string(i).c_str());}draw->AddCircleFilled(point(active->X,active->Y),4,IM_COL32(255,135,90,255));
}
void EditorUI::QualitySettings() {
    if (!quality_) {return;}
    if (ImGui::Begin("Quality Settings",&quality_)) {
        ImGui::InputText("Profile name",&qualityDraft_.Name);
        int mode=qualityDraft_.IsCustom() ? 3:static_cast<int>(qualityDraft_.Base);
        if (ImGui::Combo("Profile",&mode,"Low\0Medium\0High\0Custom\0")) {
            if (mode < 3) {qualityDraft_=MakeQualityProfile(static_cast<QualityPreset>(mode));}
            else {const auto s=ExpandQuality(qualityDraft_);if (s) {qualityDraft_.Name="Custom";qualityDraft_.Overrides.TargetFps=s.Value().TargetFps;}}
        }
        if (ImGui::Button("Use default profile")) {qualityDraft_=MakeDefaultQualityProfile();}
        if (qualityDraft_.IsCustom()) {int base=static_cast<int>(qualityDraft_.Base);if (ImGui::Combo("Inherit preset",&base,"Low\0Medium\0High\0")) {qualityDraft_.Base=static_cast<QualityPreset>(base);}}
        const auto expanded=ExpandQuality(qualityDraft_);
        if (expanded) {
            auto s=expanded.Value();auto& o=qualityDraft_.Overrides;
            int resolution=static_cast<int>(s.Resolution);if (ImGui::Combo("Resolution",&resolution,"Relative\0Fixed\0")) {o.Resolution=static_cast<ResolutionMode>(resolution);}
            if (s.Resolution == ResolutionMode::Fixed) {
                if (ImGui::DragInt("Width",&s.FixedWidth,8,1,16384)) {o.FixedWidth=s.FixedWidth;}
                if (ImGui::DragInt("Height",&s.FixedHeight,8,1,16384)) {o.FixedHeight=s.FixedHeight;}
            } else {
                if (ImGui::SliderFloat("Render scale",&s.ResolutionScale,.5f,2,"%.2fx")) {o.ResolutionScale=s.ResolutionScale;}
                if (ImGui::IsItemHovered()) {ImGui::SetTooltip("Above 1x, render extra samples and downsample to the viewport. The height cap still applies.");}
                if (ImGui::DragInt("Height cap",&s.MaxRenderHeight,8,1,16384)) {o.MaxRenderHeight=s.MaxRenderHeight;}
            }
            if (ImGui::DragInt("Target FPS (0 = unlimited)",&s.TargetFps,1,0,240)) {o.TargetFps=s.TargetFps;}
            int samples=s.MsaaSamples == 1 ? 0:s.MsaaSamples == 2 ? 1:s.MsaaSamples == 4 ? 2:3;
            if (ImGui::Combo("MSAA",&samples,"Off\0x2\0x4\0x8\0")) {o.MsaaSamples=1<<samples;}
            int texture=static_cast<int>(s.Textures);if (ImGui::Combo("Textures",&texture,"Low (512)\0Medium (2048)\0High (8192)\0")) {o.Textures=static_cast<TextureQuality>(texture);}
            if (ImGui::SliderInt("Anisotropy",&s.Anisotropy,1,16)) {o.Anisotropy=s.Anisotropy;}
            int lighting=static_cast<int>(s.Lighting);
            if (ImGui::Combo("Lighting",&lighting,"Unlit\0Basic\0Advanced (normal maps + local lights)\0")) {
                s.Lighting=static_cast<LightingMode>(lighting);
                o.Lighting=s.Lighting;
                if (s.Pbr && s.Lighting != LightingMode::Advanced) { s.Pbr=false;o.Pbr=false; }
            }
            if (ImGui::Checkbox("Frustum culling",&s.FrustumCulling)) {o.FrustumCulling=s.FrustumCulling;}
            int demand=static_cast<int>(s.OnDemand);if (ImGui::Combo("On demand",&demand,"Off\0On\0Auto\0")) {o.OnDemand=static_cast<OnDemandMode>(demand);}
            int shadow=static_cast<int>(s.Shadow);if (ImGui::Combo("Sun shadow",&shadow,"Off\0Basic\0PCF (3x3)\0PCSS (contact softening)\0")) {o.Shadow=static_cast<ShadowMode>(shadow);}
            int shadowSize=s.ShadowResolution == 512 ? 0:s.ShadowResolution == 1024 ? 1:s.ShadowResolution == 2048 ? 2:3;if (ImGui::Combo("Shadow size",&shadowSize,"512\0 1024\0 2048\0 4096\0")) {o.ShadowResolution=512<<shadowSize;}
            if (s.Shadow != ShadowMode::Off) {
                if (ImGui::SliderFloat("Shadow depth bias",&s.ShadowDepthBias,0,.1f,"%.5f")) {o.ShadowDepthBias=s.ShadowDepthBias;}
                if (ImGui::SliderFloat("Shadow slope bias",&s.ShadowSlopeBias,0,.1f,"%.5f")) {o.ShadowSlopeBias=s.ShadowSlopeBias;}
            }
            if (s.Shadow == ShadowMode::Pcss) {
                if (ImGui::SliderFloat("Sun source angle (degrees)",&s.ShadowSourceAngle,0,20,"%.3f")) {o.ShadowSourceAngle=s.ShadowSourceAngle;}
                if (ImGui::SliderInt("Blocker samples",&s.ShadowBlockerSamples,1,64)) {o.ShadowBlockerSamples=s.ShadowBlockerSamples;}
                if (ImGui::SliderInt("Filter samples",&s.ShadowFilterSamples,1,64)) {o.ShadowFilterSamples=s.ShadowFilterSamples;}
                if (ImGui::SliderFloat("Max shadow radius (texels)",&s.ShadowMaxFilterRadius,1,64,"%.1f")) {o.ShadowMaxFilterRadius=s.ShadowMaxFilterRadius;}
            }
            if (ImGui::Checkbox("HDR tone mapping",&s.PostProcessing)) {o.PostProcessing=s.PostProcessing;o.Fxaa=s.Fxaa;}
            if (ImGui::Checkbox("FXAA",&s.Fxaa)) {o.Fxaa=s.Fxaa;}
            if (ImGui::Checkbox("Contact shading (SSAO)",&s.Ssao)) {o.Ssao=s.Ssao;}
            if (ImGui::Checkbox("Automatic rigid LOD",&s.Lod)) {o.Lod=s.Lod;}
            if (ImGui::SliderFloat("LOD bias",&s.LodBias,-4,4,"%.2f")) {o.LodBias=s.LodBias;}
            if (ImGui::Checkbox("Static GPU instancing",&s.Instancing)) {o.Instancing=s.Instancing;}
            if (ImGui::Checkbox("PBR materials",&s.Pbr)) {
                o.Pbr=s.Pbr;
                if (s.Pbr && s.Lighting != LightingMode::Advanced) { o.Lighting=LightingMode::Advanced; }
            }
            int compression=static_cast<int>(s.Compression);if (ImGui::Combo("Texture compression",&compression,"None\0Auto\0BC3\0")) {o.Compression=static_cast<TextureCompression>(compression);}
            ImGui::TextWrapped("PCSS softens the directional Sun shadow with receiver distance. Low disables shadows by default.");
        } else {ImGui::TextWrapped("%s",expanded.Error().Message.c_str());}
        ImGui::Checkbox("Allow supported fallback",&qualityDraft_.AllowFallback);
        ImGui::TextUnformatted(qualityDraft_.IsCustom() ? "Custom overrides":"Preset defaults");
        if (ImGui::Button("Clear overrides")) {qualityDraft_.Overrides={};}
        ImGui::SameLine();if (ImGui::Button("Apply")) {if (Report(Viewport.SetQuality(qualityDraft_,Document.GetScene()))) {status_="Quality applied";}}
        ImGui::SameLine();if (ImGui::Button("Reset to applied")) {ResetQualityDraft();}
        if (ImGui::Button("Save profile...")) {FileDialog(Dialog::QualitySave);}ImGui::SameLine();if (ImGui::Button("Load profile...")) {FileDialog(Dialog::QualityLoad);}
        const auto& q=Viewport.Quality();ImGui::Separator();
        ImGui::Text("Applied: %s",q.Applied ? "yes":"pending visible viewport");
        if (q.Effective) {
            const auto& effective=*q.Effective;
            ImGui::Text("Render: %d x %d",q.RenderWidth,q.RenderHeight);
            ImGui::Text("MSAA requested / effective: %d / %d",q.RequestedSettings.MsaaSamples,effective.MsaaSamples);
            ImGui::Text("Texture limit: %d / %d",q.RequestedSettings.MaxTextureSize,effective.MaxTextureSize);
            ImGui::Text("Anisotropy: %d / %d",q.RequestedSettings.Anisotropy,effective.Anisotropy);
            ImGui::Text("Shadow mode / size requested: %d / %d | effective: %d / %d",static_cast<int>(q.RequestedSettings.Shadow),q.RequestedSettings.ShadowResolution,static_cast<int>(effective.Shadow),effective.ShadowResolution);
            ImGui::Text("HDR / FXAA / SSAO applied: %s / %s / %s",effective.PostProcessing ? "on":"off",
                        effective.Fxaa ? "on":"off",effective.Ssao ? "on":"off");
            ImGui::Text("LOD bias requested / effective: %.2f / %.2f",q.RequestedSettings.LodBias,effective.LodBias);
            ImGui::Text("FPS target: %d | culling: %s",effective.TargetFps,effective.FrustumCulling ? "on":"off");
            const auto mask=effective.PostProcessing ? q.Capabilities.HdrSampleCounts:q.Capabilities.SampleCounts;
            ImGui::Text("Supported %s MSAA: 1%s%s%s",effective.PostProcessing ? "HDR":"LDR",mask&(1u<<2)?", 2":"",mask&(1u<<4)?", 4":"",mask&(1u<<8)?", 8":"");
            ImGui::Text("Shadow format: %s | HDR: %s",q.Capabilities.ShadowMapping ? "supported":"unavailable",q.Capabilities.HdrPostProcessing ? "supported":"unavailable");
            for (const auto& a:q.Adjustments) {ImGui::TextWrapped("%s: %s",a.Field.c_str(),a.Reason.c_str());}
        }
        if (q.LastError) {ImGui::TextWrapped("Previous quality retained: %s",q.LastError->Message.c_str());}
        QualityOverview();
    }ImGui::End();
}
bool EditorUI::BrowserDrop(bool acceptFiles) {
    if (!pressedAsset_ && (!acceptFiles || pressedFile_.empty())) {return false;}
    if (Document.IsEditing() || InputBlocked()) {return false;}
    // Preserve ImGui's hover preview. A single move + release between frames
    // never starts a payload, so also hit-test the actual release in that case.
    bool target=false;
    if (ImGui::BeginDragDropTarget()) {
        target=ImGui::AcceptDragDropPayload(pressedAsset_?"MVX_ASSET":"MVX_FILE",
                                           ImGuiDragDropFlags_AcceptBeforeDelivery)!=nullptr;
        ImGui::EndDragDropTarget();
    } else if (!ImGui::GetDragDropPayload()) {
        target=ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    }
    return target && ImGui::IsMouseReleased(0);
}
void EditorUI::AssetBrowser() {
    std::fill(std::begin(assetRect_),std::end(assetRect_),0.0f);
    if (!assets_) {return;}
    if (!ImGui::Begin("Asset Browser",&assets_)) {ImGui::End();return;}
    const auto pos=ImGui::GetWindowPos(),size=ImGui::GetWindowSize();
    assetRect_[0]=pos.x;assetRect_[1]=pos.y;assetRect_[2]=pos.x+size.x;assetRect_[3]=pos.y+size.y;
    const float width=ImGui::GetContentRegionAvail().x;
    const bool compact=width<620;
    std::filesystem::path target;
    if (Button(Icon::Import,compact ? nullptr:"Import","Import assets",Tone::Primary)) {FileDialog(Dialog::Import);}
    Divider();
    if (Button(Icon::Layers,width<310 ? nullptr:"Imported","Models in this scene",browsingFiles_ ? Tone::Quiet:Tone::Selected,Sky)) {browsingFiles_=false;}
    ImGui::SameLine();
    if (Button(Icon::Folder,width<310 ? nullptr:"Files","Browse local models",browsingFiles_ ? Tone::Selected:Tone::Quiet,Amber)) {browsingFiles_=true;}
    ImGui::SameLine();
    if (browsingFiles_) {
        if (Button(Icon::Folder,compact ? nullptr:"Browse...","Choose a folder to browse",Tone::Normal,Amber)) {
            const FilePickerRequest request{FilePickerMode::Folder,FilePickerFilter::Model,directory_,{},"Browse model files"};
            const auto selected=picker_ ? picker_(request):nativeFiles_.Choose(request);
            if (Report(selected) && selected.Value() && !selected.Value()->empty()) {
                target=selected.Value()->front();
            }
        }
    } else {
        constexpr const char* names[]{"All models","Animated","Static","Warnings"};
        const bool filtered=assetFilter_!=AssetFilter::All;
        if (Button(Icon::Tune,compact ? nullptr:names[static_cast<int>(assetFilter_)],"Filter models and change view",
                   filtered ? Tone::Selected:Tone::Normal,filtered ? Sky:Muted,0,true)) {ImGui::OpenPopup("asset-options");}
        if (BeginButtonPopup("asset-options")) {
            ImGui::SeparatorText("Show");
            for (const auto kind:{AssetFilter::All,AssetFilter::Animated,AssetFilter::Static,AssetFilter::Warnings}) {
                if (ImGui::MenuItem(names[static_cast<int>(kind)],nullptr,kind==assetFilter_)) {assetFilter_=kind;}
            }
            ImGui::SeparatorText("View");
            if (MenuItem(Icon::Grid,"Cards",nullptr,!assetList_)) {assetList_=false;}
            if (MenuItem(Icon::Layers,"Compact rows",nullptr,assetList_)) {assetList_=true;}
            ImGui::EndPopup();
        }
    }
    if (width>=440) {
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetCursorPosX()+std::max(0.f,ImGui::GetContentRegionAvail().x-320));
    }
    if (browsingFiles_) {Search("files","Search this folder",fileFilter_);}
    else {Search("assets","Search imported models",filter_);}
    ImGui::Separator();
    if (browsingFiles_) {
        // Keep the current folder visible even when the path is much wider than the panel.
        auto current=directory_;
        if (current.filename().empty()) {current=current.parent_path();}
        std::vector<std::filesystem::path> parents;
        for (auto p=current;p.has_parent_path() && p!=p.parent_path();) {
            p=p.parent_path();
            parents.push_back(p);
        }
        ImGui::BeginDisabled(parents.empty());
        if (Button(Icon::Up,nullptr,"Parent folder",Tone::Quiet)) {target=parents.front();}
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (Button(Icon::Folder,nullptr,"Show folder in file manager",Tone::Quiet,Amber)) {Report(NativeFiles::OpenPath(directory_));}
        ImGui::SameLine();
        const auto leaf=[](const std::filesystem::path& path) {return Text(path.has_filename() ? path.filename():path);};
        const auto name=leaf(current);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{3,5});
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{5,ImGui::GetStyle().FramePadding.y});
        ImGui::PushStyleColor(ImGuiCol_Button,IM_COL32(0,0,0,0));
        const float divider=ImGui::CalcTextSize(">").x+6;
        float room=ImGui::GetContentRegionAvail().x-ImGui::CalcTextSize(name.c_str()).x-4;
        std::size_t shown=0;
        for (;shown<parents.size();++shown) {
            const float segment=ImGui::CalcTextSize(leaf(parents[shown]).c_str()).x+10+divider;
            const float overflow=shown+1<parents.size() ? ImGui::GetFrameHeight()+2+divider : 0;
            if (room<segment+overflow) {break;}
            room-=segment;
        }
        auto separator=[]() {
            ImGui::SameLine(); ImGui::AlignTextToFramePadding(); ImGui::TextDisabled(">"); ImGui::SameLine();
        };
        if (shown<parents.size()) {
            if (Button(Icon::More,nullptr,"Parent folders",Tone::Quiet,Muted)) {ImGui::OpenPopup("parents");}
            if (ImGui::BeginPopup("parents")) {
                for (auto i=shown;i<parents.size();++i) {
                    ImGui::PushID(static_cast<int>(i));
                    if (MenuItem(Icon::Folder,Text(parents[i]).c_str(),nullptr,false,true,Amber)) {target=parents[i];}
                    ImGui::PopID();
                }
                ImGui::EndPopup();
            }
            separator();
        }
        for (auto i=shown;i>0;--i) {
            const auto& path=parents[i-1];
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::Button(leaf(path).c_str())) {target=path;}
            ImGui::SetItemTooltip("%s",Text(path).c_str());
            ImGui::PopID();
            separator();
        }
        ClippedText(name.c_str(),ImGui::GetContentRegionAvail().x,Amber);
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
        if (!target.empty()) {
            directory_=target;
            fileFilter_.clear();
            ImGui::SetNextWindowScroll({0,0});
        }
    }
    ImGui::BeginChild(browsingFiles_ ? "##files":"##library",{0,0},ImGuiChildFlags_None,ImGuiWindowFlags_NoBackground);
    if (!browsingFiles_) {
        AssetId place=0,reimport=0;
        const auto& models=Document.Assets();
        const float available=ImGui::GetContentRegionAvail().x;
        const float gap=ImGui::GetStyle().ItemSpacing.x;
        const bool rows=assetList_ || available<300;
        const int columns=rows ? 1:std::max(1,static_cast<int>((available+gap)/(300+gap)));
        const float tileWidth=std::floor((available+gap)/columns)-gap;
        const float tileHeight=rows ? ImGui::GetFrameHeight()+6:64;
        const bool actions=tileWidth>=245;
        const float actionWidth=ButtonWidth();
        const float hitWidth=std::max(1.f,tileWidth-(actions ? 3*actionWidth+8 : actionWidth+4));
        int count=0;
        for (const auto& model:models) {
            const bool animated=!model->Animations.empty();
            if ((assetFilter_==AssetFilter::Animated && !animated) || (assetFilter_==AssetFilter::Static && animated) ||
                (assetFilter_==AssetFilter::Warnings && model->Warnings.empty())) {continue;}
            const auto name=model->SourcePath.empty() ? "Model "+std::to_string(model->Id):Text(model->SourcePath.filename());
            if (!ContainsText(name,filter_)) {continue;}
            if (count++ % columns) {ImGui::SameLine();}
            Id(model->Id);
            const bool selected=selectedAsset_==model->Id;
            const auto accent=!model->Warnings.empty() ? Amber : animated ? Iris:Sky;
            const auto a=ImGui::GetCursorScreenPos();
            const ImVec2 b{a.x+tileWidth,a.y+tileHeight};
            auto* d=ImGui::GetWindowDrawList();
            d->AddRectFilled(a,b,selected ? IM_COL32(36,70,107,255) : IM_COL32(43,53,66,255),5);
            if (selected) {d->AddRect(a,b,accent,5);}
            ImGui::BeginGroup();
            if (ImGui::InvisibleButton("asset",{hitWidth,tileHeight},ImGuiButtonFlags_EnableNav)) {
                selectedAsset_=model->Id;
                if (pressedAsset_==model->Id && ImGui::GetIO().MouseClickedLastCount[0]==2 && !Document.IsEditing()) {place=model->Id;}
            }
            if (ImGui::IsItemClicked() && !Document.IsEditing()) {pressedAsset_=model->Id;}
            if (ImGui::IsItemHovered()) {
                d->AddRectFilled(a,b,IM_COL32(99,177,250,30),5);
            }
            if (ImGui::IsItemVisible()) {
                const float center=a.y+tileHeight*.5f;
                const auto icon=animated ? Icon::Animation:Icon::Cube;
                const float end=a.x+hitWidth-1;
                if (rows) {
                    DrawIcon(icon,{a.x+16,center},accent,18);
                    if (hitWidth>35) {
                        ImGui::RenderTextEllipsis(d,{a.x+32,center-ImGui::GetFontSize()*.5f},{end,b.y},end,name.c_str(),nullptr,nullptr);
                    }
                } else {
                    d->AddRectFilled({a.x+7,a.y+7},{a.x+45,b.y-7},IM_COL32(20,30,43,255),4);
                    DrawIcon(icon,{a.x+26,center},accent,26);
                    ImGui::RenderTextEllipsis(d,{a.x+53,a.y+11},{end,a.y+30},end,name.c_str(),nullptr,nullptr);
                    const auto subtitle=animated ? std::to_string(model->Animations.size())+(model->Animations.size()==1 ? " clip":" clips") :
                        std::to_string(model->Meshes.size())+(model->Meshes.size()==1 ? " mesh":" meshes");
                    d->PushClipRect({a.x+53,a.y},{end,b.y},true);
                    d->AddText({a.x+53,a.y+35},Muted,(subtitle+"  /  "+std::to_string(model->Materials.size())+
                                (model->Materials.size()==1 ? " material":" materials")).c_str());
                    d->PopClipRect();
                }
            }
            if (ImGui::BeginDragDropSource()) {
                ImGui::SetDragDropPayload("MVX_ASSET",&model->Id,sizeof(AssetId));
                ImGui::TextUnformatted(name.c_str()); ImGui::EndDragDropSource();
            }
            if (ImGui::BeginItemTooltip()) {
                ImGui::TextUnformatted(Text(model->SourcePath).c_str());
                ImGui::TextDisabled("Double-click to place or drag to the viewport or hierarchy.\nRight-click for more actions.");
                for (const auto& warning:model->Warnings) {ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(Amber),"%s",warning.c_str());}
                ImGui::EndTooltip();
            }
            ImGui::OpenPopupOnItemClick("actions");
            ImGui::SameLine(0,4);
            const float actionY=ImGui::GetCursorPosY()+(tileHeight-ImGui::GetFrameHeight())*.5f;
            if (actions) {
                ImGui::SetCursorPosY(actionY);
                ImGui::BeginDisabled(Document.IsEditing());
                if (Button(Icon::Plus,nullptr,"Place instance",Tone::Quiet,Aqua)) {place=selectedAsset_=model->Id;}
                ImGui::EndDisabled();
                ImGui::SameLine(0,2);
                ImGui::SetCursorPosY(actionY);
                if (Button(Icon::Tune,nullptr,"Inspect asset",Tone::Quiet,Sky)) {selectedAsset_=model->Id;ShowPanel(Panel::AssetInspector);}
                ImGui::SameLine(0,2);
            }
            ImGui::SetCursorPosY(actionY);
            if (Button(Icon::More,nullptr,"Asset actions",Tone::Quiet,Muted)) {ImGui::OpenPopup("actions");}
            if (ImGui::BeginPopup("actions")) {
                selectedAsset_=model->Id;
                if (MenuItem(Icon::Plus,"Place instance",nullptr,false,!Document.IsEditing())) {place=model->Id;}
                if (MenuItem(Icon::Tune,"Inspect asset")) {ShowPanel(Panel::AssetInspector);}
                if (!model->SourcePath.empty()) {
                    ImGui::Separator();
                    if (MenuItem(Icon::Reload,"Reimport source",nullptr,false,!Document.IsEditing())) {reimport=model->Id;}
                    if (MenuItem(Icon::Folder,"Show in Files",nullptr,false,model->SourcePath.has_parent_path(),Amber)) {
                        directory_=model->SourcePath.parent_path();
                        fileFilter_=name;
                        browsingFiles_=true;
                    }
                    if (MenuItem(Icon::NewFile,"Copy source path")) {ImGui::SetClipboardText(Text(model->SourcePath).c_str());}
                }
                ImGui::EndPopup();
            }
            ImGui::EndGroup();
            ImGui::PopID();
        }
        if (models.empty()) {
            EmptyState(Icon::Import,"No imported assets","Drop models here to import, or drop into the viewport to place them in the scene.");
            if (Button(Icon::Folder,"Browse local files","Find a model on disk",Tone::Quiet,Amber)) {browsingFiles_=true;}
        } else if (!count) {
            ImGui::TextDisabled("No matching models");
            if (Button(Icon::Close,"Clear filters","Show all imported models",Tone::Quiet,Sky)) {
                assetFilter_=AssetFilter::All;
                filter_.clear();
            }
        }
        if (place) {PlaceAsset(place);}
        if (reimport) {ReimportAsset(reimport);}
    } else {
        try {
            struct File {std::filesystem::path Path;bool Folder;};
            std::vector<File> files;
            for (const auto& entry:std::filesystem::directory_iterator(directory_,std::filesystem::directory_options::skip_permission_denied)) {
                const bool folder=entry.is_directory();
                if ((folder || ModelFile(entry.path())) && ContainsText(Text(entry.path().filename()),fileFilter_)) {files.push_back({entry.path(),folder});}
            }
            std::sort(files.begin(),files.end(),[](const File& a,const File& b) {
                return a.Folder!=b.Folder ? a.Folder : a.Path<b.Path;
            });
            if (files.empty()) {
                if (fileFilter_.empty()) {ImGui::TextWrapped("No folders or supported models here. Browse for a glTF, GLB, OBJ or FBX file.");}
                else {
                    ImGui::TextDisabled("No matching folders or models");
                    if (Button(Icon::Close,"Clear search","Show all files in this folder",Tone::Quiet,Sky)) {fileFilter_.clear();}
                }
            }
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{4,1});
            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(files.size()));
            while (clipper.Step()) {
                for (int i=clipper.DisplayStart;i<clipper.DisplayEnd;++i) {
                    const auto& file=files[static_cast<size_t>(i)];
                    const auto path=Text(file.Path), label=Text(file.Path.filename());
                    ImGui::PushID(path.c_str());
                    const auto a=ImGui::GetCursorScreenPos();
                    const float h=ImGui::GetFrameHeight(), row=std::max(1.f,ImGui::GetContentRegionAvail().x-h-6);
                    bool open=ImGui::Selectable("##entry",false,ImGuiSelectableFlags_AllowDoubleClick,{row,h}) &&
                        (ImGui::IsMouseDoubleClicked(0) || ImGui::IsKeyPressed(ImGuiKey_Enter));
                    DrawIcon(file.Folder ? Icon::Folder:Icon::Cube,{a.x+12,a.y+h*.5f},file.Folder ? Amber:Sky,16);
                    if (row>30) {
                        ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(),{a.x+28,a.y+ImGui::GetStyle().FramePadding.y},
                            {a.x+row,a.y+h},a.x+row,label.c_str(),nullptr,nullptr);
                    }
                    ImGui::SetItemTooltip("%s\n%s",label.c_str(),file.Folder ? "Double-click to open folder":"Double-click to import. Drag to the viewport to place.");
                    if (!file.Folder && ImGui::IsItemClicked() && !Document.IsEditing()) {pressedFile_=file.Path;}
                    if (!file.Folder && ImGui::BeginDragDropSource()) {
                        ImGui::SetDragDropPayload("MVX_FILE",path.c_str(),path.size()+1);
                        ImGui::TextUnformatted(label.c_str());ImGui::EndDragDropSource();
                    }
                    ImGui::OpenPopupOnItemClick("actions");
                    ImGui::SameLine();
                    if (Button(Icon::More,nullptr,"File actions",Tone::Quiet,Muted)) {ImGui::OpenPopup("actions");}
                    if (ImGui::BeginPopup("actions")) {
                        if (file.Folder) {
                            if (MenuItem(Icon::Folder,"Open folder",nullptr,false,true,Amber)) {open=true;}
                        } else {
                            if (MenuItem(Icon::Import,"Import to library")) {open=true;}
                            if (MenuItem(Icon::Plus,"Import and place",nullptr,false,!Document.IsEditing(),Aqua)) {Import(file.Path,true);}
                        }
                        if (MenuItem(Icon::NewFile,"Copy path")) {ImGui::SetClipboardText(path.c_str());}
                        ImGui::EndPopup();
                    }
                    if (open) {
                        if (file.Folder) {directory_=file.Path;fileFilter_.clear();ImGui::SetScrollY(0);}
                        else {Import(file.Path,false);}
                    }
                    ImGui::PopID();
                }
            }
            ImGui::PopStyleVar();
        } catch (const std::exception& e) {ImGui::TextWrapped("%s",e.what());}
    }
    ImGui::EndChild();
    ImGui::End();
}
void EditorUI::ViewportPanel() {
    gizmoVisible_=false;viewportRect_={};
    if (!viewport_) {FinishTerrainStroke(true);StopCameraEdit(true);if (gizmoEditing_) {if (Document.IsEditing()) {(void)Document.CancelEdit();}ImGuizmo::Enable(false);gizmoEditing_=false;}Viewport.Resize(0,0);return;}
    if (ImGui::Begin("Viewport",&viewport_)) {
        if (welcome_ && Document.GetScene().Size()==0 && Document.Assets().empty() && Viewport.Ui.Empty() && !uiDesigner_) {
            Welcome();
            ImGui::End();
            return;
        }
        ViewportToolbar();
        const auto available = ImGui::GetContentRegionAvail(); const auto& io = ImGui::GetIO();
        if (available.x > 1 && available.y > 1) {
            Viewport.Resize(static_cast<int>(std::min(65536.0f,available.x*sapp_dpi_scale())),static_cast<int>(std::min(65536.0f,available.y*sapp_dpi_scale())));
            // Reserve the image's hit area first. Draw the final texture below
            // the gizmos after input and rendering have finished.
            ImGui::Dummy(available);
            const auto imageMin=ImGui::GetItemRectMin();
            const bool hovered = ImGui::IsItemHovered();
            auto* drawList=ImGui::GetWindowDrawList();
            drawList->ChannelsSplit(2);
            drawList->ChannelsSetCurrent(1);
            if (BrowserDrop(true)) {
                if (pressedAsset_) {PlaceAsset(pressedAsset_);}
                else {Import(pressedFile_,true);}
            }
            const bool modal = InputBlocked();
            const bool uiBlocked=UiViewportInput(imageMin.x,imageMin.y,available.x,available.y,hovered,modal);
            if (uiBlocked) {StopCameraEdit(false);controls_.Reset();cameraDrag_=false;}
            if (io.AppFocusLost || modal) {StopCameraEdit(true);}
            else if (!uiBlocked && !terrainStroke_) {
                auto camera = Document.GetScene().MainCamera;
                ViewerInputEvent event; event.Shift = io.KeyShift;
                bool changed = false;
                for (int button = 1; button < 3; ++button) {
                    event.Button = button == 1 ? ViewerMouseButton::Left : ViewerMouseButton::Middle;
                    if (hovered && !gizmoEditing_ && !gizmoSuppressed_ && ImGui::IsMouseClicked(button)) {if (!Document.IsEditing() && Report(Document.BeginEdit())) {cameraEditing_=true;}event.Type = ViewerInputType::MouseDown; controls_.Process(camera,event,{},static_cast<int>(available.y)); cameraDrag_ = true; }
                    if (ImGui::IsMouseReleased(button)) { event.Type = ViewerInputType::MouseUp; controls_.Process(camera,event,{},static_cast<int>(available.y)); }
                }
                if (cameraDrag_) { event.Type = ViewerInputType::MouseMove; event.DeltaX = io.MouseDelta.x; event.DeltaY = io.MouseDelta.y; changed = controls_.Process(camera,event,{},static_cast<int>(available.y)); }
                if (!io.MouseDown[0] && !io.MouseDown[1] && !io.MouseDown[2]) { cameraDrag_ = false; }
                if (hovered && !gizmoEditing_ && !gizmoSuppressed_ && io.MouseWheel != 0) { event.Type = ViewerInputType::Scroll; event.ScrollY = io.MouseWheel; changed = controls_.Process(camera,event,{},static_cast<int>(available.y)) || changed; }
                if (changed) { Report(Document.SetCamera(camera)); }
                if (!cameraDrag_ && cameraEditing_) {StopCameraEdit(false);}
            }
            const bool terrainInput = TerrainInput(io.MousePos.x-imageMin.x,io.MousePos.y-imageMin.y,
                {available.x,available.y},hovered&&!uiBlocked&&!cameraDrag_,io.AppFocusLost||modal);
            const bool surfaceInput = !terrainInput && SurfaceInput(io.MousePos.x-imageMin.x,io.MousePos.y-imageMin.y,
                {available.x,available.y},hovered,modal||uiBlocked||cameraDrag_);
            const bool toolOwnsInput = terrainInput || surfaceInput;
            TransformTools(imageMin.x,imageMin.y,available.x,available.y,!modal&&!uiBlocked&&!cameraDrag_&&!toolOwnsInput,!toolOwnsInput && !selectOnly_);
            if (!io.AppFocusLost && !modal && !uiBlocked) {
                if (!toolOwnsInput && hovered && !gizmoBlockInput_ && !io.WantTextInput && ImGui::IsMouseClicked(0)) {try {Report(Document.Select(detail::PickSceneObject(Document.GetScene(),Viewport.Aspect(),(io.MousePos.x-imageMin.x)/available.x*2-1,1-(io.MousePos.y-imageMin.y)/available.y*2)));ImGui::SetWindowFocus();}catch (const std::exception& e) {ShowError({ErrorCode::InvalidArgument,e.what(),"Check the camera and visible model bounds.",{}});}}
                if (!uiNumberFocus_ && !terrainStroke_ && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !io.WantTextInput && !gizmoEditing_ && !gizmoSuppressed_) {
                    if (cameraEditing_) {if (ImGui::IsKeyPressed(ImGuiKey_Escape,false)) {StopCameraEdit(true);}}
                    else if (AllowShortcuts()) {
                        if (!io.KeyCtrl && !io.KeySuper && !io.KeyAlt) {
                            if (ImGui::IsKeyPressed(ImGuiKey_Q,false)) {SelectTransformTool(-1);}
                            if (ImGui::IsKeyPressed(ImGuiKey_W,false)) {SelectTransformTool(0);}
                            if (ImGui::IsKeyPressed(ImGuiKey_E,false)) {SelectTransformTool(1);}
                            if (ImGui::IsKeyPressed(ImGuiKey_R,false)) {SelectTransformTool(2);}
                            if (ImGui::IsKeyPressed(ImGuiKey_G,false)) {grid_=!grid_;gridChosen_=true;}
                            if (ImGui::IsKeyPressed(ImGuiKey_F,false)) {FrameScene(!io.KeyShift);}
                            if (ImGui::IsKeyPressed(ImGuiKey_F2,false) && Document.Selection()) {
                                ShowPanel(Panel::Hierarchy);
                                BeginRename(Document.Selection());
                            }
                        }
                        if (ImGui::IsKeyPressed(ImGuiKey_Delete,false) && Document.Selection()) {deleteObject_=Document.Selection();}
                        if (!toolOwnsInput && ImGui::IsKeyPressed(ImGuiKey_Escape,false)) {Report(Document.Select(NoObject));controls_.Reset();cameraDrag_=false;}
                    }
                }
            }
            UpdateTerrainContours();
            DrawSurfaceMarks(imageMin.x,imageMin.y,{available.x,available.y});
            DrawGarmentOverlay(imageMin.x,imageMin.y,{available.x,available.y});
            Viewport.Render(Document.GetScene());
            if (showStats_ && available.x>215 && available.y>64) {
                char stats[96];
                std::snprintf(stats,sizeof(stats),"%d x %d    %zu draws",Viewport.Width(),Viewport.Height(),Viewport.Stats().LastDrawCalls);
                const auto extent=ImGui::CalcTextSize(stats);
                const ImVec2 end{imageMin.x+available.x-9,imageMin.y+9+extent.y+10};
                const ImVec2 top{end.x-extent.x-16,imageMin.y+9};
                drawList->AddRectFilled(top,end,IM_COL32(12,17,24,214),4);
                drawList->AddText({top.x+8,top.y+5},IM_COL32_WHITE,stats);
            }
            drawList->ChannelsSetCurrent(0);
            const auto texture=Viewport.Texture();
            if (texture.id) {drawList->AddImage(simgui_imtextureid(texture),imageMin,{imageMin.x+available.x,imageMin.y+available.y});}
            drawList->ChannelsMerge();
        } else {FinishTerrainStroke(true);StopCameraEdit(true);if (gizmoEditing_) {if (Document.IsEditing()) {(void)Document.CancelEdit();}ImGuizmo::Enable(false);gizmoEditing_=false;}Viewport.Resize(0,0);}
    } else {FinishTerrainStroke(true);StopCameraEdit(true);if (gizmoEditing_) {if (Document.IsEditing()) {(void)Document.CancelEdit();}ImGuizmo::Enable(false);gizmoEditing_=false;}Viewport.Resize(0,0);}
    ImGui::End();
}
void EditorUI::DropFiles(const std::vector<std::filesystem::path>& paths,float x,float y) {
    if (InputBlocked() || Document.IsEditing()) {Record(ConsoleLevel::Warning,"Finish the current operation before dropping files.");return;}
    const bool library=assets_ && x >= assetRect_[0] && y >= assetRect_[1] && x < assetRect_[2] && y < assetRect_[3];
    for (const auto& path:paths) {
        auto name=Text(path.filename());std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c) {return static_cast<char>(std::tolower(c));});
        if (name.ends_with(".mvxquality.json")) {LoadQualityProfile(path);break;}
        if (name.ends_with(".mvxpose.json")) {Report(Document.LoadPoseFile(Document.Selection(),path),Document.Selection());break;}
        if (name.ends_with(".json")) {RequestOpen(path);break;}
        Import(path,!library);
    }
}
void EditorUI::Console() {
    if (!console_) {return;}
    if (!ImGui::Begin("Console",&console_)) {ImGui::End();return;}
    struct Level {const char* Name;bool* Enabled;ImU32 Color;int Count=0;};
    Level levels[]{{"Info",&consoleInfo_,Sky},{"Warning",&consoleWarnings_,Amber},{"Error",&consoleErrors_,Rose}};
    const auto levelOf=[&](const ConsoleEntry& entry) -> Level& {
        return levels[entry.Level==ConsoleLevel::Error ? 2 : entry.Level==ConsoleLevel::Warning ? 1 : 0];
    };
    for (const auto& entry:consoleEntries_) {++levelOf(entry).Count;}

    const float width=ImGui::GetContentRegionAvail().x;
    const float gap=ImGui::GetStyle().ItemSpacing.x;
    const float button=ButtonWidth();
    const float check=ImGui::GetFrameHeight()+ImGui::GetStyle().ItemInnerSpacing.x;
    float controls=button+2*gap+check+ImGui::CalcTextSize("Auto-scroll").x;
    for (const auto& level:levels) {
        controls+=gap+check+ImGui::CalcTextSize(level.Name).x+ImGui::CalcTextSize(" 256").x;
    }
    const bool compact=width<controls+195;
    const bool filtered=!consoleInfo_ || !consoleWarnings_ || !consoleErrors_;
    const float menuWidth=width>=240 ? ImGui::CalcTextSize("Filters").x+55 : button;
    const float searchWidth=width-(compact ? menuWidth+gap : controls);
    Search("console",searchWidth<194 ? "Search log":"Search messages and paths",consoleFilter_,searchWidth<48 ? width : searchWidth);
    if (searchWidth>=48) {ImGui::SameLine();}
    if (compact && Button(Icon::Tune,width>=240 ? "Filters":nullptr,"Console filters and settings",
                          filtered ? Tone::Selected:Tone::Normal,Sky,menuWidth,width>=240)) {
        ImGui::OpenPopup("filters");
    }
    bool jump=false;
    if (!compact || BeginButtonPopup("filters")) {
        for (const auto& level:levels) {
            char label[48];
            std::snprintf(label,sizeof(label),"%s %d###%s",level.Name,level.Count,level.Name);
            ImGui::PushStyleColor(ImGuiCol_CheckMark,level.Color);
            ImGui::Checkbox(label,level.Enabled);
            ImGui::PopStyleColor();
            if (!compact) {ImGui::SameLine();}
        }
        if (compact) {ImGui::Separator();}
        jump=ImGui::Checkbox("Auto-scroll",&consoleFollow_) && consoleFollow_;
        ImGui::SetItemTooltip("Follow new messages at the bottom. Scroll up to pause.");
        if (!compact) {ImGui::SameLine();}
        ImGui::BeginDisabled(consoleEntries_.empty());
        if (Button(Icon::Trash,compact ? "Clear log":nullptr,"Clear all console messages",Tone::Quiet,Rose)) {
            consoleEntries_.clear();
        }
        ImGui::EndDisabled();
        if (compact) {ImGui::EndPopup();}
    }

    std::filesystem::path reveal;
    ObjectId select=NoObject;
    if (ImGui::BeginChild("##messages",{0,0},ImGuiChildFlags_AlwaysUseWindowPadding)) {
        const bool atEnd=ImGui::GetScrollY()>=ImGui::GetScrollMaxY()-1;
        const float rowWidth=ImGui::GetContentRegionAvail().x;
        const float labelWidth=ImGui::CalcTextSize("Warning").x+2*gap;
        const bool stacked=rowWidth<labelWidth+3*(button+gap)+140;
        bool found=false;
        for (std::size_t i=0;i<consoleEntries_.size();++i) {
            const auto& entry=consoleEntries_[i];
            const auto& level=levelOf(entry);
            if (!*level.Enabled) {continue;}
            const auto path=Text(entry.Source);
            if (!ContainsText(entry.Message,consoleFilter_) && !ContainsText(path,consoleFilter_)) {continue;}
            if (found) {ImGui::Separator();}
            found=true;
            const bool hasObject=entry.Object && Document.GetScene().Contains(entry.Object);
            const bool hasPath=!path.empty();
            const float actions=button+(stacked ? 0 : (int(hasObject)+int(hasPath))*(button+gap));
            const auto folder=[&] {reveal=entry.Source.has_parent_path() ? entry.Source.parent_path() : ".";};
            const auto message=[&](float space) {
                ImGui::BeginGroup();
                ImGui::AlignTextToFramePadding();
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+space);
                ImGui::TextUnformatted(entry.Message.c_str());
                ImGui::PopTextWrapPos();
                if (hasPath) {ClippedText(path.c_str(),space,Muted);}
                ImGui::EndGroup();
            };
            ImGui::PushID(static_cast<int>(i));
            ImGui::PushID(entry.Message.c_str());
            ImGui::BeginGroup();
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(level.Color),"%s",level.Name);
            if (!stacked) {
                ImGui::SameLine(labelWidth);
                message(rowWidth-labelWidth-actions-gap);
            }
            if (rowWidth>=labelWidth+actions) {ImGui::SameLine(rowWidth-actions);}
            if (!stacked && hasPath) {
                if (Button(Icon::Folder,nullptr,"Open folder",Tone::Quiet,Amber)) {folder();}
                ImGui::SameLine();
            }
            if (!stacked && hasObject) {
                if (Button(Icon::Focus,nullptr,"Select object",Tone::Quiet,Sky)) {select=entry.Object;}
                ImGui::SameLine();
            }
            if (Button(Icon::More,nullptr,"Message actions",Tone::Quiet,Muted)) {ImGui::OpenPopup("actions");}
            if (stacked) {message(rowWidth);}
            ImGui::EndGroup();
            if (ImGui::BeginPopupContextItem("actions")) {
                if (ImGui::MenuItem("Copy message")) {
                    ImGui::SetClipboardText(entry.Message.c_str());
                    status_="Message copied";
                }
                if (hasPath && MenuItem(Icon::Folder,"Open folder",nullptr,false,true,Amber)) {folder();}
                if (hasObject && MenuItem(Icon::Focus,"Select object")) {select=entry.Object;}
                ImGui::EndPopup();
            }
            ImGui::PopID();
            ImGui::PopID();
        }
        if (found) {
            if (jump || (consoleFollow_ && atEnd)) {ImGui::SetScrollHereY(1);}
        } else if (consoleEntries_.empty()) {
            EmptyState(Icon::Console,"No messages","Editor messages, warnings and errors appear here.");
        } else {
            ImGui::TextDisabled("No matching messages");
            if (Button(Icon::Reload,"Reset filters","Show all messages",Tone::Quiet,Sky)) {
                consoleFilter_.clear();
                consoleInfo_=consoleWarnings_=consoleErrors_=true;
            }
        }
    }
    ImGui::EndChild();
    ImGui::End();
    // Reporting a failed action may append another entry and evict the oldest one.
    if (select && Report(Document.Select(select))) {inspectingWorld_=false;ShowPanel(Panel::Inspector);}
    if (!reveal.empty()) {Report(NativeFiles::OpenPath(reveal));}
}
void EditorUI::Dialogs() {
    ProjectPicker();
    UiUnsavedDialog();
    const char* title = "Unsaved changes";
    bool confirm = pending_ != Action::None && Document.IsDirty();
#if MINVEX_EDITOR_PLUGINS
    if (pluginPrompt_) {
        title = "Unsaved plugin settings";
        confirm = true;
    }
#endif
    if (confirm && dialog_ == Dialog::None && error_.empty()) ImGui::OpenPopup(title);
    if (ImGui::BeginPopupModal(title,nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
#if MINVEX_EDITOR_PLUGINS
        if (pluginPrompt_) ListUnsavedPlugins();
        else
#endif
        ImGui::TextUnformatted("Save changes before continuing?");
        if (ImGui::Button("Save")) {
            ResolvePending(UnsavedChoice::Save);ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine(); if (ImGui::Button("Discard")) { ResolvePending(UnsavedChoice::Discard); ImGui::CloseCurrentPopup(); }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape,false)) {
            ResolvePending(UnsavedChoice::Cancel);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (deleteObject_ && !Document.GetScene().Contains(deleteObject_)) {deleteObject_=NoObject;}
    if (deleteObject_) {ImGui::OpenPopup("Delete subtree?");}
    if (ImGui::BeginPopupModal("Delete subtree?",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {ImGui::TextUnformatted("Delete the selected object and its children?");ImGui::TextUnformatted("Imported assets remain in the library.");if (ImGui::Button("Delete")) {Report(Document.RemoveObject(deleteObject_),deleteObject_);deleteObject_=NoObject;ImGui::CloseCurrentPopup();}ImGui::SameLine();if (ImGui::Button("Cancel")) {deleteObject_=NoObject;ImGui::CloseCurrentPopup();}ImGui::EndPopup();}
    if (!error_.empty()) { ImGui::OpenPopup("Operation failed"); }
    if (ImGui::BeginPopupModal("Operation failed",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize()*65); ImGui::TextUnformatted(error_.c_str()); ImGui::PopTextWrapPos();
        if (ImGui::Button("Close")) { error_.clear(); ImGui::CloseCurrentPopup(); } ImGui::EndPopup();
    }
}
void EditorUI::Draw() {
    ImGuizmo::BeginFrame();
    if (ImGui::GetIO().AppFocusLost || ImGui::IsKeyDown(ImGuiKey_Escape) || InputBlocked() || ImGui::IsMouseClicked(0)) {
        pressedAsset_=0;pressedFile_.clear();
    }
    PollAssetJobs();
    PollAnimationEvents();
    if (pendingQuality_) {const auto profile=std::move(*pendingQuality_);pendingQuality_.reset();Report(ApplyQualityProfile(profile));lastAnalysis_=-1;}
    Menu(); Toolbar(); Dockspace(); Hierarchy(); Inspector(); BoneInspector(); AssetBrowser(); AssetInspector(); AnimationControls(); ParticlePanel(); QualitySettings(); UiDesigner(); TerrainPanel(); SurfacePanel();
#if MINVEX_EDITOR_PHYSICS
    BoxPhysicsPanel();
#endif
#if MINVEX_EDITOR_PLUGINS
    PluginPanel();
#endif
    ViewportPanel(); PerformancePanel(); RenderDebugger(); AnimationDebugger(); Console(); StatusBar(); ImportPreview(); Dialogs();
    FocusRequestedPanel();
    if (!ImGui::IsMouseDown(0)) {pressedAsset_=0;pressedFile_.clear();}
}
} // namespace lv::editor
