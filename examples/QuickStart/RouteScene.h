#pragma once

#include "Port.h"
#include <span>

namespace route {
inline constexpr lv::NavigationLayout Layout{19,11,1,{-9.5f,0,-5.5f}};
inline constexpr lv::Vec3 Start{-8,0,2},Goal{8,0,-2};
inline constexpr float Radius=.39f,Speed=3;
inline constexpr lv::NavigationObstacle Gates[]{{9,4,1,2},{9,9,1,2}};

inline lv::ViewerOptions Options() {
    auto options=studio::Options();
    options.Title="Minvex | Port logistics";
    return options;
}
inline lv::Camera Camera(bool top=false) {
    lv::Camera camera;
    camera.Projection=lv::CameraProjection::Orthographic;
    camera.Target={0,0,-2.05f};
    camera.Position=top ? lv::Vec3{0,32,-2.05f} : lv::Vec3{-2.24f,30,18};
    camera.Up=top ? lv::Vec3{0,0,-1} : lv::Vec3{0,1,0};
    camera.OrthographicHeight=top ? 17.3f : 16.68f;
    camera.FarPlane=85;
    return camera;
}

class RouteScene {
    lv::Simulation simulation_{lv::NavigationGrid(Layout),{1./60,4096,1}};
    lv::SimulationAgentId agent_=0;
    lv::ObjectId floor_{},carrier_{},pickup_{},drop_{};
    std::array<lv::ObjectId,2> barriers_{};
    std::array<bool,2> closed_{};
    lv::Vec3 start_=Start,goal_=Goal;
    double elapsed_=0;
    std::vector<lv::Vec3> path_;
    std::vector<lv::ObjectId> lines_,nodes_;

    void Spawn(lv::Vec3 start) {
        if (agent_) { simulation_.RemoveAgent(agent_); }
        start_=start;
        lv::AgentBehavior behavior;
        behavior.States.emplace_back().Action=lv::AgentAction::Move;
        agent_=simulation_.AddAgent(start,behavior,{.Radius=Radius,.Speed=Speed,.TurnSpeed=12});
        simulation_.SetGoal(agent_,goal_);
        elapsed_=0;
    }

    // Before the first tick, use the synchronous A* query on this exact grid.
    // Once moving, the displayed points come from Simulation::RemainingPath.
    void Preview(lv::Scene& scene) {
        path_=Grid().FindPath(State().Position,goal_,Radius).Waypoints;
        Present(scene);
    }

    void Present(lv::Scene& scene) {
        const auto state=State();
        float angle=state.Heading;
        if (state.Status==lv::AgentStatus::Idle && !path_.empty()) {
            angle=std::atan2(path_[0].X-state.Position.X,path_[0].Z-state.Position.Z);
        }
        scene.SetTransform(carrier_,{state.Position,studio::Rotate({0,1,0},angle)});
        scene.SetTransform(pickup_,{start_});
        scene.SetTransform(drop_,{goal_});
        auto from=state.Position;
        const auto use=[&](std::vector<lv::ObjectId>& ids,std::size_t i,lv::Transform transform) {
            if (i==ids.size()) { ids.push_back(scene.AddModel(scene.GetObject(ids.front()).Model)); }
            scene.SetVisible(ids[i],true);
            scene.SetTransform(ids[i],transform);
        };
        std::size_t active=0;
        for (const auto p:path_) {
            const float x=p.X-from.X,z=p.Z-from.Z,span=std::hypot(x,z);
            if (span>.0001f) {
                use(lines_,active,{{from.X+x*.5f,.067f,from.Z+z*.5f},
                                  studio::Rotate({0,1,0},std::atan2(-z,x)),{span,1,1}});
                use(nodes_,active,{{p.X,.072f,p.Z}});
                ++active;
            }
            from=p;
        }
        for (std::size_t i=active;i<lines_.size();++i) {
            scene.SetVisible(lines_[i],false);
            scene.SetVisible(nodes_[i],false);
        }
    }

public:
    void Build(lv::Scene& scene) {
        using namespace port;
        lines_.clear();
        nodes_.clear();
        studio::Lighting(scene);
        scene.Sun={{.45f,-1,-.29f},{1,.92f,.81f},3.82f,.014f};
        scene.SetEnvironmentLighting({.Intensity=.56f,.Studio=true});
        scene.MainCamera=Camera();
        Parts port;
        floor_=Terminal(scene,port);
        Harbour(port);
        lv::NavigationObstacleId id=10;
        for (const auto& stack:Freight) { simulation_.SetObstacle(id++,stack.Cells); }
        carrier_=Carrier(scene);
        scene.SetUserKey(carrier_,"route.carrier");
        Parts pickup,destination;
        pickup.Cylinder({0,.034f,0},.49f,.058f,Mint,0,.45f,{},.008f,.39f);
        pickup_=pickup.Add(scene,"Loading point");
        scene.SetUserKey(pickup_,"route.start");
        destination.Cylinder({0,.073f,0},.489f,.121f,Hull,0,.45f,{},.018f,.377f);
        destination.Cylinder({0,.144f,0},.488f,.044f,Amber,0,.45f,{},.012f,.377f);
        destination.Cylinder({0,.04f,0},.27f,.072f,Amber,0,.45f,{},.016f,.171f);
        for (float side:{-1.f,1.f}) {
            destination.Box({0,.475f,side*.438f},{.107f,.744f,.081f},Amber,.015f);
            destination.Box({0,.867f,side*.438f},{.129f,.109f,.119f},White,.026f);
        }
        destination.Box({0,1.167f,-.438f},{.055f,.711f,.055f},White,.015f);
        destination.Box({.293f,1.34f,-.438f},{.565f,.36f,.066f},Amber,.012f);
        for (int i=0;i<3;++i) {
            for (int j=0;j<2;++j) {
                destination.Box({.119f+.174f*i,1.25f+.18f*j,-.399f},{.175f,.18f,.018f},(i+j)%2 ? White : Hull);
            }
        }
        drop_=destination.Add(scene,"Delivery point");
        scene.SetUserKey(drop_,"route.goal");
        for (unsigned i=0;i<2;++i) {
            const float z=Layout.Origin.Z+Gates[i].Z+1;
            barriers_[i]=i==0 ? Gate(scene,z) : scene.AddModel(scene.GetObject(barriers_[0]).Model,{{0,0,z}});
            scene.SetUserKey(barriers_[i],i==0 ? "route.gate" : "route.bypass");
            for (float side:{-1.f,1.f}) {
                port.Box({.366f*side,.013f,z},{.025f,.019f,1.927f},Amber);
                for (int k=-3;k<=3;++k) {
                    port.Box({.257f*side,.013f,z+.236f*k},{.139f,.017f,.093f},Amber,0,0,.45f,Rotate({0,1,0},-.5f));
                }
            }
        }
        port.Add(scene,"Container terminal");
        Parts rail,node;
        rail.Box({},{1,.034f,.168f},Mint);
        node.Cylinder({},.116f,.051f,Mint);
        node.Cylinder({0,.031f,0},.054f,.016f,White);
        lines_.push_back(rail.Add(scene,"Route segment"));
        nodes_.push_back(node.Add(scene,"Route node"));
        Reset(scene);
    }

