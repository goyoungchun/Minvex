#include "TestHarness.h"
#include <minvex/ModelComparison.h>

using namespace test;
using lv::PartChange;

namespace {
std::size_t Node(lv::ModelAsset& model,std::string name,std::optional<std::size_t> parent={}) {
    model.Nodes.push_back({.Name=std::move(name),.Parent=parent});
    return model.Nodes.size()-1;
}

void Part(lv::ModelAsset& model,std::string name,std::size_t parent,float x=0,std::string meshName={}) {
    const auto node=Node(model,std::move(name),parent);
    const auto mesh=model.Meshes.size();
    model.Meshes.push_back({std::move(meshName),{{lv::MakeCube()}}});
    model.Nodes[node].MeshIndex=mesh;
    model.Parts.push_back({mesh,lv::Mat4::Translation({x,0,0}),static_cast<lv::JointId>(node)});
}

const lv::ModelPartComparison& Find(const std::vector<lv::ModelPartComparison>& rows,std::string_view name) {
    const auto found=std::ranges::find_if(rows,[&](const auto& row){return row.Name==name;});
    if (found==rows.end()) { throw std::runtime_error("Comparison row is missing: "+std::string(name)); }
    return *found;
}

void ChangesAndReordering() {
    lv::ModelAsset before,after;
    before.Materials.resize(1);
    after.Materials.resize(2);
    after.Materials[1].RoughnessFactor=.4f;
    const auto a=Node(before,"assembly"),b=Node(after,"assembly");
    Part(before,"cover",a);
    Part(before,"bracket",a);
    Part(before,"obsolete",a);
    Part(before,"jig",a,1);
    Part(before,"fastener",a);
    Part(after,"fastener",b,0.00003f);
    Part(after,"jig",b,1.2f);
    Part(after,"new sensor",b);
    Part(after,"bracket",b);
    Part(after,"cover",b);
    after.Meshes[after.Parts[3].MeshIndex].Primitives[0].Geometry.Vertices[0].Position[0]+=.1f;
    after.Meshes[after.Parts[3].MeshIndex].Primitives[0].MaterialIndex=1;

    const auto rows=lv::CompareModelVersions(before,after).Value();
    Check(rows.size()==6 && rows[0].Name=="fastener","rows follow the current revision then append earlier unmatched parts");
    Check(Find(rows,"cover").Changes==PartChange::None && Find(rows,"cover").Before->Index==0 &&
        Find(rows,"cover").After->Index==4,"renumbered parts and meshes preserve node identity");
    Check(Find(rows,"jig").Changes==PartChange::Moved,"a changed reference transform is classified as moved");
    Check(Find(rows,"fastener").Changes==PartChange::None,"default tolerance suppresses small translation noise");
    Check(lv::HasPartChange(Find(rows,"bracket").Changes,PartChange::Mesh) &&
        lv::HasPartChange(Find(rows,"bracket").Changes,PartChange::Material),"mesh and material changes can coexist");
    Check(Find(rows,"new sensor").Changes==PartChange::Added && !Find(rows,"new sensor").Before &&
        Find(rows,"obsolete").Changes==PartChange::Removed && !Find(rows,"obsolete").After,"additions and removals are separate");
    Check(!lv::CompareModelVersions(before,after,{.PositionTolerance=-1}),"invalid tolerances are rejected");
}

void HierarchyAndDuplicateNames() {
    lv::ModelAsset before,after;
    before.Materials.resize(1);
    after.Materials.resize(1);
    const auto a=Node(before,"assembly"),b=Node(after,"assembly");
    const auto oldLeft=Node(before,"left",a),oldRight=Node(before,"right",a);
    const auto newLeft=Node(after,"left",b),newRight=Node(after,"renamed branch",b);
    Part(before,"bolt",oldLeft,1);
    Part(before,"bolt",oldRight,-1);
    Part(after,"bolt",newRight,-1.4f);
    Part(after,"bolt",newLeft,1);
    Part(before,"pin",a);
    Part(before,"pin",a);
    Part(after,"pin",b);
    Part(before,"",a,0,"named mesh");
    Part(after,"",b,1,"named mesh");
    Part(before,"",a);
    Part(after,"",b);
    const auto rows=lv::CompareModelVersions(before,after).Value();
    Check(rows[0].Before->Index==1 && rows[0].Changes==PartChange::Moved &&
        rows[1].Before->Index==0 && rows[1].Changes==PartChange::None,"paths disambiguate siblings and a unique remaining name survives reparenting");
    Check(std::ranges::count_if(rows,[](const auto& row){return row.Changes==PartChange::Unresolved;})==5,
        "indistinguishable duplicate names and entirely unnamed parts remain unresolved");
    Check(Find(rows,"named mesh").Changes==PartChange::Moved,"unique mesh names match anonymous nodes");
    auto removedBranch=after;
    removedBranch.Parts.erase(removedBranch.Parts.begin());
    const auto removed=lv::CompareModelVersions(before,removedBranch).Value();
    Check(std::ranges::any_of(removed,[](const auto& row){return row.Name=="bolt" && row.Changes==PartChange::Removed;}),
        "a used counterpart does not make a removed same-named part ambiguous");
}

void TexturesByValue() {
    lv::ModelAsset before;
    before.Materials.resize(1);
    before.Materials[0].BaseColorTexture=0;
    before.Images={{1,1,{20,30,40,255}},{1,1,{1,2,3,255}}};
    before.Textures={{0},{1}};
    Part(before,"painted",Node(before,"root"));
    auto after=before;
    std::swap(after.Images[0],after.Images[1]);
    after.Materials[0].BaseColorTexture=1;
    Check(lv::CompareModelVersions(before,after).Value().front().Changes==PartChange::None,
        "renumbering image and texture references keeps identical appearance matched");
    after.Images[1].Rgba[0]=90;
    Check(lv::CompareModelVersions(before,after).Value().front().Changes==PartChange::Material,
        "changed texture pixels are detected without geometry changes");
}
}

int main() {
    try {
        ChangesAndReordering();
        HierarchyAndDuplicateNames();
        TexturesByValue();
        const auto dir=std::filesystem::path(MINVEX_COMPARISON_ASSETS);
        lv::AssetRegistry assets;
        const auto before=assets.LoadModel(dir/"MaintenanceGearbox.glb");
        const auto after=assets.LoadModel(dir/"MaintenanceGearboxAlt.glb");
        const auto rows=lv::CompareModelVersions(*before,*after).Value();
        Check(rows.size()==8 && std::ranges::all_of(rows,[](const auto& row){return row.Before && row.After;}),
            "the real gearbox variants match all eight parts despite reordered nodes");
        Check(lv::HasPartChange(Find(rows,"driven_gear").Changes,PartChange::Moved),
            "the alternate gearbox reports its moved driven gear");
    } catch (const std::exception& error) {
        Check(false,error.what());
    }
    return Finish();
}
