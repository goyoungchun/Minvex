#include <minvex/Traffic.h>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <random>
#include <stdexcept>

namespace lv {
namespace {
void Check(bool ok) {
    if (!ok) throw std::invalid_argument("Invalid road network, route or vehicle spacing.");
}
}
Traffic::Traffic(std::vector<Vec3> nodes,std::vector<RoadLane> lanes,std::vector<RoadTrip> trips,TrafficOptions options)
    : options_(options), nodes_(std::move(nodes)), lanes_(std::move(lanes)), trips_(std::move(trips)) {
    Check(nodes_.size()>=2 && nodes_.size()<=4096 && !lanes_.empty() && lanes_.size()<=8192 &&
          trips_.size()<=1024 && options.TickSeconds>0 && options.TickSeconds<=1 &&
          options.Separation>0 && std::isfinite(options.Separation) && options.ClearanceTicks>0);
    for (auto p:nodes_) Check(std::isfinite(p.X) && std::isfinite(p.Y) && std::isfinite(p.Z));
    for (const auto& lane:lanes_) {
        auto s=lane.Signal;
        Check(lane.From<nodes_.size() && lane.To<nodes_.size() && lane.Speed>0 &&
              lane.Junction<=256 && s.Period && s.Start<s.Period && s.Green<=s.Period-s.Start);
        const auto a=nodes_[lane.From], b=nodes_[lane.To];
        const double length=std::hypot(double(a.X)-b.X,double(a.Y)-b.Y,double(a.Z)-b.Z);
        Check(length>=options.Separation && lane.Speed*options.TickSeconds<=options.Separation);
        lengths_.push_back(length);
    }
    std::size_t events=0;
    for (auto& trip:trips_) {
        Check(!trip.Lanes.empty() && trip.Lanes.size()<=128);
        events+=trip.Lanes.size();
        for (std::size_t i=0;i<trip.Lanes.size();++i) {
            Check(trip.Lanes[i]<lanes_.size());
            if (i) Check(lanes_[trip.Lanes[i-1]].To==lanes_[trip.Lanes[i]].From);
        }
        Check(trip.StartMeters>=0 && trip.StartMeters<lengths_[trip.Lanes.front()]);
    }
    crossings_.reserve(events);
    freeAt_.resize(nodes_.size()+256);
    order_.resize(trips_.size());
    std::iota(order_.begin(),order_.end(),0u);
    frontToBack_=order_;
    std::mt19937 rng(options.Seed);
    for (auto i=order_.size();i>1;--i) std::swap(order_[i-1],order_[rng()%i]);
    Reset();
    for (const auto& a:vehicles_)
        for (const auto& b:vehicles_)
            if (&a!=&b && a.Lane==b.Lane) Check(std::abs(a.Meters-b.Meters)>=options.Separation);
}
Vec3 Traffic::Position(unsigned lane,double distance) const {
    const auto a=nodes_[lanes_[lane].From], b=nodes_[lanes_[lane].To];
    const auto t=float(distance/lengths_[lane]);
    return {std::lerp(a.X,b.X,t),std::lerp(a.Y,b.Y,t),std::lerp(a.Z,b.Z,t)};
}
void Traffic::Reset() {
    tick_=0;
    crossings_.clear();
    std::ranges::fill(freeAt_,0);
    legs_.assign(trips_.size(),0);
    vehicles_.clear();
    for (const auto& t:trips_) {
        auto lane=t.Lanes.front();
        vehicles_.push_back({Position(lane,t.StartMeters),lane,t.StartMeters});
    }
}
void Traffic::Step() {
    // First advance each queue from its leader. No lane changes during this pass.
    std::ranges::sort(frontToBack_,[&](unsigned i,unsigned j) {
        const auto& a=vehicles_[i];
        const auto& b=vehicles_[j];
        return a.Lane==b.Lane ? a.Meters>b.Meters : a.Lane<b.Lane;
    });
    const VehicleProgress* ahead=nullptr;
    for (unsigned i:frontToBack_) {
        auto& car=vehicles_[i];
        if (car.ArrivalTick) continue;
        const auto& road=lanes_[car.Lane];
        const auto length=lengths_[car.Lane];
        auto next=car.Meters+road.Speed*options_.TickSeconds;
        if (ahead && ahead->Lane==car.Lane)
            next=std::min(next,ahead->Meters-options_.Separation);
        car.Meters=std::clamp(next,car.Meters,length);
        ahead=&car;
    }
    // Only simultaneous claims on a junction or merge use the seeded priority.
    for (unsigned i:order_) {
        auto& car=vehicles_[i];
        if (car.ArrivalTick) continue;
        const auto& road=lanes_[car.Lane];
        const auto length=lengths_[car.Lane];
        if (length-car.Meters<=length*1e-12) {
            const auto& route=trips_[i].Lanes;
            const bool last=legs_[i]+1==route.size();
            const auto key=road.Junction ? nodes_.size()+road.Junction-1 : road.To;
            bool allowed=road.Signal.Allows(tick_) && freeAt_[key]<=tick_;
            if (!last) {
                const auto dest=route[legs_[i]+1];
                for (const auto& other:vehicles_)
                    if (!other.ArrivalTick && other.Lane==dest && other.Meters<options_.Separation*(1-1e-12))
                        allowed=false;
            }
            car.Meters=length;
            if (allowed) {
                freeAt_[key]=tick_+options_.ClearanceTicks;
                crossings_.push_back({i,road.To,tick_+1});
                if (last) car.ArrivalTick=tick_+1;
                else {
                    car.Lane=route[++legs_[i]];
                    car.Meters=0;
                }
            }
        }
        car.Position=Position(car.Lane,car.Meters);
    }
    ++tick_;
}
} // namespace lv
