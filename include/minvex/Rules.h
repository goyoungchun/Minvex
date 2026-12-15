#pragma once

#include <minvex/Plugin.h>
#include <minvex/Signals.h>
#include <optional>

namespace lv {
enum class RuleState { Unknown = -1, Normal = 0, Warning = 1 };
enum class RuleReason { Missing, Expired, BelowThreshold, Holding, Entered, Latched, Released };

struct RuleCondition {
    std::string Name;
    SignalUnit Unit;
    double Enter, Release;
};
struct RuleDecision {
    RuleState State = RuleState::Unknown;
    bool Changed = false;
    RuleReason Reason = RuleReason::Missing;
    std::string Channel;
};

// Enter when all conditions hold continuously. Any release ends the warning.
// If both thresholds coincide, equality always means warning.
class ThresholdRule {
public:
    ThresholdRule(std::vector<RuleCondition> conditions, double holdSeconds,
                  std::string eventName, std::string objectKey = {});
    Result<RuleDecision> Evaluate(std::span<const Signal> signals, double now,
                                  PluginRegistry* events = nullptr);
    void Reset() noexcept;
private:
    std::vector<RuleCondition> conditions_;
    double hold_, last_ = -1;
    std::optional<double> since_, expiry_;
    std::string event_, key_;
    RuleState state_ = RuleState::Unknown;
};
} // namespace lv
