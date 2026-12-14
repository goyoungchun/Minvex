#pragma once
#include "ExampleQuality.h"
#include <chrono>
#include <thread>

namespace minvex_examples {
// The two low-level Sokol examples draw straight to the swapchain and have no
// Viewer scheduler. Wait only for the part of this frame not spent in Present.
class FrameClock {
    using Clock = std::chrono::steady_clock;
    Clock::time_point next_{}, previous_{};
public:
    double Wait() {
        using namespace std::chrono;
        constexpr auto period = duration_cast<Clock::duration>(duration<double>(1. / TargetFps));
        auto now = Clock::now();
        if (now + microseconds(500) < next_) {
            std::this_thread::sleep_until(next_);
            now = Clock::now();
        }
        if (now >= next_ + period) next_ = now;
        next_ += period;
        const double delta = previous_ == Clock::time_point{} ? 0. : duration<double>(now-previous_).count();
        previous_ = now;
        return delta;
    }
};
}
