#include "TestHarness.h"
#include <minvex/Viewer.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>
#if defined(_WIN32)
#include "NativeCadence.h"
#include <sokol_app.h>
#include <sokol_gfx.h>
#include <windows.h>
#undef GetObject
#endif

using namespace test;
namespace {
void Require(const lv::Result<void>& result) { if (!result) { throw std::runtime_error(result.Error().Message); } }
bool Same(lv::Vec3 a, lv::Vec3 b) { return Near(a.X,b.X) && Near(a.Y,b.Y) && Near(a.Z,b.Z); }

#if defined(_WIN32)
void CheckNativeCadence() {
    lv::detail::NativeCadence ticks;
    double now=0;
    ticks.Observe(now);
    for (int i=0;i<8;++i) {ticks.Observe(now+=1./60);}
    for (int i=0;i<12;++i) {
        // A 4 ms return still leaves about 12 ms before the next scene is due.
        Check(ticks.Observe(now+=.004)>.012,"early VSync wake waits for the scene instead of blitting");
        ticks.Observe(now+=.0127);
        ticks.Observe(now+=.0333);
        ticks.Observe(now+=1./60);
    }
    for (int hz:{120,144,30}) {
        for (int i=0;i<8;++i) {ticks.Observe(now+=1./hz);}
        Check(std::abs(ticks.Observe(now+=1./hz)-1./hz)<1e-6,"estimate follows refresh changes");
    }
    Check(std::abs(ticks.Observe(now+1)-1./60)<1e-6,"resume discards stale refresh history");
}

int CheckViewerRate(int target) {
    lv::ViewerOptions options;
    options.Quality=lv::MakeQualityProfile(lv::QualityPreset::Low);
    options.Quality.Overrides.TargetFps=target;
    options.VSync=false;
    lv::Viewer viewer(options);
    Check(bool(viewer.AddModel(Fixture("SharedBox.glb"))),"pacing fixture loads");
    lv::ViewerRunOptions run;
    run.FrameLimit=16;
    double elapsed=0;
    std::uint64_t callbacks=0;
    run.OnFrame=[&](auto& v,const lv::ViewerFrameInfo& frame) {
        if (!callbacks) {
            const auto state=v.GetQuality();
            Check(state && state.Value().Effective && state.Value().Effective->TargetFps==target,
                  "Viewer preserves the requested rate without VSync");
        } else {
            elapsed+=frame.DeltaTimeSeconds;
        }
        Check(frame.FrameNumber==callbacks++,"cached ticks never advance the frame number");
    };
    const auto result=viewer.Run(run);
    Check(result && callbacks==run.FrameLimit,"rate check completes a full frame sequence");
    if (target) {Check(elapsed>=.49,"30 FPS does not run 15 updates ahead of their deadlines");}
    std::printf("Target %d: %llu callbacks, %.3f ms of elapsed updates\n",target,callbacks,elapsed*1000);
    return Finish();
}
#endif

int CheckResourcePools() {
    auto low = lv::MakeQualityProfile(lv::QualityPreset::Low);
    low.Overrides.TargetFps = 0;
    lv::ViewerOptions options;
    options.Width = 320;
    options.Height = 180;
    options.Quality = low;
    options.GpuPools.Buffers = 340;
    options.GpuPools.Shaders = 12;
    options.GpuPools.Pipelines = 32;
    lv::Viewer viewer(options);
    lv::ModelAsset equipment;
    equipment.Meshes.push_back({"Equipment", {{lv::MakeCube(), 0, false}, {lv::MakeCube(), 1, false}}});
    equipment.Parts.push_back({0});
    equipment.Materials.resize(2);
    equipment.Materials[1].DoubleSided = true;
    equipment.ModelBounds = {{-.5f,-.5f,-.5f},{.5f,.5f,.5f}};
    auto& scene = viewer.GetScene();
    for (int i = 0; i < 40; ++i) {
        lv::Transform transform;
        transform.Position = {static_cast<float>(i % 8) * 2, static_cast<float>(i / 8) * 2, 0};
        scene.AddModel(std::make_shared<lv::ModelAsset>(equipment), transform);
    }
    lv::ViewerRunOptions run;
    run.FrameLimit = 5;
    run.OnFrame = [&](lv::Viewer& v, const lv::ViewerFrameInfo& frame) {
        auto alternate = low;
        alternate.Overrides.Shadow = lv::ShadowMode::Basic;
        alternate.Overrides.MsaaSamples = 4;
        alternate.Overrides.PostProcessing = true;
        alternate.AllowFallback = true;
        if (frame.FrameNumber == 0) {
            std::vector<lv::ObjectId> extra;
            for (int i = 0; i < 6; ++i) { extra.push_back(scene.AddModel(std::make_shared<lv::ModelAsset>(equipment))); }
            // Replacing the renderer used to duplicate 160 live buffers. The
            // 46-model scene itself needs only 184, so this switch must fit.
            Require(v.SetQuality(alternate));
            const auto shared = v.GetRenderDebugInfo().Value().GpuPools.Buffers;
            Check(shared.Used == 184 && shared.Peak == 184 && shared.Capacity == 340,
                  "quality changes reuse resident mesh buffers within the configured pool");
            Require(v.SetQuality(low));
            // 86 distinct models require 344 buffers even with full sharing.
            for (int i = 0; i < 40; ++i) { extra.push_back(scene.AddModel(std::make_shared<lv::ModelAsset>(equipment))); }
            const auto failed = v.SetQuality(alternate);
            Check(!failed && failed.Error().Code == lv::ErrorCode::InsufficientResource &&
                failed.Error().Message.find("340/340") != std::string::npos &&
                v.GetQuality().Value().Requested == low, "quality failure retains the previous configuration and reports the configured pool count");
            const auto restored = v.GetRenderDebugInfo().Value().GpuPools.Buffers;
            Check(restored.Used == shared.Used && restored.Peak == 340,
                  "failed switch releases only the candidate's extra buffers");
            for (auto id : extra) { scene.RemoveObject(id); }
        } else {
            const auto debug = v.GetRenderDebugInfo().Value();
            const auto count = [&](lv::DebugResourceKind kind) {
                return std::ranges::count(debug.Resources, kind, &lv::DebugResource::Kind);
            };
            Check(debug.RenderedFrames == frame.FrameNumber && count(lv::DebugResourceKind::Buffer) >= 160 &&
                count(lv::DebugResourceKind::Shader) <= 4 && count(lv::DebugResourceKind::Pipeline) < 32,
                "80 resident primitives render with shared shader and pipeline slots after each transition");
            if (frame.FrameNumber < 4) {
                const auto& next = frame.FrameNumber == 2 ? low : alternate;
                Require(v.SetQuality(next));
                Check(v.GetQuality().Value().Requested == next, "quality can change with the whole scene resident");
            }
        }
    };
    const auto result = viewer.Run(run);
    Check(bool(result), result ? "viewer renders the large scene" : result.Error().Message.c_str());
    return Finish();
}
}

