#pragma once
#include <minvex/Asset.h>
#include <minvex/Quality.h>
#include <minvex/Scene.h>
#include "assets/TerrainSurface.h"
#include <algorithm>
#include <bit>

namespace lv::detail {
inline constexpr std::uint64_t MeshFallbackTextureBytes = 8; // White 2D texture and neutral 2D array.
inline const TerrainSurface* TerrainSurfaceFor(const ModelAsset& asset) noexcept {
    if (!asset.Terrain || !asset.Terrain->Surface() ||
        asset.Textures.size()<FirstTerrainTileTexture+TerrainLayerCount) { return nullptr; }
    return &*asset.Terrain->Surface();
}

inline bool UsesEmission(const MaterialAsset& material) noexcept {
    const auto& color = material.EmissiveFactor;
    return material.EmissiveStrength > 0 && (color.X > 0 || color.Y > 0 || color.Z > 0);
}

struct MaterialTextures {
    std::optional<std::size_t> Base, Normal, MetallicRoughness, Emissive, Occlusion;
    bool operator==(const MaterialTextures&) const = default;
};

inline bool HasSkyReflections(const Scene& scene, const RenderSettings& settings) noexcept {
    const auto& sky = scene.GetAtmosphereSky();
    return settings.Lighting != LightingMode::Unlit && settings.MaxTextureSize >= 2 && sky && sky->ReflectionIntensity > 0;
}

inline bool HasEnvironmentLighting(const Scene& scene, const RenderSettings& settings) noexcept {
    return HasSkyReflections(scene,settings) ||
        (settings.Lighting != LightingMode::Unlit && scene.GetEnvironmentLighting().Enabled());
}

inline bool UsesSkyboxClouds(const VolumetricCloudSettings& clouds, const RenderSettings& settings) noexcept {
    return clouds.Mode == CloudRenderMode::Skybox ||
        (clouds.Mode == CloudRenderMode::Auto && settings.Textures == TextureQuality::Low);
}

inline int SkyReflectionWidth(const RenderSettings& settings) noexcept {
    const int requested = settings.Textures == TextureQuality::Low ? 128 : settings.Textures == TextureQuality::High ? 512 : 256;
    return static_cast<int>(std::bit_floor(static_cast<unsigned>(std::min(requested,settings.MaxTextureSize))));
}

inline bool SkyReflectionHdr(const RenderSettings& settings, const QualityCapabilities& caps) noexcept {
    return settings.Textures != TextureQuality::Low && caps.HdrPostProcessing;
}

inline std::uint64_t SkyReflectionBytes(int width, bool hdr) noexcept {
    std::uint64_t texels=0;
    for (int w=width;w>=2;w/=2) { texels+=std::uint64_t(w)*(w/2); }
    return 2*texels*(hdr ? 8 : 4);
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
