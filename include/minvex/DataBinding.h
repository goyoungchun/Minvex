#pragma once

#include <minvex/Plugin.h>
#include <minvex/Properties.h>
#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <string_view>

namespace lv {
inline constexpr std::size_t MaxDataFileBytes = 4 * 1024 * 1024;
inline constexpr std::size_t MaxDataSamples = 65536, MaxDataChannels = 64, MaxDataValues = 524288;

struct DataBinding {
    std::string Channel;
    PropertyTarget Target;
    double Scale = 1, Offset = 0;
    std::optional<double> Threshold; // If present, converted value >= threshold maps to 1, else 0.
};
using DataValues = std::map<std::string, double, std::less<>>;
struct DataSample {
    double Time = 0;
    DataValues Values;
};
using DataRecording = std::vector<DataSample>;

struct DataBatch {
    DataRecording Samples;
    std::size_t Dropped = 0, Expired = 0;
};

// Only the inbox crosses threads. A new session invalidates old producers.
class DataInbox final {
public:
    using Session = std::uint64_t;
    static constexpr std::size_t Capacity = 256;
    Session Open();
    void Close(Session session);
    Result<void> Push(Session session, DataSample sample);
    // Both times are seconds on the same monotonic clock as DataSample::Time.
    // Returns fresh, due samples in order. Future samples stay queued.
    Result<DataBatch> Drain(Session session, double now, double maxAge);

private:
    std::mutex mutex_;
    std::deque<DataSample> samples_;
    Session session_ = 0;
    bool open_ = false;
    std::size_t dropped_ = 0;
    double lastTime_ = -1, lastDrain_ = -1;
};

Result<std::vector<DataBinding>> LoadDataBindings(const std::filesystem::path& path);
Result<void> SaveDataBindings(const std::filesystem::path& path, std::span<const DataBinding> bindings);
Result<DataRecording> LoadDataRecording(const std::filesystem::path& path); // .csv or .json
Result<DataSample> ParseDataSample(std::string_view json); // One live JSON object, up to 16 KiB.

// Apply one complete numeric sample on the Scene thread.
Result<void> ApplyDataBindings(Scene& scene, std::span<const DataBinding> bindings, const DataValues& values);

// Holds each sample until the next time. Start resets time to zero. A "seek" event
// with ObjectKey equal to the plugin ID sets absolute seconds instead of advancing.
Result<Plugin> MakeDataReplay(std::string id, std::vector<DataBinding> bindings, DataRecording recording);
// In-memory MinvexDataBindings document and JSON sample array, each <= MaxDataFileBytes.
Result<Plugin> ParseDataReplay(std::string id, std::string_view bindings, std::string_view recording);
} // namespace lv
