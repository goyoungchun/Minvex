#include "FrameProfiling.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <locale>
#if defined(_WIN32)
#include <windows.h>
#endif

namespace lv::detail {
std::uint64_t FrameThreadCycles() {
#if defined(_WIN32)
    ULONG64 cycles=0;QueryThreadCycleTime(GetCurrentThread(),&cycles);return cycles;
#else
    return 0;
#endif
}

FrameProfile::FrameProfile() {
#if defined(_WIN32)
    const auto size=GetEnvironmentVariableA("MINVEX_FRAME_TRACE",nullptr,0);
    if (size) {
        std::string value(size,'\0');const auto copied=GetEnvironmentVariableA("MINVEX_FRAME_TRACE",value.data(),size);
        if (copied && copied<size) {value.resize(copied);Path=std::move(value);}
    }
#else
    if (const auto path=std::getenv("MINVEX_FRAME_TRACE");path&&*path) {Path=path;}
#endif
    if (!Path.empty()) {Rows.reserve(24000);Active=this;}
}

FrameProfile::~FrameProfile() {
    if (Active==this) {Active=nullptr;}
    if (Path.empty()) {return;}
    if (Dropped) {std::fprintf(stderr,"Frame trace capacity reached, %zu ticks omitted.\n",Dropped);}
    try {
        std::ofstream file(Path);
        file.imbue(std::locale::classic());
        file<<std::setprecision(12);
        file<<"frame,startMs,workMs,startCycles,workCycles";
        constexpr const char* names[]={
            "callback","render","prepare","uiRaster","uiUpload","uiDraw","commit","nativeLayout","nativeTarget",
            "nativeDraw","nativeCopy","acquire","present","wait","cachePresent","simulation","sceneUpdate","collect",
            "hash","upload","cullBatch","sunShadow","localShadow","skyReflection","reflection","sky","opaque","water","transparent","particles","post"
        };
        static_assert(std::size(names)==Phases);
        for (auto name:names) {file<<','<<name<<"Ms,"<<name<<"Cycles";}
        file<<",nativePresentation,frameId,kind,submittedMs,sceneIntervalMs,assets,gpuScope,gpuStatus,gpuReason,gpuMs";
        for (std::size_t i=FirstPass;i<Phases;++i) {file<<','<<names[i]<<"GpuMs,"<<names[i]<<"GpuStatus";}
        file<<'\n';
        for (const auto& row:Rows) {
            file<<row.Frame<<','<<row.StartMs<<','<<row.WorkMs<<','<<row.StartCycles<<','<<row.WorkCycles;
            for (std::size_t i=0;i<Phases;++i) {file<<','<<row.Wall[i]<<','<<row.Cycles[i];}
            file<<','<<row.NativePresentation<<','<<row.FrameId<<','<<row.Kind<<',';
            if (row.SubmittedMs>=0) {file<<row.SubmittedMs;}
            file<<',';
            if (row.SceneIntervalMs>=0) {file<<row.SceneIntervalMs;}
            file<<','<<row.Assets<<','<<row.GpuScope<<','<<row.Status<<','<<row.Reason<<',';
            if (row.GpuMs>=0) {file<<row.GpuMs;}
            for (std::size_t p=0;p<Passes;++p) {
                file<<',';
                if (row.PassMs[p]>=0) {file<<row.PassMs[p]<<",valid";}
                else {file<<','<<(!row.Executed[p] ? "not_executed" : row.GpuMs<0 ? row.Reason : row.PassReason);}
            }
            file<<'\n';
        }
        file.close();if (!file) {std::fprintf(stderr,"Cannot write frame trace.\n");}
    }catch (...) {std::fprintf(stderr,"Cannot write frame trace.\n");}
}
}
