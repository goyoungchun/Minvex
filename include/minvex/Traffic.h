#pragma once
#include <minvex/Math.h>
#include <cstdint>
#include <span>
#include <vector>

namespace lv {
struct LaneSignal {
    unsigned Period=1, Start=0, Green=1; // Ticks. No wrap within a period.
    bool Allows(std::uint64_t tick) const noexcept {
        return Period && tick%Period>=Start && tick%Period-Start<Green;
    }
};
struct RoadLane {
    unsigned From, To; // Node indices. Each directed lane is a straight segment.
    double Speed=10;   // metres per second
    LaneSignal Signal{}; // At the downstream end
    unsigned Junction=0; // 1..256 share a lock across distinct stop lines. Zero uses To.
};
struct RoadTrip {
    std::vector<unsigned> Lanes;
    double StartMeters=0;
};
struct TrafficOptions {
    double TickSeconds=.1, Separation=4;
    unsigned ClearanceTicks=10;
    std::uint32_t Seed=1;
};
struct VehicleProgress {
    Vec3 Position{};
    unsigned Lane=0;
    double Meters=0;
    std::uint64_t ArrivalTick=0; // Zero while on the road
};
struct Crossing {
    unsigned Vehicle, Node;
    std::uint64_t Tick;
    bool operator==(const Crossing&) const = default;
};
class Traffic {
public:
    Traffic(std::vector<Vec3> nodes, std::vector<RoadLane> lanes, std::vector<RoadTrip> trips,
            TrafficOptions options={});
    void Step();
    void Reset();
    std::uint64_t Tick() const noexcept { return tick_; }
    std::span<const VehicleProgress> Vehicles() const noexcept { return vehicles_; }
    std::span<const Crossing> Crossings() const noexcept { return crossings_; }
private:
    Vec3 Position(unsigned lane,double distance) const;
    TrafficOptions options_;
    std::vector<Vec3> nodes_;
    std::vector<RoadLane> lanes_;
    std::vector<double> lengths_;
    std::vector<RoadTrip> trips_;
    std::vector<unsigned> order_,frontToBack_,legs_;
    std::vector<std::uint64_t> freeAt_;
    std::vector<VehicleProgress> vehicles_;
    std::vector<Crossing> crossings_;
    std::uint64_t tick_=0;
};
} // namespace lv
