#pragma once
#if defined(_WIN32)
#include <chrono>
#include <thread>
#endif

namespace lv::detail {
// attempt() returns 0 or a system error code. On Windows, antivirus and indexer opens can briefly
// deny replacing or renaming a file that was just written, so access-denied and sharing errors are
// retried. A permanent error still surfaces within 310 ms.
template<typename Attempt>
int RetryFileAccess(Attempt attempt) {
    int error = attempt();
#if defined(_WIN32)
    for (unsigned retry = 0; retry < 5 && (error == 5 || error == 32 || error == 33); ++retry) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10u << retry));
        error = attempt();
    }
#endif
    return error;
}
} // namespace lv::detail
