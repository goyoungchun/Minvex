#pragma once
#include <minvex/Debug.h>
namespace lv::detail {
void StartGpuPoolTracking();
GpuPoolDebugInfo QueryGpuPools();
}
