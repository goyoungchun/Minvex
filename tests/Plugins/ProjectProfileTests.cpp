#include <minvex/ProjectProfile.h>
#include <minvex/Scene.h>
#include <chrono>
#include <fstream>
#include <functional>
#include <iostream>
#include <string_view>
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>
#endif

namespace {
using namespace lv;
namespace fs = std::filesystem;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

void Write(const fs::path& path, const std::string& bytes) {
    std::ofstream out(path, std::ios::binary);
    CHECK(out << bytes);
    out.close();
    CHECK(out);
}

std::string Profile(const std::string& instances, const std::string& scene = R"({"factory":"rack"})",
                    const std::string& required = R"(["app"])") {
    return R"({"format":"MinvexProjectProfile","version":1,"scene":)" + scene +
           R"(,"required":)" + required + R"(,"optional":["audio","extra"],"instances":[)" + instances + "]}";
}

std::string Entry(const std::string& id, const std::string& extras = {}, const std::string& component = "app") {
    return R"({"id":")" + id + R"(","component":")" + component + R"(","factory":"build")" + extras + "}";
}

struct TemporaryLink {
    fs::path Path;
    bool Created = false;
    ~TemporaryLink() {
        // Never descend into the target or remove a pre-existing entry.
        std::error_code ec;
        if (Created) fs::remove(Path, ec);
    }
};

#ifdef _WIN32
// NTFS directory junctions don't require the symbolic link privilege.
std::error_code CreateJunction(TemporaryLink& link, const fs::path& target) {
    struct MountPoint {
        DWORD Tag = IO_REPARSE_TAG_MOUNT_POINT;
        WORD Length = 0, Reserved = 0;
        WORD TargetOffset = 0, TargetLength = 0, PrintOffset = 0, PrintLength = 0;
        wchar_t Names[(MAXIMUM_REPARSE_DATA_BUFFER_SIZE - 16) / sizeof(wchar_t)]{};
    } data;
    const auto name = L"\\??\\" + target.native();
    CHECK(name.size() + 2 <= std::size(data.Names));
    name.copy(data.Names, name.size());
    data.TargetLength = static_cast<WORD>(name.size() * sizeof(wchar_t));
    data.PrintOffset = static_cast<WORD>(data.TargetLength + sizeof(wchar_t));
    data.Length = static_cast<WORD>(8 + data.PrintOffset + sizeof(wchar_t));
    link.Created = fs::create_directory(link.Path);
    CHECK(link.Created);
    const HANDLE handle = CreateFileW(link.Path.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        throw std::system_error(GetLastError(), std::system_category(), "Open junction directory");
    DWORD bytes = 0;
    const auto ok = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, &data, 8 + data.Length,
                                    nullptr, 0, &bytes, nullptr);
    const auto error = GetLastError();
    CloseHandle(handle);
    if (!ok) return {static_cast<int>(error), std::system_category()};
    return {};
}
#endif

void Reject(const fs::path& path, const std::string& text, std::string_view match) {
    Write(path, text);
    auto result = LoadProjectProfile(path);
    CHECK(!result && result.Error().Code == ErrorCode::InvalidData);
    CHECK(result.Error().SourcePath == path && !result.Error().Hint.empty());
    CHECK(result.Error().Message.find(match) != std::string::npos);
}

int LinkEscape(const fs::path& path) {
    const auto root = path.parent_path();
    const auto sibling = root.parent_path() / "project-sibling";
    fs::create_directories(sibling);
    Write(sibling / "data.json", "{}");
    const auto name = "link-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    {
        TemporaryLink link{root / name};
        std::error_code ec;
        fs::create_directory_symlink(sibling, link.Path, ec);
        link.Created = !ec;
        const bool symlink = !ec;
#ifdef _WIN32
        if (ec) ec = CreateJunction(link, fs::canonical(sibling));
#endif
        if (ec == std::errc::permission_denied || ec == std::errc::operation_not_permitted) {
            std::cout << "OS denied directory link creation: " << ec.message() << '\n';
            return 77;
        }
        if (ec) throw std::system_error(ec, "Create directory link");
        CHECK(fs::equivalent(link.Path / "data.json", sibling / "data.json"));
        const auto reference = name + "/data.json";
        Reject(path, Profile(Entry("one", R"(,"input":")" + reference + "\"")), "one.input");
        Reject(path, Profile(Entry("two", R"(,"settings":")" + reference + "\"")), "two.settings");
        Reject(path, Profile("", R"({"file":")" + reference + "\"}"), "scene");
        std::cout << "Rejected directory " << (symlink ? "symlink" : "junction")
                  << " escape for scene, settings and input.\n";
    }
    CHECK(!fs::exists(root / name) && fs::is_regular_file(sibling / "data.json"));
    return 0;
}

