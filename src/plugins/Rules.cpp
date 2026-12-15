#include <minvex/Rules.h>
#include <cmath>
#include <set>
#include <string_view>

namespace lv {
ThresholdRule::ThresholdRule(std::vector<RuleCondition> conditions, double holdSeconds,
                             std::string eventName, std::string objectKey)
    : conditions_(std::move(conditions)), hold_(holdSeconds),
      event_(std::move(eventName)), key_(std::move(objectKey)) {}

void ThresholdRule::Reset() noexcept {
    last_ = -1;
    state_ = RuleState::Unknown;
    since_.reset();
    expiry_.reset();
}

Result<RuleDecision> ThresholdRule::Evaluate(std::span<const Signal> signals, double now, PluginRegistry* events) {
    auto invalid = [](const char* message) {
        return Result<RuleDecision>::Failure({ErrorCode::InvalidArgument, message,
            "Check condition names, release thresholds, hold time and sample timestamps.", {}});
    };
    if (conditions_.empty() || !std::isfinite(now) || now < 0 || now < last_ ||
        !std::isfinite(hold_) || hold_ < 0 || event_.empty())
        return invalid("Invalid rule configuration or non-monotonic time.");

    std::set<std::string_view> names;
    RuleDecision next;
    std::optional<double> expiry;
    std::string below, release;
    for (const auto& condition : conditions_) {
        if (condition.Name.empty() || !names.insert(condition.Name).second ||
            !std::isfinite(condition.Enter) || !std::isfinite(condition.Release) ||
            condition.Release > condition.Enter)
            return invalid("Invalid rule condition.");
        const Signal* found = nullptr;
        for (const auto& sample : signals) {
            if (sample.Name != condition.Name) continue;
            if (found) return invalid("Ambiguous rule input.");
            found = &sample;
        }
        if (!found) {
            if (next.Channel.empty()) next.Channel = condition.Name;
            continue;
        }
        auto converted = ReadSignal(*found, condition.Unit, now);
        if (!converted) return Result<RuleDecision>::Failure(converted.Error());
        const auto& signal = converted.Value();
        if (signal.State != SignalState::Valid) {
            if (next.Channel.empty()) {
                next.Channel = condition.Name;
                next.Reason = signal.State == SignalState::Expired ? RuleReason::Expired : RuleReason::Missing;
            }
            continue;
        }
        if (signal.Lifetime > 0 && (!expiry || *expiry > signal.Time + signal.Lifetime))
            expiry = signal.Time + signal.Lifetime;
        if (signal.Value < condition.Enter) {
            if (below.empty()) below = condition.Name;
            if (signal.Value <= condition.Release && release.empty()) release = condition.Name;
        }
    }
    const bool interrupted = expiry_ && now >= *expiry_;
    std::optional<double> since;
    if (next.Channel.empty()) {
        if (state_ == RuleState::Warning && !interrupted && release.empty()) {
            next.State = RuleState::Warning;
            next.Reason = RuleReason::Latched;
        } else if (!below.empty()) {
            next.State = RuleState::Normal;
            next.Reason = state_ == RuleState::Warning ? RuleReason::Released : RuleReason::BelowThreshold;
            next.Channel = release.empty() ? below : release;
        } else {
            since = interrupted ? now : since_.value_or(now);
            const bool ready = now - *since >= hold_;
            next.State = ready ? RuleState::Warning : RuleState::Normal;
            next.Reason = ready ? RuleReason::Entered : RuleReason::Holding;
        }
    }
    next.Changed = next.State != state_;
    if (events && next.Changed) {
        auto posted = events->Post({event_, key_, static_cast<double>(next.State)});
        if (!posted) return Result<RuleDecision>::Failure(posted.Error());
    }
    last_ = now;
    state_ = next.State;
    expiry_ = expiry;
    since_ = since;
    return Result<RuleDecision>::Success(std::move(next));
}
} // namespace lv
