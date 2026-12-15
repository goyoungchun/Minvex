#include <minvex/Rules.h>
#include <minvex/Scene.h>
#include <array>
#include <cstdio>
#include <limits>

namespace {
using namespace lv;
using enum SignalUnit;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)

void Units() {
    std::array samples{Signal{"a","rack1",Watt,4800,0,5},Signal{"b","rack2",Kilowatt,4.8,1,2}};
    auto sum = SumSignals(samples, Kilowatt, 1).Value();
    CHECK(sum.Value == 9.6 && sum.Lifetime == 3);
    CHECK(MaxSignal(samples, Watt, 1).Value().ObjectKey == "rack1");
    std::swap(samples[0], samples[1]);
    CHECK(MaxSignal(samples, Watt, 1).Value().ObjectKey == "rack2");
    CHECK(SumSignals(samples, Watt, 3).Value().State == SignalState::Expired);
    CHECK(ReadSignal(sum, Watt, 3).Value().State == SignalState::Expired);
    samples[0].Unit = Celsius;
    CHECK(!SumSignals(samples, Watt, 1) && !MaxSignal(samples, Celsius, 3));
    samples[0].Unit = Watt;
    samples[0].Value = samples[1].Value = 0;
    CHECK(SumSignals(samples, Watt, 1).Value().State == SignalState::Valid);
    samples[0].State = SignalState::Missing;
    CHECK(MaxSignal(samples, Watt, 1).Value().State == SignalState::Missing);
    CHECK(!ReadSignal(samples[0], Watt, 0));
    samples[0].Value = std::numeric_limits<double>::infinity();
    CHECK(!ReadSignal(samples[0], Watt, 1));
    CHECK(!SumSignals({}, Watt, 0));
}

void Transitions() {
    Scene scene;
    PluginRegistry registry(scene);
    ThresholdRule rule({{"temp",Celsius,36,34}}, 2, "temperature.state", "stop");
    std::array data{Signal{"temp","stop",Celsius,36,0,3}};
    std::vector<int> delivered;
    double now = 0;
    RuleDecision last;
    Plugin sensor, receiver;
    sensor.Id = "sensor";
    sensor.OnTick = [&](Scene&, const PluginFrame&) {
        last = rule.Evaluate(data, now, &registry).Value();
        return Result<void>::Success();
    };
    receiver.Id = "receiver";
    receiver.Dependencies = {"sensor"};
    receiver.OnTick = [&](Scene&, const PluginFrame& frame) {
        for (auto& event : frame.Events) {
            CHECK(event.Name == "temperature.state" && event.ObjectKey == "stop");
            delivered.push_back(int(event.Value));
        }
        return Result<void>::Success();
    };
    CHECK(!rule.Evaluate(data, now, &registry)); // Failed Post must not commit the transition.
    CHECK(registry.Register(sensor) && registry.Register(receiver) && registry.Start());
    auto step = [&](double time, RuleState state, bool change) {
        now = time;
        CHECK(registry.Tick(.1));
        CHECK(last.State == state && last.Changed == change);
    };
    using enum RuleState;
    step(0, Normal, true);
    CHECK(delivered.empty() && last.Reason == RuleReason::Holding);
    step(1.99, Normal, false);
    step(2, Warning, true);
    CHECK(delivered == std::vector<int>{0});
    data[0].Value = 35;
    step(2.1, Warning, false);
    data[0].Value = 34;
    step(2.2, Normal, true);
    data[0].Value = 36;
    step(2.3, Normal, false);
    step(3, Unknown, true);
    CHECK(last.Reason == RuleReason::Expired);
    data[0].Time = 4;
    step(4, Normal, true);
    step(5.9, Normal, false);
    step(6, Warning, true);
    step(6.1, Warning, false);
    CHECK((delivered == std::vector<int>{0,1,0,-1,0,1}));
    CHECK(registry.Stop());
    CHECK(!rule.Evaluate(data, 6));
    rule.Reset();
    CHECK(rule.Evaluate({}, 0).Value().State == Unknown);
    data[0].Time = 0;
    CHECK(rule.Evaluate(data, 0).Value().State == Normal);
    data[0].Time = 5;
    CHECK(rule.Evaluate(data, 5).Value().State == Normal); // No evaluations during outage.
    ThresholdRule both({{"a",Kilowatt,4,3},{"b",Celsius,30,30}},0,"pair");
    std::array pair{Signal{"a","",Watt,4100},Signal{"b","",Celsius,30}};
    CHECK(both.Evaluate(pair,0).Value().State == Warning);
    pair[1].Value = 29;
    CHECK(both.Evaluate(pair,1).Value().State == Normal);
    pair[1].Name = "a";
    CHECK(!both.Evaluate(pair,1));
}
}
int main() try {
    Units();
    Transitions();
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr,"%s\n",error.what());
    return 1;
}
