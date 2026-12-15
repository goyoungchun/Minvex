#pragma once
// Opt-in diagnostics only. No clocks, allocation or file IO in normal builds.
#include <cstdint>
namespace lv::detail {
enum class FramePhase {
    Callback,Render,Prepare,UiRaster,UiUpload,UiDraw,Commit,NativeLayout,NativeTarget,NativeDraw,NativeCopy,Acquire,Present,
    Wait,CachePresent,Simulation,SceneUpdate,Collect,Hash,Upload,CullBatch,
    // Contiguous GPU timestamp pairs. Each range can execute at most once per render.
    SunShadow,LocalShadow,SkyReflection,Reflection,Sky,Opaque,Water,Transparent,Particles,Post,Count
};
}
#if defined(MINVEX_FRAME_PROFILING)
#include <array>
#include <chrono>
#include <string>
#include <vector>
namespace lv::detail {
std::uint64_t FrameThreadCycles();
struct FrameProfile {
    using Clock=std::chrono::steady_clock;
    static constexpr std::size_t Phases=static_cast<std::size_t>(FramePhase::Count);
    static constexpr std::size_t FirstPass=static_cast<std::size_t>(FramePhase::SunShadow);
    static constexpr std::size_t Passes=Phases-FirstPass;
    struct Markers {
        virtual void Mark(std::size_t pass,bool begin) noexcept=0;
    };
    struct Row {
        std::uint64_t FrameId=0,Frame=0,StartCycles=0,WorkCycles=0,Assets=0;
        int NativePresentation=-1;
        double StartMs=0,WorkMs=0,SubmittedMs=-1,SceneIntervalMs=-1;
        std::array<double,Phases> Wall{};
        std::array<std::uint64_t,Phases> Cycles{};
        std::array<bool,Passes> Executed{};
        const char* Kind="skipped";
        const char* GpuScope="none";
        const char* Status="missing";
        const char* Reason="no_render";
        const char* PassReason="unsupported";
        double GpuMs=-1;
        std::array<double,Passes> PassMs{};
        Row() {PassMs.fill(-1);}
        void Missing(const char* reason) {Status="missing";Reason=reason;}
        void Discard(const char* reason) {Status="discarded";Reason=reason;}
        void Measured(double ms) {GpuMs=ms;Status="valid";Reason="";}
    };
    inline static thread_local FrameProfile* Active=nullptr;
    // Internal scale experiments only. Zero keeps the host's normal Sokol default.
    inline static thread_local int EmbeddedBufferPoolSize=0;
    Clock::time_point Start=Clock::now();
    double LastSceneSubmitMs=-1;
    // Rows never move while a native query owns a pointer. The graphics session
    // drains or abandons its queries before destroying this collector.
    std::vector<Row> Rows;
    Row* Current=nullptr;
    Markers* Writer=nullptr;
    Row PendingUpdate;
    std::string Path;
    std::size_t Dropped=0;
    FrameProfile();
    ~FrameProfile();
    FrameProfile(const FrameProfile&)=delete;
    FrameProfile& operator=(const FrameProfile&)=delete;
    static Row* CurrentRow() {return Active ? Active->Current : nullptr;}
    static void Rendered(std::uint64_t assets) {
        if (auto* row=CurrentRow()) {row->Kind="rendered";row->Assets=assets;}
    }
    static void Submitted(bool cached) {
        if (auto* row=CurrentRow()) {
            if (cached) {row->Kind="cached";row->Missing("cached_present");}
            row->SubmittedMs=std::chrono::duration<double,std::milli>(Clock::now()-Active->Start).count();
            if (!cached) {
                const auto previous=Active->LastSceneSubmitMs;
                if (previous>=0) {row->SceneIntervalMs=row->SubmittedMs-previous;}
                Active->LastSceneSubmitMs=row->SubmittedMs;
            }
        }
    }
};
struct ProfileFrame {
    FrameProfile* Profile=FrameProfile::Active;
    FrameProfile::Clock::time_point Begin;
    explicit ProfileFrame(std::uint64_t frame,int nativePresentation=-1) {
        if (!Profile) {return;}
        if (Profile->Rows.size()==Profile->Rows.capacity()) {++Profile->Dropped;Profile=nullptr;return;}
        Begin=FrameProfile::Clock::now();
        auto& row=Profile->Rows.emplace_back();
        Profile->Current=&row;
        // Embedded Update calls precede the next Render. Keep them separate from workMs.
        constexpr auto sim=static_cast<std::size_t>(FramePhase::Simulation);
        row.Wall[sim]=Profile->PendingUpdate.Wall[sim];Profile->PendingUpdate.Wall[sim]=0;
        row.Cycles[sim]=Profile->PendingUpdate.Cycles[sim];Profile->PendingUpdate.Cycles[sim]=0;
        row.FrameId=Profile->Rows.size();
        row.Frame=frame;row.NativePresentation=nativePresentation;
        row.StartMs=std::chrono::duration<double,std::milli>(Begin-Profile->Start).count();
        row.StartCycles=FrameThreadCycles();
    }
    ~ProfileFrame() {
        if (!Profile) {return;}
        auto& row=*Profile->Current;
        row.WorkMs=std::chrono::duration<double,std::milli>(FrameProfile::Clock::now()-Begin).count();
        row.WorkCycles=FrameThreadCycles()-row.StartCycles;
        Profile->Current=nullptr;
    }
};
struct ProfileScope {
    FrameProfile::Row* Row=nullptr;
    FrameProfile::Clock::time_point Begin;
    std::uint64_t Cycles=0;
    std::size_t Index;
    explicit ProfileScope(FramePhase phase):Index(static_cast<std::size_t>(phase)) {
        auto* profile=FrameProfile::Active;
        if (!profile || phase==FramePhase::Count) {return;}
        Row=profile->Current;
        if (!Row && phase==FramePhase::Simulation) {Row=&profile->PendingUpdate;}
        if (!Row) {return;}
        if (Index>=FrameProfile::FirstPass) {
            const auto pass=Index-FrameProfile::FirstPass;
            Row->Executed[pass]=true;
            if (profile->Writer) {profile->Writer->Mark(pass,true);}
        }
        Begin=FrameProfile::Clock::now();Cycles=FrameThreadCycles();
    }
    void End() {
        if (!Row) {return;}
        Row->Wall[Index]+=std::chrono::duration<double,std::milli>(FrameProfile::Clock::now()-Begin).count();
        Row->Cycles[Index]+=FrameThreadCycles()-Cycles;
        if (Index>=FrameProfile::FirstPass && FrameProfile::Active->Writer) {
            FrameProfile::Active->Writer->Mark(Index-FrameProfile::FirstPass,false);
        }
        Row=nullptr;
    }
    ~ProfileScope() {End();}
};
}
#else
namespace lv::detail {
struct FrameProfile {
    ~FrameProfile() {}
    static void Rendered(std::uint64_t) {}
    static void Submitted(bool) {}
};
struct ProfileFrame {explicit ProfileFrame(std::uint64_t) {} ~ProfileFrame() {}};
struct ProfileScope {explicit ProfileScope(FramePhase) {} void End() {} ~ProfileScope() {}};
}
#endif
