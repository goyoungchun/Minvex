#include "ProjectTemplates.h"
#include <minvex/Asset.h>
#include <json.hpp>

#include <bit>
#include <fstream>
#include <stdexcept>
#include <unordered_map>

namespace lv::editor {
namespace {
using Json=nlohmann::json;
namespace fs=std::filesystem;

// The studio builders create single-mesh procedural models. Store them as
// ordinary GLBs so a project is portable, reimportable and independent of
// the code that generated it. Imported garments and terrain use SceneIO.
class StudioGlb {
    Json root_={{"asset",{{"version","2.0"},{"generator","Minvex"}}},{"scene",0}};
    std::vector<std::uint8_t> bytes_;
    template<class T> void Append(const T& value) {
        static_assert(std::endian::native==std::endian::little && std::is_trivially_copyable_v<T>);
        const auto* p=reinterpret_cast<const std::uint8_t*>(&value);
        bytes_.insert(bytes_.end(),p,p+sizeof(T));
    }
    template<class Range,class Field>
    std::size_t FieldData(const Range& items,Field field,const char* type,int component=5126) {
        const auto offset=bytes_.size();
        for (const auto& item:items) { Append(field(item)); }
        auto& views=root_["bufferViews"];
        auto& accessors=root_["accessors"];
        views.push_back({{"buffer",0},{"byteOffset",offset},{"byteLength",bytes_.size()-offset}});
        accessors.push_back({{"bufferView",views.size()-1},{"componentType",component},{"type",type},{"count",items.size()}});
        return accessors.size()-1;
    }
    template<class Range>
    std::size_t Data(const Range& items,const char* type,int component=5126) {
        return FieldData(items,[](const auto& value)->const auto& { return value; },type,component);
    }
    void Mesh(const ModelAsset& model) {
        const auto& mesh=model.Meshes.front();
        Json primitives=Json::array();
        for (const auto& p:mesh.Primitives) {
            const auto& vertices=p.Geometry.Vertices;
            auto lo=vertices.front().Position,hi=lo;
            for (const auto& v:vertices) {
                for (int i=0;i<3;++i) {
                    lo[i]=std::min(lo[i],v.Position[i]);
                    hi[i]=std::max(hi[i],v.Position[i]);
                }
            }
            const auto position=FieldData(vertices,[](const Vertex& v){return v.Position;},"VEC3");
            root_["accessors"][position]["min"]=lo;
            root_["accessors"][position]["max"]=hi;
            Json attributes={{"POSITION",position}};
            attributes["NORMAL"]=FieldData(vertices,[](const Vertex& v){return v.Normal;},"VEC3");
            attributes["COLOR_0"]=FieldData(vertices,[](const Vertex& v){return v.Color;},"VEC4");
            if (p.HasSkinning) {
                attributes["JOINTS_0"]=FieldData(vertices,[](const Vertex& v){return v.Joints;},"VEC4",5123);
                attributes["WEIGHTS_0"]=FieldData(vertices,[](const Vertex& v){return v.Weights;},"VEC4");
            }
            primitives.push_back({{"attributes",attributes},{"material",p.MaterialIndex},
                                  {"indices",Data(p.Geometry.Indices,"SCALAR",5125)}});
        }
        root_["meshes"].push_back({{"name",mesh.Name},{"primitives",primitives}});
        bool unlit=false;
        for (const auto& mat:model.Materials) {
            Json material={{"name",mat.Name},{"doubleSided",mat.DoubleSided},
                           {"pbrMetallicRoughness",{{"baseColorFactor",mat.BaseColor},
                           {"roughnessFactor",mat.RoughnessFactor},{"metallicFactor",mat.MetallicFactor}}}};
            if (mat.Unlit || mat.Shading==ShadingModel::Unlit) {
                unlit=true;
                material["extensions"]["KHR_materials_unlit"]=Json::object();
            }
            if (mat.AlphaBlend) { material["alphaMode"]="BLEND"; }
            root_["materials"].push_back(std::move(material));
        }
        if (unlit) { root_["extensionsUsed"].push_back("KHR_materials_unlit"); }
    }
    void Rig(const ModelAsset& model) {
        Json roots=Json::array();
        auto& nodes=root_["nodes"];
        if (model.Nodes.empty()) {
            nodes.push_back({{"mesh",0}});
            roots.push_back(0);
        }
        for (const auto& n:model.Nodes) {
            const auto t=DecomposeTRS(n.LocalTransform);
            Json node={{"name",n.Name},{"translation",{t.Position.X,t.Position.Y,t.Position.Z}},
                       {"rotation",{t.Rotation.X,t.Rotation.Y,t.Rotation.Z,t.Rotation.W}},
                       {"scale",{t.Scale.X,t.Scale.Y,t.Scale.Z}}};
            if (n.MeshIndex) { node["mesh"]=*n.MeshIndex; }
            if (n.SkinIndex) { node["skin"]=*n.SkinIndex; }
            nodes.push_back(std::move(node));
        }
        for (std::size_t i=0;i<model.Nodes.size();++i) {
            if (const auto parent=model.Nodes[i].Parent) { nodes[*parent]["children"].push_back(i); }
            else { roots.push_back(i); }
        }
        root_["scenes"].push_back({{"nodes",roots}});
        for (const auto& skin:model.Skins) {
            const auto bind=FieldData(skin.InverseBindMatrices,[](const Mat4& m){return m.Elements;},"MAT4");
            root_["skins"].push_back({{"name",skin.Name},{"joints",skin.Joints},{"inverseBindMatrices",bind}});
        }
        for (const auto& clip:model.Animations) {
            Json animation={{"name",clip.Name}};
            for (const auto& track:clip.Tracks) {
                if (track.Path!=AnimationPath::Rotation) { throw std::invalid_argument("Expected a template rotation track."); }
                const auto time=Data(track.Times,"SCALAR");
                root_["accessors"][time]["min"]=Json::array({track.Times.front()});
                root_["accessors"][time]["max"]=Json::array({track.Times.back()});
                const auto output=Data(track.Values,"VEC4");
                animation["channels"].push_back({{"sampler",animation["samplers"].size()},
                    {"target",{{"node",track.Joint},{"path","rotation"}}}});
                animation["samplers"].push_back({{"input",time},{"output",output},
                    {"interpolation",track.Interpolation==AnimationInterpolation::Step ? "STEP":"LINEAR"}});
            }
            root_["animations"].push_back(std::move(animation));
        }
    }
public:
    void Write(const ModelAsset& model,const fs::path& path) {
        if (model.Meshes.size()!=1 || !model.Textures.empty() || model.Parts.size()!=1) {
            throw std::invalid_argument("Unsupported template mesh. Supply imported assets with their sources.");
        }
        Mesh(model);
        Rig(model);
        root_["buffers"].push_back({{"byteLength",bytes_.size()}});
        auto json=root_.dump();
        while (json.size()%4) { json+=' '; }
        const auto n=static_cast<std::uint32_t>(json.size()),m=static_cast<std::uint32_t>(bytes_.size());
        const std::uint32_t header[]={0x46546c67,2,28+n+m,n,0x4e4f534a},binary[]={m,0x004e4942};
        std::ofstream file(path,std::ios::binary);
        file.exceptions(std::ios::failbit|std::ios::badbit);
        file.write(reinterpret_cast<const char*>(header),sizeof(header));
        file.write(json.data(),n);
        file.write(reinterpret_cast<const char*>(binary),sizeof(binary));
        file.write(reinterpret_cast<const char*>(bytes_.data()),m);
        file.close();
    }
};
} // namespace

void SaveTemplateGeometry(Scene& scene,const std::filesystem::path& assets) {
    AssetRegistry registry;
    std::unordered_map<ModelHandle,ModelHandle> converted;
    for (const auto id:scene.ObjectIds()) {
        const auto& object=scene.GetObject(id);
        const auto model=object.Model;
        if (!model || model->Human || model->Terrain || model->Garment) { continue; }
        auto& replacement=converted[model];
        if (!replacement) {
            const auto file=assets/("part-"+std::to_string(converted.size())+".glb");
            StudioGlb{}.Write(*model,file);
            replacement=registry.LoadModel(file);
        }
        const auto overrides=object.MaterialOverrides;
        scene.SetModel(id,replacement);
        for (const auto& [slot,material]:overrides) { scene.SetMaterial(id,slot,material); }
    }
}
} // namespace lv::editor
