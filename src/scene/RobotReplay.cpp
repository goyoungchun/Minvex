#include <minvex/RobotReplay.h>
#include "core/JsonFile.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <set>
#include <type_traits>

namespace lv {
namespace {
void Require(bool ok,const char* error) { if (!ok) { throw std::invalid_argument(error); } }
double Number(const nlohmann::json& value) {
    Require(value.is_number(),"Replay times and channel values must be numbers.");
    const auto number=value.get<double>();
    Require(std::isfinite(number),"Replay values must be finite.");
    return number;
}
void Validate(const RobotRecording& r) {
    Require(!r.Joints.empty() && r.Joints.size()<=128 && r.Sensors.size()<=64 && r.Events.size()<=4096 &&
        !r.Samples.empty() && r.Samples.size()<=100000 && r.Samples.front().Time==0,"Invalid replay dimensions or start time.");
    const auto text=[](std::string_view s){return !s.empty() && s.size()<=256 && s.find('\0')==std::string_view::npos;};
    std::set<std::pair<std::string,std::string>> joints;
    for (const auto& joint:r.Joints) {
        const double length=std::hypot(double(joint.Axis.X),double(joint.Axis.Y),double(joint.Axis.Z));
        Require(text(joint.ObjectKey) && text(joint.Node) && std::isfinite(length) && length>0 &&
            joints.emplace(joint.ObjectKey,joint.Node).second,"Invalid or duplicate joint channel.");
    }
    std::set<std::string_view> names;
    for (const auto& sensor:r.Sensors) {
        Require(text(sensor.Name) && (sensor.Unit.empty() || text(sensor.Unit)) && names.insert(sensor.Name).second,"Invalid or duplicate sensor.");
    }
    double previous=-1;
    for (const auto& sample:r.Samples) {
        Require(std::isfinite(sample.Time) && sample.Time>previous && sample.Angles.size()==r.Joints.size() &&
            sample.Sensors.size()==r.Sensors.size(),"Replay samples must have increasing times and all channels.");
        for (double angle:sample.Angles) { Require(std::isfinite(angle) && std::abs(angle)<=1e9,"Invalid angle sample."); }
        for (double value:sample.Sensors) { Require(std::isfinite(value),"Invalid sensor sample."); }
        previous=sample.Time;
    }
    previous=0;
    for (const auto& event:r.Events) {
        Require(std::isfinite(event.Time) && event.Time>=previous && event.Time<=r.Samples.back().Time &&
            text(event.Label) && (event.ObjectKey.empty() || text(event.ObjectKey)),"Invalid or unsorted replay event.");
        previous=event.Time;
    }
}
}

Result<RobotRecording> LoadRobotRecording(const std::filesystem::path& path) {
    try {
        const auto root=detail::ReadJsonFile(path,16*1024*1024);
        Require(root.at("format")=="MinvexRobotReplay" && root.at("version")==1,"Unsupported robot replay format.");
        const auto list=[&](const char* key,std::size_t limit) -> const nlohmann::json& {
            const auto& values=root.at(key);
            Require(values.is_array() && values.size()<=limit,"Invalid replay list.");
            return values;
        };
        RobotRecording r;
        for (const auto& joint:list("joints",128)) {
            const auto& axis=joint.at("axis");
            Require(axis.is_array() && axis.size()==3,"A joint axis requires three coordinates.");
            r.Joints.push_back({joint.at("object"),joint.at("node"),
                {float(Number(axis[0])),float(Number(axis[1])),float(Number(axis[2]))}});
        }
        for (const auto& sensor:list("sensors",64)) { r.Sensors.push_back({sensor.at("name"),sensor.at("unit")}); }
        for (const auto& row:list("samples",100000)) {
            Require(row.at("angles").is_array() && row.at("angles").size()==r.Joints.size() &&
                row.at("sensors").is_array() && row.at("sensors").size()==r.Sensors.size(),"Invalid replay sample width.");
            auto& sample=r.Samples.emplace_back();
            sample.Time=Number(row.at("time"));
            for (const auto& value:row.at("angles")) { sample.Angles.push_back(Number(value)); }
            for (const auto& value:row.at("sensors")) { sample.Sensors.push_back(Number(value)); }
        }
        for (const auto& event:list("events",4096)) {
            r.Events.push_back({Number(event.at("time")),event.at("label"),event.value("object",std::string{})});
        }
        Validate(r);
        return Result<RobotRecording>::Success(std::move(r));
    } catch (const std::exception& error) {
        return Result<RobotRecording>::Failure({ErrorCode::InvalidData,error.what(),"Check replay channels and timestamps.",path});
    }
}

RobotReplay::RobotReplay(Scene& scene,RobotRecording recording) : scene_(scene),recording_(std::move(recording)) {
    Validate(recording_);
    for (const auto& joint:recording_.Joints) {
        const auto id=scene.FindObjectByUserKey(joint.ObjectKey);
        const auto& object=scene.GetObject(id);
        Require(bool(object.Model) && !object.LeaderPose,"Replay requires an independently posed model.");
        const auto node=FindSkeletonJoint(object.Model->Skeleton,joint.Node);
        const auto& reference=object.Model->Skeleton.Joints[node];
        Require(reference.Editable,"Replay joints require editable reference transforms.");
        const auto found=std::ranges::find(targets_,id,&Target::Id);
        const auto index=static_cast<std::size_t>(found-targets_.begin());
        if (found==targets_.end()) { targets_.push_back({id,object.Model}); }
        const auto axis=joint.Axis;
        const double length=std::hypot(double(axis.X),double(axis.Y),double(axis.Z));
        channels_.push_back({index,node,{float(axis.X/length),float(axis.Y/length),float(axis.Z/length)},reference.ReferenceLocal});
    }
    for (const auto& event:recording_.Events) {
        const auto id=event.ObjectKey.empty() ? NoObject : scene.FindObjectByUserKey(event.ObjectKey);
        Require(event.ObjectKey.empty() || id,"Replay event target is missing.");
        eventObjects_.push_back(id);
    }
    Seek(0);
}

void RobotReplay::Seek(double seconds) {
    Require(std::isfinite(seconds),"Replay time must be finite.");
    const double time=std::clamp(seconds,0.0,Duration());
    const auto& samples=recording_.Samples;
    const auto upper=std::ranges::upper_bound(samples,time,{},&ReplaySample::Time);
    const auto& a=*std::prev(upper);
    const auto& b=upper==samples.end() ? a : *upper;
    const double fraction=b.Time==a.Time ? 0 : (time-a.Time)/(b.Time-a.Time);
    std::vector<AnimationPlayer> players;
    std::vector<PoseAsset> poses;
    for (const auto& target:targets_) {
        const auto& object=scene_.GetObject(target.Id);
        Require(object.Model==target.Model && !object.LeaderPose,"Replay target model or pose source changed.");
        players.push_back(object.Animation);
        poses.push_back(object.Animation.Overrides());
    }
    for (std::size_t i=0;i<channels_.size();++i) {
        const auto& channel=channels_[i];
        const auto angle=std::remainder(std::lerp(a.Angles[i],b.Angles[i],fraction),360.)*std::numbers::pi/360.;
        const auto n=channel.Axis;
        const float s=float(std::sin(angle)),w=float(std::cos(angle)),x=n.X*s,y=n.Y*s,z=n.Z*s;
        auto local=channel.Reference;
        const auto p=local.Rotation;
        local.Rotation={p.W*x+p.X*w+p.Y*z-p.Z*y,p.W*y-p.X*z+p.Y*w+p.Z*x,
            p.W*z+p.X*y-p.Y*x+p.Z*w,p.W*w-p.X*x-p.Y*y-p.Z*z};
        auto& pose=poses[channel.Target];
        const auto found=std::ranges::find(pose.Joints,channel.Joint,&PoseJoint::Joint);
        if (found==pose.Joints.end()) { pose.Joints.push_back({channel.Joint,local}); }
        else { found->Local=local; }
    }
    for (std::size_t i=0;i<targets_.size();++i) { players[i].ApplyPose(poses[i]); }
    static_assert(std::is_nothrow_move_assignable_v<AnimationPlayer>);
    for (std::size_t i=0;i<targets_.size();++i) { scene_.GetAnimation(targets_[i].Id)=std::move(players[i]); }
    time_=time;
    sample_=static_cast<std::size_t>(&a-samples.data());
}

std::optional<std::size_t> RobotReplay::ActiveEvent() const noexcept {
    const auto& events=recording_.Events;
    const auto upper=std::ranges::upper_bound(events,time_,{},&ReplayEvent::Time);
    return upper==events.begin() ? std::nullopt : std::optional{static_cast<std::size_t>(upper-events.begin()-1)};
}
ObjectId RobotReplay::SeekEvent(std::size_t index) {
    const auto target=eventObjects_.at(index);
    if (target) { (void)scene_.GetObject(target); }
    Seek(recording_.Events.at(index).Time);
    return target;
}
} // namespace lv
