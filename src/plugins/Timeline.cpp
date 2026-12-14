#include <minvex/Timeline.h>
#include <minvex/Scene.h>
#include "DataBindingInternal.h"
#include "Document.h"

namespace lv {
namespace {
using namespace detail::document;
void ValidateMode(TrackInterpolation mode) {
    using enum TrackInterpolation;
    Check(mode==Step || mode==Linear || mode==SmoothStep,"Unknown interpolation.");
}
void ValidateInput(const TimedInput& item) {
    const auto& event=item.Event;
    Check(std::isfinite(item.Time) && item.Time>=0 && std::isfinite(event.Value) &&
          !event.Name.empty() && ValidText(event.Name,MaxPluginNameBytes) &&
          ValidText(event.ObjectKey,MaxPluginNameBytes),"Invalid timeline input.");
}
void ValidateInputs(std::span<const TimedInput> inputs) {
    Check(inputs.size()<=MaxTimelineInputs,"Too many timeline inputs.");
    double previous=0;
    for (const auto& item:inputs) {
        ValidateInput(item);
        Check(item.Time>=previous,"Timeline inputs must be in time order.");
        previous=item.Time;
    }
}
}

Timeline::Timeline(const DataRecording& recording, TrackInterpolation mode) {
    detail::ValidateRecording(recording);
    for (const auto& entry : recording.front().Values) {
        std::vector<TimelineKey> keys;
        keys.reserve(recording.size());
        for (auto& row:recording) keys.push_back({row.Time,row.Values.at(entry.first)});
        AddTrack(entry.first,std::move(keys),mode);
    }
}

void Timeline::AddTrack(std::string channel, std::vector<TimelineKey> keys, TrackInterpolation mode) {
    ValidateMode(mode);
    Check(!channel.empty() && channel!="time" && ValidText(channel,MaxPluginNameBytes) &&
          !tracks_.contains(channel) && tracks_.size()<MaxDataChannels,"Invalid or duplicate timeline channel.");
    Check(!keys.empty() && keys.size()<=MaxDataSamples && keys.size()<=MaxDataValues-keyCount_,
          "Invalid key count.");
    double previous=-1;
    for (auto k:keys) {
        Check(std::isfinite(k.Time) && k.Time>=0 && k.Time>previous && std::isfinite(k.Value),
              "Keys must be finite, nonnegative in time and strictly ordered.");
        previous=k.Time;
    }
    const auto count=keys.size();
    tracks_.emplace(std::move(channel),Track{std::move(keys),mode});
    keyCount_+=count;
    duration_=std::max(duration_,previous);
}

void Timeline::SetInterpolation(std::string_view channel, TrackInterpolation mode) {
    ValidateMode(mode);
    auto it=tracks_.find(channel);
    Check(it!=tracks_.end(),"Missing timeline channel.");
    it->second.Mode=mode;
}

double Timeline::Track::At(double t) const {
    if (t<=Keys.front().Time) return Keys.front().Value;
    if (t>=Keys.back().Time) return Keys.back().Value;
    const auto next=std::ranges::upper_bound(Keys,t,{},&TimelineKey::Time);
    const auto& a=*(next-1);
    if (Mode==TrackInterpolation::Step) return a.Value;
    auto u=(t-a.Time)/(next->Time-a.Time);
    if (Mode==TrackInterpolation::SmoothStep) u=u*u*(3-2*u);
    return std::lerp(a.Value,next->Value,u);
}

void Timeline::SetInputs(std::vector<TimedInput> inputs) {
    ValidateInputs(inputs);
    Check(inputs.empty() || inputs.back().Time<=duration_,"Input beyond timeline duration.");
    inputs_=std::move(inputs);
}

void Timeline::Record(PluginEvent event) {
    Check(inputs_.size()<MaxTimelineInputs,"Too many timeline inputs.");
    TimedInput item{time_,std::move(event)};
    ValidateInput(item);
    inputs_.insert(std::ranges::upper_bound(inputs_,time_,{},&TimedInput::Time),std::move(item));
}

void Timeline::SetRate(double rate) {
    Check(std::isfinite(rate) && rate!=0,"Expected a finite nonzero playback rate.");
    rate_=rate;
}

TimelineFrame Timeline::Sample() const {
    TimelineFrame frame;
    frame.Time=time_;
    for (auto& [name,track] : tracks_) frame.Values.emplace(name,track.At(time_));
    for (auto& input : inputs_) {
        if (input.Time>time_) break;
        frame.Latest.insert_or_assign(input.Event.Name,input.Event);
    }
    return frame;
}

TimelineFrame Timeline::Seek(double seconds) {
    Check(std::isfinite(seconds),"Invalid seek time.");
    time_=std::clamp(seconds,0.,duration_);
    return Sample();
}

TimelineFrame Timeline::Advance(double elapsed) {
    Check(std::isfinite(elapsed) && elapsed>=0,"Invalid frame interval.");
    if (!playing_ || elapsed==0) return Sample();
    const auto previous=time_;
    time_=std::clamp(std::fma(elapsed,rate_,time_),0.,duration_);
    if (rate_>0 ? time_==duration_ : time_==0) Pause();
    auto frame=Sample();
    if (time_>previous) {
        auto first=std::ranges::upper_bound(inputs_,previous,{},&TimedInput::Time);
        for (;first!=inputs_.end() && first->Time<=time_;++first) frame.Events.push_back(first->Event);
    }
    return frame;
}

Result<void> ApplyTimelineFrame(Scene& scene, const TimelineFrame& frame, const TimelineBindings& bindings) {
    auto camera=scene.MainCamera;
    try {
        Check(std::isfinite(frame.Time) && frame.Time>=0,"Invalid timeline time.");
        const auto bind=[&](Vec3& p, const auto& channels) {
            float* axes[]={&p.X,&p.Y,&p.Z};
            for (std::size_t i=0;i<3;++i) {
                if (channels[i].empty()) continue;
                auto it=frame.Values.find(channels[i]);
                Check(it!=frame.Values.end() && std::abs(it->second)<=std::numeric_limits<float>::max(),
                      "Missing or invalid camera channel.");
                *axes[i]=float(it->second);
            }
        };
        bind(camera.Position,bindings.CameraPosition);
        bind(camera.Target,bindings.CameraTarget);
        (void)camera.ViewProjection(1);
        if (!bindings.Objects.empty()) {
            auto result=ApplyDataBindings(scene,bindings.Objects,frame.Values);
            if (!result) return result;
        }
    } catch (const std::invalid_argument& e) {
        return Result<void>::Failure({ErrorCode::InvalidArgument,e.what(),{},{}});
    }
    scene.MainCamera=camera;
    try {
        if (bindings.SampleSimulation) bindings.SampleSimulation(frame.Time);
        if (bindings.UpdateUi) bindings.UpdateUi(frame);
    } catch (const std::exception& e) {
        return Result<void>::Failure({ErrorCode::CallbackFailure,e.what(),{},{}});
    } catch (...) {
        return Result<void>::Failure({ErrorCode::CallbackFailure,"Timeline callback failed.",{},{}});
    }
    return Result<void>::Success();
}

Result<void> SaveTimelineInputs(const std::filesystem::path& path, std::span<const TimedInput> inputs) {
    return File<void>(path,[&] {
        ValidateInputs(inputs);
        auto list=Json::array();
        for (auto& [time,event]:inputs)
            list.push_back({{"time",time},{"name",event.Name},{"objectKey",event.ObjectKey},{"value",event.Value}});
        detail::WriteJsonFile({{"format","MinvexTimelineInputs"},{"version",1},{"inputs",std::move(list)}},
                              path,MaxDataFileBytes);
        return Result<void>::Success();
    });
}

Result<std::vector<TimedInput>> LoadTimelineInputs(const std::filesystem::path& path) {
    return File<std::vector<TimedInput>>(path,[&] {
        auto root=detail::ReadJsonFile(path,MaxDataFileBytes);
        Keys(root,{"format","version","inputs"});
        Header(root,"MinvexTimelineInputs");
        const auto& list=root.at("inputs");
        Check(list.is_array() && list.size()<=MaxTimelineInputs,"Invalid timeline input list.");
        std::vector<TimedInput> inputs;
        for (auto& item:list) {
            Keys(item,{"time","name","objectKey","value"});
            inputs.push_back({Number(item.at("time")),{Name(item.at("name")),
                item.at("objectKey").get<std::string>(),Number(item.at("value"))}});
        }
        ValidateInputs(inputs);
        return Result<std::vector<TimedInput>>::Success(std::move(inputs));
    });
}
} // namespace lv
