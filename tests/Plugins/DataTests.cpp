#include <minvex/DataBinding.h>
#include <minvex/Scene.h>
#include <clocale>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>

namespace {
using namespace lv;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

void Write(const std::filesystem::path& path, std::string_view bytes) {
    std::ofstream output(path, std::ios::binary);
    CHECK(output << bytes);
}
void CsvNumbers(const std::filesystem::path& csv) {
    // Exercise the C conversion path with a comma decimal separator before starting any threads.
    const std::string original = std::setlocale(LC_NUMERIC, nullptr);
#if defined(_WIN32)
    CHECK(std::setlocale(LC_NUMERIC, "fr-FR"));
#elif defined(__APPLE__)
    CHECK(std::setlocale(LC_NUMERIC, "fr_FR.UTF-8"));
#endif
    Write(csv, "time,x,y\r\n0,-1.25,-0\r\n.5,1.,-2.5E+2\r\n"
               "1e0,1.7976931348623157e308,4.9406564584124654e-324\r\n");
    const auto data = LoadDataRecording(csv);
#if defined(_WIN32) || defined(__APPLE__)
    CHECK(std::string_view(std::localeconv()->decimal_point) == ",");
#endif
    CHECK(std::setlocale(LC_NUMERIC, original.c_str()));
    CHECK(data && data.Value().size() == 3);
    const auto& rows = data.Value();
    CHECK(rows[0].Values.at("x") == -1.25 && std::signbit(rows[0].Values.at("y")));
    CHECK(rows[1].Time == .5 && rows[1].Values.at("x") == 1 && rows[1].Values.at("y") == -250);
    CHECK(rows[2].Time == 1 && rows[2].Values.at("x") == std::numeric_limits<double>::max());
    CHECK(rows[2].Values.at("y") == std::numeric_limits<double>::denorm_min());

    for (auto token : {"", " ", " 1", "1 ", "\t1", "+1", "0x1p2", "-0x1", ".", "1x", "1e", "2e-",
                       "1e309", "-1e999", "1e-999", "nan", "-Inf", "Infinity"}) {
        Write(csv, std::string("time,x\r\n0,1\r\n1,") + token + "\r\n");
        const auto bad = LoadDataRecording(csv);
        CHECK(!bad && bad.Error().Code == ErrorCode::InvalidData && bad.Error().SourcePath == csv);
        CHECK(bad.Error().Message.find("CSV line 3") != std::string::npos);
    }
    auto upper = csv;
    upper.replace_extension(".CSV");
    Write(upper, "time,x\n0,42\n");
    CHECK(LoadDataRecording(upper) && LoadDataRecording(upper).Value().front().Values.at("x") == 42);
    Write(csv, "time,x\n1e-,42\n");
    const auto badTime = LoadDataRecording(csv);
    CHECK(!badTime && badTime.Error().Message.find("CSV line 2") != std::string::npos);
}
void Files(const std::filesystem::path& folder) {
    std::filesystem::create_directories(folder);
    auto config = folder / "bindings.json", csv = folder / "test.csv", json = folder / "test.json";
    std::vector<DataBinding> bindings{
        {"temperature", {"lamp", SceneProperty::Red, 2}, .5, -2, 0},
        {"other", {"x", SceneProperty::PositionZ}, 1, 0, {}}};
    CHECK(SaveDataBindings(config, bindings));
    bindings.back().Target = bindings.front().Target;
    CHECK(!SaveDataBindings(config, bindings));
    const auto loaded = LoadDataBindings(config).Value();
    CHECK(loaded.size() == 2 && loaded[0].Target.Material == 2 && loaded[0].Target.Property == SceneProperty::Red);
    CHECK(loaded[0].Scale == .5 && loaded[0].Offset == -2 && loaded[0].Threshold == 0);
    CHECK(!loaded[1].Threshold && loaded[1].Target.ObjectKey == "x");
    const std::string valid = R"({"format":"MinvexDataBindings","version":1,"bindings":[{"channel":"a","object":"x","property":"visible"}]})";
    Write(config, valid);
    CHECK(LoadDataBindings(config));
    for (auto suffix : {R"(,"unknown":0})", R"(,"version":1})"}) {
        Write(config, valid.substr(0,valid.size()-1) + suffix);
        CHECK(!LoadDataBindings(config));
    }
    auto wrong = valid;
    wrong[wrong.find('1')] = '2';
    Write(config, wrong);
    CHECK(!LoadDataBindings(config));
    Write(config, std::string(MaxDataFileBytes + 1,' '));
    CHECK(LoadDataBindings(config).Error().SourcePath == config);

    CsvNumbers(csv);
    Write(csv, "\xef\xbb\xbftime,power\r\n0,1\r\n1,1.2e2\r\n");
    CHECK(LoadDataRecording(csv).Value().back().Values.at("power") == 120);
    for (auto invalid : {"time,a,a\n0,1,1","time,a\n1,0","time,a\n0,1,2","time,x\n0,1\n0,2",
                         "time,a\n0,nan","time,a\n0,inf","time,a\n0,1x","time,a\n0,","time,time\n0,0"}) {
        Write(csv, invalid);
        CHECK(!LoadDataRecording(csv));
    }
    for (auto invalid : {R"([{"time":0,"x":true}])", R"([{"time":0,"x":1,"x":2}])",
                         R"([{"time":0,"x":1},{"time":2,"x":0},{"time":1,"x":0}])",
                         R"([{"time":0,"x":1},{"time":1,"y":2}])", "[]", "{}"}) {
        Write(json, invalid);
        CHECK(!LoadDataRecording(json));
    }
}
void Live() {
    CHECK(ParseDataSample(R"({"time":42,"x":2})").Value().Time == 42);
    CHECK(!ParseDataSample(R"({"time":42,"x":1,"x":2})"));
    CHECK(!ParseDataSample(R"({"time":-1,"x":1})"));
    CHECK(!ParseDataSample(R"({"time":0})"));
    CHECK(!ParseDataSample(std::string(16385,' ')));
    DataInbox inbox;
    auto first = inbox.Open();
    CHECK(inbox.Push(first, {0, {{"x",1}}}));
    auto active = inbox.Open();
    inbox.Close(first);
    CHECK(!inbox.Push(first, {1, {{"x",2}}}));
    CHECK(!inbox.Drain(first, 1, 1));
    CHECK(inbox.Drain(active, 0, 1).Value().Samples.empty());
    bool pushed = true;
    std::thread producer([&] {
        for (std::size_t i = 0; i <= DataInbox::Capacity; ++i)
            if (!inbox.Push(active, {double(i), {{"x",double(i)}}})) pushed = false;
    });
    producer.join();
    CHECK(pushed && !inbox.Push(active, {0, {{"x",0}}}));
    auto batch = inbox.Drain(active, 4, 1).Value();
    CHECK(batch.Dropped == 1 && batch.Expired == 2 && batch.Samples.size() == 2);
    CHECK(batch.Samples[0].Time == 3 && batch.Samples[1].Time == 4);
    CHECK(!inbox.Drain(active, 3, 1));
    CHECK(inbox.Drain(active, 4, 1).Value().Dropped == 0);
    auto rest = inbox.Drain(active, DataInbox::Capacity, 1).Value();
    CHECK(rest.Samples.back().Time == DataInbox::Capacity);
    inbox.Close(active);
    CHECK(!inbox.Push(active, {300, {{"x",0}}}) && !inbox.Drain(active, 300, 1));
}
void Playback() {
    Scene scene;
    auto id = scene.CreateObject();
    scene.SetUserKey(id, "target");
    std::vector<DataBinding> bindings{
        {"a", {"target", SceneProperty::PositionX}, 2, 1, {}},
        {"b", {"target", SceneProperty::Visible}, 2, 1, 5}};
    const DataRecording data{{0, {{"a",0},{"b",1}}}, {1, {{"a",1},{"b",2}}}};
    CHECK(!ApplyDataBindings(scene, bindings, {{"a",1}}));
    CHECK(!ApplyDataBindings(scene, bindings, {{"a",1},{"b",std::numeric_limits<double>::max()}}));
    CHECK(scene.GetObject(id).LocalTransform.Position.X == 0);
    CHECK(!MakeDataReplay("x", bindings, {}));
    CHECK(!MakeDataReplay("x", bindings, {{0,{{"a",0}}}}));
    PluginRegistry host(scene);
    auto replay = MakeDataReplay("x", bindings, data).Value();
    CHECK(host.Register(replay));
    CHECK(host.Start() && !scene.GetObject(id).Visible);
    CHECK(host.Tick(.75) && !scene.GetObject(id).Visible);
    Scene other;
    other.SetUserKey(other.CreateObject(), "target");
    PluginRegistry independent(other);
    CHECK(independent.Register(replay) && independent.Start() && independent.Tick(.1));
    CHECK(host.Tick(.25) && scene.GetObject(id).Visible && scene.GetObject(id).LocalTransform.Position.X == 3);
    scene.RemoveObject(id);
    CHECK(host.Tick(0).Error().Code == ErrorCode::InvalidHandle);
    id = scene.CreateObject();
    scene.SetUserKey(id,"target");
    CHECK(host.Start() && !scene.GetObject(id).Visible && scene.GetObject(id).LocalTransform.Position.X == 1);
    CHECK(host.Tick(.25) && !scene.GetObject(id).Visible);
    CHECK(host.Post({"seek","x",5}) && host.Tick(0) && scene.GetObject(id).Visible);
    CHECK(host.Post({"seek","x",-1}) && host.Tick(10) && !scene.GetObject(id).Visible);

    DataInbox inbox;
    auto session = inbox.Open();
    for (const auto& row : data) CHECK(inbox.Push(session, row));
    auto live = inbox.Drain(session, 1, 1).Value();
    CHECK(live.Samples.size() == data.size());
    for (const auto& row : live.Samples) {
        CHECK(ApplyDataBindings(other, bindings, row.Values));
        CHECK(host.Post({"seek","x",row.Time}) && host.Tick(0));
        const auto& observed = other.GetObject(other.FindObjectByUserKey("target"));
        CHECK(observed.Visible == scene.GetObject(id).Visible);
        CHECK(observed.LocalTransform.Position.X == scene.GetObject(id).LocalTransform.Position.X);
    }
}
}

int main(int argc, char** argv) try {
    CHECK(argc == 2);
    Files(argv[1]);
    Live();
    Playback();
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