int main(int argc, char* argv[]) {
    if (argc != 2) { return 2; }
    const std::string mode(argv[1]);
    if (mode == "resource-pools") { return CheckResourcePools(); }
#if defined(_WIN32)
    if (mode=="pacing-30" || mode=="pacing-unlimited") {return CheckViewerRate(mode=="pacing-30" ? 30:0);}
#endif
    const bool animated = mode == "animation" || mode == "animation-manual";
    lv::ViewerOptions viewerOptions;
#if defined(_WIN32)
    std::uint64_t commits=0;
    std::uint64_t inputEvents=0;
    unsigned delivered=0;
    constexpr unsigned messageCount=48;
    std::jthread messages;
    const bool pointer=mode=="pacing-input";
    const bool pacing=pointer || mode=="pacing" || mode=="pacing-vsync";
    if (mode=="pacing-vsync") {CheckNativeCadence();}
    using Clock=std::chrono::steady_clock;
    std::atomic<Clock::time_point> sent{};
    double latencyMs=-1;
    if (pacing) {
        viewerOptions.VSync=mode=="pacing-vsync";
        viewerOptions.Quality=lv::MakeQualityProfile(lv::QualityPreset::Low);
        viewerOptions.Quality.Overrides.TargetFps=5;
    }
#endif
    lv::Viewer viewer(viewerOptions);
    lv::Viewer nested;
    lv::ObjectId modelId = 0;
    if (mode != "empty") {
        const auto model = viewer.AddModel(Fixture(animated ? "AnimatedRibbon.gltf" : "SharedBox.glb"));
        if (!model) { Check(false,model.Error().Message.c_str()); return Finish(); }
        modelId = model.Value();
    }
    if (animated) { Require(viewer.PlayAnimation(modelId,0)); viewer.GetScene().GetAnimation(modelId).Seek(.5); }
    std::uint64_t callbacks = 0;
    bool consume = false, throwInput = false, recursive = false;
    lv::ViewerRunOptions options;
    options.FrameLimit = 3;
#if defined(_WIN32)
    // Allow for coarse Windows sleep granularity on the input producer.
    if (pointer) {
        options.FrameLimit=6;
        // Exercise the 5 FPS wait after swapchain startup, not the first
        // DXGI Present, which runs outside Minvex's message pump.
        options.OnSubmitted=[&] {
            if (callbacks!=2) {return;}
            const auto window=static_cast<HWND>(const_cast<void*>(sapp_win32_get_hwnd()));
            messages=std::jthread([window,&delivered,&sent] {
                std::this_thread::sleep_for(std::chrono::milliseconds(40));
                const auto start=Clock::now();
                sent.store(start);
                for (;delivered<messageCount;++delivered) {
                    // Do not accumulate coarse Windows timer rounding on every move.
                    std::this_thread::sleep_until(start+std::chrono::milliseconds(3*delivered));
                    if (!PostMessageW(window,WM_MOUSEMOVE,0,MAKELPARAM(100+delivered,80))) {break;}
                }
            });
        };
    }
#endif
    if (mode == "telemetry") {options.FrameLimit=80;}
    options.AdvanceAnimations = mode != "animation-manual";
    double expectedTime = .5;
    options.OnInput = [&](lv::Viewer& v, const lv::ViewerInputEvent& event) {
#if defined(_WIN32)
        ++inputEvents;
        if (pointer && event.Type==lv::ViewerInputType::MouseMove && latencyMs<0) {
            const auto start=sent.load();
            if (start!=Clock::time_point{}) {
                latencyMs=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
            }
        }
#endif
        if (recursive && event.Key == lv::ViewerKey::Space) {
            const auto reentered = v.ProcessInput(event);
            Check(!reentered && reentered.Error().Code == lv::ErrorCode::InvalidState,"recursive input is rejected without stack overflow");
            return true;
        }
        if (throwInput && event.Type == lv::ViewerInputType::Scroll) { throw std::runtime_error("expected input failure"); }
        return consume;
    };
    options.OnFrame = [&](lv::Viewer& v, const lv::ViewerFrameInfo& info) {
#if defined(_WIN32)
        if (pacing && info.FrameNumber == 0) {
            Check(sg_add_commit_listener({[](void* data) {++*static_cast<std::uint64_t*>(data);},&commits}),
                "watch D3D11 swapchain submissions across FPS-capped callbacks");
            if (mode == "pacing") {
                // Synchronous window queries must not each submit a cached frame.
                const auto window = static_cast<HWND>(const_cast<void*>(sapp_win32_get_hwnd()));
                messages = std::jthread([window,&delivered] {
                    for (; delivered < messageCount; ++delivered) {
                        if (!SendMessageTimeoutW(window,WM_NULL,0,0,SMTO_BLOCK,1000,nullptr)) { break; }
                    }
                });
            }
        }
#endif
        Check(v.IsRunning(),"OnFrame runs while Viewer owns the native loop");
        Check(info.FrameNumber == callbacks && info.FramebufferWidth > 0 && info.FramebufferHeight > 0 &&
            std::isfinite(info.DeltaTimeSeconds) && info.DeltaTimeSeconds >= 0,"frame callback receives valid framebuffer/timing information");
        ++callbacks;
        if (mode == "telemetry") {
            auto t=v.GetTelemetry();Check(t && t.Value().Live && t.Value().Hardware.ActiveGraphicsDevice && !t.Value().Hardware.GpuName.empty() && !t.Value().Hardware.Formats.empty(),"live telemetry identifies the actual graphics device and relevant format support");
            if (info.FrameNumber == 1) {Require(v.SetDebugView(lv::DebugView::Wireframe));}
            if (info.FrameNumber == 2) {const auto debug=v.GetRenderDebugInfo();Check(debug && debug.Value().Live && debug.Value().LineCount>0 && t.Value().Frames.DebugRendering,"Viewer public debug API drives real wireframe rendering and inspection");Require(v.SetDebugView(lv::DebugView::Lit));}
            if (info.FrameNumber == 20) {
                const auto& s=t.Value();Check(s.Frames.SampleCount > 0 && s.Frames.DrawCalls > 0 && s.Frames.Triangles > 0 && s.Frames.AverageCpuMs.Value,"actual rendered frames expose timing and draw/triangle counters");
                auto estimate=lv::EstimateQualityResources(s.Quality.Requested,s.Quality.Capabilities,v.GetScene(),info.FramebufferWidth,info.FramebufferHeight);
                Check(estimate && estimate.Value().Cost.TotalBytes == s.Resident.TotalBytes && estimate.Value().Cost.TextureBytes == s.Resident.TextureBytes,"public estimate matches resident renderer logical allocation accounting");
                Check(!s.System.GpuMemoryUsage.Value || s.System.GpuMemoryUsage.Status == lv::MetricStatus::Measured,"native memory availability is explicit rather than fabricated");
            }
            if (info.FrameNumber == 25) {const auto old=v.GetScene().GetObject(modelId).Model;v.GetScene().ReplaceModel(old,std::make_shared<lv::ModelAsset>(*old));}
            if (info.FrameNumber == 26) {Check(t.Value().Frames.SampleCount == 1 && t.Value().Frames.GpuSampleCount == 0,"replacing resident scene assets starts fresh evidence and discards the in-flight old generation");}
            if (info.FrameNumber == 35) {const auto& f=t.Value().Frames;Check(f.GpuFrameMs.Status == lv::MetricStatus::Unsupported || (f.GpuSampleCount > 0 && f.GpuSampleCount <= f.TotalRenderedFrames && f.AverageGpuMs.Value && f.P95GpuMs.Value && f.LastGpuSampleAtSeconds && *f.LastGpuSampleAtSeconds <= f.CapturedAtSeconds),"native asynchronous GPU results populate bounded statistics with submission timestamps");}
            if (info.FrameNumber == 40) {auto p=lv::MakeQualityProfile(lv::QualityPreset::Low);Require(v.SetQuality(p));auto changed=v.GetTelemetry();Check(changed && changed.Value().PreviousQualityFrames && changed.Value().Frames.SampleCount == 0 && changed.Value().Frames.GpuSampleCount == 0,"successful quality change retains before history and resets CPU/GPU windows without old pending results");}
        }
        if (mode == "quality") {
            auto caps=v.GetQualityCapabilities();Check(caps && caps.Value().GraphicsAvailable,"Viewer exposes active graphics capabilities");
            if (info.FrameNumber == 0) {
                auto low=lv::MakeQualityProfile(lv::QualityPreset::Low);low.Overrides.ResolutionScale=.5f;low.Overrides.Shadow=lv::ShadowMode::Pcss;low.Overrides.ShadowSourceAngle=2.f;Require(v.SetQuality(low));
                auto state=v.GetQuality();Check(state && state.Value().Applied && state.Value().RenderWidth <= info.FramebufferWidth/2 && state.Value().Effective->TargetFps == 30 && state.Value().Effective->Shadow == lv::ShadowMode::Pcss,"SetQuality applies Custom PCSS with Low resolution and pacing inside OnFrame");
                auto invalid=low;invalid.Overrides.ShadowBlockerSamples=0;Check(!v.SetQuality(invalid) && v.GetQuality().Value().Requested == low,"runtime quality failure retains prior requested/effective settings");
            }
            if (info.FrameNumber == 1) {
                auto high=lv::MakeQualityProfile(lv::QualityPreset::High);high.AllowFallback=true;Require(v.SetQuality(high));
                Check(v.GetQuality().Value().Requested.Base == lv::QualityPreset::High && v.GetQuality().Value().Applied,"runtime can raise quality without reopening window");Require(v.RequestRedraw());
            }
        }
        if (animated) {
            if (mode == "animation") { expectedTime += info.DeltaTimeSeconds; }
            Check(std::abs(v.GetScene().GetAnimation(modelId).Time()-expectedTime) < 0.000001,"runtime advances animation before OnFrame, or leaves it to manual updates");
            if (mode == "animation-manual") { v.GetScene().UpdateAnimations(.125); expectedTime += .125; }
        }
        if (mode == "callback-error") { throw std::runtime_error("expected frame failure"); }
        if (mode == "render-error") { v.GetScene().MainCamera.Target = v.GetScene().MainCamera.Position; return; }
        if (mode == "normal" && info.FrameNumber == 0) {
            options.FrameLimit = 1; // Run must use its original options snapshot.
            const auto self = v.Run();
            Check(!self && self.Error().Code == lv::ErrorCode::InvalidState,"reentrant Run returns InvalidState");
            const auto second = nested.Run();
            Check(!second && second.Error().Code == lv::ErrorCode::InvalidState,"another Viewer cannot take over the active Sokol context");
        }
        if (mode == "normal" && info.FrameNumber == 1) {
            lv::ModelOptions placed; placed.Transform.Position.X = 2;
            const auto model = v.AddModel(Fixture("SharedBox.glb"),placed);
            Check(model.HasValue() && v.GetScene().Size() == 2,"OnFrame may add a shared model before resource upload");
            Require(v.SetVisible(modelId,false));
            Require(v.FrameScene());
        }
        if (mode == "input" && info.FrameNumber == 0) {
            lv::ViewerInputEvent event;
            event.Type = lv::ViewerInputType::MouseDown; event.Button = lv::ViewerMouseButton::Left;
            Require(v.ProcessInput(event));
            event.Type = lv::ViewerInputType::MouseMove; event.DeltaX = 40;
            const auto camera = v.GetScene().MainCamera;
            consume = true; Require(v.ProcessInput(event)); consume = false;
            Check(Same(camera.Position,v.GetScene().MainCamera.Position),"OnInput can consume an event before default orbit");
            Require(v.ProcessInput(event));
            Check(!Same(camera.Position,v.GetScene().MainCamera.Position),"unconsumed input reaches default camera controls");
            consume = true; event.Type = lv::ViewerInputType::MouseUp; Require(v.ProcessInput(event)); consume = false;
            const auto released = v.GetScene().MainCamera;
            event.Type = lv::ViewerInputType::MouseMove; Require(v.ProcessInput(event));
            Check(Same(released.Position,v.GetScene().MainCamera.Position),"consumed release still ends a camera drag");
            event.Type = lv::ViewerInputType::MouseDown; Require(v.ProcessInput(event));
            consume = true; event.Type = lv::ViewerInputType::FocusLost; Require(v.ProcessInput(event)); consume = false;
            const auto unfocused = v.GetScene().MainCamera;
            event.Type = lv::ViewerInputType::MouseMove; Require(v.ProcessInput(event));
            Check(Same(unfocused.Position,v.GetScene().MainCamera.Position),"consumed focus-loss still resets drag state");
            throwInput = true; event.Type = lv::ViewerInputType::Scroll; event.ScrollY = 1;
            const auto rejected = v.ProcessInput(event);
            Check(!rejected && rejected.Error().Code == lv::ErrorCode::CallbackFailure,"input callback exception is returned as Result");
            throwInput = false;
            Require(v.ProcessInput(event));
            recursive = true; event = {}; event.Type = lv::ViewerInputType::KeyDown; event.Key = lv::ViewerKey::Space;
            Require(v.ProcessInput(event)); recursive = false;
        }
    };
    std::jthread closer;
    if (mode == "close") {
        options.FrameLimit = 0;
        closer = std::jthread([&](std::stop_token token) {
            while (!viewer.IsRunning() && !token.stop_requested()) { std::this_thread::yield(); }
            if (!token.stop_requested()) { viewer.RequestClose(); }
        });
    }
    const auto result = viewer.Run(options);
    if (closer.joinable()) { closer.request_stop(); closer.join(); }
    Check(!viewer.IsRunning(),"Run returns with running state cleared");
#if defined(_WIN32)
    if (pacing) {
        if (messages.joinable()) {
            messages.join();
            Check(delivered==messageCount,"window messages are serviced while waiting for a scene frame");
        }
        if (pointer) {
            std::printf("First pointer callback after %.3f ms\n",latencyMs);
            Check(inputEvents>=messageCount && latencyMs>=0 && latencyMs<150,
                  "pointer input reaches OnInput before the next 5 FPS deadline");
        }
        std::printf("%s: %llu callbacks, %llu submissions, %llu input events\n",
                    mode.c_str(),callbacks,commits,inputEvents);
        const auto telemetry=viewer.GetTelemetry();
        Check(telemetry && telemetry.Value().Frames.TotalRenderedFrames == callbacks,
            "cached swapchain blits are not counted as new scene frames");
        if (mode=="pacing-vsync") {Check(commits>callbacks,"unsubmitted VSync ticks still fill the discard swapchain");}
        else if (pointer) {Check(commits>=callbacks && commits<callbacks+messageCount/4,
                "pointer moves during a wait do not cause a stream of cached presents");}
        else {Check(commits>=callbacks&&commits<callbacks*10,"timer wakeups do not repeatedly submit cached swapchains");}
    }
#endif
    if (mode == "callback-error" || mode == "render-error") {
        const auto code = mode == "callback-error" ? lv::ErrorCode::CallbackFailure : lv::ErrorCode::Rendering;
        Check(!result && result.Error().Code == code && !result.Error().Hint.empty(),"runtime failure is returned after graphics cleanup");
        Check(callbacks == 1,"a failed callback/render does not execute another user frame");
        Require(viewer.SetCamera(lv::Camera{}));
    } else {
        Check(result.HasValue(),result ? "standalone run succeeds" : result.Error().Message.c_str());
        if (mode != "close") { Check(callbacks == (mode == "telemetry" ? 80u:mode=="pacing-input" ? 6u:3u),"frame limit uses the Run entry snapshot"); }
    }
    if (mode == "telemetry") {
        const auto t=viewer.GetTelemetry();Check(t && !t.Value().Live && t.Value().Frames.SampleCount > 0,"last telemetry snapshot survives graphics cleanup and is marked historical");
        if (t) {
            Check(t.Value().Frames.GpuFrameMs.Status == lv::MetricStatus::Unsupported || (t.Value().Frames.GpuFrameMs.Value && *t.Value().Frames.GpuFrameMs.Value >= 0),"supported GPU timestamps resolve asynchronously without blocking");
            Check(t.Value().System.ProcessCpuPercent.Value.has_value(),"native runtime refreshes process counters after one second");
            TemporaryDirectory temp;Check(bool(lv::SaveTelemetry(t.Value(),temp.File("native.json"))),"native telemetry snapshot exports after shutdown");
        }
    }
    const auto again = viewer.Run();
    Check(!again && again.Error().Code == lv::ErrorCode::InvalidState,"Viewer cannot start a second native session");
    const auto other = nested.Run();
    Check(!other && other.Error().Code == lv::ErrorCode::InvalidState,"process cannot start another standalone event loop after cleanup");
    return Finish();
}
