#include "ViewerState.h"
#include "RuntimePlatform.h"
#include "renderer/RenderSurface.h"
#include "platform/GraphicsSession.h"
#include "platform/FrameProfiling.h"
#include "platform/GpuResourceError.h"
#include "platform/GpuPoolTracking.h"

#include <sokol_gfx.h>
#include <sokol_glue.h>
#include <sokol_log.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>

#if defined(_WIN32)
#include "NativeCadence.h"
#include <windows.h>
#endif

namespace lv::detail {
namespace {
std::atomic_bool standaloneUsed{false};

class FrameWait {
public:
    FrameWait() = default;
    FrameWait(const FrameWait&) = delete;
    FrameWait& operator=(const FrameWait&) = delete;
    ~FrameWait() {
#if defined(_WIN32)
        if (timer_) { CloseHandle(timer_); }
#endif
    }
    void Wait(std::chrono::milliseconds delay) noexcept {
        ProfileScope profileWait(FramePhase::Wait);
#if defined(_WIN32)
        if (Arm(static_cast<double>(delay.count()) / 1000) && WaitForSingleObject(timer_,INFINITE) == WAIT_OBJECT_0) {
            return;
        }
#endif
        // Older Windows versions and other platforms retain their native wait.
        std::this_thread::sleep_for(delay);
    }
#if defined(_WIN32)
    // Return to the native message pump immediately on input or resize.
    bool WaitForDeadline(double seconds) noexcept {
        ProfileScope profileWait(FramePhase::Wait);
        if (Arm(seconds)) {
            const auto wait=MsgWaitForMultipleObjectsEx(1,&timer_,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            if (wait!=WAIT_FAILED) {return wait==WAIT_OBJECT_0;}
        }
        return MsgWaitForMultipleObjectsEx(0,nullptr,static_cast<DWORD>(std::ceil(seconds*1000)),
            QS_ALLINPUT,MWMO_INPUTAVAILABLE)==WAIT_TIMEOUT;
    }
#endif
private:
#if defined(_WIN32)
    bool Arm(double seconds) noexcept {
        if (!attempted_) {
            attempted_=true;
            // A private high-resolution timer keeps the system timer period unchanged.
            timer_=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_MODIFY_STATE | SYNCHRONIZE);
        }
        LARGE_INTEGER due{};
        due.QuadPart=-static_cast<LONGLONG>(std::ceil(seconds*10'000'000));
        return timer_&&SetWaitableTimer(timer_,&due,0,nullptr,nullptr,FALSE);
    }
    HANDLE timer_ = nullptr;
    bool attempted_ = false;
#endif
};

struct Runtime {
    Viewer& Facade;
    ViewerState& State;
    const ViewerRunOptions& Options;
    RenderSurface Surface;
    FrameWait Wait;
#if defined(_WIN32)
    NativeCadence NativeTicks;
#endif
    double LastUpdate = 0;
#if defined(__APPLE__)
    bool DisplayClock = false;
#endif
    std::uint64_t Frames = 0;
    bool Initialized = false, Failed = false, InPass = false;
    ErrorCode Code = ErrorCode::GraphicsInitialization;
    char Message[2048]{};
    char Hint[512]{};

    Runtime(Viewer& facade,ViewerState& state,const ViewerRunOptions& options)
        : Facade(facade),State(state),Options(options) {}

