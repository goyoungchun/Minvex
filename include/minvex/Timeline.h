#pragma once
#include <minvex/DataBinding.h>
#include <array>

namespace lv {
enum class TrackInterpolation { Step, Linear, SmoothStep };
struct TimelineKey { double Time, Value; };
struct TimedInput { double Time; PluginEvent Event; };
inline constexpr std::size_t MaxTimelineInputs = 4096;

struct TimelineFrame {
    double Time = 0;
    DataValues Values;
    std::map<std::string,PluginEvent,std::less<>> Latest; // Last input per event name through Time.
    std::vector<PluginEvent> Events; // Only forward Advance produces events, in (previous, Time].
};

// Owns all keys and inputs. Starts paused at zero. Time is in seconds.
class Timeline {
public:
    Timeline() = default;
    explicit Timeline(const DataRecording& recording, TrackInterpolation mode = TrackInterpolation::Step);
    void AddTrack(std::string channel, std::vector<TimelineKey> keys,
                  TrackInterpolation mode = TrackInterpolation::Linear);
    void SetInterpolation(std::string_view channel, TrackInterpolation mode);
    void SetInputs(std::vector<TimedInput> inputs);
    void Record(PluginEvent event); // Insert at the cursor, after existing inputs at that time.
    std::span<const TimedInput> Inputs() const noexcept { return inputs_; }
    double Duration() const noexcept { return duration_; }
    double Time() const noexcept { return time_; }
    void SetRate(double rate);
    double Rate() const noexcept { return rate_; }
    void Play() noexcept { playing_ = true; }
    void Pause() noexcept { playing_ = false; }
    bool Playing() const noexcept { return playing_; }
    TimelineFrame Sample() const;
    TimelineFrame Seek(double seconds); // Clamp without emitting events.
    TimelineFrame Advance(double elapsedSeconds);
private:
    struct Track {
        std::vector<TimelineKey> Keys;
        TrackInterpolation Mode;
        double At(double seconds) const;
    };
    std::map<std::string,Track,std::less<>> tracks_;
    std::vector<TimedInput> inputs_;
    std::size_t keyCount_ = 0;
    double duration_ = 0, time_ = 0, rate_ = 1;
    bool playing_ = false;
};

struct TimelineBindings {
    std::vector<DataBinding> Objects;
    std::array<std::string,3> CameraPosition{}, CameraTarget{}; // Empty axis leaves it unchanged.
    // Sample absolute time, including on seek. Host supplies seekable simulation and UI adapters.
    std::function<void(double)> SampleSimulation;
    std::function<void(const TimelineFrame&)> UpdateUi;
};
Result<void> ApplyTimelineFrame(Scene& scene, const TimelineFrame& frame, const TimelineBindings& bindings);
Result<void> SaveTimelineInputs(const std::filesystem::path& path, std::span<const TimedInput> inputs);
Result<std::vector<TimedInput>> LoadTimelineInputs(const std::filesystem::path& path);
} // namespace lv
