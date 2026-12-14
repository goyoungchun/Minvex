#include <minvex/Crowd.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace lv {
namespace {
// Minimum distance between a walking segment and another person's reserved position.
double Clearance(Vec3 a, Vec3 b, Vec3 other) {
    const double x=double(b.X)-a.X,z=double(b.Z)-a.Z;
    const double dx=double(other.X)-a.X,dz=double(other.Z)-a.Z;
    const auto length=x*x+z*z;
    const auto t=length>0 ? std::clamp((dx*x+dz*z)/length,0.,1.) : 0.;
    return std::hypot(dx-t*x,dz-t*z);
}
}
Crowd::Crowd(NavigationGrid grid,std::span<const Walker> people,float radius,SimulationOptions options)
    : simulation_(std::move(grid),options),separation_(2.*radius) {
    if (!(radius>0) || people.empty() || people.size()>MaxSimulationAgents)
        throw std::invalid_argument("Expected positive radius and 1..128 walkers.");
    const auto& layout=simulation_.Grid().Layout();
    density_.resize(std::size_t(layout.Width)*layout.Depth);
    for (const auto& person:people) {
        for (const auto& other:people_)
            if (Clearance(person.Start,person.Start,other.Position)<separation_)
                throw std::invalid_argument("Overlapping starts.");
        const auto& map=simulation_.Grid();
        if (map.Trace(person.Start,person.Start,radius) || map.Trace(person.Goal,person.Goal,radius,false))
            throw std::invalid_argument("Invalid crowd endpoint.");
        AgentBehavior behavior;
        AgentState state;
        state.Action=AgentAction::Move;
        state.Target=person.Goal;
        behavior.States.push_back(state);
        AgentMotion motion;
        motion.Speed=person.Speed;
        motion.Radius=radius;
        agents_.push_back(simulation_.AddAgent(person.Start,std::move(behavior),motion));
        people_.push_back({simulation_.GetAgent(agents_.back()).Position});
    }
    Count();
}
void Crowd::Count() {
    const auto& layout=simulation_.Grid().Layout();
    const auto cell=double(layout.CellSize);
    std::ranges::fill(density_,0.);
    stats_={};
    for (const auto& p:people_) {
        const int x=std::clamp(int((double(p.Position.X)-layout.Origin.X)/cell),0,layout.Width-1);
        const int z=std::clamp(int((double(p.Position.Z)-layout.Origin.Z)/cell),0,layout.Depth-1);
        auto& d=density_[std::size_t(z)*layout.Width+x];
        d+=1/(cell*cell);
        stats_.PeakPerSquareMeter=std::max(stats_.PeakPerSquareMeter,d);
        stats_.Queued+=p.Queued;
        stats_.Arrived+=p.Arrived;
    }
}
CrowdStats Crowd::Step() {
    simulation_.Step();
    // Reserve positions in insertion order. Denied moves feed back into Simulation.
    for (std::size_t i=0;i<agents_.size();++i) {
        auto& p=people_[i];
        const auto& candidate=simulation_.GetAgent(agents_[i]);
        bool denied=false;
        for (const auto& other:people_)
            if (&other!=&p && Clearance(p.Position,candidate.Position,other.Position)<separation_) {
                denied=true;
                break;
            }
        if (!denied) p.Position=candidate.Position;
        p.Arrived=!denied && candidate.Status==AgentStatus::Arrived;
        p.Queued=denied || candidate.Status==AgentStatus::Blocked || candidate.Status==AgentStatus::Stuck ||
                 candidate.Status==AgentStatus::Unreachable;
        if (denied) simulation_.ReportPosition(agents_[i],p.Position);
    }
    Count();
    return stats_;
}
void Crowd::Reset() {
    for (std::size_t i=0;i<agents_.size();++i) {
        simulation_.ResetAgent(agents_[i]);
        people_[i]={simulation_.GetAgent(agents_[i]).Position};
    }
    Count();
}
void Crowd::SetObstacle(NavigationObstacleId id,NavigationObstacle obstacle) {
    simulation_.SetObstacle(id,obstacle);
}
bool Crowd::RemoveObstacle(NavigationObstacleId id) { return simulation_.RemoveObstacle(id); }
} // namespace lv
