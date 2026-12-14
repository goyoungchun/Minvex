#pragma once
#include <minvex/DynamicsPlugins.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace lv::detail {
template<class World,class Controls>
Plugin FixedStepPlugin(std::string id,World& world,double step,Controls controls,
                       std::function<void(Scene&,const World&)> observe) {
    Plugin plugin;
    plugin.Id=id;
    plugin.OnTick=[id=std::move(id),&world,step,controls,observe=std::move(observe),fraction=0.,paused=false]
        (Scene& scene,const PluginFrame& frame) mutable {
        if (frame.FirstTick) {
            fraction=0;
            paused=false;
            controls=Controls{};
        }
        bool reset=false;
        for (const auto& event:frame.Events) {
            if (event.ObjectKey!=id) continue;
            if (event.Name=="pause") {
                if (event.Value!=0 && event.Value!=1)
                    return Result<void>::Failure({ErrorCode::InvalidArgument,"Expected pause 0 or 1.",{},{}});
                paused=event.Value!=0;
            } else if (event.Name=="reset") {
                world.Reset();
                controls=Controls{};
                fraction=0;
                reset=true;
            } else if (auto result=controls(world,event); !result) return result;
        }
        if (!paused && !reset) {
            const double total=fraction+frame.DeltaSeconds/step;
            if (!(total>=0 && total<10001))
                return Result<void>::Failure({ErrorCode::InvalidArgument,"Frame exceeds 10000 fixed steps.",{},{}});
            // Snap only floating-point roundoff at a whole tick boundary.
            const auto tolerance=8*std::numeric_limits<double>::epsilon()*std::max(total,1.);
            const auto ticks=std::size_t(std::floor(total+tolerance));
            if (ticks>10000)
                return Result<void>::Failure({ErrorCode::InvalidArgument,"Frame exceeds 10000 fixed steps.",{},{}});
            fraction=std::max(0.,total-double(ticks));
            if (ticks) {
                if (auto result=world.Step(ticks); !result) return result;
            }
        }
        if (observe) observe(scene,world);
        return Result<void>::Success();
    };
    return plugin;
}
} // namespace lv::detail
