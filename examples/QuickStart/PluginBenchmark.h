#pragma once
#include "../ExampleQuality.h"
#include <minvex/Viewer.h>
#include <stdexcept>
#include <string>

namespace plugin_benchmark {
inline constexpr unsigned Samples = 240, Frames = 30 + Samples;
inline constexpr double Step = 1. / minvex_examples::TargetFps;

inline void Configure(lv::ViewerOptions& options) {
    options.Quality = minvex_examples::Quality(lv::QualityPreset::Low);
    options.Width = 1280;
    options.Height = 720;
    options.HighDpi = false;
    options.EnableDefaultInput = false;
}

inline void Save(const lv::TelemetrySnapshot& snapshot, const std::filesystem::path& file) {
    const auto& q = snapshot.Quality;
    if (!q.Applied || !q.Effective || q.Requested.Base != lv::QualityPreset::Low ||
        q.Effective->TargetFps != minvex_examples::TargetFps || q.RenderWidth != 1280 || q.RenderHeight != 720 ||
        snapshot.Frames.SampleCount != Samples || snapshot.Frames.TotalRenderedFrames != Frames) {
        throw std::runtime_error("Expected 270 Low 1280x720 frames at target 60 FPS with 240 telemetry samples. Got " +
            std::to_string(snapshot.Frames.TotalRenderedFrames) + " frames, " + std::to_string(q.RenderWidth) +
            "x" + std::to_string(q.RenderHeight) + ", target " +
            std::to_string(q.Effective ? q.Effective->TargetFps : 0) + " FPS, " +
            std::to_string(snapshot.Frames.SampleCount) + " samples.");
    }
    const auto saved = lv::SaveTelemetry(snapshot,file);
    if (!saved) throw std::runtime_error(saved.Error().Message);
}
}
