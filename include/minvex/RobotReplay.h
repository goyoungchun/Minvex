#pragma once
#include <minvex/Scene.h>

namespace lv {
struct ReplayJoint { std::string ObjectKey, Node; Vec3 Axis{0,0,1}; };
struct ReplaySensor { std::string Name, Unit; };
struct ReplaySample {
    double Time=0;
    std::vector<double> Angles; // Unwrapped degrees, relative to the reference-local rotation.
    std::vector<double> Sensors;
};
struct ReplayEvent { double Time=0; std::string Label, ObjectKey; };
struct RobotRecording {
    std::vector<ReplayJoint> Joints;
    std::vector<ReplaySensor> Sensors;
    std::vector<ReplaySample> Samples;
    std::vector<ReplayEvent> Events;
};
Result<RobotRecording> LoadRobotRecording(const std::filesystem::path& path);

// Binds to Scene user keys on the Scene owner thread. The Scene must outlive the replay.
class RobotReplay {
public:
    RobotReplay(Scene& scene,RobotRecording recording);
    const RobotRecording& Recording() const noexcept { return recording_; }
    double Time() const noexcept { return time_; }
    double Duration() const noexcept { return recording_.Samples.back().Time; }
    std::span<const double> Sensors() const noexcept { return recording_.Samples[sample_].Sensors; }
    std::optional<std::size_t> ActiveEvent() const noexcept;
    ObjectId SeekEvent(std::size_t index);
    void Seek(double seconds); // Clamps to the recording; angles interpolate, sensor values hold.
private:
    struct Channel { std::size_t Target; JointId Joint; Vec3 Axis; Transform Reference; };
    struct Target { ObjectId Id; ModelHandle Model; };
    Scene& scene_;
    RobotRecording recording_;
    std::vector<Target> targets_;
    std::vector<Channel> channels_;
    std::vector<ObjectId> eventObjects_;
    double time_=0;
    std::size_t sample_=0;
};
} // namespace lv
