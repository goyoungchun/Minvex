#pragma once
#include <cstdint>
#include <minvex/Scene.h>
#include "renderer/MaterialTextures.h"
namespace lv::detail {
inline void HashResourceIdentity(std::uint64_t& hash,const void* identity) noexcept {
    const auto value=reinterpret_cast<std::uintptr_t>(identity);
    for (int i=0;i<8;++i) {hash^=(static_cast<std::uint64_t>(value)>>(i*8))&255;hash*=1099511628211ull;}
}
inline void HashEnvironmentResources(std::uint64_t& hash,const EnvironmentLighting& light) noexcept {
    static constexpr char studio = 0;
    HashResourceIdentity(hash,light.Studio ? static_cast<const void*>(&studio) : light.Map.get());
}
inline void HashMaterialResources(std::uint64_t& hash,std::span<const RenderItem> items,
                                  const RenderSettings& settings,bool environment) {
    const auto integer=[&](std::uint64_t value) {for (int i=0;i<8;++i) {hash^=(value>>(i*8))&255;hash*=1099511628211ull;}};
    for (const auto& item:items) {
        if (!item.MaterialOverrides || item.MaterialOverrides->empty()) {continue;}
        for (std::size_t index=0;index<item.Model->Materials.size();++index) {
            const auto found=item.MaterialOverrides->find(index);
            if (found == item.MaterialOverrides->end()) {continue;}
            // Only active bindings affect residency. Animating the brightness of an
            // untextured lamp must not discard the entire frame history.
            const auto textures=SelectMaterialTextures(found->second,settings,environment);
            if (textures==SelectMaterialTextures(item.Model->Materials[index],settings,environment)) {continue;}
            integer(item.Object);integer(index);
            for (auto texture:{textures.Base,textures.Normal,textures.MetallicRoughness,textures.Emissive,textures.Occlusion}) {
                integer(texture ? *texture+1 : 0);
            }
        }
    }
}
}
