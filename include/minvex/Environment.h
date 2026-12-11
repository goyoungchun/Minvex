#pragma once

#include <minvex/Math.h>
#include <minvex/Result.h>

#include <array>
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

enum class AtmospherePreset { Day, GoldenHour, Night };
enum class CloudRenderMode { Auto, Skybox, Volumetric };

struct VolumetricCloudSettings {
    float Coverage = .52f; // Fraction in [0,1]. Zero disables cloud sampling.
    float Density = .85f; // Optical density multiplier in [0,3].
    float BaseHeightMeters = 1100; // Above the atmosphere's ground level, [40,15000].
    float ThicknessMeters = 1700; // [100,8000].
    float ScaleMeters = 2400; // Horizontal feature scale, [50,20000].
    std::array<float, 2> WindMetersPerSecond{4, 1}; // World X and Z, each in [-60,60].
    float TimeSeconds = 0; // Simulation phase in [0,86400] seconds.
    CloudRenderMode Mode = CloudRenderMode::Auto; // Low uses a skybox layer, Medium/High use volume sampling.
    bool Animate = true;
    float ShadowStrength = .75f; // Direct sunlight attenuation in [0,1].
};

struct AtmosphereSky {
    float GroundLevelMeters = 0; // Scene Y corresponding to sea level, [-1000000,1000000].
    float Haze = .24f; // Aerosol amount in [0,1].
    float Exposure = 1; // Background radiance multiplier in [.05,8].
    bool SunVisible = true; // The disc lies opposite Scene::Sun.Direction.
    bool MoonVisible = true;
    Vec3 MoonDirection{.35f, .4f, -.85f}; // World direction toward the Moon.
    float MoonAngularDiameterDegrees = .54f; // [.1,6].
    float MoonPhase = .83f; // Zero is new, one is full.
    float StarsIntensity = .7f; // Night sky only, [0,2].
    VolumetricCloudSettings Clouds;
    float ReflectionIntensity = 1; // PBR specular environment strength in [0,4]; zero uses the existing HDR environment.

    void Validate() const; // Throws std::invalid_argument for invalid values.
};

// A bounded horizontal water plane. Scene supports one plane.
struct WaterSurface {
    Vec3 Center{};
    std::array<float,2> HalfSizeMeters{25,25}; // World X/Z, [0.1,10000].
    Vec3 ShallowColor{.13f,.48f,.37f}; // Linear scattering colors, [0,1].
    Vec3 DeepColor{.012f,.09f,.115f};
    float ClarityMeters = 2.8f; // Extinction distance, [.1,100].
    float RippleStrength = .45f; // Surface-normal perturbation in [0,1].
    float TimeSeconds = 0; // Periodic animation phase in [0,1024].
    bool Animate = true;
    void Validate() const;
};

} // namespace lv
