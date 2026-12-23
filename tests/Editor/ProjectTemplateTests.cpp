#include "ProjectTemplates.h"
#include "../../src/core/FileRetry.h"
#include <minvex/EditorDocument.h>

#include <chrono>
#include <cstdio>
#include <stdexcept>

namespace {
namespace fs=std::filesystem;
using namespace lv;
using namespace lv::editor;
void Check(bool ok,const char* message) { if (!ok) { throw std::runtime_error(message); } }
void Require(Result<void> r) {
    if (!r) { throw std::runtime_error(r.Error().Message+" "+r.Error().Hint); }
}

void Exercise(const fs::path& dir,const fs::path& garments,std::string_view key,const char* lookup) {
    const auto file=CreateProject(key,dir,garments);
    const auto root=file.parent_path().parent_path();
    const auto moved=dir/("moved "+root.filename().string());
    std::error_code error;
    detail::RetryFileAccess([&] { fs::rename(root,moved,error); return error.value(); });
    Check(!error,"Cannot move the created project.");
    EditorDocument doc;
    Require(doc.Open(moved/"scenes"/file.filename()));
    const auto& scene=doc.GetScene();
    const auto object=scene.FindObjectByUserKey(lookup);
    Check(object!=NoObject,"Template lost its key object.");
    Check(scene.GetObject(scene.ObjectIds().front()).UserMetadata.at("minvex.template")==key,"Missing template identity.");
    for (const auto& asset:doc.Assets()) {
        auto path=fs::relative(asset->SourcePath,moved);
        Check(!path.empty() && *path.begin()=="assets" && fs::exists(asset->SourcePath),"External asset in project.");
    }
    const auto& model=scene.GetObject(object).Model;
    if (key=="skin") { Check(model && !model->Skins.empty() && model->Animations.size()==1,"Bend animation not preserved."); }
    if (key=="fitting") {
        Check(model && model->Garment && scene.GetClothSurface(object) && scene.FindObjectByUserKey("studio.a.body"),
              "Missing garment, cloth or reference wearer.");
    }
    if (key=="survey") { Check(model && model->Terrain && scene.GetWaterSurface().has_value(),"Lost terrain or water."); }
    if (key=="car" || key=="bike") {
        Check(bool(scene.FindObjectByUserKey("vehicle.wheel.3"))==(key=="car"),"Vehicle variant mismatch.");
    }
    Require(doc.RenameObject(object,"My test object"));
    Check(doc.IsDirty(),"Template is not editable.");
    Require(doc.Save(doc.Path()));
    EditorDocument reopened;
    Require(reopened.Open(doc.Path()));
    const auto& other=reopened.GetScene();
    Check(other.GetObject(other.FindObjectByUserKey(lookup)).Name=="My test object","Edit was not restored.");
    Check(other.Size()==scene.Size(),"Save/reopen changed the scene hierarchy.");
    std::printf("%s: %zu objects, %zu local assets\n",std::string(key).c_str(),scene.Size(),doc.Assets().size());
}
} // namespace

#ifdef _WIN32
int wmain(int argc,wchar_t** argv) try {
#else
int main(int argc,char** argv) try {
#endif
    Check(argc==3,"Expected a test directory and garment sources.");
    const auto dir=fs::absolute(argv[1])/std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    fs::create_directories(dir/"camera");
    constexpr std::array objects{"camera.glass","robot.payload","connector.flex","survey.terrain",
                                "studio.b.top","vehicle.chassis","route.carrier","lab.drop"};
    static_assert(ProjectTemplates.size()==objects.size());
    for (std::size_t i=0;i<objects.size();++i) {
        const auto& t=ProjectTemplates[i];
        if (Available(t.Kind)) { Exercise(dir,argv[2],t.Key,objects[i]); }
    }
    Exercise(dir,argv[2],"bike","vehicle.chassis");
    Check(fs::is_empty(dir/"camera"),"An existing project was overwritten.");
    bool rejected=false;
    try { CreateProject("../other",dir,argv[2]); } catch (const std::invalid_argument&) { rejected=true; }
    Check(rejected,"Unknown template accepted.");
    fs::create_directory(dir/"empty-catalog");
    rejected=false;
    try { CreateProject("fitting",dir,dir/"empty-catalog"); } catch (const std::exception&) { rejected=true; }
    Check(rejected && !fs::exists(dir/"fitting") && fs::exists(dir/"moved fitting"),
          "Failed generation must release only its own folder.");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr,"%s\n",error.what());
    return 1;
}
