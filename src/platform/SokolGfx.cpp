#define SOKOL_GFX_IMPL
#define SOKOL_TRACE_HOOKS
#include <sokol_gfx.h>
#include "GpuPoolTracking.h"

#include <algorithm>

namespace lv::detail {
#if defined(MINVEX_FRAME_PROFILING) && defined(SOKOL_METAL)
// The pinned Sokol backend exposes the queue but not its current command buffer.
// Borrow it here, where the backend state is visible, before sg_commit clears it.
const void* CurrentMetalTraceBuffer() noexcept {
    return (__bridge const void*)_sg.mtl.cmd_buffer;
}
#endif
namespace {
GpuPoolDebugInfo peaks;

template<auto Stats, auto Pool>
void RecordPeak() {
    auto& peak = (peaks.*Pool).Peak;
    peak = std::max(peak, (sg_query_stats().total.*Stats).alive);
}

GpuPoolUsage Usage(const sg_total_resource_stats& stats, GpuPoolUsage peak) {
    return {stats.alive, std::max(stats.alive, peak.Peak), stats.alive + stats.free};
}
}

void StartGpuPoolTracking() {
    peaks = {};
    if (!sg_isvalid()) { return; }
    sg_trace_hooks hooks{};
#define MINVEX_TRACK_POOL(Name, Field, Stats) \
    hooks.make_##Name = [](const sg_##Name##_desc*, sg_##Name handle, void*) { \
        if (handle.id) { RecordPeak<&sg_total_stats::Stats, &GpuPoolDebugInfo::Field>(); } \
    }; \
    hooks.alloc_##Name = [](sg_##Name handle, void*) { \
        if (handle.id) { RecordPeak<&sg_total_stats::Stats, &GpuPoolDebugInfo::Field>(); } \
    };
    MINVEX_TRACK_POOL(buffer, Buffers, buffers)
    MINVEX_TRACK_POOL(image, Images, images)
    MINVEX_TRACK_POOL(sampler, Samplers, samplers)
    MINVEX_TRACK_POOL(shader, Shaders, shaders)
    MINVEX_TRACK_POOL(pipeline, Pipelines, pipelines)
    MINVEX_TRACK_POOL(view, Views, views)
#undef MINVEX_TRACK_POOL
    (void)sg_install_trace_hooks(&hooks);
}

GpuPoolDebugInfo QueryGpuPools() {
    const auto stats = sg_query_stats().total;
    return {Usage(stats.buffers, peaks.Buffers), Usage(stats.images, peaks.Images),
            Usage(stats.samplers, peaks.Samplers), Usage(stats.shaders, peaks.Shaders),
            Usage(stats.pipelines, peaks.Pipelines), Usage(stats.views, peaks.Views)};
}
}
