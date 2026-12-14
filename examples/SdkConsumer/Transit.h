#pragma once
#include <minvex/Traffic.h>
#include <minvex/Crowd.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace lab {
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
    static constexpr unsigned EndTick=170;
    static constexpr lv::LaneSignal East{200,0,18},South{200,40,18};
    lv::Traffic Roads{
        {{-9,0,1.25f},{-6.75f,0,1.25f},{9,0,1.25f},
         {-1.25f,0,-9},{-1.25f,0,-6.75f},{-1.25f,0,9},
         {13.25f,0,-1.25f},{6.75f,0,-1.25f},{-13.25f,0,-1.25f},
         {1.25f,0,13.25f},{1.25f,0,6.75f},{1.25f,0,-13.25f}},
        {{0,1,4,East},{1,2,4},{3,4,4,South},{4,5,4},{6,7,4,East},{7,8,4},{9,10,4,South},{10,11,4}},
        {{{0,1}},{{2,3}},{{4,5}},{{6,7}}},{.1,2,1,17}};
    std::array<Group,4> Groups{};
    unsigned Tick=0,PeakPassengers=0,Crossed=0,Conflicts=0;
    bool Departed=false;
    static Pair Platform(int route,float along,float side) {
        if (route==0) return {{{along-.71f,0,side},{along+.71f,0,side}}};
        return {{{-side,0,along-.71f},{-side,0,along+.71f}}};
    }
    Pair Seats(int route) const {
        auto p=Roads.Vehicles()[route].Position;
        return Platform(route,route?p.Z:p.X,1.25f);
    }
    Transit() {
        for (int i=0;i<2;++i) {
            Groups[i].Positions=Platform(i,-11.4f,3.65f);
            Groups[i].Start(Stage::Approach,Platform(i,-9,3.65f));
        }
        Groups[2].Positions={{{9,0,-3.75f},{9.8f,0,-3.75f}}};
        Groups[2].Start(Stage::Approach,{{{4,0,-3.75f},{4.8f,0,-3.75f}}});
        Groups[3].Positions={{{6.15f,0,4},{6.15f,0,4.8f}}};
        Groups[3].Start(Stage::Approach,{{{3.75f,0,4},{3.75f,0,4.8f}}});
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
        // Wait for the last eastbound vehicle to clear the zebra crossing.
        if (i==2) return Roads.Vehicles()[0].Position.X>7.25f && !Go(0);
        return Tick>=24 && Roads.Tick()<38;
    }
    void Step() {
        if (Tick>=EndTick) return;
        ++Tick;
        if (Count(Stage::Riding)==4) Departed=true;
        if (Departed) Roads.Step();
        for (int i=0;i<4;++i) {
            auto& g=Groups[i];
            if (g.Mode==Stage::Waiting) {
                if (i<2 && Tick>=20) g.Start(Stage::Boarding,Seats(i));
                if (i==2 && WalkLight(i)) g.Start(Stage::Crossing,{{{4,0,3.75f},{4.8f,0,3.75f}}},1.8f);
                if (i==3 && WalkLight(i)) g.Start(Stage::Crossing,{{{-3.75f,0,4},{-3.75f,0,4.8f}}},1.8f);
            }
            if (g.Mode==Stage::Riding) {
                auto seats=Seats(i);
                auto p=g.Positions.front();
                g.MetersRidden+=std::hypot(seats[0].X-p.X,seats[0].Z-p.Z);
                g.Positions=seats;
                if (Roads.Vehicles()[i].ArrivalTick) g.Start(Stage::Alighting,Platform(i,9,3.65f));
            } else if (g.Walk && g.Advance()) {
                switch (g.Mode) {
                case Stage::Approach: g.Mode=Stage::Waiting; break;
                case Stage::Boarding: g.Mode=Stage::Riding; break;
                case Stage::Alighting: g.Start(Stage::Walking,Platform(i,12.3f,3.65f)); break;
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
                const auto dx=std::abs(p.X-q.X),dz=std::abs(p.Z-q.Z);
                if ((v%2?dz:dx)<(v<2?2.46f:1.84f) && (v%2?dx:dz)<1.2f) ++Conflicts;
            }
        }
        PeakPassengers=std::max(PeakPassengers,Count(Stage::Riding));
    }
};
} // namespace lab