    void Fail(ErrorCode code, const char* message, const char* hint) noexcept {
        if (!Failed) {
            Failed = true; Code = code;
            std::snprintf(Message,sizeof(Message),"%s",message);
            std::snprintf(Hint,sizeof(Hint),"%s",hint);
        }
        State.CloseRequested.store(true);
    }
    void Capture(ErrorCode code, const char* hint) noexcept {
        try { throw; }
        catch (const GpuPoolExhausted& error) {
            if (Failed && Code == ErrorCode::InsufficientResource) {
                std::snprintf(Message, sizeof(Message), "%s", error.what());
            } else {
                Fail(ErrorCode::InsufficientResource, error.what(), GpuPoolHint);
            }
        }
        catch (const std::bad_alloc&) { Fail(ErrorCode::InsufficientResource,"Runtime allocation failed.","Reduce model/resource sizes and retry."); }
        catch (const std::exception& error) { Fail(code,error.what(),hint); }
        catch (...) { Fail(code,"Callback/runtime threw a non-standard exception.",hint); }
    }
    bool Stop() const noexcept { return Failed || State.CloseRequested.load(); }
};

void Log(const char* tag, std::uint32_t level, std::uint32_t item, const char* message,
         std::uint32_t line, const char* file, void* user) noexcept {
    auto& runtime = *static_cast<Runtime*>(user);
    if (runtime.Surface.Applying() && level <= 1) {
        if (std::strcmp(tag, "sg") == 0) { runtime.Surface.RecordPoolExhaustion(item); }
        slog_func(tag,level,item,message,line,file,nullptr);
        return;
    }
    if (level <= 1) {
        char description[2048];
        if (std::strcmp(tag, "sg") == 0 && DescribeFullPool(description, sizeof(description), item)) {
            runtime.Fail(ErrorCode::InsufficientResource, description, GpuPoolHint);
        } else {
            std::snprintf(description,sizeof(description),"%s error %u: %s",tag,item,message ? message : "See the native graphics diagnostics.");
            runtime.Fail(runtime.Initialized ? ErrorCode::Rendering : ErrorCode::GraphicsInitialization,
                description,"Check graphics-driver/backend compatibility and GPU resource limits.");
        }
    }
    // Sokol PANIC is fatal by contract; never resume native initialization from
    // a state the backend declares unrecoverable. Ordinary errors return Result.
    slog_func(tag,level,item,message,line,file,nullptr);
}

void Initialize(void* user) noexcept {
    auto& runtime = *static_cast<Runtime*>(user);
    try {
        sg_desc graphics{};
        const auto& pools = runtime.State.Options.GpuPools;
        graphics.buffer_pool_size = pools.Buffers;
        graphics.image_pool_size = pools.Images;
        graphics.sampler_pool_size = pools.Samplers;
        graphics.shader_pool_size = pools.Shaders;
        graphics.pipeline_pool_size = pools.Pipelines;
        graphics.view_pool_size = pools.Views;
        graphics.environment = sglue_environment();
        graphics.logger.func = Log; graphics.logger.user_data = &runtime;
        sg_setup(graphics);
        StartGpuPoolTracking();
        if (!sg_isvalid()) {
            runtime.Fail(ErrorCode::GraphicsInitialization,"Sokol GFX setup failed.","Use a compatible D3D11/Metal device and current graphics driver.");
            return;
        }
        runtime.State.Width = std::max(1,static_cast<int>(std::lround(sapp_widthf()/sapp_dpi_scale())));
        runtime.State.Height = std::max(1,static_cast<int>(std::lround(sapp_heightf()/sapp_dpi_scale())));
        runtime.State.UiLogicalWidth=sapp_widthf()/sapp_dpi_scale();runtime.State.UiLogicalHeight=sapp_heightf()/sapp_dpi_scale();
        if (runtime.State.AutoFrame) {
            const auto fit = runtime.Facade.FrameScene();
            if (!fit && fit.Error().Code != ErrorCode::InvalidState) { runtime.Fail(fit.Error().Code,fit.Error().Message.c_str(),fit.Error().Hint.c_str()); return; }
        }
        const auto quality=runtime.Surface.ApplyQuality(runtime.State.Quality.Requested,runtime.State.World,sapp_width(),sapp_height());
        if (!quality) {runtime.Fail(quality.Error().Code,quality.Error().Message.c_str(),quality.Error().Hint.c_str());return;}
        const auto debug=runtime.Surface.SetDebugOptions(runtime.State.Debug);if (!debug) {runtime.Fail(debug.Error().Code,debug.Error().Message.c_str(),debug.Error().Hint.c_str());return;}
        const auto commands=runtime.Surface.SetDebugDraw(runtime.State.DebugCommands);if (!commands) {runtime.Fail(commands.Error().Code,commands.Error().Message.c_str(),commands.Error().Hint.c_str());return;}
        runtime.State.Quality=runtime.Surface.Quality();runtime.LastUpdate=RenderClockSeconds();
        runtime.Initialized = !runtime.Failed;
    } catch (...) { runtime.Capture(ErrorCode::GraphicsInitialization,"Check the Scene and GPU resource availability."); }
}

void Present(Runtime& runtime) {
    sg_pass pass{};
    pass.swapchain = [&] {ProfileScope profileAcquire(FramePhase::Acquire);return sglue_swapchain();}();
    pass.action.colors[0].load_action = SG_LOADACTION_CLEAR;
    const auto& color = runtime.State.Options.ClearColor;
    pass.action.colors[0].clear_value = {color[0],color[1],color[2],color[3]};
    pass.action.depth.load_action = SG_LOADACTION_CLEAR;
    pass.action.depth.clear_value = 1;
    sg_begin_pass(pass); runtime.InPass = true;
    {ProfileScope profilePresent(FramePhase::Present);runtime.Surface.Present();}
    sg_end_pass(); runtime.InPass = false;
    {ProfileScope profileCommit(FramePhase::Commit);sg_commit();}
}

void SkipSceneFrame(Runtime& runtime, std::chrono::milliseconds delay) {
#if defined(_WIN32)
    // Sokol calls DXGI Present even when the frame callback returns early.
    // A discard swapchain needs a new copy of the cached image in each buffer.
    if (runtime.Surface.Texture().id) {
        ProfileScope profileCache(FramePhase::CachePresent);
        Present(runtime);
        FrameProfile::Submitted(true);
    }
    if (runtime.State.Options.VSync || delay.count()==0) { return; }
#endif
    // Metal already gets paced by the display link or obscured-window timer.
#if !defined(__APPLE__)
    runtime.Wait.Wait(delay);
#else
    (void)runtime;
    (void)delay;
#endif
}

void Frame(void* user) noexcept {
    auto& runtime = *static_cast<Runtime*>(user);
    if (runtime.Stop()) { sapp_quit(); return; }
    const int width = sapp_width(), height = sapp_height();
    if (width <= 0 || height <= 0) { return; }
#if defined(MINVEX_FRAME_PROFILING)
    ProfileFrame profileFrame(runtime.Frames,StandalonePresentationState());
#else
    ProfileFrame profileFrame(runtime.Frames);
#endif
    try {
        const auto dpi = sapp_dpi_scale();
        runtime.State.Width = std::max(1,static_cast<int>(std::lround(static_cast<float>(width)/dpi)));
        runtime.State.Height = std::max(1,static_cast<int>(std::lround(static_cast<float>(height)/dpi)));
        runtime.State.HasViewportSize = true;
        runtime.State.UiLogicalWidth=width/dpi;runtime.State.UiLogicalHeight=height/dpi;
        (void)runtime.Surface.Resize(runtime.State.World,width,height);runtime.State.Quality=runtime.Surface.Quality();
        auto now=RenderClockSeconds();
        if (runtime.State.HotReload) {(void)runtime.Facade.PollHotReload(now);}
        runtime.Surface.SetUi(&runtime.State.Ui,dpi);
#if defined(_WIN32)
        auto remaining=runtime.Surface.SecondsUntilDue(now);
        // If the scene is due before the next native tick, presenting the
        // cached frame now can delay its replacement by a whole refresh.
        // Sokol's duration filter resets on a single outlier. Average actual
        // callback intervals so an early return cannot force a redundant blit.
        const double nextTick=runtime.NativeTicks.Observe(now);
        if (!runtime.State.Options.VSync || remaining<=nextTick) {
            while (remaining>0 && !runtime.Stop()) {
                if (!runtime.Wait.WaitForDeadline(std::min(remaining,.008))) {
                    // Service synchronous queries and dispatch one pending pointer
                    // move or leave through Sokol's own window procedure. Returning from
                    // Frame for every move would present the cache and, with
                    // VSync, can cost a whole refresh just before the deadline.
                    // Leave other events (including resize/quit) to the outer pump.
                    MSG message{};
                    bool pump=PeekMessageW(&message,nullptr,0,0,PM_NOREMOVE)!=0;
                    const auto type=message.message;
                    if (pump && (type==WM_MOUSEMOVE || type==WM_MOUSELEAVE) &&
                        message.hwnd==sapp_win32_get_hwnd() && PeekMessageW(&message,message.hwnd,type,type,PM_REMOVE)) {
                        // WM_QUIT bypasses the filter, including on a nested send.
                        if (message.message==WM_QUIT) {PostQuitMessage(static_cast<int>(message.wParam));}
                        else {DispatchMessageW(&message);pump=false;}
                    }
                    if (runtime.Stop()) {sapp_quit();return;}
                    if (pump || sapp_width()!=width || sapp_height()!=height || sapp_dpi_scale()!=dpi) {
                        SkipSceneFrame(runtime,std::chrono::milliseconds(0));
                        return;
                    }
                }
                now=RenderClockSeconds();
                remaining=runtime.Surface.SecondsUntilDue(now);
            }
            if (runtime.Stop()) {sapp_quit();return;}
        }
#endif
        double cadence=now;
#if defined(__APPLE__)
        const auto& quality=runtime.Surface.Quality().Effective;
        const double display=StandaloneDisplayDeadline(quality ? quality->TargetFps:0);
        const bool usingDisplayClock=display>0;
        if (usingDisplayClock!=runtime.DisplayClock) {
            runtime.Surface.ResetPacing();
            runtime.DisplayClock=usingDisplayClock;
        }
        if (usingDisplayClock) {cadence=display;}
#endif
        if (!runtime.Surface.Due(cadence)) {SkipSceneFrame(runtime,std::chrono::milliseconds(1));return;}
        const auto elapsed=now-runtime.LastUpdate;runtime.LastUpdate=now;
        const ViewerFrameInfo info{runtime.Frames,std::isfinite(elapsed) ? std::clamp(elapsed,0.0,0.25) : 0.0,width,height};
        {
            ProfileScope simulation(FramePhase::Simulation);
            if (runtime.Options.AdvanceCameraEffects) { runtime.State.World.MainCamera.Effects.Advance(info.DeltaTimeSeconds); }
            if (runtime.Options.AdvanceAnimations) { runtime.State.World.UpdateAnimations(info.DeltaTimeSeconds); }
            runtime.State.World.AdvanceAtmosphere(info.DeltaTimeSeconds);
            runtime.State.World.AdvanceWater(info.DeltaTimeSeconds);
        }
        if (runtime.Options.OnFrame) {
            ProfileScope profileCallback(FramePhase::Callback);
            try { runtime.Options.OnFrame(runtime.Facade,info); }
            catch (...) { runtime.Capture(ErrorCode::CallbackFailure,"Handle exceptions inside OnFrame or return control without throwing."); }
        }
        if (runtime.Stop()) { sapp_quit(); return; }
        {
            ProfileScope simulation(FramePhase::Simulation);
            if (runtime.Options.AdvanceCloth && runtime.State.World.HasGarmentDynamics()) {
                runtime.State.World.UpdateCloth(info.DeltaTimeSeconds);
            }
            if (runtime.Options.AdvanceParticles && runtime.State.World.HasParticleEffects()) {
                runtime.State.World.UpdateParticles(info.DeltaTimeSeconds);
            }
        }
        const bool submitted=runtime.Surface.Render(runtime.State.World,cadence,runtime.Options.FrameLimit != 0 || bool(runtime.Options.OnFrame),runtime.State.Options.ClearColor);
        if (!submitted) {SkipSceneFrame(runtime,std::chrono::milliseconds(8));return;}
        Present(runtime);
        FrameProfile::Submitted(false);
        ++runtime.Frames;
        if (runtime.Options.OnSubmitted) {
            try { runtime.Options.OnSubmitted(); }
            catch (...) { runtime.Capture(ErrorCode::CallbackFailure,"Handle exceptions inside OnSubmitted."); }
        }
        if (runtime.Options.FrameLimit && runtime.Frames >= runtime.Options.FrameLimit) { runtime.State.CloseRequested.store(true); }
        if (runtime.Stop()) { sapp_quit(); }
    } catch (...) {
        if (runtime.InPass) { sg_end_pass(); runtime.InPass = false; }
        runtime.Capture(ErrorCode::Rendering,"Check Scene transforms, camera/light values and available GPU resources.");
        sapp_quit();
    }
}

ViewerMouseButton MouseButton(sapp_mousebutton button) noexcept {
    switch (button) {
    case SAPP_MOUSEBUTTON_LEFT: return ViewerMouseButton::Left;
    case SAPP_MOUSEBUTTON_RIGHT: return ViewerMouseButton::Right;
    case SAPP_MOUSEBUTTON_MIDDLE: return ViewerMouseButton::Middle;
    default: return ViewerMouseButton::None;
    }
}

void Event(const sapp_event* source, void* user) noexcept {
    auto& runtime = *static_cast<Runtime*>(user);
    if (source->type == SAPP_EVENTTYPE_QUIT_REQUESTED) {
        runtime.State.CloseRequested.store(true);
        return;
    }
    if (runtime.Stop()) { return; }
    try {
        ViewerInputEvent event;
        switch (source->type) {
        case SAPP_EVENTTYPE_MOUSE_DOWN: event.Type = ViewerInputType::MouseDown; break;
        case SAPP_EVENTTYPE_MOUSE_UP: event.Type = ViewerInputType::MouseUp; break;
        case SAPP_EVENTTYPE_MOUSE_MOVE: event.Type = ViewerInputType::MouseMove; break;
        case SAPP_EVENTTYPE_MOUSE_SCROLL: event.Type = ViewerInputType::Scroll; break;
        case SAPP_EVENTTYPE_KEY_DOWN: event.Type = ViewerInputType::KeyDown; break;
        case SAPP_EVENTTYPE_KEY_UP: event.Type = ViewerInputType::KeyUp; break;
        case SAPP_EVENTTYPE_CHAR:
            if (source->char_code<32||source->char_code==127) {return;}
            event.Type = ViewerInputType::Character;
            event.Character = static_cast<char32_t>(source->char_code);
            break;
        case SAPP_EVENTTYPE_RESIZED: event.Type = ViewerInputType::Resized; break;
        case SAPP_EVENTTYPE_MOUSE_LEAVE:
            if (runtime.State.PointerCapture != ViewerMouseButton::None) { return; }
            [[fallthrough]];
        case SAPP_EVENTTYPE_UNFOCUSED:
        case SAPP_EVENTTYPE_ICONIFIED: event.Type = ViewerInputType::FocusLost; break;
        default: return;
        }
        const float dpi = sapp_dpi_scale() > 0 ? sapp_dpi_scale() : 1;
        event.Button = MouseButton(source->mouse_button);
        event.DeltaX = source->mouse_dx/dpi; event.DeltaY = source->mouse_dy/dpi;
        event.X=source->mouse_x/dpi;event.Y=source->mouse_y/dpi;
        event.ScrollY = source->scroll_y;
        event.Width = std::max(0,static_cast<int>(std::lround(sapp_widthf()/dpi)));
        event.Height = std::max(0,static_cast<int>(std::lround(sapp_heightf()/dpi)));
        runtime.State.UiLogicalWidth=sapp_widthf()/dpi;runtime.State.UiLogicalHeight=sapp_heightf()/dpi;
        event.Shift = (source->modifiers & SAPP_MODIFIER_SHIFT) != 0;
        event.Shortcut = (source->modifiers & (SAPP_MODIFIER_CTRL | SAPP_MODIFIER_SUPER)) != 0;
        event.Repeat = source->key_repeat;
        constexpr ViewerKey letters[]{ViewerKey::A,ViewerKey::B,ViewerKey::C,ViewerKey::D,ViewerKey::E,ViewerKey::F,
            ViewerKey::G,ViewerKey::H,ViewerKey::I,ViewerKey::J,ViewerKey::K,ViewerKey::L,ViewerKey::M,ViewerKey::N,
            ViewerKey::O,ViewerKey::P,ViewerKey::Q,ViewerKey::R,ViewerKey::S,ViewerKey::T,ViewerKey::U,ViewerKey::V,
            ViewerKey::W,ViewerKey::X,ViewerKey::Y,ViewerKey::Z};
        if (source->key_code >= SAPP_KEYCODE_A && source->key_code <= SAPP_KEYCODE_Z) {
            event.Key = letters[source->key_code-SAPP_KEYCODE_A];
        } else if (source->key_code >= SAPP_KEYCODE_0 && source->key_code <= SAPP_KEYCODE_9) {
            event.Key = static_cast<ViewerKey>(static_cast<int>(ViewerKey::Digit0)+source->key_code-SAPP_KEYCODE_0);
        } else switch (source->key_code) {
        case SAPP_KEYCODE_ESCAPE: event.Key = ViewerKey::Escape; break;
        case SAPP_KEYCODE_SPACE: event.Key = ViewerKey::Space; break;
        case SAPP_KEYCODE_TAB: event.Key = ViewerKey::Tab; break;
        case SAPP_KEYCODE_ENTER:
        case SAPP_KEYCODE_KP_ENTER: event.Key = ViewerKey::Enter; break;
        case SAPP_KEYCODE_BACKSPACE: event.Key = ViewerKey::Backspace; break;
        case SAPP_KEYCODE_DELETE: event.Key = ViewerKey::Delete; break;
        case SAPP_KEYCODE_LEFT: event.Key = ViewerKey::Left; break;
        case SAPP_KEYCODE_RIGHT: event.Key = ViewerKey::Right; break;
        case SAPP_KEYCODE_UP: event.Key = ViewerKey::Up; break;
        case SAPP_KEYCODE_DOWN: event.Key = ViewerKey::Down; break;
        case SAPP_KEYCODE_HOME: event.Key = ViewerKey::Home; break;
        case SAPP_KEYCODE_END: event.Key = ViewerKey::End; break;
        case SAPP_KEYCODE_PAGE_UP: event.Key = ViewerKey::PageUp; break;
        case SAPP_KEYCODE_PAGE_DOWN: event.Key = ViewerKey::PageDown; break;
        case SAPP_KEYCODE_INSERT: event.Key = ViewerKey::Insert; break;
        default: break;
        }
        const auto handled = runtime.Facade.ProcessInput(event);
        if (!handled && !(handled.Error().Code == ErrorCode::InvalidState && event.Key == ViewerKey::F)) {
            runtime.Fail(handled.Error().Code,handled.Error().Message.c_str(),handled.Error().Hint.c_str());
        }
    } catch (...) { runtime.Capture(ErrorCode::Rendering,"Check the input callback and camera state."); }
}

void Cleanup(void* user) noexcept {
    auto& runtime = *static_cast<Runtime*>(user);
    try {if (runtime.Initialized) {runtime.State.LastTelemetry=runtime.Surface.Telemetry(RenderClockSeconds());runtime.State.LastTelemetry->Live=false;}}catch (...) { /* Diagnostic collection must not prevent native cleanup. */ }
    runtime.Surface.Clear();runtime.State.Quality.Applied=false;runtime.State.Quality.Effective.reset();runtime.State.Quality.RenderWidth=runtime.State.Quality.RenderHeight=0;
    runtime.State.Controls.Reset();
    if (sg_isvalid()) { sg_shutdown(); }
}
} // namespace

bool GraphicsRuntimeAvailable() noexcept {return true;}

Result<void> RunStandalone(Viewer& viewer, ViewerState& state, const ViewerRunOptions& options) {
    if (!StandaloneMainThread()) {
        return Result<void>::Failure({ErrorCode::WrongThread,"macOS standalone windows must run on the main thread.","Construct and run the Viewer on the application's main thread.",{}});
    }
    bool expected = false;
    if (!standaloneUsed.compare_exchange_strong(expected,true)) {
        return Result<void>::Failure({ErrorCode::InvalidState,"This process has already used its standalone event-loop session.","Create a new process for another standalone Viewer session.",{}});
    }
    // Claim the session before reading Sokol's non-thread-safe global state.
    // Another Viewer on another owner thread must fail without touching it.
    GraphicsLease graphicsLease{&state};
    if (!graphicsLease.Acquire()) {standaloneUsed.store(false);return Result<void>::Failure({ErrorCode::InvalidState,"Another Minvex graphics session is active.","Shutdown EmbeddedRenderer before entering Standalone Run.",{}});}
    if (!StandaloneApplicationAvailable() || sg_isvalid() || sapp_isvalid()) {
        standaloneUsed.store(false);
        return Result<void>::Failure({ErrorCode::InvalidState,"An existing application/graphics context already owns the standalone runtime.","Use EmbeddedRenderer for a compatible native Host integration.",{}});
    }
    FrameProfile frameProfile;
    Runtime runtime{viewer,state,options};
    state.ApplyQuality=[&](const QualityProfile& profile) {
        if (!sg_isvalid()) {QualityState next;next.Requested=profile;next.RequestedSettings=ExpandQuality(profile).Value();state.Quality=std::move(next);return Result<void>::Success();}
        const auto result=runtime.Surface.ApplyQuality(profile,state.World,std::max(1,sapp_width()),std::max(1,sapp_height()));state.Quality=runtime.Surface.Quality();return result;
    };
    state.Invalidate=[&]{runtime.Surface.Invalidate();};
    state.ReadTelemetry=[&]{return runtime.Surface.Telemetry(RenderClockSeconds());};
    state.ApplyDebug=[&](const DebugOptions& o) {return runtime.Surface.SetDebugOptions(o);};
    state.ApplyDebugDraw=[&](const DebugDraw& d) {return runtime.Surface.SetDebugDraw(d);};
    state.ReadDebug=[&]{return runtime.Surface.Inspect();};
    state.CloseRequested.store(false);
    state.HasRun = true;
    state.ActiveRun = &options;
    state.Running.store(true);
    struct ResetRunning { ViewerState& State; ~ResetRunning() { State.ApplyQuality={};State.Invalidate={};State.ReadTelemetry={};State.ApplyDebug={};State.ApplyDebugDraw={};State.ReadDebug={};State.ActiveRun = nullptr; State.PointerCapture=ViewerMouseButton::None;State.Running.store(false); } } reset{state};
    sapp_desc app{};
    app.user_data = &runtime;
    app.init_userdata_cb = Initialize; app.frame_userdata_cb = Frame;
    app.cleanup_userdata_cb = Cleanup; app.event_userdata_cb = Event;
    app.width = state.Options.Width; app.height = state.Options.Height;
    app.window_title = state.Options.Title.c_str(); app.sample_count = 1;
    app.high_dpi = state.Options.HighDpi; app.srgb = true;
    app.disable_vsync = !state.Options.VSync;
    // The pinned Metal backend reads its own layer flag, not disable_vsync.
    // Its CADisplayLink may still pace callbacks at the display refresh rate.
    app.metal.disable_display_sync = !state.Options.VSync;
    app.logger.func = Log; app.logger.user_data = &runtime;
    RunStandaloneApplication(app);
    if (runtime.Failed) { return Result<void>::Failure({runtime.Code,runtime.Message,runtime.Hint,{}}); }
    return Result<void>::Success();
}

} // namespace lv::detail