    lv::AgentSnapshot State() const { return simulation_.GetAgent(agent_); }
    const lv::NavigationGrid& Grid() const { return simulation_.Grid(); }
    std::span<const lv::Vec3> Path() const { return path_; }
    lv::ObjectId Floor() const { return floor_; }
    bool Closed(unsigned index=0) const { return closed_.at(index); }
    void Restart(lv::Scene& scene) {
        Spawn(start_);
        Preview(scene);
    }
    double Distance() const {
        double metres=0;
        auto p=State().Position;
        for (auto q:path_) { metres+=std::hypot(p.X-q.X,p.Z-q.Z); p=q; }
        return metres;
    }

    void Reset(lv::Scene& scene) {
        for (unsigned i=0;i<2;++i) {
            simulation_.RemoveObstacle(i+1);
            scene.SetVisible(barriers_[i],false);
        }
        closed_={};
        goal_=Goal;
        Spawn(Start);
        Preview(scene);
    }

    // Do not lower a barrier on the carrier or either selected endpoint.
    bool SetGate(lv::Scene& scene,bool closed,unsigned index=0) {
        if (closed_.at(index)==closed) { return true; }
        if (closed) {
            simulation_.SetObstacle(index+1,Gates[index]);
            for (auto p:{State().Position,start_,goal_}) {
                if (Grid().Trace(p,p,Radius)) {
                    simulation_.RemoveObstacle(index+1);
                    return false;
                }
            }
        } else {
            simulation_.RemoveObstacle(index+1);
            // Opening a shorter route does not invalidate the current one.
            simulation_.SetGoal(agent_,goal_);
        }
        closed_[index]=closed;
        scene.SetVisible(barriers_[index],closed);
        Preview(scene);
        return true;
    }

    bool Select(lv::Scene& scene,lv::Vec3 p,bool start) {
        const lv::Vec3 center{std::round(p.X),0,std::round(p.Z)};
        if (Grid().Trace(center,center,Radius)) { return false; }
        if (start) { Spawn(center); }
        else { goal_=center; simulation_.SetGoal(agent_,goal_); }
        Preview(scene);
        return true;
    }

    void Advance(lv::Scene& scene,double seconds) {
        if (!std::isfinite(seconds) || seconds<0 || seconds>60) { throw std::invalid_argument("Invalid route step."); }
        elapsed_+=seconds;
        const double dt=simulation_.TickSeconds();
        const auto ticks=static_cast<unsigned>(elapsed_/dt+1e-9);
        if (!ticks) { return; }
        elapsed_=std::max(0.,elapsed_-ticks*dt);
        for (unsigned i=0;i<ticks;++i) { simulation_.Step(); }
        const auto points=simulation_.RemainingPath(agent_);
        path_.assign(points.begin(),points.end());
        Present(scene);
    }
};
} // namespace route
