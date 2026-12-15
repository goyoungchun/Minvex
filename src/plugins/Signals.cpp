#include <minvex/Signals.h>
#include <algorithm>
#include <cmath>
#include <limits>

namespace lv {
namespace {
Result<Signal> BadSignal(const char* message) {
    return Result<Signal>::Failure({ErrorCode::InvalidArgument, message,
        "Use finite, compatible samples on the same monotonic clock.", {}});
}

bool IsPower(SignalUnit unit) {
    return unit == SignalUnit::Watt || unit == SignalUnit::Kilowatt;
}

Result<Signal> Reduce(std::span<const Signal> inputs, SignalUnit unit, double now, bool sum) {
    if (inputs.empty()) return BadSignal("No signals to aggregate.");
    Signal result{"", "", unit, 0, now};
    double expires = std::numeric_limits<double>::infinity();
    bool first = true;
    for (const auto& input : inputs) {
        auto read = ReadSignal(input, unit, now);
        if (!read) return read;
        const auto& value = read.Value();
        result.Time = std::min(result.Time, value.Time);
        if (value.Lifetime > 0) expires = std::min(expires, value.Time + value.Lifetime);
        if (value.State == SignalState::Missing || result.State == SignalState::Valid)
            result.State = value.State;
        if (value.State != SignalState::Valid) continue;
        if (sum) {
            result.Value += value.Value;
            if (!std::isfinite(result.Value)) return BadSignal("Signal sum overflow.");
        } else if (first || value.Value > result.Value) {
            result.Name = value.Name;
            result.ObjectKey = value.ObjectKey;
            result.Value = value.Value;
        }
        first = false;
    }
    if (std::isfinite(expires)) result.Lifetime = expires - result.Time;
    if (result.State != SignalState::Valid) {
        result.Name.clear();
        result.ObjectKey.clear();
        result.Value = 0;
    }
    return Result<Signal>::Success(std::move(result));
}
} // namespace

Result<Signal> ReadSignal(Signal input, SignalUnit unit, double now) {
    if (!std::isfinite(now) || !std::isfinite(input.Time) || input.Time < 0 || now < input.Time ||
        !std::isfinite(input.Value) || !std::isfinite(input.Lifetime) || input.Lifetime < 0 ||
        !std::isfinite(input.Time + input.Lifetime) ||
        (input.Lifetime > 0 && input.Time + input.Lifetime == input.Time))
        return BadSignal("Invalid signal value, timestamp or lifetime.");
    if (unit != SignalUnit::Number && unit != SignalUnit::Celsius && !IsPower(unit))
        return BadSignal("Unknown signal unit.");
    if (input.Unit != unit) {
        if (!IsPower(input.Unit) || !IsPower(unit)) return BadSignal("Incompatible signal units.");
        input.Value = unit == SignalUnit::Watt ? input.Value * 1000 : input.Value / 1000;
        if (!std::isfinite(input.Value)) return BadSignal("Signal conversion overflow.");
        input.Unit = unit;
    }
    if (input.State != SignalState::Valid && input.State != SignalState::Expired && input.State != SignalState::Missing)
        return BadSignal("Unknown signal state.");
    if (input.State == SignalState::Valid && input.Lifetime > 0 && now >= input.Time + input.Lifetime)
        input.State = SignalState::Expired;
    return Result<Signal>::Success(std::move(input));
}

Result<Signal> SumSignals(std::span<const Signal> inputs, SignalUnit unit, double now) {
    return Reduce(inputs, unit, now, true);
}

Result<Signal> MaxSignal(std::span<const Signal> inputs, SignalUnit unit, double now) {
    return Reduce(inputs, unit, now, false);
}
} // namespace lv
