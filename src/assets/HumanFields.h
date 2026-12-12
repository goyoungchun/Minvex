#pragma once

#include <minvex/Human.h>
#include <array>

namespace lv::detail {

// Reference-pose planes used when solving the chest, waist and hip circumferences.
std::array<float, 3> TorsoSectionHeights(const HumanBody& body);

struct HumanField {
    const char* Key;
    const char* Label;
    const char* Unit;
    float HumanMeasurements::* Value;
};

inline constexpr HumanField HumanFields[]{
    {"height", "Height", "cm", &HumanMeasurements::HeightCm},
    {"weight", "Weight", "kg", &HumanMeasurements::WeightKg},
    {"chest", "Chest circumference", "cm", &HumanMeasurements::ChestCm},
    {"waist", "Waist circumference", "cm", &HumanMeasurements::WaistCm},
    {"hips", "Hip circumference", "cm", &HumanMeasurements::HipsCm},
    {"legLength", "Leg length", "cm", &HumanMeasurements::LegLengthCm},
    {"armLength", "Arm length", "cm", &HumanMeasurements::ArmLengthCm},
    {"torsoLength", "Torso length", "cm", &HumanMeasurements::TorsoLengthCm},
    {"shoulderWidth", "Shoulder width", "cm", &HumanMeasurements::ShoulderWidthCm},
    {"thigh", "Thigh circumference", "cm", &HumanMeasurements::ThighCm},
    {"calf", "Calf circumference", "cm", &HumanMeasurements::CalfCm},
    {"upperArm", "Upper arm circumference", "cm", &HumanMeasurements::UpperArmCm},
    {"forearm", "Forearm circumference", "cm", &HumanMeasurements::ForearmCm},
};

} // namespace lv::detail
