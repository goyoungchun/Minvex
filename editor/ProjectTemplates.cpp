#include "ProjectTemplates.h"
#include "CameraScene.h"
#include "ProceduralScene.h"
#include "SkinningScene.h"
#include "SurveyScene.h"
#include "FitStudio.h"
#include "VehicleScene.h"
#if MINVEX_EDITOR_SIMULATION
#include "RouteScene.h"
#endif
#if MINVEX_EDITOR_PHYSICS
#include "PhysicsLab.h"
#endif

#include <algorithm>
#include <stdexcept>

namespace lv::editor {
namespace fs=std::filesystem;
bool Available(ProjectKind kind) noexcept {
    if (kind==ProjectKind::Route) { return MINVEX_EDITOR_SIMULATION!=0; }
    if (kind==ProjectKind::Physics) { return MINVEX_EDITOR_PHYSICS!=0; }
    return true;
}
const ProjectTemplate& ProjectByKey(std::string_view key) {
    if (key=="bike") { key="car"; }
    for (const auto& entry:ProjectTemplates) { if (entry.Key==key) { return entry; } }
    throw std::invalid_argument("Unknown project template. Use --list-templates to see available keys.");
}

namespace {
fs::path NewFolder(const fs::path& parent,const std::string& name) {
    if (!fs::is_directory(parent)) { throw std::invalid_argument("Choose an existing project parent folder."); }
    // create_directory is the reservation. Never reuse or overwrite another project.
    for (int i=1;i<=1000;++i) {
        auto path=parent/(i==1?name:name+"-"+std::to_string(i));
        std::error_code error;
        if (fs::create_directory(path,error)) { return path; }
        if (error && error!=std::errc::file_exists) { throw fs::filesystem_error("Cannot create a project",path,error); }
    }
    throw std::runtime_error("Choose a different folder for the project.");
}
void Build(Scene& scene,ProjectKind kind,bool bike,const fs::path& assets,const fs::path& garments) {
    switch (kind) {
    case ProjectKind::Camera: product::CameraScene{}.Build(scene); break;
    case ProjectKind::Robot: ProceduralScene{}.Initialize(scene); break;
    case ProjectKind::Connector: scene.SetUserKey(skinning::Build(scene),"connector.flex"); break;
    case ProjectKind::Survey: survey::Build(scene); break;
    case ProjectKind::Fitting: {
        const auto local=assets/"garments";
        fs::create_directory(local);
        // Only copy known catalog files. Never recursively import a user's folder.
        for (const auto& piece:GarmentCatalog()) {
            if (fs::is_regular_file(garments/piece.Filename)) {
                fs::copy_file(garments/piece.Filename,local/piece.Filename,fs::copy_options::skip_existing);
            }
        }
        fitting::Studio{}.BuildFromDirectory(scene,local);
        break;
    }
    case ProjectKind::Vehicle: vehicle::Display{}.Build(scene,bike,false); break;
#if MINVEX_EDITOR_SIMULATION
    case ProjectKind::Route: route::RouteScene{}.Build(scene); break;
#endif
#if MINVEX_EDITOR_PHYSICS
    case ProjectKind::Physics: physics_lab::Lab{}.Build(scene); break;
#endif
    default: throw std::runtime_error("This template needs an optional SDK module.");
    }
}
} // namespace

fs::path CreateProject(std::string_view key,const fs::path& parent,const fs::path& garmentDirectory) {
    const auto& entry=ProjectByKey(key);
    if (!Available(entry.Kind)) { throw std::invalid_argument(std::string("Enable ")+entry.Feature+" to use this template."); }
    if (entry.Kind==ProjectKind::Fitting && !fs::is_directory(garmentDirectory)) {
        throw std::invalid_argument("The fitting room requires the Minvex garment catalog.");
    }
    const std::string name(key);
    const auto root=NewFolder(fs::absolute(parent).lexically_normal(),name);
    try {
        const auto assets=root/"assets",scenes=root/"scenes";
        fs::create_directory(assets);
        fs::create_directory(scenes);
        Scene scene;
        Build(scene,entry.Kind,key=="bike",assets,garmentDirectory);
        SaveTemplateGeometry(scene,assets);
        if (entry.Kind==ProjectKind::Connector) {
            auto& player=scene.GetAnimation(scene.FindObjectByUserKey("connector.flex"));
            player.Play(0);
            player.Seek(.5);
            player.Pause();
        }
        scene.SetUserMetadata(scene.ObjectIds().front(),"minvex.template",name);
        const auto path=scenes/(name+".mvxscene.json");
        const auto result=SaveScene(scene,path);
        if (!result) { throw std::runtime_error(result.Error().Message+" "+result.Error().Hint); }
        return path;
    } catch (...) {
        // Only the directory exclusively reserved by this call is eligible.
        std::error_code ignored;
        fs::remove_all(root,ignored);
        throw;
    }
}
} // namespace lv::editor
