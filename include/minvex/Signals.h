#pragma once

#include <minvex/Result.h>
#include <span>

namespace lv {
enum class SignalUnit { Number, Celsius, Watt, Kilowatt };
enum class SignalState { Valid, Missing, Expired };

// Seconds on the host's monotonic clock. Zero Lifetime has no expiry.
struct Signal {
    std::string Name, ObjectKey;
    SignalUnit Unit = SignalUnit::Number;
    double Value = 0, Time = 0, Lifetime = 0;
    SignalState State = SignalState::Valid;
};

Result<Signal> ReadSignal(Signal input, SignalUnit unit, double now);
// Every input must be valid for the aggregate to be valid. Ties use span order.
Result<Signal> SumSignals(std::span<const Signal> inputs, SignalUnit unit, double now);
Result<Signal> MaxSignal(std::span<const Signal> inputs, SignalUnit unit, double now);
} // namespace lv
