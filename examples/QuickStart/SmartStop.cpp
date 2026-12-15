#include "SmartStop.h"
#include "PluginBenchmark.h"
#include <minvex/Visualization.h>
#include <cstdio>
#include <iomanip>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#undef GetObject
#elif defined(__APPLE__)
#include <sys/resource.h>
#endif

namespace {
using namespace lv;
using Path=std::filesystem::path;
using Clock=std::chrono::steady_clock;
using Look=lab::StopLook;
using stop::Require;

std::uint64_t PeakResidentBytes() {
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS info{};
    if (GetProcessMemoryInfo(GetCurrentProcess(),&info,sizeof(info))) return info.PeakWorkingSetSize;
#elif defined(__APPLE__)
    rusage info{};
    if (!getrusage(RUSAGE_SELF,&info)) return info.ru_maxrss;
#endif
    return 0;
}
const char* Status(const stop::Station& stop) {
    if (!stop.sample.Session) return "WAITING";
    if (stop.state==RuleState::Unknown) return "DELAYED";
    return stop.state==RuleState::Warning?"HIGH":"NORMAL";
}
UiId Label(Viewer& viewer,bool footer) {
    UiElement item;
    item.Layout=footer?UiLayout{20,-58,580,38,0,1}:UiLayout{20,20,390,84};
    item.Typography.Size=footer?14.f:16.f;
    item.Typography.Weight=550;
    item.Normal.Fill.fill({.009f,.023f,.041f,.94f});
    item.Normal.Text=footer?studio::Color{.87f,.92f,1,1}:studio::Color{.55f,.97f,.9f,1};
    item.Normal.Radius.fill(8);
    item.BlocksInput=false;
    return Require(viewer.GetUi().Add(item));
}
void Check(bool value,const char* failure) {
    if (!value) throw std::runtime_error(failure);
}
} // namespace

