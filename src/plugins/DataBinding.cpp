#include "DataBindingInternal.h"
#include "core/Utf8.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <memory>
#include <set>
#include <string_view>
#include <tuple>

namespace lv {
namespace {
bool ValidKey(std::string_view key) {
    return !key.empty() && key.size() <= MaxPluginNameBytes && key.find('\0') == key.npos && detail::ValidUtf8(key);
}
void ValidateValues(const DataValues& values) {
    if (values.empty() || values.size() > MaxDataChannels)
        throw std::invalid_argument("Invalid channel count.");
    for (const auto& [channel, value] : values) {
        if (!ValidKey(channel) || channel == "time" || !std::isfinite(value))
            throw std::invalid_argument("Invalid channel name or value.");
    }
}

struct Playback {
    std::vector<DataBinding> Bindings;
    DataRecording Samples;
};
}

DataInbox::Session DataInbox::Open() {
    std::lock_guard lock(mutex_);
    samples_.clear();
    lastTime_ = lastDrain_ = -1;
    dropped_ = 0;
    open_ = true;
    return ++session_;
}

void DataInbox::Close(Session session) {
    std::lock_guard lock(mutex_);
    if (session != session_) return;
    open_ = false;
    samples_.clear();
}

Result<void> DataInbox::Push(Session session, DataSample sample) {
    try {
        detail::ValidateSample(sample);
    } catch (const std::invalid_argument& e) {
        return Result<void>::Failure({ErrorCode::InvalidData, e.what(), {}, {}});
    }
    std::lock_guard lock(mutex_);
    if (!open_ || session != session_)
        return Result<void>::Failure({ErrorCode::InvalidState, "Inactive input session.", {}, {}});
    if (sample.Time <= lastTime_)
        return Result<void>::Failure({ErrorCode::InvalidData, "Out-of-order sample or invalid time.", {}, {}});
    samples_.push_back(std::move(sample));
    lastTime_ = samples_.back().Time;
    if (samples_.size() > Capacity) {
        samples_.pop_front();
        ++dropped_;
    }
    return Result<void>::Success();
}

Result<DataBatch> DataInbox::Drain(Session session, double now, double maxAge) {
    std::lock_guard lock(mutex_);
    if (!open_ || session != session_)
        return Result<DataBatch>::Failure({ErrorCode::InvalidState, "Inactive input session.", {}, {}});
    if (!std::isfinite(now) || !std::isfinite(maxAge) || now < 0 || now < lastDrain_ || maxAge < 0)
        return Result<DataBatch>::Failure({ErrorCode::InvalidArgument, "Invalid clock or sample lifetime.", {}, {}});
    DataBatch batch;
    batch.Samples.reserve(samples_.size());
    batch.Dropped = std::exchange(dropped_, 0);
    lastDrain_ = now;
    while (!samples_.empty() && samples_.front().Time <= now) {
        if (now - samples_.front().Time > maxAge) ++batch.Expired;
        else batch.Samples.push_back(std::move(samples_.front()));
        samples_.pop_front();
    }
    return Result<DataBatch>::Success(std::move(batch));
}

void detail::ValidateBindings(std::span<const DataBinding> bindings) {
    using enum SceneProperty;
    if (bindings.empty() || bindings.size() > MaxPropertyWrites)
        throw std::invalid_argument("Invalid binding count.");
    std::set<std::tuple<std::string_view, SceneProperty, std::size_t>> fields;
    for (const auto& b : bindings) {
        auto field = b.Target.Property;
        if (!ValidKey(b.Channel) || b.Channel == "time" || !ValidKey(b.Target.ObjectKey) ||
            !std::isfinite(b.Scale) || !std::isfinite(b.Offset) ||
            (b.Threshold && !std::isfinite(*b.Threshold)) || field < PositionX || field > Blue ||
            (field < Red && b.Target.Material != 0))
            throw std::invalid_argument("Invalid channel, target or conversion.");
        if (field == RotationY || field == RotationZ) field = RotationX;
        if (!fields.emplace(b.Target.ObjectKey, field, b.Target.Material).second)
            throw std::invalid_argument("Duplicate binding destination.");
    }
}

void detail::ValidateSample(const DataSample& sample) {
    if (!std::isfinite(sample.Time) || sample.Time < 0)
        throw std::invalid_argument("Invalid sample time.");
    ValidateValues(sample.Values);
}

void detail::ValidateRecording(const DataRecording& recording) {
    if (recording.empty() || recording.size() > MaxDataSamples || recording.front().Time != 0 ||
        recording.front().Values.size() * recording.size() > MaxDataValues)
        throw std::invalid_argument("Recording must start at zero and fit sample limits.");
    double previous = -1;
    const auto& first = recording.front().Values;
    for (const auto& sample : recording) {
        detail::ValidateSample(sample);
        if (sample.Time <= previous)
            throw std::invalid_argument("Sample times must be finite and strictly increasing.");
        previous = sample.Time;
        if (!std::ranges::equal(first, sample.Values, [](const auto& a, const auto& b) { return a.first == b.first; }))
            throw std::invalid_argument("Channel names must match across samples.");
    }
}

Result<void> ApplyDataBindings(Scene& scene, std::span<const DataBinding> bindings, const DataValues& values) {
    try {
        detail::ValidateBindings(bindings);
        ValidateValues(values);
        std::vector<PropertyWrite> writes;
        writes.reserve(bindings.size());
        for (const auto& binding : bindings) {
            const auto channel = values.find(binding.Channel);
            if (channel == values.end()) throw std::invalid_argument("Missing channel: " + binding.Channel);
            const double value = channel->second * binding.Scale + binding.Offset;
            if (!std::isfinite(value)) throw std::invalid_argument("Conversion overflow: " + binding.Channel);
            writes.push_back({binding.Target, binding.Threshold ? double(value >= *binding.Threshold) : value});
        }
        return ApplyProperties(scene, writes);
    } catch (const std::invalid_argument& e) {
        return Result<void>::Failure({ErrorCode::InvalidData, e.what(), {}, {}});
    }
}

Result<Plugin> MakeDataReplay(std::string id, std::vector<DataBinding> bindings, DataRecording recording) {
    try {
        if (!ValidKey(id)) throw std::invalid_argument("Invalid replay ID.");
        detail::ValidateBindings(bindings);
        detail::ValidateRecording(recording);
        for (const auto& b : bindings) {
            if (!recording.front().Values.contains(b.Channel))
                throw std::invalid_argument("Missing channel: " + b.Channel);
        }
        auto state = std::make_shared<const Playback>(Playback{std::move(bindings), std::move(recording)});
        Plugin plugin;
        plugin.Module = "data_binding";
        plugin.Id = id;
        plugin.OnStart = [state](Scene& scene) {
            return ApplyDataBindings(scene, state->Bindings, state->Samples.front().Values);
        };
        plugin.OnTick = [state, id, time = 0.](Scene& scene, const PluginFrame& frame) mutable {
            time = (frame.FirstTick ? 0. : time) + frame.DeltaSeconds;
            for (const auto& event : frame.Events)
                if (event.Name == "seek" && event.ObjectKey == id) time = event.Value;
            time = std::clamp(time, 0., state->Samples.back().Time);
            const auto next = std::ranges::upper_bound(state->Samples, time, {}, &DataSample::Time);
            return ApplyDataBindings(scene, state->Bindings, std::prev(next)->Values);
        };
        return Result<Plugin>::Success(std::move(plugin));
    } catch (const std::invalid_argument& e) {
        return Result<Plugin>::Failure({ErrorCode::InvalidData, e.what(), {}, {}});
    }
}
} // namespace lv
