#pragma once

#include <minvex/Quality.h>
#include <algorithm>
#include <array>

namespace lv::detail {
inline std::array<int,2> WaterReflectionSize(int width,int height,TextureQuality quality) noexcept {
    const int percent=quality==TextureQuality::High ? 58 : quality==TextureQuality::Medium ? 44 : 34;
    return {std::max(1,width*percent/100),std::max(1,height*percent/100)};
}
inline std::uint64_t WaterTargetBytes(const RenderSettings& settings,int width,int height,bool depth) noexcept {
    const auto [rw,rh]=WaterReflectionSize(width,height,settings.Textures);
    const auto color=settings.PostProcessing ? 8u : 4u;
    return color*std::uint64_t(width)*height +
        std::uint64_t(rw)*rh*((color+4)*settings.MsaaSamples+(settings.MsaaSamples>1 ? color : 0))+
        (depth ? 4ull*((width+1)/2)*((height+1)/2) : 0);
}
}