#if defined(_WIN32)
int wmain(int argc,wchar_t** argv) try {
#else
int main(int argc,char** argv) try {
#endif
    const auto folder=Path(argv[0]).parent_path()/"stop";
    Path recording=folder/"temperature.csv",pack=folder/"surfaces.glb",stream,benchmark,audit;
    bool exercise=false,high=false,live=false,stepped=false;
    int duration=0;
    Look selected=Look::A;
    for (int i=1;i<argc;++i) {
        const Path arg=argv[i];
        auto value=[&] {
            Check(++i<argc && *argv[i],"Missing option value.");
            return Path(argv[i]);
        };
        if (arg=="--exercise") exercise=true;
        else if (arg=="--step-replay") stepped=true;
        else if (arg=="--high") high=true;
        else if (arg=="--pack") pack=value();
        else if (arg=="--replay") { recording=value(); live=false; }
        else if (arg=="--live") { stream=value(); live=true; }
        else if (arg=="--audit") audit=value();
        else if (arg=="--seconds") {
            const auto text=value().string();
            std::size_t end=0;
            duration=std::stoi(text,&end);
            Check(end==text.size() && duration>0,"Expected positive seconds.");
        } else if (arg=="--benchmark") benchmark=value();
        else if (arg=="--look") {
            const auto name=value().string();
            Check(name.size()==1 && name[0]>='A' && name[0]<='D',"Expected look A, B, C or D.");
            selected=Look(name[0]-'A');
        } else throw std::runtime_error("Usage: minvex_smart_stop [--look A|B|C|D] [--high] [--pack file.glb] "
            "[--replay file.csv] [--live file.csv] [--audit submissions.csv] [--seconds N] [--exercise | --benchmark file.json | --step-replay]");
    }
    const bool measure=!benchmark.empty();
    Check(!measure || (!exercise && !live && !duration),"Benchmark uses a fixed recording clock.");
    Check(!exercise || (!live && !duration),"Exercise mode requires the bundled fixture.");
    Check(!stepped || (!live && duration && duration<=65536 && stream.empty()),
          "Use --step-replay with --seconds 1..65536 and a simulated recording.");
    Check(audit.empty() || ((live || stepped) && !std::filesystem::exists(audit) &&
        std::filesystem::absolute(audit).lexically_normal()!=std::filesystem::absolute(live?stream:recording).lexically_normal()),
        "Use a new, separate output file for a live or stepped audit.");
    auto options=studio::Options();
    options.Title="Minvex | Smart stop";
    const auto quality=options.Quality;
    plugin_benchmark::Configure(options);
    if (high) options.Quality=quality;
    Viewer viewer(options);
    auto& scene=viewer.GetScene();
    studio::LiveGraph graph(viewer.GetUi(),stop::TemperatureGraphOptions(),3);
    stop::Station station(scene);
    const auto title=Label(viewer,false),help=Label(viewer,true);
    if (!measure) stop::BindTemperatureGraph(station,graph);
    auto appearance=[&](Look look) {
        station.Appearance(look,pack);
        if (!station.city->lookError.empty()) {
            std::fprintf(stderr,"Using A. %s\n",station.city->lookError.c_str());
            Check(!measure,"Requested benchmark appearance unavailable.");
        }
    };
    const auto loading=Clock::now();
    appearance(selected);
    station.Open(live?stream:recording,live);
    const auto ready=Clock::now();
    auto start=ready;
    std::optional<Clock::time_point> first;
    std::ofstream log;
    if (!audit.empty()) {
        log.exceptions(std::ios::badbit|std::ios::failbit);
        log.open(audit);
        log<<std::setprecision(17)<<"session,sequence,tempC,receivedUnixMs,submittedUnixMs,state\n";
    }
    std::optional<stop::Reading> pending;
    auto source=[&](bool follow) {
        station.Open(follow?stream:recording,follow);
        graph.Reset();
        live=follow;
        pending.reset();
        start=Clock::now();
    };
    const char* names[]{"A   Original","B   Surfaces","C   Detail","D   Afternoon"};
    std::string lastTitle,lastHelp;
    auto labels=[&] {
        std::string text=live?"LIVE     ":"REPLAY     ";
        if (stepped) text="SIMULATION     ";
        text+=names[int(station.city->look)];
        text+=std::string("     /     ")+Status(station);
        if (station.sample.Session) {
            text+="\n"+FormatDataLabel(station.sample.TempC,"C",1)+"     age "+FormatDataLabel(station.Age(),"s",1)+
                "     session "+std::to_string(station.sample.Session);
            text+="\nReceived at +"+FormatDataLabel(station.sample.Time,"s",1)+"     #"+std::to_string(station.sample.Sequence);
        } else text+="\nWaiting for the first sensor reading";
        std::string guide="1 - 4   Appearance";
        if (stepped) guide="Simulated time     /     1 second per submitted frame";
        else if (audit.empty()) guide+=stream.empty()?"          R   Restart recording":"          R   Replay          L   Live";
        if (!stepped && !measure) guide+="          G   Graph";
        if (!station.city->lookError.empty()) guide+="     Pack unavailable";
        if (text!=lastTitle) Require(viewer.GetUi().SetRuntimeText(title,lastTitle=text));
        if (guide!=lastHelp) Require(viewer.GetUi().SetRuntimeText(help,lastHelp=guide));
    };
    ViewerRunOptions run;
    if (measure) run.FrameLimit=plugin_benchmark::Frames;
    if (stepped) run.FrameLimit=duration;
    if (exercise) run.FrameLimit=stream.empty()?9:11;
    run.OnInput=[&](auto&,const ViewerInputEvent& event) {
        if (measure || stepped || event.Type!=ViewerInputType::KeyDown || event.Repeat) return false;
        const auto key=event.Key;
        if (key>=ViewerKey::Digit1 && key<=ViewerKey::Digit4)
            appearance(Look(int(key)-int(ViewerKey::Digit1)));
        else if (key==ViewerKey::R && audit.empty()) source(false);
        else if (key==ViewerKey::L && !stream.empty() && audit.empty()) source(true);
        else if (key==ViewerKey::G && !event.Shortcut) graph.ToggleVisibility();
        else if (!event.Shortcut && graph.Key(key)) return true;
        else if (key==ViewerKey::Escape) viewer.RequestClose();
        else return false;
        return true;
    };
    run.OnSubmitted=[&] {
        if (!first) first=Clock::now();
        if (!pending) return;
        using namespace std::chrono;
        // A replay submission cannot measure real receipt-to-render latency.
        const auto ms=stepped?0:duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
        const auto& row=*pending;
        log<<row.Session<<','<<row.Sequence<<','<<row.TempC<<','<<row.ReceivedUnixMs<<','<<ms<<','<<int(station.state)<<std::endl;
        pending.reset();
    };
    unsigned frames=0;
    run.OnFrame=[&](auto&,const ViewerFrameInfo& info) {
        if (!measure&&!stepped)
            for (const auto id:Require(viewer.GetUi().PollActivations())) graph.Activate(id);
        auto now=Clock::now();
        double time=std::chrono::duration<double>(now-start).count();
        double dt=std::min(.25,double(info.DeltaTimeSeconds));
        if (measure) { dt=plugin_benchmark::Step; time=(frames+1)*dt; }
        if (stepped) { dt=frames?1.:0.; time=frames; }
        if (exercise) {
            auto press=[&](ViewerKey key) {
                ViewerInputEvent event;
                event.Key=key;
                event.Type=ViewerInputType::KeyDown;
                Require(viewer.ProcessInput(event));
                event.Type=ViewerInputType::KeyUp;
                Require(viewer.ProcessInput(event));
            };
            if (frames==3 || frames==5) {
                const auto position=scene.GetObject(station.city->cars[0]).LocalTransform.Position;
                const auto tick=station.city->tick;
                const auto state=station.state;
                press(frames==3?ViewerKey::Digit4:ViewerKey::Digit1);
                const auto after=scene.GetObject(station.city->cars[0]).LocalTransform.Position;
                Check(station.city->tick==tick && station.state==state && std::hypot(position.X-after.X,position.Z-after.Z)<.0001f &&
                    station.city->look==(frames==3?Look::D:Look::A),"Appearance changed the journey or temperature.");
            }
            if (frames==7 || frames==10) press(ViewerKey::R);
            if (frames==9) press(ViewerKey::L);
            if (frames==1 || frames==3) press(ViewerKey::G);
            Check(graph.Visible()==(frames!=1 && frames!=2),"Graph visibility mismatch.");
            if (frames==3) {
                press(ViewerKey::T);
                press(ViewerKey::S);
                press(ViewerKey::A);
                press(ViewerKey::P);
                press(ViewerKey::W);
            }
            if (frames>=3) Check(graph.Options().Kind==UiGraphKind::Curve && graph.Options().CurveStrength==.75f &&
                graph.Options().Overlays[0].Visible && graph.Options().Overlays[0].Kind==UiGraphKind::Curve &&
                graph.Options().WindowSeconds==30,"Graph control state lost.");
            constexpr double times[]{0,1,2.5,2.55,4.5,6.1,7.1,0,1,0,0};
            time=times[frames];
            dt=.15;
        }
        const auto events=station.transitions;
        station.Poll(time);
        if (stepped && station.updated)
            Check(!station.sample.ReceivedUnixMs,"Stepped playback requires simulated samples.");
        if (station.updated && log.is_open()) pending=station.sample;
        station.city->Advance(scene,dt);
        if (events!=station.transitions) {
            std::printf("t=%.3f session=%llu T=%.3f C %s\n",station.Now(),
                        static_cast<unsigned long long>(station.sample.Session),station.sample.TempC,Status(station));
            std::fflush(stdout);
        }
        if (exercise) {
            constexpr int states[]{0,1,1,1,0,-1,1,0,1,1,0};
            constexpr unsigned counts[]{1,2,2,2,3,4,5,1,2,1,1};
            Check(int(station.state)==states[frames] && station.transitions==counts[frames],"Unexpected display transition.");
            if (frames>=9) Check(live==(frames==9) && station.sample.Session==(frames==9?2:1),
                                  "Old input survived a source change.");
        }
        labels();
        ++frames;
        if (!stepped && duration && std::chrono::duration<double>(now-ready).count()>=duration) viewer.RequestClose();
    };
    Require(viewer.Run(run));
    if (run.FrameLimit) Check(frames==run.FrameLimit,"Viewer closed early.");
    if (measure) {
        const auto snapshot=Require(viewer.GetTelemetry());
        if (high) {
            Check(snapshot.Frames.SampleCount==plugin_benchmark::Samples && snapshot.Quality.Applied &&
                  snapshot.Quality.RenderWidth==1280 && snapshot.Quality.RenderHeight==720,
                  "Incomplete 720p quality measurement.");
            Require(SaveTelemetry(snapshot,benchmark));
        } else plugin_benchmark::Save(snapshot,benchmark);
        std::printf("look=%c packLoads=%d buildMs=%.3f firstSubmitMs=%.3f peakResidentBytes=%llu\n",
                    'A'+int(station.city->look),station.city->surfaces!=NoObject,
                    std::chrono::duration<double,std::milli>(ready-loading).count(),
                    std::chrono::duration<double,std::milli>(first.value()-loading).count(),
                    static_cast<unsigned long long>(PeakResidentBytes()));
    }
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 1;
}
