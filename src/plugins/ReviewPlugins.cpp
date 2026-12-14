#include <minvex/ReviewPlugins.h>
#include <algorithm>
#include <memory>
#include <stdexcept>
#include <utility>

namespace lv {
Plugin MakeRobotReplayPlugin(std::string id,RobotRecording recording,
                             std::function<void(const RobotReplay&)> observe) {
    struct State {
        std::optional<RobotReplay> Replay;
        bool Paused=false;
    };
    auto state=std::make_shared<State>();
    Plugin plugin;
    plugin.Module="review_plugins";
    plugin.Id=id;
    plugin.OnStart=[state,data=std::move(recording)](Scene& scene) {
        if (state->Replay)
            return Result<void>::Failure({ErrorCode::InvalidState,"Replay is already bound.",{},{}});
        state->Replay.emplace(scene,data);
        state->Paused=false;
        return Result<void>::Success();
    };
    plugin.OnTick=[state,id=std::move(id),observe=std::move(observe)](Scene&,const PluginFrame& frame) {
        auto& replay=state->Replay.value();
        std::optional<double> seek;
        for (const auto& event:frame.Events) {
            if (event.ObjectKey!=id) continue;
            if (event.Name=="seek") seek=event.Value;
            if (event.Name=="pause") {
                if (event.Value!=0 && event.Value!=1)
                    return Result<void>::Failure({ErrorCode::InvalidArgument,"Expected pause 0 or 1.",{},{}});
                state->Paused=event.Value!=0;
            }
        }
        replay.Seek(seek ? *seek : replay.Time()+(state->Paused?0:frame.DeltaSeconds));
        if (observe) observe(replay);
        return Result<void>::Success();
    };
    plugin.OnStop=[state](Scene&){ state->Replay.reset(); };
    return plugin;
}

Plugin MakeFitReviewPlugin(std::string id,std::vector<std::string> keys,
                           std::function<void(const FitReview&)> observe,float toleranceMeters) {
    if (!observe || keys.empty() || keys.size()>8) throw std::invalid_argument("Expected observer and 1..8 garments.");
    Plugin plugin;
    plugin.Module="review_plugins";
    plugin.Id=id;
    plugin.OnTick=[id=std::move(id),keys=std::move(keys),observe=std::move(observe),toleranceMeters]
        (Scene& scene,const PluginFrame& frame) {
        if (frame.FirstTick || std::ranges::any_of(frame.Events,[&](const auto& e) {
            return e.ObjectKey==id && e.Name=="review";
        })) {
            std::vector<ObjectId> outfit;
            for (const auto& key:keys) {
                auto object=scene.FindObjectByUserKey(key);
                if (object==NoObject)
                    return Result<void>::Failure({ErrorCode::InvalidHandle,"Missing garment: "+key,{},{}});
                outfit.push_back(object);
            }
            observe(ReviewOutfit(scene,outfit,toleranceMeters));
        }
        return Result<void>::Success();
    };
    return plugin;
}
} // namespace lv
