#pragma once
#include "../ExampleQuality.h"
#include <minvex/Viewer.h>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <string_view>

namespace plugin_benchmark {
inline constexpr unsigned Samples = 240;
#ifdef MINVEX_PROFILE_VIEWER
// Source-only profiling runs. Leave the normal SDK and short telemetry contract intact.
inline unsigned Frames = 30 + Samples;
inline int MeasuredTarget = minvex_examples::TargetFps;
#else
inline constexpr unsigned Frames = 30 + Samples;
inline constexpr int MeasuredTarget = minvex_examples::TargetFps;
#endif
inline constexpr double Step = 1. / minvex_examples::TargetFps;

inline void Configure(lv::ViewerOptions& options) {
    options.Quality = minvex_examples::Quality(lv::QualityPreset::Low);
    options.Width = 1280;
    options.Height = 720;
    options.HighDpi = false;
    options.EnableDefaultInput = false;
#ifdef MINVEX_PROFILE_VIEWER
#if defined(_MSC_VER)
    char value[32]{};
    std::size_t length=0;
    if (getenv_s(&length,value,sizeof(value),"MINVEX_VIEWER_PROBE")) {
        throw std::runtime_error("Invalid MINVEX_VIEWER_PROBE.");
    }
    const std::string_view probe=value;
#else
    const auto* value=std::getenv("MINVEX_VIEWER_PROBE");
    const std::string_view probe=value ? value : "";
#endif
    Frames=30+Samples;
    MeasuredTarget=minvex_examples::TargetFps;
    if (probe=="long") {
        Frames=120+61*minvex_examples::TargetFps;
    } else if (!probe.empty()) {
        if (probe!="uncapped" && probe!="no-vsync" && probe!="uncapped-no-vsync") {
            throw std::runtime_error("Unknown MINVEX_VIEWER_PROBE.");
        }
        options.VSync=probe=="uncapped";
        if (probe!="no-vsync") {
            MeasuredTarget=0;
            options.Quality.Overrides.TargetFps=0;
        }
    }
#endif
}

inline void Save(const lv::TelemetrySnapshot& snapshot, const std::filesystem::path& file) {
    const auto& q = snapshot.Quality;
    if (!q.Applied || !q.Effective || q.Requested.Base != lv::QualityPreset::Low ||
        q.Effective->TargetFps != MeasuredTarget || q.RenderWidth != 1280 || q.RenderHeight != 720 ||
        snapshot.Frames.SampleCount != Samples || snapshot.Frames.TotalRenderedFrames != Frames) {
        throw std::runtime_error("Unexpected benchmark frame count, target, quality or render size. Got " +
            std::to_string(snapshot.Frames.TotalRenderedFrames) + " frames, " + std::to_string(q.RenderWidth) +
            "x" + std::to_string(q.RenderHeight) + ", target " +
            std::to_string(q.Effective ? q.Effective->TargetFps : 0) + " FPS, " +
            std::to_string(snapshot.Frames.SampleCount) + " samples.");
    }
    const auto saved = lv::SaveTelemetry(snapshot,file);
    if (!saved) throw std::runtime_error(saved.Error().Message);
}
}
