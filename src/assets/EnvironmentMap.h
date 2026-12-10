#pragma once

#include <minvex/Environment.h>

#include <array>
#include <vector>

namespace lv {

class EnvironmentMap {
public:
    static constexpr int Width = 64, Height = 32, Levels = 7;
    static constexpr std::size_t Texels = 2731;
    static constexpr int DetailedWidth = 2*Width, DetailedHeight = 2*Height;
    static constexpr std::size_t DetailedBaseTexels = DetailedWidth*DetailedHeight;
    std::array<Vec3,9> Diffuse{};
    std::vector<Vec3> Specular; // Mip chain from 128x64 down to 1x1. Low skips the first mip.
};

namespace detail {
const EnvironmentMapHandle& StudioEnvironmentMap();
}

} // namespace lv