void Validation(const fs::path& path) {
    const auto root = path.parent_path();
    Write(root / "settings.json", "{}");
    Write(root.parent_path() / "outside.json", "{}");
    const auto invalid = std::bind_front(Reject, path);
    auto changed = Profile("");
    changed.replace(changed.find("version") + 9, 1, "2");
    invalid(changed, "version");
    invalid(std::string(MaxProjectProfileBytes + 1, ' '), "limit");
    invalid(R"({"format":"MinvexProjectProfile","version":1,"version":2})", "Duplicate JSON");
    invalid(Profile("", R"({"factory":"rack","file":"settings.json"})"), "scene");
    invalid(Profile("", R"({"file":"../outside.json"})"), "scene");
    const auto appearance = [](const std::string& value) {
        return R"({"appearance":)" + value + "," + Profile("").substr(1);
    };
    invalid(appearance(R"("")"), "appearance");
    invalid(appearance("42"), "appearance");
    Write(path, appearance(R"("A")"));
    CHECK(LoadProjectProfile(path).Value().Appearance == "A");
    invalid(Profile(Entry("one", R"(,"settings":"../outside.json")")), "one.settings");
    invalid(Profile(Entry("one", R"(,"input":"C:/outside.json")")), "one.input");
    invalid(Profile(Entry("one", R"(,"input":"..\\outside.json")")), "one.input");
    invalid(Profile(Entry("one", R"(,"input":"/outside.json")")), "one.input");
    invalid(Profile(Entry("one", R"(,"settings":"absent.json")")), "one.settings");
    invalid(Profile(Entry("one", R"(,"input":".")")), "one.input");
    const auto unicode = root / u8"\uC548\uB0B4.json";
    Write(unicode, "{}");
    Write(path, Profile(Entry("one", R"(,"settings":"\uC548\uB0B4.json")")));
    CHECK(LoadProjectProfile(path).Value().Instances.front().Settings == fs::canonical(unicode));

    invalid(Profile(Entry("a") + "," + Entry("a")), "Duplicate instance ID");
    invalid(Profile(Entry("a", "", "undeclared")), "undeclared");
    invalid(Profile(Entry("a", R"(,"dependencies":["b"])")), "missing dependency b");
    invalid(Profile(Entry("a", R"(,"dependencies":["b"])") + "," +
                    Entry("b", R"(,"dependencies":["a"])")), "cyclic");
    invalid(Profile(Entry("a", R"(,"writes":[{"object":"rack","property":"visible","material":1}])")),
            "material");
    invalid(Profile(Entry("a", R"(,"writes":[{"object":"rack","property":"rotation.x"}])") + "," +
                    Entry("b", R"(,"writes":[{"object":"rack","property":"rotation.z"}])")), "rack");
    invalid(Profile(Entry("a", R"(,"writes":[{"object":"lamp","property":"visible"}])") + "," +
                    Entry("b", R"(,"writes":[{"object":"lamp","property":"visible"}])")), "lamp");
    std::string many;
    for (std::size_t i = 0; i < MaxPlugins; ++i) {
        if (i) many += ',';
        many += Entry(std::to_string(i));
    }
    Write(path, Profile(many));
    CHECK(LoadProjectProfile(path).Value().Instances.size() == MaxPlugins);
    invalid(Profile(many + "," + Entry("overflow")), "128");
    Write(path, Profile(Entry("a", R"(,"input":"settings.json","settings":"settings.json")"),
                        R"({"file":"settings.json"})"));
    const auto profile = LoadProjectProfile(path).Value();
    CHECK(profile.Appearance.empty());
    CHECK(profile.SceneFactory.empty() && profile.SceneFile == fs::canonical(root / "settings.json"));
    CHECK(profile.Instances[0].Settings == profile.SceneFile && profile.Instances[0].Input == profile.SceneFile);
}

