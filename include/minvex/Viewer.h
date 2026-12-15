#pragma once

#include <minvex/Result.h>
#include <minvex/Scene.h>
#include <minvex/Quality.h>
#include <minvex/Telemetry.h>
#include <minvex/Debug.h>
#include <minvex/AssetLoading.h>
#include <minvex/Ui.h>

#include <functional>
#include <memory>

namespace lv {

namespace detail { struct ViewerState; }
class Viewer;

enum class ViewerInputType { MouseDown, MouseUp, MouseMove, Scroll, KeyDown, FocusLost, Resized, KeyUp, Character };
enum class ViewerMouseButton { None, Left, Right, Middle };
enum class ViewerKey {
    Unknown, Escape, F, Space, Tab, Enter, Backspace, Delete, A,
    Left, Right, Up, Down, B, C, D, E, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    Digit0, Digit1, Digit2, Digit3, Digit4, Digit5, Digit6, Digit7, Digit8, Digit9,
    Home, End, PageUp, PageDown, Insert
};

// Mouse deltas and viewport dimensions are in logical window pixels (HiDPI
// independent). FrameInfo uses actual framebuffer pixels instead.
struct ViewerInputEvent {
    ViewerInputType Type = ViewerInputType::MouseMove;
    ViewerMouseButton Button = ViewerMouseButton::None;
    ViewerKey Key = ViewerKey::Unknown;
    float DeltaX = 0, DeltaY = 0, ScrollY = 0;
    int Width = 0, Height = 0;
    bool Shift = false;
    bool Repeat = false;
    float X = 0, Y = 0; // Absolute logical pointer position for UI and scene picking.
    char32_t Character = 0; // Unicode code point for Character events.
    bool Shortcut = false; // Ctrl or Command modifier.
};

struct CameraControlOptions {
    float OrbitSpeed = 0.005f; // Radians per logical pixel.
    float PanSpeed = 1.0f;
    float ZoomSpeed = 0.15f;
    float MinimumDistance = 0.0001f;
    float MaximumDistance = 100'000'000.0f;
};

// Slot counts for the entire graphics session. Zero uses the backend default.
// Explicit counts must be in 1..65535. Set before constructing the Viewer.
struct ViewerGpuPoolOptions {
    int Buffers = 0, Images = 0, Samplers = 0, Shaders = 0, Pipelines = 0, Views = 0;
};

struct ViewerOptions {
    int Width = 1280, Height = 720;
    std::string Title = "Minvex Viewer"; // UTF-8, at most 126 bytes.
    bool HighDpi = true;
    bool VSync = true;
    bool EnableDefaultInput = true;
    bool AutoFrame = true;
    std::array<float, 4> ClearColor{0.035f, 0.045f, 0.065f, 1.0f};
    CameraControlOptions CameraControls;
    QualityProfile Quality=MakeDefaultQualityProfile();
    ViewerGpuPoolOptions GpuPools;
    bool AutoStudioLighting = true; // Apply the studio on the first GLB/glTF added to an empty Viewer.
};

struct ModelOptions {
    lv::Transform Transform;
    ObjectId Parent = NoObject;
    ImportSettings Import;
};

struct ViewerFrameInfo {
    std::uint64_t FrameNumber = 0; // Zero-based index of the upcoming frame.
    double DeltaTimeSeconds = 0;
    int FramebufferWidth = 0, FramebufferHeight = 0;
};

struct ViewerRunOptions {
    // Copied once at Run entry; callbacks may still capture mutable user state.
    // Zero runs until the window closes or RequestClose() is called.
    std::uint64_t FrameLimit = 0;
    // Runs before upload/draw. May mutate this Viewer's Scene or request exit.
    std::function<void(Viewer&, const ViewerFrameInfo&)> OnFrame;
    // Runs after UI handling except while the application owns a pointer gesture.
    // Return true to consume an event before the default controls.
    std::function<bool(Viewer&, const ViewerInputEvent&)> OnInput;
    bool AdvanceAnimations = true; // Advance before OnFrame; disable for manual Scene updates.
    bool AdvanceParticles = true; // Advance after OnFrame; disable for manual Scene updates.
    bool AdvanceCameraEffects = true; // Advance before OnFrame.
    bool AdvanceCloth = true; // Advance after OnFrame, using its updated pins and forces.
    // After submission of a newly rendered frame, before display or GPU completion.
    std::function<void()> OnSubmitted;
};

// Synchronous standalone facade. Construct/use on the owning thread, run on the
// application's main thread on macOS. RequestClose/IsRunning are thread-safe.
// One standalone event-loop session is supported per process; no ImGui required.
class Viewer final {
public:
    explicit Viewer(ViewerOptions options = {});
    ~Viewer();
    Viewer(const Viewer&) = delete;
    Viewer& operator=(const Viewer&) = delete;
    Viewer(Viewer&&) = delete;
    Viewer& operator=(Viewer&&) = delete;

