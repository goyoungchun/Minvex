#pragma once

#include <minvex/SceneIO.h>

#include <array>
#include <string_view>

namespace lv::editor {
enum class ProjectKind { Camera, Robot, Connector, Survey, Fitting, Vehicle, Route, Physics };

struct ProjectTemplate {
    ProjectKind Kind;
    const char* Key;
    const char* Title;
    const char* Summary;
    const char* Image;
    const char* Feature;
};

inline constexpr std::array<ProjectTemplate,8> ProjectTemplates{{
    {ProjectKind::Camera,"camera","Camera","Lens assembly and finishes","studio-camera.png",""},
    {ProjectKind::Robot,"robot","Robot workbench","Pick and place workcell","studio-robot.png",""},
    {ProjectKind::Connector,"skin","Flex connector","Two bones and a bend clip","studio-skin.png",""},
    {ProjectKind::Survey,"survey","Alpine survey","Elevation, contours and water","alpine-survey.png",""},
    {ProjectKind::Fitting,"fitting","Fitting room","Compare two fitted outfits","studio-fitting.png",""},
    {ProjectKind::Vehicle,"car","Vehicle","Coupe or motorcycle","studio-car.png",""},
    {ProjectKind::Route,"route","Pathfinding","Routing and detours","studio-route.png","MINVEX_BUILD_SIMULATION"},
    {ProjectKind::Physics,"physics","Physics lab","Gravity, impact and friction","studio-physics.png","MINVEX_BUILD_PHYSICS"}
}};

bool Available(ProjectKind kind) noexcept;
const ProjectTemplate& ProjectByKey(std::string_view key);
// Create a new, uniquely named subfolder. The returned scene and its assets
// are independent of the example sources and of any previous project.
std::filesystem::path CreateProject(std::string_view key,const std::filesystem::path& parent,
                                    const std::filesystem::path& garmentDirectory);
void SaveTemplateGeometry(Scene& scene,const std::filesystem::path& assets);
} // namespace lv::editor