void Factories(const fs::path& path) {
    int built = 0;
    ProjectFactories app;
    app.Scenes["rack"] = [&](Scene& world) {
        ++built;
        world.SetUserKey(world.CreateObject(), "rack");
        return Result<void>::Success();
    };
    app.Components["extra"]["build"] = [](const Scene&, const ProjectInstance&) {
        return Result<Plugin>::Success({});
    };
    ProjectSession session;
    const auto prepare = [&](const std::string& entries) {
        Write(path, Profile(entries));
        return session.Prepare(path, app);
    };
    const auto absent = prepare(Entry("meter"));
    CHECK(absent.Error().Code == ErrorCode::UnsupportedFeature);
    CHECK(absent.Error().Message.find("meter") != std::string::npos && !absent.Error().Hint.empty());
    app.Components.try_emplace("app");
    CHECK(prepare(Entry("a")).Error().Message.find("app.build") != std::string::npos);
    app.Components["app"]["build"] = app.Components["extra"]["build"];
    const auto optional = Entry("audio", "", "audio") + "," +
                          Entry("fx", R"(,"dependencies":["audio"])", "extra");
    CHECK(!prepare(optional + "," + Entry("a", R"(,"dependencies":["fx"])")));
    CHECK(built == 0);
    CHECK(prepare(optional + "," + Entry("a")));
    CHECK(!session.World() && !session.Current() && session.Warnings().size() == 3);
    CHECK(session.Start() && session.Inspect().Value().size() == 1);
    auto* running = session.World();
    auto missing = prepare(Entry("bad", R"(,"writes":[{"object":"absent","property":"visible"}])"));
    CHECK(!missing && missing.Error().Message.find("absent") != std::string::npos);
    CHECK(missing.Error().Message.find("bad") != std::string::npos && session.World() == running);
    CHECK(!prepare(Entry("bad", R"(,"writes":[{"object":"rack","property":"red"}])")));
    CHECK(prepare(Entry("a")));
    CHECK(!prepare(Entry("a", R"(,"dependencies":["unknown"])")));
    CHECK(!session.Start() && session.World() == running);
    app.Components["app"]["build"] = [](const Scene&, const ProjectInstance& instance) {
        Plugin plugin;
        if (instance.Id == "old") ++plugin.ApiVersion;
        if (instance.Id == "wrong-id") plugin.Id = "unrelated";
        if (instance.Id == "wrong-module") plugin.Module = "other";
        if (instance.Id == "extra-dependency") plugin.Dependencies = {"hidden"};
        return Result<Plugin>::Success(std::move(plugin));
    };
    for (const std::string id : {"old", "wrong-id", "wrong-module", "extra-dependency"}) {
        const auto result = prepare(Entry(id));
        CHECK(!result && result.Error().Code == ErrorCode::UnsupportedFeature);
        CHECK(result.Error().Message.find(id) != std::string::npos && session.World() == running);
        CHECK(!session.Start() && session.Inspect().Value().front().Active);
    }
    app.Components["app"]["build"] = [](const Scene&, const ProjectInstance&) -> Result<Plugin> {
        throw std::runtime_error("broken factory");
    };
    CHECK(prepare(Entry("a")).Error().Code == ErrorCode::CallbackFailure);
    CHECK(session.World() == running && session.Tick(.25));
    Write(path, Profile("", R"({"file":"settings.json"})"));
    CHECK(!session.Prepare(path, app));
    app.LoadScene = [](Scene& world, const fs::path& file) {
        CHECK(file.is_absolute() && file.filename() == "settings.json");
        world.SetUserKey(world.CreateObject(), "loaded");
        return Result<void>::Success();
    };
    CHECK(session.Prepare(path, app) && session.Start());
    CHECK(session.World()->FindObjectByUserKey("loaded") != NoObject);
}

