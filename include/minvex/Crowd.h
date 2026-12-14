#pragma once
#include <minvex/Simulation.h>

namespace lv {
struct Walker {
    Vec3 Start, Goal;
    float Speed=1.4f;
};
struct WalkerState {
    Vec3 Position;
    bool Arrived=false, Queued=false;
};
struct CrowdStats {
    unsigned Arrived=0, Queued=0;
    double PeakPerSquareMeter=0;
};
// Single-owner thread. Uses Simulation's solid navigation and transient obstacles.
class Crowd {
public:
    Crowd(NavigationGrid grid, std::span<const Walker> people, float radius=.25f,
          SimulationOptions options={});
    CrowdStats Step();
    void Reset();
    void SetObstacle(NavigationObstacleId id, NavigationObstacle obstacle);
    bool RemoveObstacle(NavigationObstacleId id);
    std::span<const WalkerState> People() const noexcept { return people_; }
    // X fastest, in the navigation layout's cells.
    std::span<const double> Density() const noexcept { return density_; }
    CrowdStats Stats() const noexcept { return stats_; }
private:
    void Count();
    Simulation simulation_;
    std::vector<SimulationAgentId> agents_;
    std::vector<WalkerState> people_;
    std::vector<double> density_;
    double separation_;
    CrowdStats stats_;
};
} // namespace lv
