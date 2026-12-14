#pragma once
#include <minvex/Quality.h>

namespace minvex_examples {
inline constexpr int TargetFps = 60;

// Apply after choosing the preset. In particular, SDK Low normally targets 30.
inline lv::QualityProfile Quality(lv::QualityPreset preset) {
    auto profile = lv::MakeQualityProfile(preset);
    profile.Overrides.TargetFps = TargetFps;
    return profile;
}
}
