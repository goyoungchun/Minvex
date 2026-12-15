#pragma once
#include <minvex/ProjectProfile.h>
#include <minvex/Rules.h>
#include <minvex/Scene.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace building {
// App-owned one-minute dispatch model from the Quick Start pavilion. The
// gallery shows the battery fraction and flags a high building load.
struct Microgrid {
    static constexpr double Capacity = 8; // kWh
    int Minute = 8 * 60;
    double Energy = 2, Seconds = 0;
    bool ChargingCar = false;
    lv::ThresholdRule Alarm{{{"demand", lv::SignalUnit::Kilowatt, 5, 4}}, 0, "load", "pavilion"};

    double Sun() const {
        return std::max(0., std::sin((Minute - 360) * std::numbers::pi / 720.));
    }
    lv::Result<lv::Signal> Demand() const {
        using enum lv::SignalUnit;
        const auto sun = Sun();
        const auto shade = std::clamp((sun - .28) * 1.6, 0., 1.);
        const lv::Signal loads[] = {
            {"base", "pavilion", Watt, 450},
            {"occupancy", "pavilion", Kilowatt, Minute >= 420 && Minute < 1080 ? 1.4 : 0.},
            {"lighting", "pavilion", Watt, 650 * std::clamp(1. - 4 * sun, 0., 1.)},
            {"cooling", "pavilion", Kilowatt, 1.15 * sun * (1. - .65 * shade)},
            {"car", "pavilion", Watt, ChargingCar ? 3600. : 0.}
        };
        return lv::SumSignals(loads, Kilowatt, 0);
    }

    lv::Result<void> Tick(lv::Scene& scene, const lv::PluginFrame& frame,
                          const std::array<lv::PropertyTarget, 2>& targets) {
        if (frame.DeltaSeconds > 86400)
            return lv::Result<void>::Failure({lv::ErrorCode::InvalidArgument, "Step exceeds one simulation day.", {}, {}});
        for (const auto& event : frame.Events)
            if (event.Name == "charge" && event.ObjectKey == "pavilion") ChargingCar = event.Value > 0;
        const auto until = Seconds + frame.DeltaSeconds;
        auto demand = Demand();
        for (auto next = (std::floor(Seconds / 60.) + 1.) * 60.; next <= until; next += 60.) {
            if (!demand) return lv::Result<void>::Failure(demand.Error());
            const auto solar = 14 * .4 * Sun();
            const auto battery = std::clamp(solar - demand.Value().Value, -3., 3.);
            Energy = std::clamp(Energy + battery / 60., 0., Capacity);
            Minute = (Minute + 1) % 1440;
            demand = Demand();
        }
        Seconds = until;
        if (!demand) return lv::Result<void>::Failure(demand.Error());
        auto signal = std::move(demand).Value();
        signal.Name = "demand";
        signal.Time = Seconds;
        auto result = Alarm.Evaluate({&signal, 1}, Seconds);
        if (!result) return lv::Result<void>::Failure(result.Error());
        const lv::PropertyWrite values[] = {
            {targets[0], std::max(.005, Energy / Capacity)},
            {targets[1], result.Value().State == lv::RuleState::Warning ? 1. : 0.}
        };
        return lv::ApplyProperties(scene, values);
    }
};

inline lv::Result<lv::Plugin> MakePower(const lv::Scene&, const lv::ProjectInstance& instance) {
    if (instance.Writes.size() != 2 || instance.Writes[0].Property != lv::SceneProperty::ScaleY ||
        instance.Writes[1].Property != lv::SceneProperty::Visible)
        return lv::Result<lv::Plugin>::Failure({lv::ErrorCode::InvalidData,
            "Declare a battery scale.y followed by a load warning visible target.", {}, {}});
    const std::array targets{instance.Writes[0], instance.Writes[1]};
    lv::Plugin plugin;
    plugin.OnTick = [targets, grid = Microgrid{}](lv::Scene& scene, const lv::PluginFrame& frame) mutable {
        return grid.Tick(scene, frame, targets);
    };
    return lv::Result<lv::Plugin>::Success(std::move(plugin));
}
} // namespace building
