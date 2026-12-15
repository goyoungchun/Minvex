#pragma once
#include <minvex/Traffic.h>
#include <minvex/Crowd.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <numbers>

namespace lab {
// Three avenues cross three streets. At 7 m/s one block takes half
// a signal cycle. A second wave shares the shuttles' return journey.
struct Boulevards {
    static constexpr float Block=31.5f,Edge=54,Stop=7.5f,Lane=1.5f;
    static constexpr unsigned Vehicles=16,Period=90,NextWave=3*Period;
    static constexpr lv::LaneSignal Signal(bool vertical,bool corner) {
        return {Period,vertical==corner?Period/2:0u,22};
    }
    static lv::Traffic Build() {
        std::vector<lv::Vec3> nodes;
        std::vector<lv::RoadLane> lanes;
        std::vector<lv::RoadTrip> trips;
        for (bool vertical:{false,true}) for (float side:{-Block,Block}) for (float sign:{-1.f,1.f}) {
            lv::RoadTrip trip;
            for (float t:{-Edge,-Block-Stop,-Stop,Block-Stop,Edge}) {
                const auto n=unsigned(nodes.size());
                nodes.push_back(vertical?lv::Vec3{side-sign*Lane,0,sign*t}:lv::Vec3{sign*t,0,side+sign*Lane});
                if (t==-Edge) continue;
                trip.Lanes.push_back(unsigned(lanes.size()));
                // Leave room for the blue shuttle turning off the north road.
                const bool behindBus=!vertical && side<0 && sign>0 && t==-Stop;
                lanes.push_back({n-1,n,behindBus?5.:7.,t==Edge?lv::LaneSignal{}:Signal(vertical,t!=-Stop)});
            }
            // Stagger the two approaches without changing lane separation.
            trip.StartMeters=side*sign<0 ? 10 : 8;
            trips.push_back(trip);
            trip.StartMeters-=6;
            trips.push_back(trip);
        }
        return lv::Traffic(std::move(nodes),std::move(lanes),std::move(trips),{.1,5,7,37});
    }
    lv::Traffic Roads=Build();
    unsigned previous=0;
    void Reset() { previous=0; Roads.Reset(); }
    void Step() {
        if (Roads.Tick()==NextWave) {
            previous=Passed();
            Roads.Reset();
        }
        Roads.Step();
    }
    static bool Vertical(unsigned car) {return car>=Vehicles/2;}
    static float Direction(unsigned car) {return car%4<2?-1.f:1.f;}
    static lv::LaneSignal SignalAt(const lv::Crossing& c) {
        return Signal(Vertical(c.Vehicle),c.Node%5!=2);
    }
    unsigned Passed() const {
        return previous+unsigned(std::ranges::count_if(Roads.Crossings(),[](auto c){return c.Node%5!=4;}));
    }
};

// Distances in metres. Both shuttles stay at the curb until their passengers have boarded.
struct Transit {
    using Point=lv::Vec3;
    using Pair=std::array<Point,2>;
    enum class Stage { Approach, Waiting, Boarding, Riding, Alighting, Crossing, Walking, Done };
    struct Group {
        Pair Positions{};
        Stage Mode=Stage::Approach;
        std::unique_ptr<lv::Crowd> Walk;
        double MetersRidden=0;
        void Start(Stage mode,Pair goals,float speed=1.6f) {
            lv::Walker people[]={{Positions[0],goals[0],speed},{Positions[1],goals[1],speed}};
            Walk=std::make_unique<lv::Crowd>(lv::NavigationGrid({30,30,1,{-15,0,-15}}),people,.27f,
                                             lv::SimulationOptions{.1,256,8});
            Mode=mode;
        }
        bool Advance() {
            const auto arrived=Walk->Step().Arrived;
            for (int i=0;i<2;++i) Positions[i]=Walk->People()[i].Position;
            if (arrived==2) Walk.reset();
            return arrived==2;
        }
    };
    static constexpr unsigned DepartureTick=34,EndTick=510;
    static constexpr lv::LaneSignal East{320,0,22},South{320,45,22};
    static constexpr float Lane=1.25f,Quarter=std::numbers::pi_v<float>*.5f;
    // The hub clock starts after boarding. Outer lights have been running
    // since the start of the scene, including those first 34 ticks.
    static lv::LaneSignal OuterLight(bool vertical,bool corner) {
        auto light=Boulevards::Signal(vertical,corner);
        light.Start=(light.Start+light.Period-DepartureTick)%light.Period;
        return light;
    }
    struct Network {
        std::vector<Point> nodes;
        std::vector<lv::RoadLane> lanes;
        std::vector<lv::RoadTrip> trips;
        std::vector<float> headings;
        std::vector<unsigned> stopLines;
        // Keep headings unwrapped across successive turns. A vehicle at a
        // red light keeps the tangent of the approach, even at zero speed.
        int direction=0;
        void Start(Point p,int dir) {
            trips.emplace_back();
            nodes.push_back(p);
            direction=dir;
            headings.push_back(dir*Quarter);
        }
        void To(Point p,double speed,lv::LaneSignal light={},float turn=0) {
            const auto n=unsigned(nodes.size());
            trips.back().Lanes.push_back(unsigned(lanes.size()));
            lanes.push_back({n-1,n,speed,light});
            if (light.Period>1) stopLines.push_back(n);
            nodes.push_back(p);
            headings.push_back((direction+turn)*Quarter);
        }
        // Coordinates identify the crossing of the road centre lines.
        // Offset the two tangents to the right lanes, then join them with
        // a quarter circle. Right turns take the tighter inside corner.
        void Turn(float x,float z,int sign) {
            constexpr Point axes[]={{1,0,0},{0,0,1},{-1,0,0},{0,0,-1}};
            const auto in=axes[direction&3],out=axes[(direction+sign)&3];
            const bool vertical=in.Z!=0;
            const float inOffset=(vertical?x:z)?Boulevards::Lane:Lane;
            const float outOffset=(vertical?z:x)?Boulevards::Lane:Lane;
            const bool center=!x && !z;
            const auto light=center?(vertical?South:East):OuterLight(vertical,x && z);
            const Point lane{x-inOffset*in.Z,0,z+inOffset*in.X};
            To({lane.X-Boulevards::Stop*in.X,0,lane.Z-Boulevards::Stop*in.Z},center?4:5,light);
            const Point corner{lane.X-outOffset*out.Z,0,lane.Z+outOffset*out.X};
            const float radius=sign>0?(center?2.2f:2.8f):5.6f;
            const int pieces=sign>0?5:10;
            for (int i=0;i<=pieces;++i) {
                const float t=float(i)/pieces;
                const float u=radius*(std::sin(t*Quarter)-1),v=radius*(1-std::cos(t*Quarter));
                const Point p{corner.X+u*in.X+v*out.X,0,corner.Z+u*in.Z+v*out.Z};
                // Each chord takes an integral number of 100 ms steps.
                // Otherwise Traffic shortens the last step at every node.
                const auto last=nodes.back();
                const double chord=std::hypot(double(p.X)-last.X,double(p.Z)-last.Z);
                To(p,i?chord/(sign>0?.3:.2):4,{},sign*t);
            }
            direction+=sign;
        }
        Network() {
            constexpr auto b=Boulevards::Block;
            constexpr int right=1,left=-1;
            // Orange circles the park counterclockwise and returns from the east.
            Start({-9,0,Lane},0);
            Turn(0,0,right); Turn(0,b,left); Turn(b,b,left); Turn(b,0,left); Turn(0,0,left);
            To({-Lane,0,9},4);
            // Blue runs clockwise around the clock tower, returning from the north.
            Start({-Lane,0,-9},1);
            Turn(0,0,right); Turn(-b,0,right); Turn(-b,-b,right); Turn(0,-b,right); Turn(0,0,left);
            To({9,0,Lane},4);
            // Clear the return lanes instead of parking on the approaches.
            Start({13.25f,0,-Lane},2);
            To({7.5f,0,-Lane},4,East);
            To({-b+Boulevards::Stop,0,-Lane},5.8,OuterLight(false,false));
            To({-Boulevards::Edge,0,-Lane},5.8);
            Start({Lane,0,13.25f},3);
            To({Lane,0,7.5f},4,South);
            To({Lane,0,-b+Boulevards::Stop},4,OuterLight(true,false));
            To({Lane,0,-Boulevards::Edge},5.8);
        }
    };
    static const Network& Routes() {
        static const Network network;
        return network;
    }
    float Heading(unsigned vehicle) const {
        const auto& map=Routes();
        const auto& car=Roads.Vehicles()[vehicle];
        const auto& lane=map.lanes[car.Lane];
        const auto a=map.nodes[lane.From],b=map.nodes[lane.To];
        return std::lerp(map.headings[lane.From],map.headings[lane.To],
                         float(car.Meters)/std::hypot(b.X-a.X,b.Z-a.Z));
    }
    unsigned Passed() const {
        return unsigned(std::ranges::count_if(Roads.Crossings(),[](auto c) {
            const auto& stops=Routes().stopLines;
            return std::ranges::find(stops,c.Node)!=stops.end();
        }));
    }
    // Additional foot traffic stays on the sidewalks of the surrounding
    // blocks. Keep this crowd separate from the eight tracked passengers.
    static constexpr unsigned Locals=24;
    static lv::Crowd Pavement() {
        std::vector<lv::Walker> walkers;
        for (bool vertical:{false,true}) for (float side:{-1.f,1.f}) for (float sign:{-1.f,1.f}) {
            auto route=[&](float from,float to,float offset,float speed) {
                auto point=[&](float t) {
                    return vertical?Point{side*offset,0,sign*t}:Point{sign*t,0,side*offset};
                };
                if (side*sign<0) std::swap(from,to);
                walkers.push_back({point(from),point(to),speed});
            };
            route(14.5f,26.f,4.19f,.96f+.17f*sign);
            route(50.f,38.f,4.38f,1.08f-.25f*side);
            route(6.6f,24.7f,27.2f,1.32f+.18f*side);
        }
        return lv::Crowd(lv::NavigationGrid({108,108,1,{-54,0,-54}}),walkers,.26f,{.1,256,8});
    }
    lv::Crowd Sidewalks=Pavement();
    Boulevards Outer;
    lv::Traffic Roads{Routes().nodes,Routes().lanes,Routes().trips,{.1,.6,1,17}};
    std::array<Group,4> Groups{};
    unsigned Tick=0,PeakPassengers=0,Crossed=0,Conflicts=0;
    bool Departed=false;
    static Pair Platform(int route,float along,float side) {
        if (route==0) return {{{along-.71f,0,side},{along+.71f,0,side}}};
        return {{{-side,0,along-.71f},{-side,0,along+.71f}}};
    }
    static Pair Seats(Point p,float heading) {
        const float x=.71f*std::cos(heading),z=.71f*std::sin(heading);
        return {{{p.X-x,0,p.Z-z},{p.X+x,0,p.Z+z}}};
    }
    Pair Seats(int route) const {
        return Seats(Roads.Vehicles()[route].Position,Heading(route));
    }
    Transit() { StartGroups(); }
    void Reset() {
        Tick=PeakPassengers=Crossed=Conflicts=0;
        Departed=false;
        Sidewalks.Reset();
        Outer.Reset();
        Roads.Reset();
        Groups={};
        StartGroups();
    }
    void StartGroups() {
        for (int i=0;i<2;++i) {
            Groups[i].Positions=Platform(i,-11.4f,3.65f);
            Groups[i].Start(Stage::Approach,Platform(i,-9,3.65f));
        }
        Groups[2].Positions={{{9,0,-3.75f},{9.8f,0,-3.75f}}};
        Groups[2].Start(Stage::Approach,{{{4,0,-3.75f},{4.8f,0,-3.75f}}});
        Groups[3].Positions={{{6.15f,0,4},{6.15f,0,4.8f}}};
        Groups[3].Start(Stage::Approach,{{{3.25f,0,4},{3.25f,0,4.8f}}});
    }
    unsigned Count(Stage stage) const {
        unsigned n=0;
        for (auto& g:Groups) if (g.Mode==stage) n+=unsigned(g.Positions.size());
        return n;
    }
    bool Go(int route) const {
        return Departed && (route?South:East).Allows(Roads.Tick());
    }
    bool WalkLight(int i) const {
        // Release each crossing once the last car has cleared it. The
        // returning shuttles use both crossings in the next signal cycle.
        if (Roads.Tick()>=East.Period) return false;
        return i==2?Roads.Vehicles()[2].Position.X<1.5f:Roads.Vehicles()[3].Position.Z<1.5f;
    }
    void Step() {
        if (Tick>=EndTick) return;
        ++Tick;
        Outer.Step();
        Sidewalks.Step();
        const auto before=std::array{Roads.Vehicles()[0].Position,Roads.Vehicles()[1].Position};
        if (Tick>DepartureTick && Count(Stage::Riding)==4) Departed=true;
        if (Departed) Roads.Step();
        std::array<Point,4> forward;
        for (unsigned v=0;v<forward.size();++v) {
            const float heading=Heading(v);
            forward[v]={std::cos(heading),0,std::sin(heading)};
        }
        for (int i=0;i<4;++i) {
            auto& g=Groups[i];
            if (g.Mode==Stage::Waiting) {
                if (i<2 && Tick>=20) g.Start(Stage::Boarding,Seats(i));
                if (i==2 && WalkLight(i)) g.Start(Stage::Crossing,{{{4,0,3.75f},{4.8f,0,3.75f}}},1.8f);
                if (i==3 && WalkLight(i)) g.Start(Stage::Crossing,{{{-3.75f,0,4},{-3.75f,0,4.8f}}},1.8f);
            }
            if (g.Mode==Stage::Riding) {
                const auto& bus=Roads.Vehicles()[i];
                g.MetersRidden+=std::hypot(bus.Position.X-before[i].X,bus.Position.Z-before[i].Z);
                g.Positions=Seats(i);
                if (bus.ArrivalTick) g.Start(Stage::Alighting,Platform(1-i,9,3.65f));
            } else if (g.Walk && g.Advance()) {
                switch (g.Mode) {
                case Stage::Approach: g.Mode=Stage::Waiting; break;
                case Stage::Boarding: g.Mode=Stage::Riding; break;
                case Stage::Alighting: g.Start(Stage::Walking,Platform(1-i,12.3f,3.65f)); break;
                case Stage::Crossing:
                    Crossed+=2;
                    if (i==2) g.Start(Stage::Walking,{{{4,0,9},{4.8f,0,9}}});
                    else g.Start(Stage::Walking,{{{-7.5f,0,4},{-7.5f,0,4.8f}}});
                    break;
                case Stage::Walking: g.Mode=Stage::Done; break;
                default: break;
                }
            }
            if (g.Mode==Stage::Crossing && !WalkLight(i)) ++Conflicts;
            for (auto p:g.Positions) for (unsigned v=0;v<4;++v) {
                if (unsigned(i)==v && i<2 && (g.Mode==Stage::Riding || g.Mode==Stage::Boarding ||
                                            g.Mode==Stage::Alighting)) continue;
                const auto q=Roads.Vehicles()[v].Position;
                const auto dx=p.X-q.X,dz=p.Z-q.Z;
                const auto f=forward[v];
                if (std::abs(f.X*dx+f.Z*dz)<(v<2?2.46f:1.84f) && std::abs(f.X*dz-f.Z*dx)<1.2f) ++Conflicts;
            }
        }
        PeakPassengers=std::max(PeakPassengers,Count(Stage::Riding));
    }
};
} // namespace lab
