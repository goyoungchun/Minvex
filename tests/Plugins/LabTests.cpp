#include "../../examples/SdkConsumer/LabData.h"
#include <minvex/Audio.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <numbers>
#include <numeric>
#include <stdexcept>
#include <thread>

namespace {
using namespace lv;
#define CHECK(test) do { if (!(test)) throw std::runtime_error(#test); } while (false)
void Near(double a,double b,double tol=1e-6) { CHECK(std::abs(a-b)<=tol); }
template<class Fn> void Reject(Fn fn) {
    try { fn(); } catch (const std::invalid_argument&) {return;}
    throw std::runtime_error("Expected rejection");
}
void TrafficTest() {
    auto t=lab::Roads();
    std::vector<Crossing> log;
    for (int run=0;run<2;++run) {
        for (int step=0;step<100;++step) {
            t.Step();
            for (auto& a:t.Vehicles()) for (auto& b:t.Vehicles())
                if (&a!=&b && !a.ArrivalTick && !b.ArrivalTick && a.Lane==b.Lane)
                    CHECK(std::abs(a.Meters-b.Meters)>=3.99999);
        }
        CHECK(t.Crossings().size()==8);
        constexpr int cross[]{15,25,41,51};
        for (unsigned i=0;i<4;++i) {
            auto event=t.Crossings()[i];
            CHECK(event.Vehicle==i && event.Tick==std::uint64_t(cross[i]));
            CHECK(t.Vehicles()[i].ArrivalTick==event.Tick+43);
        }
        if (run) CHECK(std::ranges::equal(log,t.Crossings()));
        log.assign(t.Crossings().begin(),t.Crossings().end());
        t.Reset();
        CHECK(!t.Tick() && !t.Vehicles()[0].ArrivalTick && t.Crossings().empty());
    }
    auto merge=[](unsigned seed) {
        Traffic flow({{-5,0,0},{0,0,-5},{0,0,0},{6,0,0}},{{0,2,10},{1,2,10},{2,3,10}},
                     {{{0,2}},{{1,2}}},{.1,4,1,seed});
        for(int i=0;i<20;++i) flow.Step();
        CHECK(flow.Crossings().size()==4 && flow.Crossings()[1].Tick>=9);
        return flow.Crossings()[0].Vehicle;
    };
    CHECK(merge(1)==merge(1) && merge(1)!=merge(2));
    Reject([]{Traffic({{},{5,0,0}},{{0,1}},{{{0,0}}});});
    Reject([]{Traffic({{},{5,0,0}},{{0,1}},{{{0}},{{0},1}});});
    Reject([]{Traffic({{},{5,0,0}},{{0,1,1,{0,0,0}}},{});});
}
void VolumeTest() {
    std::vector<float> data{0,1,2,3,4,5,6,7,8,9,10,11};
    ScalarGrid g{3,2,2,{1,2,3},{.5f,2,3},data};
    ColorScale scale{0,11,{0,0,0,1},{.5f,.5f,.5f,1},{1,1,1,1}};
    auto z=SliceVolume(g,VolumeAxis::Z,1,scale);
    CHECK(z.Image.Width==3 && z.Image.Height==2 && z.Image.Rgba[0]==209 && z.Image.Rgba[20]==185);
    Near(z.TopLeft.Y,4);
    Near(z.TopLeft.Z,6);
    Near(z.Right.X,.5);
    Near(z.Down.Y,-2);
    auto x=SliceVolume(g,VolumeAxis::X,2,scale);
    CHECK(x.Image.Width==2 && x.Image.Rgba[0]==116 && x.Image.Rgba[4]==255);
    auto y=SliceVolume(g,VolumeAxis::Y,0,scale);
    CHECK(y.Image.Width==3 && y.Image.Rgba[0]==139 && y.Image.Rgba[12]==0);
    auto pair=MakeVoxelSurface(g,10);
    CHECK(pair && pair->Vertices.size()==40 && pair->Indices.size()==60);
    Near(SolidVolume(*pair),6);
    CHECK(!MakeVoxelSurface(g,12));
    std::array<float,2> ray{1,1};
    auto image=RenderVolume({1,1,2,{},{1,1,.5f},ray},VolumeAxis::Z,std::log(2.));
    CHECK(image.Image.Rgba[3]==128 && image.Image.Rgba[0]==255);
    Reject([&]{ SliceVolume(g,VolumeAxis::X,3); });
    Reject([&]{ RenderVolume(g,VolumeAxis::Z,-1); });
    Reject([&]{ auto bad=g; bad.Spacing.Y=0; ValidateVolume(bad); });
    Reject([&]{ ValidateVolume({513,1,1,{},{1,1,1},data}); });
    std::vector<float> limit(256*256*65);
    ValidateVolume({256,256,64,{},{1,1,1},std::span(limit).first(MaxVolumeSamples)});
    Reject([&]{ValidateVolume({256,256,65,{},{1,1,1},limit});});
    data.back()=std::numeric_limits<float>::quiet_NaN();
    Reject([&]{ MakeVoxelSurface(g,1); });
}
void FieldTest(const std::filesystem::path& input) {
    auto result=LoadField(input);
    CHECK(result);
    auto& heat=result.Value();
    auto step=Diffuse(heat,.1,1);
    Near(step.Seconds,1);
    for (unsigned i=0;i<27;++i) Near(step.Values[i],i==13?340:300);
    Near(heat.Values[13],400);
    Reject([&]{ Diffuse(heat,.2,1); });
    const std::filesystem::path file="lab-test-field.json";
    std::ofstream(file)<<R"({"format":"MinvexField","version":1,"size":[5,1,1],"origin":[0,0,0],"spacing":[0.5,1,1],"seconds":0,"quantity":"concentration","unit":"kg/m3","samples":[0,1,4,9,16]})";
    auto solute=LoadField(file);
    CHECK(solute && solute.Value().Quantity==FieldQuantity::Concentration);
    auto solution=Diffuse(solute.Value(),.125,.5);
    Near(solution.Values[2],4.5);
    Near(solution.Values.front(),0);
    Near(solution.Values.back(),16);
    const auto load=[&](std::string_view unit) {
        std::ofstream out(file);
        out<<R"({"format":"MinvexField","version":1,"size":[2,1,1],"origin":[1,0,0],"spacing":[2,1,1],"seconds":2,"quantity":"velocity","unit":")"
           <<unit<<R"(","samples":[[1,0,0],[0,2,0]]})";
        out.close();
        return LoadField(file);
    };
    auto flow=load("m/s");
    CHECK(flow);
    auto vectors=FlowVectors(flow.Value());
    CHECK(vectors.size()==2 && vectors[1].Origin.X==3 && vectors[1].Direction.Y==2);
    CHECK(MakeVectorField(vectors,.5f));
    Reject([&]{Diffuse(flow.Value(),.1,1);});
    CHECK(load("km/h").Error().Code==ErrorCode::InvalidData);
    CHECK(LoadField("lab-absent.json").Error().Code==ErrorCode::SceneIo);
}
void AudioTest() {
    std::vector<float> wave(4096);
    for (unsigned i=0;i<wave.size();++i)
        wave[i]=float(.2+.6*std::sin(2*std::numbers::pi*i/32)+.1*(i%2?1:-1));
    auto spectrum=AnalyzeSpectrum(wave,32768);
    auto bin=std::ranges::max_element(spectrum.Amplitude)-spectrum.Amplitude.begin();
    Near(bin*spectrum.BinHz,1024);
    Near(spectrum.Amplitude[128],.6);
    Near(spectrum.Amplitude.front(),.2);
    Near(spectrum.Amplitude.back(),.1);
    AudioVoice v({1,-1},48000,true);
    std::array<float,6> stereo{};
    v.Place({0,0,-1});
    v.Render(stereo);
    const auto gain=stereo[0];
    Near(gain,stereo[1]); Near(gain*gain,.5);
    v.Seek(0); v.Place({0,0,-4}); v.Render(stereo);
    Near(stereo[0]/gain,.25);
    v.Pause(true); v.Render(stereo);
    CHECK(v.Cursor()==1 && std::ranges::all_of(stereo,[](float x){return x==0;}));
    v.Place({1,0,0}); v.Pause(false); v.Render(stereo);
    Near(stereo[0],0); Near(stereo[1],-1);
    AudioVoice once({.75f},8000);
    once.Render(stereo);
    CHECK(once.Cursor()==1 && stereo[2]==0);
    Reject([&]{v.Place({},{},{});});
    Reject([&]{AnalyzeSpectrum(std::span(wave).first(31),48000);});
    Reject([&]{v.Seek(2);});
    Reject([&]{v.Render(std::span(stereo).first(3));});
}
int DeviceTest() {
    using namespace std::chrono_literals;
    AudioVoice silence(std::vector<float>(96000),48000);
    silence.Pause(true);
    AudioDevice a,b;
    auto exercise=[&](AudioDevice& d) {
        CHECK(d.IsOpen());
        std::this_thread::sleep_for(50ms);
        CHECK(d.Cursor()==0);
        d.Place({3,0,0});
        d.Pause(false);
        for (int i=0;i<100 && !d.Cursor();++i) std::this_thread::sleep_for(10ms);
        d.Pause(true);
        const auto cursor=d.Cursor();
        std::this_thread::sleep_for(60ms);
        CHECK(cursor>0 && d.Cursor()==cursor);
        std::cout<<"Stereo frames consumed before pause: "<<cursor<<'\n';
        d.Close();
        d.Close();
        CHECK(!d.IsOpen());
    };
    if (!a.Open(silence)) {
        std::cout<<"No 48000 Hz output device\n";
        return 77;
    }
    CHECK(!b.Open(silence));
    exercise(a);
    CHECK(b.Open(silence));
    exercise(b);
    return 0;
}
#ifdef MINVEX_LAB_CROWD
// Project both footprints onto each vehicle's forward and lateral axes.
// Parallel traffic on the opposite lane can be closer than a bus length.
struct Footprint {
    Vec3 center;
    float angle,length,width; // Half extents
    bool Separated(const Footprint& b) const {
        const auto dx=b.center.X-center.X,dz=b.center.Z-center.Z;
        const float c=std::abs(std::cos(angle-b.angle)),s=std::abs(std::sin(angle-b.angle));
        return std::abs(dx*std::cos(angle)+dz*std::sin(angle))>length+c*b.length+s*b.width ||
               std::abs(dz*std::cos(angle)-dx*std::sin(angle))>width+s*b.length+c*b.width;
    }
    void CheckClear(const Footprint& b) const { CHECK(Separated(b) || b.Separated(*this)); }
};
void CrowdTest() {
    using Stage=lab::Transit::Stage;
    using Grid=lab::Boulevards;
    lab::Transit first,replay;
    std::array<bool,4> waited{};
    std::array<double,2> turning{};
    unsigned redWait=0;
    for (unsigned tick=1;tick<=lab::Transit::EndTick;++tick) {
        const std::array heading{first.Heading(0),first.Heading(1)};
        first.Step();
        replay.Step();
        CHECK(!first.Conflicts);
        const auto cars=first.Outer.Roads.Vehicles();
        CHECK(cars.size()==Grid::Vehicles && first.Outer.Roads.Tick()==1+(tick-1)%Grid::NextWave);
        if (tick==Grid::NextWave || tick==first.EndTick) {
            for (auto car:cars) CHECK(car.ArrivalTick);
            for (auto c:first.Outer.Roads.Crossings())
                if (c.Node%5!=4) CHECK(Grid::SignalAt(c).Allows(c.Tick-1));
        }
        const auto hub=first.Roads.Vehicles();
        for (unsigned i=0;i<2;++i) {
            const float change=std::abs(first.Heading(i)-heading[i]);
            CHECK(change<.15f);
            turning[i]+=change;
            const Footprint bus{hub[i].Position,first.Heading(i),2.16f,1.f};
            const auto onRoad=[](float x) {
                return std::abs(x)<=2.6f || std::abs(std::abs(x)-Grid::Block)<=3.25f;
            };
            for (float axle:{-1.48f,1.48f}) for (float side:{-.97f,.97f}) {
                const auto x=bus.center.X+axle*std::cos(bus.angle)-side*std::sin(bus.angle);
                const auto z=bus.center.Z+axle*std::sin(bus.angle)+side*std::cos(bus.angle);
                CHECK(onRoad(x) || onRoad(z));
            }
            for (unsigned j=i+1;j<hub.size();++j)
                bus.CheckClear({hub[j].Position,first.Heading(j),j<2?2.16f:1.59f,j<2?1.f:.85f});
            for (unsigned j=0;j<cars.size();++j) if (!cars[j].ArrivalTick)
                bus.CheckClear({cars[j].Position,Grid::Vertical(j)?first.Quarter:0,1.59f,.85f});
        }
        const auto local=first.Sidewalks.People();
        CHECK(local.size()==lab::Transit::Locals);
        for (unsigned i=0;i<local.size();++i) {
            const auto a=local[i].Position,b=replay.Sidewalks.People()[i].Position;
            Near(a.X,b.X); Near(a.Z,b.Z);
            for (float coord:{a.X,a.Z}) {
                CHECK(std::abs(coord)>2.86f);
                CHECK(std::abs(std::abs(coord)-Grid::Block)>3.51f);
            }
        }
        for (bool corner:{true,false})
            CHECK(!(Grid::Signal(true,corner).Allows(tick) && Grid::Signal(false,corner).Allows(tick)));
        for (unsigned i=0;i<cars.size();++i) {
            const auto p=cars[i].Position;
            const auto q=replay.Outer.Roads.Vehicles()[i].Position;
            Near(p.X,q.X); Near(p.Z,q.Z);
            if (cars[i].ArrivalTick) continue;
            const bool vertical=Grid::Vertical(i);
            const auto along=Grid::Direction(i)*(vertical?p.Z:p.X);
            if (vertical && std::abs(along+Grid::Block+Grid::Stop)<1e-4 &&
                !Grid::Signal(true,true).Allows(tick)) ++redWait;
            for (unsigned j=0;j<i;++j) {
                if (cars[j].ArrivalTick) continue;
                const auto other=cars[j].Position;
                const auto dx=std::abs(p.X-other.X),dz=std::abs(p.Z-other.Z);
                const bool cross=vertical!=Grid::Vertical(j);
                CHECK(dx>(cross?2.5f:vertical?1.7f:3.2f) || dz>(cross?2.5f:vertical?3.2f:1.7f));
            }
        }
        std::vector<Vec3> all;
        for (int i=0;i<4;++i) {
            auto& g=first.Groups[i];
            waited[i]|=g.Mode==Stage::Waiting;
            CHECK(g.Mode==replay.Groups[i].Mode);
            for (int j=0;j<2;++j) {
                const auto p=g.Positions[j];
                Near(p.X,replay.Groups[i].Positions[j].X);
                Near(p.Z,replay.Groups[i].Positions[j].Z);
                for (auto other:all) CHECK(std::hypot(p.X-other.X,p.Z-other.Z)>.54f);
                all.push_back(p);
                if (g.Mode==Stage::Riding) {
                    auto seat=first.Seats(i)[j];
                    Near(p.X,seat.X); Near(p.Z,seat.Z);
                }
            }
        }
        CHECK(all.size()==8);
        if (tick==35 || tick==55 || tick==95 || tick==405 || tick==first.EndTick)
            std::cout<<"Tick "<<tick<<": aboard "<<first.Count(Stage::Riding)
                     <<", crossing "<<first.Count(Stage::Crossing)<<", arrived "<<first.Count(Stage::Done)<<'\n';
        if (tick==55) CHECK(first.Count(Stage::Riding)==4 && first.Heading(0)>0 && first.Heading(0)<first.Quarter);
        if (tick==95) CHECK(first.Groups[2].Mode==Stage::Crossing && first.Heading(1)>first.Quarter);
        if (tick==125) CHECK(first.Groups[3].Mode==Stage::Crossing);
        if (tick==200) CHECK(hub[0].Position.X>30 && hub[0].Position.Z>30);
        if (tick==243) CHECK(hub[1].Position.X<-28 && hub[1].Position.Z<-28);
        if (tick==405) CHECK(first.Groups[0].Mode==Stage::Alighting && first.Count(Stage::Riding)==2);
    }
    CHECK(std::ranges::all_of(waited,[](bool value){return value;}));
    CHECK(first.Count(Stage::Done)==8 && first.Crossed==4 && first.PeakPassengers==4);
    for (auto angle:turning) Near(angle,5*first.Quarter,1e-4);
    Near(first.Groups[0].MetersRidden,141.891,.001);
    Near(first.Groups[1].MetersRidden,128.469,.001);
    for (auto& vehicle:first.Roads.Vehicles()) CHECK(vehicle.ArrivalTick>0);
    CHECK(first.Passed()==14);
    for (auto c:first.Roads.Crossings()) {
        const auto& route=first.Routes();
        if (std::ranges::find(route.stopLines,c.Node)==route.stopLines.end()) continue;
        const auto p=route.nodes[c.Node];
        const bool vertical=std::abs(p.X)<3 || std::abs(std::abs(p.X)-Grid::Block)<3;
        const bool outer=std::max(std::abs(p.X),std::abs(p.Z))>10;
        const bool corner=std::min(std::abs(p.X),std::abs(p.Z))>10;
        if (outer) CHECK(Grid::Signal(vertical,corner).Allows(c.Tick-1+first.DepartureTick));
        else CHECK((vertical?first.South:first.East).Allows(c.Tick-1));
    }
    CHECK(redWait && first.Outer.Passed()==2*3*Grid::Vehicles);
    CHECK(first.Sidewalks.Stats().Arrived==lab::Transit::Locals);
    for (int count:{8,32,128}) {
        std::vector<Walker> walkers;
        for (int i=0;i<count;++i) {
            float x=1.5f+(i%8),z=1.5f+i/8;
            walkers.push_back({{x,0,z},{x+22,0,z},2});
        }
        Crowd group(NavigationGrid({36,19,1}),walkers,.28f,{.1,2048,32});
        group.SetObstacle(1,{10,0,1,19,true});
        std::vector<double> micros;
        unsigned peak=0;
        for (int i=0;i<240;++i) {
            if (i==70) CHECK(group.RemoveObstacle(1));
            const auto start=std::chrono::steady_clock::now();
            auto stats=group.Step();
            micros.push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count());
            if (i<70) {peak=std::max(peak,stats.Queued); CHECK(!stats.Arrived);}
            Near(std::accumulate(group.Density().begin(),group.Density().end(),0.),count);
            CHECK(group.People().size()==std::size_t(count));
        }
        std::ranges::sort(micros);
        std::cout<<"Walkers "<<count<<" / peak queue "<<peak<<" / arrived "<<group.Stats().Arrived
                 <<" / Step p95 us "<<micros[227]<<'\n';
        CHECK(peak>0 && group.Stats().Arrived==unsigned(count));
    }
}
#endif
}
int main(int argc,char** argv) try {
    CHECK(argc>=2);
    const std::string name=argv[1];
    if (name=="traffic") TrafficTest();
    else if (name=="volume") VolumeTest();
    else if (name=="field" && argc==3) FieldTest(argv[2]);
    else if (name=="audio") AudioTest();
    else if (name=="device") return DeviceTest();
#ifdef MINVEX_LAB_CROWD
    else if (name=="crowd") CrowdTest();
#endif
    else throw std::invalid_argument("Unknown test");
    std::cout<<name<<" passed\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
