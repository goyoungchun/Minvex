#pragma once
#include "SceneRenderer.h"
#include "GraphicsQuality.h"
#include <minvex/Telemetry.h>
#include <minvex/Ui.h>
#include <sokol_gfx.h>

namespace lv::detail {
class GraphicsTelemetry;
class DebugRenderer;
class UiRenderer;
class LocalShadowAtlas;
class CinematicPost;
class RenderSurface final {
public:
    RenderSurface();
    ~RenderSurface();
    Result<void> ApplyQuality(const QualityProfile& profile,const Scene& scene,int width,int height);
    Result<void> Resize(const Scene& scene,int width,int height);
    bool Render(const Scene& scene,double now,bool force=false,const std::array<float,4>& clear={.025f,.035f,.055f,1},bool bypassPacing=false);
    void Present(bool hasDepth = true) const; // In a native single-sample presentation pass.
    void Invalidate() noexcept {dirty_=true;}
    bool Due(double now) const;
    double SecondsUntilDue(double now) const;
    void ResetPacing() noexcept {scheduler_.Invalidate();}
    bool Applying() const noexcept {return applying_;}
    void RecordPoolExhaustion(unsigned item) noexcept;
    void Clear() noexcept;
    int Width() const noexcept {return state_.RenderWidth;}
    int Height() const noexcept {return state_.RenderHeight;}
    sg_view Texture() const noexcept;
    sg_image ColorImage() const noexcept;
    void SetUi(const UiCanvas* canvas,float scale=1);
    const QualityState& Quality() const noexcept {return state_;}
    SceneRenderStats Stats() const noexcept {return renderer_ ? renderer_->GetStats():SceneRenderStats{};}
    std::uint64_t RenderedFrames() const noexcept {return frames_;}
    TelemetrySnapshot Telemetry(double now);
    Result<void> SetDebugOptions(const DebugOptions& options);
    Result<void> SetDebugDraw(const DebugDraw& commands);
    const DebugOptions& Debug() const noexcept {return debug_;}
    RenderDebugInfo Inspect() const;
    sg_view InspectionTexture(int target) const noexcept; // 0 final, 1 resolved scene, 2 shadow.
    sg_sampler InspectionSampler(int target) const noexcept;
private:
    struct Targets;
    struct Presenter;
    struct Panorama;
    struct Atmosphere;
    struct SkyReflection;
    struct WaterRenderer;
    struct ShadowTargets;
    struct DebugPreview;
    std::unique_ptr<Targets> targets_;
    std::unique_ptr<CinematicPost> cinematicPost_;
    std::unique_ptr<UiRenderer> uiRenderer_;
    const UiCanvas* ui_=nullptr;
    std::uint64_t uiRevision_=0;
    float uiScale_=1;
    std::unique_ptr<Presenter> presenter_;
    std::unique_ptr<Panorama> panorama_;
    std::unique_ptr<Atmosphere> atmosphere_;
    std::unique_ptr<SkyReflection> skyReflection_;
    std::unique_ptr<WaterRenderer> water_;
    std::uint64_t lastWaterReflectionDraws_=0,lastWaterReflectionTriangles_=0;
    std::shared_ptr<MeshResourceCache> meshResources_;
    std::unique_ptr<SceneRenderer> renderer_;
    std::vector<ParticleEmitterDebugInfo> lastParticleDiagnostics_;
    std::vector<ObjectInstancingDebugInfo> lastInstancingDiagnostics_;
    UiFrameDebugInfo lastUiDiagnostics_;
    bool lastPanoramaDrawn_ = false;
    bool lastAtmosphereDrawn_ = false;
    bool lastSkyboxDrawn_ = false, lastSkyReflectionUpdated_ = false;
    char applyingPoolError_[128]{};
    std::unique_ptr<ShadowTargets> shadow_;
    std::unique_ptr<LocalShadowAtlas> localShadow_;
    std::unique_ptr<GraphicsTelemetry> telemetry_;
    std::unique_ptr<DebugRenderer> debugRenderer_;
    std::unique_ptr<DebugPreview> debugPreview_;
    DebugOptions debug_;
    DebugDraw debugDraw_;
    std::uint64_t debugLines_=0,debugCalls_=0;
    FrameMonitor frameMonitor_;
    std::optional<std::uint64_t> monitoredAssets_;
    std::optional<FrameStatistics> previousFrames_;
    std::string previousName_;
    QualityState state_;
    RenderScheduler scheduler_;
    int outputWidth_=0,outputHeight_=0,failedWidth_=-1,failedHeight_=-1;
    bool applying_=false,dirty_=true;
    std::uint64_t frames_=0;
    sg_view SceneTexture() const noexcept;
    Result<void> Fail(lv::Error error);
};
double RenderClockSeconds() noexcept;
}
