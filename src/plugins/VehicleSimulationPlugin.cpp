#include "DynamicsPluginInternal.h"

namespace lv {
Plugin MakeVehicleSimulationPlugin(std::string id,VehicleSimulation& vehicle,
                                   std::function<void(Scene&,const VehicleSimulation&)> observe) {
    struct Command {
        VehicleControls Input{};
        Result<void> operator()(VehicleSimulation& sim,const PluginEvent& event) {
            if (event.Name=="throttle") Input.Throttle=event.Value;
            else if (event.Name=="steering") Input.Steering=event.Value;
            else if (event.Name=="brake") Input.Brake=event.Value;
            else return Result<void>::Success();
            return sim.SetControls(Input);
        }
    };
    auto plugin=detail::FixedStepPlugin(std::move(id),vehicle,vehicle.World().TimeStep(),Command{},std::move(observe));
    plugin.Module="vehicle_plugin";
    return plugin;
}
} // namespace lv
