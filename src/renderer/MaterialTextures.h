#pragma once
#include <minvex/Asset.h>
#include <minvex/Quality.h>

namespace lv::detail {
inline bool UsesEmission(const MaterialAsset& material) noexcept {
    const auto& color = material.EmissiveFactor;
    return material.EmissiveStrength > 0 && (color.X > 0 || color.Y > 0 || color.Z > 0);
}

struct MaterialTextures {
    std::optional<std::size_t> Base, Normal, MetallicRoughness, Emissive, Occlusion;
};

inline MaterialTextures SelectMaterialTextures(const MaterialAsset& material, const RenderSettings& settings) noexcept {
    MaterialTextures textures;
    textures.Base = material.BaseColorTexture;
    if (settings.Lighting == LightingMode::Advanced) {
        textures.Normal = material.NormalTexture;
        if (settings.Pbr && material.Shading == ShadingModel::Pbr && !material.Unlit) {
            textures.MetallicRoughness = material.MetallicRoughnessTexture;
            if (UsesEmission(material)) { textures.Emissive = material.EmissiveTexture; }
            if (material.OcclusionStrength > 0) { textures.Occlusion = material.OcclusionTexture; }
        }
    }
    return textures;
}
} // namespace lv::detail
