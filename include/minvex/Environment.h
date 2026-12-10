#pragma once

#include <minvex/Math.h>
#include <minvex/Result.h>

#include <filesystem>
#include <memory>
#include <span>

namespace lv {

class EnvironmentMap;
using EnvironmentMapHandle = std::shared_ptr<const EnvironmentMap>;

// Copies and prefilters a 2:1 panorama of nonnegative linear RGB radiance.
// The first row is +Y, and -Z is the center. Width is 2..4096 pixels.
EnvironmentMapHandle MakeEnvironmentMap(int width, int height, std::span<const Vec3> radiance);
Result<EnvironmentMapHandle> LoadEnvironmentMap(const std::filesystem::path& path); // Radiance .hdr

struct EnvironmentLighting {
    EnvironmentMapHandle Map;
    float RotationRadians = 0; // World rotation about +Y.
    float Intensity = 1; // Linear multiplier in [0,16].
    bool Studio = false; // Built-in neutral studio with broad softboxes. Mutually exclusive with Map.
    bool Enabled() const noexcept { return Intensity > 0 && (Studio || Map); }
};

} // namespace lv
