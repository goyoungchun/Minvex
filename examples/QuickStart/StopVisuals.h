#pragma once
#include "Studio.h"
#include <filesystem>
#include <string_view>

namespace lab {
// Cumulative appearances. Rendering quality and the simulation clock belong to
// the host and are deliberately independent of these choices.
enum class StopLook { A, B, C, D };

inline std::filesystem::path DefaultStopPack() {
    return std::filesystem::path(__FILE__).parent_path()/"stop"/"surfaces.glb";
}

// This pack replaces only the three sets of plain boxes omitted by Streets
// and Signals. Check the geometry contract before modifying the scene. The
// importer also checks required extensions and nonzero TEXCOORD_0 bindings.
inline lv::ModelHandle CheckStopPack(const std::filesystem::path& path) {
    lv::ImportSettings settings;
    settings.MaxFileBytes=8*1024*1024;
    settings.MaxResourceBytes=32*1024*1024;
    settings.MaxImageDimension=1024;
    settings.MaxVertices=2048;
    settings.MaxIndices=4096;
    settings.MaxNodes=1;
    auto model=lv::ImporterRegistry{}.Import(path,settings);
    if (model->Format!=lv::AssetFormat::Gltf || !model->MissingDependencies.empty() ||
        !model->Warnings.empty() || model->Nodes.size()!=1 || model->Parts.size()!=1 ||
        model->Nodes.front().Name!="street.surfaces" || model->Meshes.size()!=1 ||
        model->Meshes.front().Primitives.size()!=3 ||
        model->Parts.front().Transform.Elements!=lv::Mat4::Identity().Elements)
        throw std::runtime_error("Expected a complete street.surfaces GLB at the junction origin.");
    struct Surface {
        std::string_view key;
        std::size_t boxes;
        float yTop;
        float edge;
    };
    constexpr Surface expected[]={{"asphalt",1,-.005f,54},{"sidewalk",16,.112f,53.735f},{"busLane",4,.012f,15.51f}};
    for (std::size_t i=0;i<3;++i) {
        const auto& spec=expected[i];
        const auto& part=model->Meshes.front().Primitives[i];
        const auto& finish=model->Materials.at(part.MaterialIndex);
        if (finish.Name!=spec.key || finish.Shading!=lv::ShadingModel::Pbr ||
            !finish.BaseColorTexture || !finish.NormalTexture || !finish.MetallicRoughnessTexture ||
            finish.NormalScale==0 || finish.RoughnessFactor==0)
            throw std::runtime_error("Missing required stop PBR maps for "+std::string(spec.key));
        const auto& mesh=part.Geometry;
        if (mesh.Vertices.size()!=24*spec.boxes || mesh.Indices.size()!=36*spec.boxes)
            throw std::runtime_error("Unexpected stop surface geometry for "+std::string(spec.key));
        float edge=0,top=-1;
        for (const auto& v:mesh.Vertices) {
            edge=std::max({edge,std::abs(v.Position[0]),std::abs(v.Position[2])});
            top=std::max(top,v.Position[1]);
        }
        if (std::abs(top-spec.yTop)>.0001f || std::abs(edge-spec.edge)>.0001f)
            throw std::runtime_error("Stop surface extent or elevation differs from the metre-scale Y-up scene.");
        for (std::size_t j=0;j<mesh.Indices.size();j+=3) {
            const auto& a=mesh.Vertices[mesh.Indices[j]].TexCoord;
            const auto& b=mesh.Vertices[mesh.Indices[j+1]].TexCoord;
            const auto& c=mesh.Vertices[mesh.Indices[j+2]].TexCoord;
            if (std::abs((b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0]))<1e-8f)
                throw std::runtime_error("Degenerate stop surface UVs for "+std::string(spec.key));
        }
    }
    return model;
}
} // namespace lab