    Result<ObjectId> AddModel(const std::filesystem::path& path, const ModelOptions& options = {});
    Result<void> RemoveModel(ObjectId id);
    Result<void> ReimportModel(ObjectId id); // Refresh the shared source asset across its Scene instances.
    // Owner-thread SceneIO. Open replaces the scene and asset registry together,
    // preserves the saved camera, remaps object IDs and invalidates pending loads on success.
    Result<void> OpenScene(const std::filesystem::path& path);
    Result<void> SaveScene(const std::filesystem::path& path) const;
    Result<AssetLoadId> AddModelAsync(const std::filesystem::path& path,const ModelOptions& options={});
    Result<AssetLoadSnapshot> GetAssetLoad(AssetLoadId id) const;
    Result<ObjectId> CommitModelLoad(AssetLoadId id); // Ready candidate only; owner-thread Scene publication/GPU upload next render.
    Result<void> CancelModelLoad(AssetLoadId id); // Cancels/forgets this Viewer's pending AddModel request.
    Result<void> SetHotReload(bool enabled);
    Result<std::size_t> PollHotReload(double now); // Also pumped by the native loop before FPS/On-Demand checks.
    Result<std::optional<Error>> GetAssetLoadError() const;
    Result<void> SetTransform(ObjectId id, const Transform& transform);
    Result<void> SetVisible(ObjectId id, bool visible);
    Result<void> SetMaterial(ObjectId id, std::size_t index, const MaterialAsset& material);
    Result<void> ResetMaterial(ObjectId id, std::size_t index);
    Result<void> SetMorphWeights(ObjectId id, JointId node, std::span<const float> weights);
    Result<void> ClearMorphWeights(ObjectId id, JointId node);
    Result<void> SetCamera(const Camera& camera); // Disables automatic framing.
    Result<void> SetCameraView(CameraView view); // Changes orientation about the current target.
    Result<void> SetLight(const DirectionalLight& light);
    Result<void> FrameScene();
    Result<void> FrameObject(ObjectId id); // Fits visible models in this subtree and disables scene-wide auto framing.
    Result<void> PlayAnimation(ObjectId id, std::size_t clip);
    Result<void> CrossFadeAnimation(ObjectId id, std::size_t clip, double durationSeconds = .3);
    Result<void> PlayBlendTree(ObjectId id, BlendTreeHandle tree, bool restart = true);
    Result<void> SetBlendParameter(ObjectId id, std::string_view name, float value);
    Result<void> SeekBlendTree(ObjectId id, double phase, AnimationSeekEvents events = AnimationSeekEvents::Silent);
    Result<void> SeekAnimation(ObjectId id, double seconds, AnimationSeekEvents events = AnimationSeekEvents::Silent);
    Result<void> SetAnimationEvents(ObjectId id, std::size_t clip, std::span<const AnimationEvent> events);
    Result<void> ResetAnimationEvents(ObjectId id, std::size_t clip);
    Result<std::vector<SceneAnimationEvent>> PollAnimationEvents();
    Result<std::size_t> DispatchAnimationEvents(std::function<void(const SceneAnimationEvent&)> callback);
    Result<void> ClearAnimationEventQueues();
    Result<void> SetAdditiveAnimation(ObjectId id, std::size_t clip, float weight = 1, const PoseAsset& reference = {}, std::span<const float> jointMask = {});
    Result<void> RestoreAdditiveAnimation(ObjectId id, const AdditiveAnimationState& state);
    Result<void> SetAdditiveWeight(ObjectId id, float weight);
    Result<void> SetAdditiveMask(ObjectId id, std::span<const float> jointMask);
    Result<void> SeekAdditive(ObjectId id, double seconds);
    Result<void> ClearAdditiveAnimation(ObjectId id);
    Result<void> PauseAnimation(ObjectId id);
    Result<void> StopAnimation(ObjectId id);
    Result<void> SetPose(ObjectId id, const PoseAsset& pose); // Manual override after animation.
    Result<void> ResetPose(ObjectId id);
    Result<void> ProcessInput(const ViewerInputEvent& event);
    // Request during the OnInput MouseDown for this button. Captured pointer events
    // bypass UI and camera controls through the matching MouseUp or FocusLost.
    Result<void> CapturePointer(ViewerMouseButton button);
    Result<void> ReleasePointer();
    Result<ViewerMouseButton> GetPointerCapture() const;
    Result<ScreenPoint> WorldToScreen(Vec3 world) const;
    Result<Vec3> ScreenToWorld(ScreenPoint point) const;
    Result<Ray> ScreenRay(float x, float y) const;
    // Closest visible model bounds at a top-left logical window position.
    // Returns NoObject for a miss; call in OnInput to honor UI consumption.
    Result<ObjectId> PickObject(float x, float y) const;
    Result<std::optional<SurfaceHit>> PickSurface(float x, float y, ObjectId object = NoObject) const;
    Result<void> SetQuality(const QualityProfile& profile);
    Result<QualityState> GetQuality() const;
    Result<QualityCapabilities> GetQualityCapabilities() const;
    Result<TelemetrySnapshot> GetTelemetry() const; // Live on owner thread; last snapshot retained after Run.
    Result<void> RequestRedraw(); // Invalidate on-demand rendering on the owner thread.
    Result<void> SetDebugOptions(const DebugOptions& options);
    Result<DebugOptions> GetDebugOptions() const;
    Result<void> SetDebugView(DebugView view);
    Result<void> SetShowSkeleton(bool show);
    Result<void> SetDebugDraw(const DebugDraw& commands); // Copies persistent world-space lines; empty clears.
    Result<RenderDebugInfo> GetRenderDebugInfo() const; // Active graphics session only; diagnostic values, no GPU ownership.

    // Advanced API: owner thread only, retaining Phase 2's exception contracts.
    Scene& GetScene() noexcept;
    const Scene& GetScene() const noexcept;
    UiCanvas& GetUi() noexcept;
    const UiCanvas& GetUi() const noexcept;

    Result<void> Run(const ViewerRunOptions& options = {});
    void RequestClose() noexcept; // No effect outside an active Run().
    bool IsRunning() const noexcept;

private:
    Result<void> Frame(ObjectId focus);
    std::unique_ptr<detail::ViewerState> state_;
};

} // namespace lv
