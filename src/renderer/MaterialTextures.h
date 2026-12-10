#pragma once
#include <minvex/Asset.h>
#include <minvex/Quality.h>
#include <minvex/Scene.h>

namespace lv::detail {
inline bool UsesEmission(const MaterialAsset& material) noexcept {
    const auto& color = material.EmissiveFactor;
    return material.EmissiveStrength > 0 && (color.X > 0 || color.Y > 0 || color.Z > 0);
}

struct MaterialTextures {
    std::optional<std::size_t> Base, Normal, MetallicRoughness, Emissive, Occlusion;
};

inline bool HasEnvironmentLighting(const Scene& scene, const RenderSettings& settings) noexcept {
    return settings.Lighting != LightingMode::Unlit && scene.GetEnvironmentLighting().Enabled();
}

inline bool UsesPbrMaterial(const MaterialAsset& material) noexcept {
    return material.Shading == ShadingModel::Pbr && !material.Unlit;
}

inline MaterialTextures SelectMaterialTextures(const MaterialAsset& material, const RenderSettings& settings,
                                               bool environment = false) noexcept {
    MaterialTextures textures;
    textures.Base = material.BaseColorTexture;
    if (settings.Lighting == LightingMode::Advanced) {
        textures.Normal = material.NormalTexture;
    }
    if (UsesPbrMaterial(material)) {
        if (environment || settings.Pbr) { textures.MetallicRoughness = material.MetallicRoughnessTexture; }
        if (settings.Pbr) {
            if (UsesEmission(material)) { textures.Emissive = material.EmissiveTexture; }
            if (material.OcclusionStrength > 0) { textures.Occlusion = material.OcclusionTexture; }
        } else if (environment && material.OcclusionStrength > 0 && material.OcclusionTexture == textures.MetallicRoughness) {
            textures.Occlusion = material.OcclusionTexture;
        }
    }
    return textures;
}
} // namespace lv::detail
