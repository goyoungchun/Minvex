#pragma once
#include "NativeText.h"
#include <algorithm>
#include <cmath>
#include <deque>

namespace lv::detail {
inline void Blend(std::uint8_t* pixel,const UiColor& color,float coverage) {
    const float a=std::clamp(color[3]*coverage,0.0f,1.0f);
    for (int k=0;k<3;++k) pixel[k]=static_cast<std::uint8_t>(std::lround(color[k]*a*255+pixel[k]*(1-a)));
    pixel[3]=static_cast<std::uint8_t>(std::lround(a*255+pixel[3]*(1-a)));
}

struct UiGraphSample {
    double Time;
    std::array<double,MaxUiGraphSeries> Values;
    bool BreakBefore;
};
struct UiGraph {
    UiGraphOptions Options;
    std::deque<UiGraphSample> Samples;
    std::uint64_t Revision;
};
std::vector<std::uint8_t> RasterGraph(const UiGraph& graph,int width,int height,float scale,
    UiColor text,NativeTextContextSlot* context);
} // namespace lv::detail
