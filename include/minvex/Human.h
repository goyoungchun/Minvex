#pragma once

#include <minvex/Asset.h>

namespace lv {

enum class HumanPreset { Male, Female };

// Model-space centimeters and kilograms. Zero selects the preset-derived value.
struct HumanMeasurements {
    float HeightCm = 0, WeightKg = 0;
    float ChestCm = 0, WaistCm = 0, HipsCm = 0;
    float LegLengthCm = 0, ArmLengthCm = 0, TorsoLengthCm = 0, ShoulderWidthCm = 0;
    float ThighCm = 0, CalfCm = 0, UpperArmCm = 0, ForearmCm = 0;
    bool operator==(const HumanMeasurements&) const = default;
};

struct HumanBody {
    HumanPreset Preset;
    HumanMeasurements Requested;
    HumanMeasurements Measurements; // Resolved in the reference pose, before Scene transforms.
};

const char* HumanModelName(HumanPreset preset);

// CPU-only, immutable, rigged model in meters. Geometry is embedded; clips
// come from the configured local human animation pack when available.
// Invalid inputs and unsupported combinations throw std::invalid_argument.
ModelHandle MakeHumanModel(HumanPreset preset, const HumanMeasurements& measurements = {});

} // namespace lv
