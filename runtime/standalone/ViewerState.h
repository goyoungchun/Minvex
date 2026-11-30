#pragma once

#include "CameraController.h"

#include <atomic>
#include <thread>

namespace lv::detail {

struct ViewerState {
    explicit ViewerState(ViewerOptions options) : Options(std::move(options)), AutoFrame(Options.AutoFrame) {
        Quality.Requested=Options.Quality;const auto expanded=ExpandQuality(Options.Quality);if (expanded) {Quality.RequestedSettings=expanded.Value();}
    }
    ViewerOptions Options;
    AssetRegistry Assets;
    Scene World;
    struct ArchivedAsset { AssetId Id; ModelHandle Embedded; };
    std::vector<ArchivedAsset> SceneLibrary;
    UiCanvas Ui;
    CameraController Controls;
    std::thread::id Owner = std::this_thread::get_id();
    std::atomic_bool Running{false}, CloseRequested{false};
    bool HasRun = false;
    bool AutoFrame;
    const ViewerInputEvent* DispatchingInput = nullptr;
    ViewerMouseButton PointerCapture = ViewerMouseButton::None;
    const ViewerRunOptions* ActiveRun = nullptr;
    int Width = 0, Height = 0;
    bool HasViewportSize = false;
    float UiLogicalWidth=0,UiLogicalHeight=0;
    QualityState Quality;
    std::function<Result<void>(const QualityProfile&)> ApplyQuality;
    std::function<void()> Invalidate;
    std::function<TelemetrySnapshot()> ReadTelemetry;
    std::optional<TelemetrySnapshot> LastTelemetry;
    DebugOptions Debug;
    DebugDraw DebugCommands;
    std::function<Result<void>(const DebugOptions&)> ApplyDebug;
    std::function<Result<void>(const DebugDraw&)> ApplyDebugDraw;
    std::function<RenderDebugInfo()> ReadDebug;
    std::unique_ptr<AssetLoader> Loader;
    std::unordered_map<AssetLoadId,ModelOptions> PendingModels;
    bool HotReload=false;
    AssetHotReload Watcher;
    struct Reload {AssetLoadId Job;ModelHandle Before;bool Again=false;};std::vector<Reload> Reloads;
    std::optional<Error> LastAssetError;
    std::array<float,2> LogicalSize() const {
        if (Running) {return {UiLogicalWidth,UiLogicalHeight};}
        return {static_cast<float>(HasViewportSize ? Width : Options.Width),
                static_cast<float>(HasViewportSize ? Height : Options.Height)};
    }
    float Aspect() const {
        return static_cast<float>(Width > 0 ? Width : Options.Width) / static_cast<float>(Height > 0 ? Height : Options.Height);
    }
};

Result<void> RunStandalone(Viewer& viewer, ViewerState& state, const ViewerRunOptions& options);
Error CurrentException(ErrorCode fallback, const char* hint);
bool GraphicsRuntimeAvailable() noexcept;

} // namespace lv::detail