void Switching(const fs::path& path) {
    std::string starts, stops, events;
    ProjectFactories app;
    ProjectSession session;
    for (std::string key : {"rack", "gallery"}) {
        app.Scenes[key] = [key](Scene& scene) {
            scene.SetUserKey(scene.CreateObject(), key);
            return Result<void>::Success();
        };
    }
    app.Components["app"]["build"] = [&](const Scene&, const ProjectInstance& instance) {
        Plugin plugin;
        const auto id = instance.Id;
        plugin.OnStart = [&, id](Scene&) {
            CHECK(!session.Stop());
            starts += id;
            if (id == "X") throw std::runtime_error("bad startup");
            return Result<void>::Success();
        };
        plugin.OnTick = [&, id](Scene&, const PluginFrame& frame) {
            CHECK(!session.Prepare(path, app) && !session.Start() && !session.Stop());
            if (id == "T") throw std::runtime_error("failed tick");
            if (frame.FirstTick && id == "A") CHECK(session.Post({"next", {}, 1}));
            for (const auto& event : frame.Events) events += id + event.Name;
            return Result<void>::Success();
        };
        plugin.OnStop = [&, id](Scene&) {
            stops += id;
            if (id == "C") throw std::runtime_error("failed cleanup");
        };
        return Result<Plugin>::Success(std::move(plugin));
    };
    const auto rack = Profile(Entry("B", R"(,"dependencies":["A"])") + "," + Entry("A"));
    Write(path, rack);
    CHECK(!session.Start() && !session.Post({"start", {}, 1}) && !session.Tick(0));
    CHECK(session.Prepare(path, app) && starts.empty());
    CHECK(session.Start() && starts == "AB");
    auto* running = session.World();
    CHECK(running->FindObjectByUserKey("rack") && session.Current()->SceneFactory == "rack");
    CHECK(session.Tick(0) && events.empty());
    const auto active = session.Inspect().Value();
    CHECK(active.size() == 2 && active[0].Id == "B" && active[0].Module == "app" && active[0].Active);

    // A failed candidate must neither stop the old plugins nor lose pending events.
    Write(path, Profile(Entry("Y") + "," + Entry("X")));
    CHECK(session.Prepare(path, app) && !session.Start());
    CHECK(session.World() == running && starts == "ABYX" && stops == "Y");
    CHECK(session.Tick(0) && events == "AnextBnext");
    CHECK(session.Post({"stale", {}, 1}));
    Write(path, Profile(Entry("C"), R"({"factory":"gallery"})"));
    CHECK(session.Prepare(path, app) && session.World() == running);
    CHECK(session.Start() && starts == "ABYXC" && stops == "YBA");
    CHECK(!session.World()->FindObjectByUserKey("rack") && session.World()->FindObjectByUserKey("gallery"));
    CHECK(session.Tick(0) && events == "AnextBnext" && session.Inspect().Value().size() == 1);
    Write(path, rack);
    CHECK(session.Prepare(path, app) && session.Start());
    CHECK(starts == "ABYXCAB" && stops == "YBAC");
    CHECK(session.Warnings().size() == 3 && session.Warnings().back().find("failed cleanup") != std::string::npos);
    CHECK(session.World()->FindObjectByUserKey("rack") && !session.World()->FindObjectByUserKey("gallery"));
    bool denied = false;
    std::thread other([&] {
        denied = session.Stop().Error().Code == ErrorCode::WrongThread &&
                 session.Prepare(path, app).Error().Code == ErrorCode::WrongThread &&
                 !session.World() && !session.Current() && !session.Inspect();
    });
    other.join();
    CHECK(denied);
    Write(path, Profile(Entry("T")));
    CHECK(session.Prepare(path, app) && session.Start());
    CHECK(session.Tick(0).Error().Code == ErrorCode::CallbackFailure);
    CHECK(!session.Inspect().Value().front().Active && !session.Tick(0));
    CHECK(session.Stop() && session.Stop() && stops == "YBACBAT");
    CHECK(!session.World() && !session.Current() && session.Inspect().Value().empty());
}
} // namespace

int main(int argc, char** argv) try {
    const bool links = argc == 3 && std::string_view(argv[2]) == "--links";
    CHECK(argc == 2 || links);
    const auto root = fs::absolute(argv[1]) / (links ? "links/project" : "project");
    fs::create_directories(root);
    const auto path = root / "minvex.profile.json";
    if (links) return LinkEscape(path);
    Validation(path);
    Factories(path);
    Switching(path);
    std::cout << "Project profile validation and switching passed.\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
