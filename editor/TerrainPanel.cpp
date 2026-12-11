#include "EditorUI.h"

#include <algorithm>
#include <imgui.h>
#include <cmath>

namespace lv::editor {
namespace {
constexpr int PaintSurface = 5;
ModelHandle SelectedTerrain(const EditorDocument& document) {
    const auto id = document.Selection();
    if (!id) { return {}; }
    const auto& model = document.GetScene().GetObject(id).Model;
    return model && model->Terrain ? model : ModelHandle{};
}
} // namespace

void EditorUI::ImportTerrain(bool png) {
    const FilePickerRequest request{FilePickerMode::Open,png ? FilePickerFilter::Png : FilePickerFilter::Csv,
        directory_,{},png ? "Open heightmap" : "Open survey grid"};
    const auto selected = picker_ ? picker_(request) : nativeFiles_.Choose(request);
    controls_.Reset();
    if (!Report(selected) || !selected.Value() || selected.Value()->empty()) { return; }
    const auto& path = selected.Value()->front();
    try {
        const auto grid = png ? LoadTerrainHeightmap(path,terrainLayout_.SpacingX,terrainLayout_.SpacingZ,
                                                      mountain_.MaximumHeight,terrainLayout_.Origin) : LoadTerrainCsv(path);
        if (Report(Document.CreateTerrain(grid))) { FrameScene(); }
    } catch (const std::exception& e) {
        ShowError({ErrorCode::InvalidData,e.what(),"Check the terrain input format, spacing and sample count.",path});
    }
}

void EditorUI::ImportTerrainTexture(ObjectId id,const TerrainGrid& grid,TerrainTextureKind kind) {
    const bool weights=kind==TerrainTextureKind::Weights;
    const bool normal=kind==TerrainTextureKind::Normal;
    const FilePickerRequest request{FilePickerMode::Open,FilePickerFilter::Png,directory_,{},
        weights ? "Open terrain RGBA weights" : normal ? "Open terrain normal PNG" : "Open terrain tile PNG"};
    const auto selected = picker_ ? picker_(request) : nativeFiles_.Choose(request);
    controls_.Reset();
    if (!Report(selected) || !selected.Value() || selected.Value()->empty()) { return; }
    const auto& path = selected.Value()->front();
    try {
        auto edited = grid;
        if (weights) {
            edited.SetSplatMap(LoadTerrainSplatMap(path));
        } else {
            auto layer = grid.Surface()->Layers[terrainPaintLayer_];
            if (normal) {
                layer.NormalImage=LoadTerrainTile(path);
                if (layer.NormalStrength==0) { layer.NormalStrength=1; }
            } else { layer.Image=LoadTerrainTile(path); }
            edited.SetSurfaceLayer(terrainPaintLayer_,std::move(layer));
        }
        Report(Document.SetTerrain(id,edited),id);
    } catch (const std::exception& e) {
        ShowError({ErrorCode::InvalidData,e.what(),"Use a PNG no larger than 256 x 256. A weight map needs RGBA channels.",path},id);
    }
}

void EditorUI::TerrainSurfaceControls(ObjectId id,const TerrainGrid& grid) {
    if (!ImGui::CollapsingHeader("Surface layers")) { return; }
    ImGui::BeginDisabled(Document.IsEditing());
    const auto& surface = grid.Surface();
    try {
        if (ImGui::Button(surface ? "Replace with selected surface preset" : "Apply selected surface preset")) {
            auto edited = grid;
            edited.SetSurface(MakeTerrainSurface(static_cast<TerrainSurfacePreset>(terrainSurfacePreset_)));
            edited.GenerateSplatMap(terrainSplatRules_);
            Report(Document.SetTerrain(id,edited),id);
        }
        if (surface) {
            if (ImGui::Button("Clear surface")) {
                auto edited = grid;
                edited.ClearSurface();
                if (Report(Document.SetTerrain(id,edited),id) && terrainTool_ == PaintSurface) { terrainTool_ = 0; }
            }
            if (ImGui::TreeNode("Automatic weights")) {
                ImGui::InputDouble("Cliff angle (degrees)",&terrainSplatRules_.RockSlopeDegrees);
                ImGui::InputDouble("High elevation fraction",&terrainSplatRules_.HighElevation);
                ImGui::InputDouble("Patch size (m)",&terrainSplatRules_.PatchMeters);
                ImGui::InputDouble("Patch variation",&terrainSplatRules_.Noise);
                ImGui::InputScalar("Patch seed",ImGuiDataType_U32,&terrainSplatRules_.Seed);
                if (ImGui::Button("Generate weights")) {
                    auto edited = grid;
                    edited.GenerateSplatMap(terrainSplatRules_);
                    Report(Document.SetTerrain(id,edited),id);
                }
                ImGui::TreePop();
            }
            if (ImGui::Button("Import RGBA weights")) { ImportTerrainTexture(id,grid,TerrainTextureKind::Weights); }
            ImGui::Text("Weight map %d x %d",surface->Splat.Width,surface->Splat.Height);
            ImGui::Combo("Layer channel",&terrainPaintLayer_,"R - Base\0G - Patches\0B - Slopes\0A - High ground\0");
            auto layer = surface->Layers[terrainPaintLayer_];
            bool changed = false;
            if (layer.Image) {
                ImGui::Text("Image tile %d x %d",layer.Image->Width,layer.Image->Height);
                if (ImGui::Button("Use procedural tile")) { layer.Image.reset(); changed = true; }
            } else {
                int pattern = static_cast<int>(layer.Pattern);
                if (ImGui::Combo("Procedural tile",&pattern,"Grass\0Soil\0Gravel\0Rock\0Sand\0Snow\0")) {
                    layer.Pattern = static_cast<TerrainTile>(pattern);
                    changed = true;
                }
            }
            if (ImGui::Button("Import tile PNG")) { ImportTerrainTexture(id,grid,TerrainTextureKind::Color); }
            changed |= ImGui::DragFloat3("Tint RGB",layer.Tint.data(),.01f,0,2,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            changed |= ImGui::DragFloat("Tile size (m)",&layer.TileMeters,.05f,.02f,10000.f,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            changed |= ImGui::SliderFloat("Roughness",&layer.Roughness,.045f,1,"%.3f",ImGuiSliderFlags_AlwaysClamp);
            changed |= ImGui::SliderFloat("Anti-tiling",&layer.Variation,0,1,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            changed |= ImGui::SliderFloat("Normal strength",&layer.NormalStrength,0,2,"%.2f",ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::Button("Import normal PNG")) { ImportTerrainTexture(id,grid,TerrainTextureKind::Normal); }
            if (layer.NormalImage) {
                ImGui::SameLine();
                if (ImGui::Button("Use procedural normal")) { layer.NormalImage.reset(); changed=true; }
            }
            if (changed) {
                auto edited = grid;
                edited.SetSurfaceLayer(terrainPaintLayer_,std::move(layer));
                Report(Document.SetTerrain(id,edited),id);
            }
            if (ImGui::Button("Paint selected layer")) { terrainTool_ = PaintSurface; surfacePick_ = false; }
        }
    } catch (const std::exception& e) {
        ShowError({ErrorCode::InvalidArgument,e.what(),"Check the layer and automatic weight settings.",{}},id);
    }
    ImGui::EndDisabled();
}

void EditorUI::TerrainPanel() {
    if (!terrainPanel_) { return; }
    if (ImGui::Begin("Terrain",&terrainPanel_)) {
        ImGui::BeginDisabled(Document.IsEditing());
        ImGui::InputInt("Columns",&terrainColumns_);
        ImGui::InputInt("Rows",&terrainRows_);
        ImGui::InputDouble("X spacing (m)",&terrainLayout_.SpacingX,0,0,"%.4f");
        ImGui::InputDouble("Z spacing (m)",&terrainLayout_.SpacingZ,0,0,"%.4f");
        if (ImGui::Button("Create plane")) {
            try {
                auto layout = terrainLayout_;
                layout.Columns = static_cast<std::size_t>(terrainColumns_);
                layout.Rows = static_cast<std::size_t>(terrainRows_);
                if (Report(Document.CreateTerrain(TerrainGrid(layout)))) { FrameScene(); }
            } catch (const std::exception& e) {
                ShowError({ErrorCode::InvalidArgument,e.what(),"Use positive spacing and a supported grid size.",{}});
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Import CSV")) { ImportTerrain(false); }
        if (ImGui::TreeNode("Heightmap and plane origin")) {
            ImGui::InputDouble("Easting",&terrainLayout_.Origin.Easting);
            ImGui::InputDouble("Northing",&terrainLayout_.Origin.Northing);
            ImGui::InputDouble("Elevation",&terrainLayout_.Origin.Elevation);
            if (ImGui::Button("Import grayscale PNG")) { ImportTerrain(true); }
            ImGui::TreePop();
        }
        ImGui::InputDouble("Maximum height / PNG range (m)",&mountain_.MaximumHeight);
        ImGui::InputDouble("Ruggedness",&mountain_.Ruggedness,0.05,0,"%.2f");
        ImGui::InputScalar("Seed",ImGuiDataType_U32,&mountain_.Seed);
        ImGui::Combo("Surface preset",&terrainSurfacePreset_,"Woodland\0Desert\0Alpine\0");
        if (ImGui::Button("Create textured draft")) {
            try {
                auto layout = terrainLayout_;
                layout.Columns = static_cast<std::size_t>(terrainColumns_);
                layout.Rows = static_cast<std::size_t>(terrainRows_);
                const auto draft = MakeTerrainDraft(layout,static_cast<TerrainSurfacePreset>(terrainSurfacePreset_),mountain_);
                if (Report(Document.CreateTerrain(draft))) { FrameScene(); }
            } catch (const std::exception& e) {
                ShowError({ErrorCode::InvalidArgument,e.what(),"Use at least 3 x 3 samples and a valid relief.",{}});
            }
        }
        const auto model = SelectedTerrain(Document);
        ImGui::BeginDisabled(!model);
        if (ImGui::Button("Apply mountain preset")) {
            try {
                auto grid = *model->Terrain;
                grid.GenerateMountain(mountain_);
                if (Report(Document.SetTerrain(Document.Selection(),grid))) { FrameScene(); }
            } catch (const std::exception& e) {
                ShowError({ErrorCode::InvalidArgument,e.what(),"Set a valid height and ruggedness in [0, 1].",{}},Document.Selection());
            }
        }
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        if (model) {
            const auto& grid = *model->Terrain;
            ImGui::Text("%zu x %zu samples | %.3f x %.3f m",grid.Layout().Columns,grid.Layout().Rows,grid.Width(),grid.Depth());
            TerrainSurfaceControls(Document.Selection(),grid);
            if (ImGui::TreeNode("Edit grid sample")) {
                ImGui::BeginDisabled(Document.IsEditing());
                ImGui::InputInt("Column (X)",&terrainSampleColumn_);
                ImGui::InputInt("Row (Z)",&terrainSampleRow_);
                terrainSampleColumn_ = std::clamp(terrainSampleColumn_,0,static_cast<int>(grid.Layout().Columns)-1);
                terrainSampleRow_ = std::clamp(terrainSampleRow_,0,static_cast<int>(grid.Layout().Rows)-1);
                const auto column = static_cast<std::size_t>(terrainSampleColumn_);
                const auto row = static_cast<std::size_t>(terrainSampleRow_);
                const auto height = grid.Heights()[row*grid.Layout().Columns+column];
                ImGui::Text("Current elevation %.3f m",height+grid.Layout().Origin.Elevation);
                ImGui::InputDouble("New elevation (m)",&terrainSampleHeight_,0,0,"%.3f");
                if (ImGui::Button("Use current")) { terrainSampleHeight_ = height+grid.Layout().Origin.Elevation; }
                ImGui::SameLine();
                if (ImGui::Button("Apply elevation") && terrainSampleHeight_ != height+grid.Layout().Origin.Elevation) {
                    try {
                        auto edited = grid;
                        edited.SetHeight(column,row,terrainSampleHeight_-grid.Layout().Origin.Elevation);
                        Report(Document.SetTerrain(Document.Selection(),edited),Document.Selection());
                    } catch (const std::exception& e) {
                        ShowError({ErrorCode::InvalidArgument,e.what(),"Enter a finite elevation within the terrain height limits.",{}},Document.Selection());
                    }
                }
                ImGui::EndDisabled();
                ImGui::TreePop();
            }
            ImGui::BeginDisabled(terrainStroke_);
            const auto* tools = grid.Surface() ? "Select / Transform\0Measure\0Raise\0Lower\0Smooth\0Paint surface\0"
                                               : "Select / Transform\0Measure\0Raise\0Lower\0Smooth\0";
            if (terrainTool_ == PaintSurface && !grid.Surface()) { terrainTool_ = 0; }
            if (ImGui::Combo("Viewport tool",&terrainTool_,tools) && terrainTool_) { surfacePick_ = false; }
            if (terrainTool_ >= 2) {
                ImGui::InputDouble("Brush radius (m)",&brushRadius_);
                if (terrainTool_ == PaintSurface) {
                    ImGui::SliderFloat("Paint opacity",&terrainPaintOpacity_,0,1);
                } else {
                    ImGui::InputDouble(terrainTool_ == 4 ? "Smooth strength [0, 1]" : "Brush height (m)",&brushStrength_);
                }
            }
            ImGui::Checkbox("Contours",&terrainContours_);
            if (terrainContours_) { ImGui::InputDouble("Contour interval (m)",&terrainInterval_,0,0,"%.3f",ImGuiInputTextFlags_EnterReturnsTrue); }
            ImGui::EndDisabled();
            if (terrainMeasured_ == Document.Selection() && !terrainPoints_.empty()) {
                const auto a = model->Terrain->Sample(terrainPoints_[0][0],terrainPoints_[0][1]);
                if (a) { ImGui::Text("A  E %.3f  N %.3f  Elev %.3f m",a->Easting,a->Northing,a->Elevation); }
                if (terrainPoints_.size() == 2) {
                    const auto b = model->Terrain->Sample(terrainPoints_[1][0],terrainPoints_[1][1]);
                    if (b) { ImGui::Text("B  E %.3f  N %.3f  Elev %.3f m",b->Easting,b->Northing,b->Elevation); }
                    if (a && b) {
                        const auto d = MeasureSurvey(*a,*b);
                        ImGui::Text("Horizontal %.3f m | Rise %+.3f m | Straight %.3f m",d.Horizontal,d.ElevationChange,d.Straight);
                    }
                }
                if (ImGui::Button("Clear measurements")) { terrainPoints_.clear(); }
            }
        }
    }
    ImGui::End();
}

void EditorUI::FinishTerrainStroke(bool cancel) {
    if (terrainStroke_ && Document.IsEditing()) { Report(cancel ? Document.CancelEdit() : Document.CommitEdit()); }
    terrainStroke_ = false;
    terrainStrokeObject_ = NoObject;
}

bool EditorUI::TerrainInput(float x,float y,ViewportSize size,bool hovered,bool cancel) {
    const auto model = SelectedTerrain(Document);
    const auto id = Document.Selection();
    if (!terrainPanel_ || !model || terrainTool_ == 0 || (terrainStroke_ && id != terrainStrokeObject_)) {
        FinishTerrainStroke(true);
        return false;
    }
    if (cancel || (terrainStroke_ && ImGui::IsKeyPressed(ImGuiKey_Escape,false))) { FinishTerrainStroke(true); return true; }
    if (terrainStroke_ && !ImGui::IsMouseDown(0)) { FinishTerrainStroke(false); }
    const bool clicked = hovered && ImGui::IsMouseClicked(0) && !Document.IsEditing();
    if (!hovered || (!clicked && !terrainStroke_)) { return true; }
    try {
        const auto& scene = Document.GetScene();
        const auto hit = Viewport.PickSurface(scene,size,x,y,id);
        if (!hit) { return true; }
        const auto local = scene.GetWorldTransform(id).InverseAffine().TransformPoint(hit->Position);
        const auto& grid = *model->Terrain;
        const std::array<double,2> point{std::clamp(double(local.X),0.0,grid.Width()),
                                         std::clamp(double(local.Z),0.0,grid.Depth())};
        if (clicked) { ImGui::SetWindowFocus(); }
        if (terrainTool_ == 1) {
            if (terrainMeasured_ != id || terrainPoints_.size() == 2) { terrainPoints_.clear(); }
            terrainMeasured_ = id;
            terrainPoints_.push_back(point);
            return true;
        }
        const bool painting = terrainTool_ == PaintSurface;
        if (painting && !grid.Surface()) { FinishTerrainStroke(true); return false; }
        const double step = painting ? std::min(grid.Width()/grid.Surface()->Splat.Width,grid.Depth()/grid.Surface()->Splat.Height)
                                     : std::min(grid.Layout().SpacingX,grid.Layout().SpacingZ);
        const double minStep = .25*step;
        const double traveled = terrainStroke_ ? std::hypot(lastBrush_[0]-point[0],lastBrush_[1]-point[1]) : 0;
        if (terrainStroke_ && traveled < minStep) { return true; }
        auto edited = grid;
        bool changed = false;
        if (painting) {
            const auto gaps = traveled/std::max(minStep,.5*brushRadius_);
            const int dabs = static_cast<int>(std::clamp(std::ceil(gaps),1.,32.));
            const auto layer = static_cast<std::size_t>(terrainPaintLayer_);
            for (int i=1;i<=dabs;++i) {
                const double progress = double(i)/dabs;
                changed |= edited.ApplyPaint({layer,std::lerp(lastBrush_[0],point[0],progress),
                    std::lerp(lastBrush_[1],point[1],progress),brushRadius_,terrainPaintOpacity_});
            }
        } else {
            changed = edited.ApplyBrush({static_cast<TerrainBrushMode>(terrainTool_-2),point[0],point[1],brushRadius_,brushStrength_});
        }
        if (clicked && Report(Document.BeginEdit(),id)) { terrainStroke_ = true; terrainStrokeObject_ = id; }
        if (changed && terrainStroke_ && !Report(Document.SetTerrain(id,edited),id)) { FinishTerrainStroke(true); }
        lastBrush_ = point;
    } catch (const std::exception& e) {
        FinishTerrainStroke(true);
        ShowError({ErrorCode::InvalidArgument,e.what(),"Check the terrain tool settings and viewport.",{}},id);
    }
    return true;
}

void EditorUI::UpdateTerrainContours() {
    const auto& scene = Document.GetScene();
    const auto id = Document.Selection();
    const auto marks = terrainMeasured_ == id ? std::span<const std::array<double,2>>(terrainPoints_)
                                              : std::span<const std::array<double,2>>{};
    auto model = terrainPanel_ && (terrainContours_ || !marks.empty()) ? SelectedTerrain(Document) : ModelHandle{};
    for (auto current = id; model && current; current = scene.GetObject(current).Parent) {
        if (!scene.GetObject(current).Visible) { model.reset(); }
    }
    if (!model && !contourModel_) { return; }
    try {
        const auto world = model ? scene.GetWorldTransform(id) : Mat4::Identity();
        const bool sameInterval = terrainInterval_ == contourInterval_ || (std::isnan(terrainInterval_) && std::isnan(contourInterval_));
        if (model == contourModel_ && (!model || (world.Elements == contourTransform_ && sameInterval &&
            terrainContours_ == contoursApplied_ && std::ranges::equal(marks,markersApplied_)))) { return; }
        contourModel_ = model;
        contourTransform_ = world.Elements;
        contourInterval_ = terrainInterval_;
        contoursApplied_ = terrainContours_;
        markersApplied_.assign(marks.begin(),marks.end());
        DebugDraw lines;
        if (model) {
            const auto& grid = *model->Terrain;
            const auto lift = static_cast<float>(0.005*std::min(grid.Layout().SpacingX,grid.Layout().SpacingZ));
            if (terrainContours_) {
                for (auto line : grid.Contours(terrainInterval_,MaxDebugLines-1024)) {
                    line.Start.Y += lift;
                    line.End.Y += lift;
                    lines.DrawLine(world.TransformPoint(line.Start),world.TransformPoint(line.End),{0.08f,0.12f,0.08f,0.9f});
                }
            }
            const auto radius = static_cast<float>(0.15*std::min(grid.Layout().SpacingX,grid.Layout().SpacingZ));
            std::vector<Vec3> measured;
            for (const auto& xy : marks) {
                if (const auto point = grid.Sample(xy[0],xy[1])) {
                    measured.push_back(world.TransformPoint({static_cast<float>(xy[0]),
                        static_cast<float>(point->Elevation-grid.Layout().Origin.Elevation),static_cast<float>(xy[1])}));
                    lines.DrawSphere(measured.back(),radius,{1,0.65f,0.1f,1},12);
                }
            }
            if (measured.size() == 2) { lines.DrawLine(measured[0],measured[1],{1,0.65f,0.1f,1}); }
        }
        Report(Viewport.SetTerrainDraw(lines),id);
    } catch (const std::exception& e) {
        Report(Viewport.SetTerrainDraw({}),id);
        ShowError({ErrorCode::InvalidArgument,e.what(),"Choose a larger positive contour interval.",{}},id);
    }
}
} // namespace lv::editor
