#include "DynamicsPluginInternal.h"

namespace lv {
Plugin MakeRobotSimulationPlugin(std::string id,RobotSimulation& world,
                                 std::function<void(Scene&,const RobotSimulation&)> observe) {
    auto controls=[](RobotSimulation& sim,const PluginEvent& event) {
        constexpr std::string_view prefix="control.";
        if (event.Name.starts_with(prefix))
            return sim.SetControl(std::string_view(event.Name).substr(prefix.size()),event.Value);
        return Result<void>::Success();
    };
    auto plugin=detail::FixedStepPlugin(std::move(id),world,world.TimeStep(),controls,std::move(observe));
    plugin.Module="robotics_plugin";
    return plugin;
}
} // namespace lv
