#include <minvex/Behavior.h>
#include <minvex/DataBinding.h>
#include <minvex/Exchange.h>
#include <minvex/Field.h>
#include <minvex/Measurement.h>
#include <minvex/ProjectProfile.h>
#include <minvex/Timeline.h>
#include <minvex/Ui.h>
#include <iostream>
#include <string_view>

namespace {
const std::filesystem::path Input = "input.json";

// Only a data validation error counts as rejection. Never treat a missing
// file, a host configuration error or a failed process as a negative result.
template<class T>
int Report(const lv::Result<T>& result) {
    if (result) {
        std::cout << "accepted\n";
    } else {
        const auto& error = result.Error();
        if (error.Code != lv::ErrorCode::InvalidData || error.SourcePath != Input) {
            std::cerr << error.Message << '\n';
            return 1;
        }
        std::cout << "invalid\n";
    }
    return 0;
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::string_view schema = argv[1];
    if (schema == "ProjectProfile") return Report(lv::LoadProjectProfile(Input));
    if (schema == "DataBindings") return Report(lv::LoadDataBindings(Input));
    if (schema == "Behavior") {
        lv::UiCanvas ui;
        return Report(lv::LoadBehaviorScript("test", Input, &ui));
    }
    if (schema == "Measurements") return Report(lv::LoadMeasurements(Input));
    if (schema == "TimelineInputs") return Report(lv::LoadTimelineInputs(Input));
    if (schema == "Exchange") return Report(lv::LoadExchange(Input));
    if (schema == "Field") return Report(lv::LoadField(Input));
    return 2;
}
