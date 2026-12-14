#pragma once
#include <minvex/Plugin.h>
#include <minvex/VehicleSimulation.h>

namespace lv {
// Borrow the simulation on its owning thread. Keep it alive and stationary in memory
// until the registry is destroyed. Only the plugin should step the world while running.
// Events target the plugin ID via ObjectKey. "pause" takes 0 or 1, "reset" skips advance.
// minvex::robotics_plugin: "control.<actuator>" sets input zero.
Plugin MakeRobotSimulationPlugin(std::string id,RobotSimulation& world,
                                 std::function<void(Scene&,const RobotSimulation&)> observe={});
// minvex::vehicle_plugin: "throttle", "steering", "brake" are normalized inputs.
Plugin MakeVehicleSimulationPlugin(std::string id,VehicleSimulation& vehicle,
                                   std::function<void(Scene&,const VehicleSimulation&)> observe={});
} // namespace lv
