#include "EditorUI.h"
#include "EditorWidgets.h"
#include "ProjectTemplates.h"
#if MINVEX_EDITOR_PHYSICS
#include "PhysicsLab.h"
#endif
#include <minvex/Particles.h>
#include <imgui.h>
#include <sokol_app.h>
#include <util/sokol_imgui.h>
#include <algorithm>
#include <cmath>

namespace lv::editor {
using namespace widgets;
namespace fs=std::filesystem;
namespace {
constexpr std::array icons{Icon::Camera,Icon::Move,Icon::Animation,Icon::Terrain,
                           Icon::Person,Icon::Tune,Icon::Globe,Icon::Cube};
std::string DisplayPath(const fs::path& file) {
    const auto text=file.generic_u8string();
    return {text.begin(),text.end()};
}
}

void EditorUI::ResetProjectState() {
#if MINVEX_EDITOR_PLUGINS
    // This runs only after the new document has been created or opened successfully.
    Report(plugins_.Clear());
    for (auto& file : pluginDraft_.Files) if (file.Dirty()) file.Discard();
    if (pluginDraft_.Managed) pluginDraft_=PluginSettings{};
    if (!projectRoot_.empty()) {
        const auto loaded=pluginDraft_.LoadProject(projectRoot_);
        if (!loaded) {
            pluginDraft_=PluginSettings{};
            ShowError(loaded.Error());
        } else if (loaded.Value()) {
            for (const auto& file:pluginDraft_.Files) if (!file.Missing().empty()) {
                pluginPanel_=true;
                Record(ConsoleLevel::Warning,"Reconnect the missing or unreadable plugin JSON.",file.Missing());
            }
        }
    }
    pluginNeedsRegistration_ = true;
#endif
    surfaceHits_.clear();
    selectedAsset_=0;
    renameTarget_=lastTreeSelection_=lastInspected_=NoObject;
    hierarchyFilter_.clear();
    if (!gridChosen_) {grid_=Document.GetScene().Size()==0;}
    controls_.Reset();
    welcome_=false;
    garmentSourceDirectory_=defaultGarments_;
    std::error_code ec;
    if (!projectRoot_.empty()) {
        const auto local=projectRoot_/"assets"/"garments";
        if (fs::is_regular_file(local/GarmentSourceFilename(GarmentStyle::Hoodie),ec)) {
            garmentSourceDirectory_=local;
        }
    }
#if MINVEX_EDITOR_PHYSICS
    boxPreview_.reset();
    boxColliders_.clear();
    UpdateBoxOverlay();
#endif
}

void EditorUI::OpenProjectScene(const fs::path& path) {
    if (!Report(Document.Open(path))) { return; }
    const auto scenes=Document.Path().parent_path();
    std::error_code ec;
    projectRoot_.clear();
    if (scenes.filename()=="scenes" && fs::is_directory(scenes.parent_path()/"assets",ec)) {
        projectRoot_=scenes.parent_path();
    }
    ResetProjectState();
    const auto& scene=Document.GetScene();
    if (scene.Size()) {
        const auto& metadata=scene.GetObject(scene.ObjectIds().front()).UserMetadata;
        const auto tag=metadata.find("minvex.template");
        if (tag!=metadata.end()) {
            ShowPanel(Panel::Viewport);
#if MINVEX_EDITOR_PHYSICS
            if (tag->second=="physics") {
                for (const auto& [key,box]:physics_lab::Setup()) {
                    if (auto id=scene.FindObjectByUserKey(key)) {
                        boxColliders_.push_back({id,box.Mass==0,box.Mass,box.Friction,box.LinearVelocity,box.AngularVelocity});
                    }
                }
                rigidBoxes_=true;
                boxOptions_={};
                boxOptions_.Seconds=physics_lab::Duration;
                boxPhysics_=true;
            }
#endif
        }
    }
    status_="Opened "+DisplayPath(path);
    Remember(path,RecentKind::Scene);
    if (!projectRoot_.empty()) { directory_=projectRoot_/"assets"; }
    Record(ConsoleLevel::Info,status_,path);
}

void EditorUI::ClearThumbnails() noexcept {
    for (auto& item:thumbnails_) {
        if (item.View.id) { sg_destroy_view(item.View); }
        if (item.Image.id) { sg_destroy_image(item.Image); }
        item={};
    }
}

sg_view EditorUI::ThumbnailView(std::size_t index,const char* file) {
    auto& item=thumbnails_.at(index);
    if (item.Tried) { return item.View; }
    item.Tried=true;
    const auto path=samplePath_.parent_path().parent_path()/"QuickStart"/"reference"/file;
    try {
        const auto image=LoadParticleTexture(path);
        // Reduce the full-resolution reference before uploading to the editor.
        const auto& src=image->Pixels();
        const int w=image->Width()/4,h=image->Height()/4;
        if (!w || !h) { return {}; }
        std::vector<std::uint8_t> pixels(w*h*4);
        for (int y=0;y<h;++y) {
            for (int x=0;x<w;++x) {
                for (int c=0;c<4;++c) {
                    unsigned sum=0;
                    for (int v=0;v<4;++v) {
                        for (int u=0;u<4;++u) { sum+=src[((y*4+v)*image->Width()+x*4+u)*4+c]; }
                    }
                    pixels[(y*w+x)*4+c]=static_cast<std::uint8_t>((sum+8)/16);
                }
            }
        }
        sg_image_desc desc{};
        // Reference PNGs contain display-encoded colours. The editor swapchain is sRGB.
        desc.width=w; desc.height=h; desc.pixel_format=SG_PIXELFORMAT_SRGB8A8;
        desc.data=sg_range{pixels.data(),pixels.size()};
        desc.label="example-thumbnail";
        item.Image=sg_make_image(desc);
        if (sg_query_image_state(item.Image)==SG_RESOURCESTATE_VALID) {
            sg_view_desc view{};
            view.texture.image=item.Image;
            item.View=sg_make_view(view);
        }
    } catch (const std::exception& e) { Record(ConsoleLevel::Warning,e.what(),path); }
    return item.View;
}

void EditorUI::ChooseProjectTemplate(std::string_view key) {
    FileDialog(Dialog::Project,key);
}

void EditorUI::ExampleMenu() {
    if (!ImGui::BeginMenu("Examples")) { return; }
    for (std::size_t i=0;i<ProjectTemplates.size();++i) {
        const auto& entry=ProjectTemplates[i];
        if (entry.Kind==ProjectKind::Vehicle) {
            if (ImGui::BeginMenu(entry.Title)) {
                if (ImGui::MenuItem("Coupe")) { ChooseProjectTemplate("car"); }
                if (ImGui::MenuItem("Motorcycle")) { ChooseProjectTemplate("bike"); }
                ImGui::EndMenu();
            }
        } else if (MenuItem(icons[i],entry.Title,nullptr,false,Available(entry.Kind))) {
            ChooseProjectTemplate(entry.Key);
        }
    }
    ImGui::EndMenu();
}

void EditorUI::TemplateGrid(bool popup) {
    const float width=ImGui::GetContentRegionAvail().x;
    const int columns=width>=600 ? 4 : width>=310 ? 2 : 1;
    const float gap=10,card=std::max(20.f,std::floor((width-gap*(columns-1))/columns));
    const float left=ImGui::GetCursorPosX();
    ImGui::PushFont(nullptr,21);
    ImGui::TextUnformatted("Example projects");
    ImGui::PopFont();
    if (width>=445) {ImGui::SameLine(left+width-235);}
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Vehicle");
    ImGui::SameLine();
    if (ImGui::RadioButton("Coupe",!motorcycle_)) { motorcycle_=false; }
    if (width>=240) { ImGui::SameLine(); }
    if (ImGui::RadioButton("Motorcycle",motorcycle_)) { motorcycle_=true; }
    ImGui::PushStyleColor(ImGuiCol_Text,Muted);
    ImGui::TextWrapped("Choose a template, then select a folder for your copy.");
    ImGui::PopStyleColor();
    ImGui::Spacing();
    const float room=ImGui::GetContentRegionAvail().y-(popup ? 54.f : 12.f);
    const bool summaries=!popup && card>=166 && room>340;
    const bool wrap=summaries && card<199;
    const float caption=summaries ? (wrap ? 72.f : 57.f) : 34.f;
    const float limit=columns==4 ? std::clamp(room*.5f-caption,78.f,180.f) : 142.f;
    const float photo=std::min(limit,card*9/16);
    const float photoWidth=std::min(card,photo*16/9);
    for (std::size_t i=0;i<ProjectTemplates.size();++i) {
        const auto& entry=ProjectTemplates[i];
        if (i%columns) { ImGui::SameLine(0,gap); }
        ImGui::PushID(entry.Key);
        const auto p=ImGui::GetCursorScreenPos();
        const auto size=ImVec2{card,photo+caption};
        const bool bike=entry.Kind==ProjectKind::Vehicle && motorcycle_;
        const auto image=ThumbnailView(bike?8:i,bike?"studio-bike.png":entry.Image);
        const bool enabled=Available(entry.Kind);
        ImGui::BeginDisabled(!enabled);
        ImGui::PushStyleColor(ImGuiCol_Button,IM_COL32(43,53,66,255));
        const bool hit=ImGui::Button("##project",size);
        ImGui::PopStyleColor();
        const bool hover=ImGui::IsItemHovered();
        auto* draw=ImGui::GetWindowDrawList();
        const ImVec2 end{p.x+card,p.y+size.y};
        if (image.id) {
            const float pad=(card-photoWidth)*.5f;
            draw->AddImageRounded(simgui_imtextureid(image),{p.x+pad,p.y},{end.x-pad,p.y+photo},{0,0},{1,1},
                enabled?IM_COL32_WHITE:IM_COL32(150,150,150,150),6,ImDrawFlags_RoundCornersTop);
        } else { DrawIcon(icons[i],{p.x+card/2,p.y+photo/2},Sky,32); }
        draw->PushClipRect(p,end,true);
        DrawIcon(icons[i],{p.x+16,p.y+photo+17},enabled ? Sky:Muted,16);
        draw->AddText({p.x+30,p.y+photo+8},enabled?IM_COL32_WHITE:Muted,
                      entry.Kind==ProjectKind::Vehicle ? (bike?"Motorcycle":"Coupe") : entry.Title);
        if (summaries) {draw->AddText(nullptr,0,{p.x+9,p.y+photo+31},Muted,entry.Summary,nullptr,card-18);}
        draw->PopClipRect();
        if (hover) { draw->AddRect(p,end,Sky,6,0,2); }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled|ImGuiHoveredFlags_ForTooltip)) {
            if (enabled) { ImGui::SetTooltip("%s",entry.Summary); }
            else { ImGui::SetTooltip("Enable %s to include this example.",entry.Feature); }
        }
        ImGui::PopID();
        if (hit) {
            if (popup) { ImGui::CloseCurrentPopup(); }
            ChooseProjectTemplate(bike?"bike":entry.Key);
        }
    }
}

void EditorUI::ProjectPicker() {
    if (chooseTemplate_) { ImGui::OpenPopup("New Project"); chooseTemplate_=false; }
    const auto* viewport=ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->GetCenter(),ImGuiCond_Appearing,{.5f,.5f});
    ImGui::SetNextWindowSize({std::min(920.f,viewport->Size.x*.94f),std::min(478.f,viewport->Size.y*.92f)},ImGuiCond_Appearing);
    bool open=true;
    if (!ImGui::BeginPopupModal("New Project",&open,ImGuiWindowFlags_NoSavedSettings)) { return; }
    TemplateGrid(true);
    ImGui::Separator();
    if (Button(Icon::Plus,"Blank project","Use the selected folder as an empty workspace")) {
        ImGui::CloseCurrentPopup();
        FileDialog(Dialog::Project);
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) { ImGui::CloseCurrentPopup(); }
    ImGui::EndPopup();
}
} // namespace lv::editor
