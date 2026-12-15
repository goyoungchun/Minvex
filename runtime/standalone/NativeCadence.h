#pragma once
#include <array>
#include <numeric>

namespace lv::detail {
// Estimate the next native VSync tick, independently of scene submissions.
// An early tick followed by a late one should not change the refresh estimate.
class NativeCadence {
public:
    double Observe(double now) noexcept {
        const double elapsed=now-last_;
        if (last_<0 || elapsed<=0 || elapsed>.1) {
            intervals_.fill(1.0/60);
            next_=0;
        } else {
            intervals_[next_]=elapsed;
            next_=(next_+1)%intervals_.size();
        }
        last_=now;
        const double mean=std::accumulate(intervals_.begin(),intervals_.end(),0.0)/intervals_.size();
        return mean<.05 ? mean:.05;
    }
private:
    // Two four-tick cycles cover the observed early / catch-up / late / normal sequence.
    std::array<double,8> intervals_{};
    std::size_t next_=0;
    double last_=-1;
};
} // namespace lv::detail
