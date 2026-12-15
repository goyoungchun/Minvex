#include "../../examples/QuickStart/TemperatureFeed.h"
#include <iostream>
#include <limits>

namespace {
namespace fs = std::filesystem;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)
constexpr auto Header = "time,session,sequence,tempC,receivedUnixMs\r\n";

template<class F> void Reject(F action) {
    try { action(); } catch (const std::runtime_error&) { return; }
    throw std::runtime_error("Accepted invalid temperature input.");
}

void Write(const fs::path& path, std::string_view data, bool append = false) {
    std::ofstream output(path, std::ios::binary | (append ? std::ios::app : std::ios::trunc));
    CHECK(output << data);
}

void Replay(const fs::path& fixture) {
    stop::Feed feed;
    Reject([&] { feed.Poll(0); });
    feed.Open(fixture, false);
    CHECK(feed.Poll(0).at(0).TempC == 29.8);
    CHECK(feed.Poll(.99).empty());
    auto rows = feed.Poll(2.5);
    CHECK(rows.size() == 2 && rows[0].TempC == 30 && rows[1].TempC == 31.2);
    CHECK(rows[1].Session == 1 && rows[1].Sequence == 3 && rows[1].Time == 2);
    CHECK(feed.Poll(4.5).at(0).TempC == 29.4);
    CHECK(feed.Poll(6.1).empty() && feed.Now() == 6.1);
    rows = feed.Poll(7.1);
    CHECK(rows.size() == 1 && rows[0].TempC == 30.4 && rows[0].Session == 2 && rows[0].Sequence == 1);
    CHECK(feed.Poll(7.1).empty());
    Reject([&] { feed.Poll(1); });
    Reject([&] { feed.Poll(std::numeric_limits<double>::quiet_NaN()); });
    feed.Open(fixture, false);
    CHECK(feed.Now() == 0 && feed.Poll(8).size() == 5);
}

void Live(const fs::path& fixture, const fs::path& dir) {
    const auto path = dir / "live.csv";
    stop::Feed feed;
    feed.Open(path, true);
    CHECK(feed.Poll(4).empty());
    Write(path, std::string(Header) + "0,1,10,29.");
    CHECK(feed.Poll(4.5).empty());
    Write(path, "8,0\r", true);
    CHECK(feed.Poll(4.6).empty());
    Write(path, "\n", true);
    CHECK(feed.Poll(5).at(0).TempC == 29.8 && feed.Now() == 0);
    Write(path, "1,1,10,42,0\n2,1,9,30,0\n", true);
    CHECK(feed.Poll(8.1).empty() && feed.Now() > 3);
    Write(path, "4,2,1,30,0\n5,1,11,100,0\n3,2,2,22,0\n", true);
    const auto valid = feed.Poll(8.5);
    CHECK(valid.size() == 1 && valid[0].Session == 2 && valid[0].TempC == 30 && feed.Now() == 4);
    CHECK(feed.Poll(10).empty() && feed.Now() == 5.5);
    Write(path, "6,2,2,25,", true);
    CHECK(feed.Poll(10.1).empty());
    feed.Open(fixture, false);
    Write(path, "0\n", true);
    CHECK(feed.Poll(0).at(0).Sequence == 1 && feed.Poll(9).size() == 4);
    feed.Open(path, false);
    CHECK(feed.Poll(7).size() == 3);

    using namespace std::chrono;
    const auto old = duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count() - 5000;
    Write(path, std::string(Header) + "0,1,1,22," + std::to_string(old) + "\n");
    feed.Open(path, true);
    CHECK(feed.Poll(0).at(0).ReceivedUnixMs == std::uint64_t(old));
    const double age = feed.Now();
    CHECK(age >= 4.9 && feed.Poll(2).empty() && std::abs(feed.Now() - age - 2) < 1e-6);
    Write(path, "");
    Reject([&] { feed.Poll(3); });
    Reject([&] { feed.Poll(4); });
}

void Validation(const fs::path& dir) {
    const auto path = dir / "invalid.csv";
    stop::Feed feed;
    Reject([&] { feed.Open(path, false); });
    for (auto row : {"", "0,1,1,21,0", "1,1,1,22,0\n", "0,2,1,22,0\n", "0,1,0,22,0\n",
                     "0,1,1,-274,0\n", "0,1,1,nan,0\n", "0,1,1,22,1,0\n", "0,1,1,20,-2\n", "0,1,1,1e-999,0\n",
                     "0,1,1,22,0\n1,3,2,23,0\n", "0,1,9007199254740992,22,0\n"}) {
        Write(path, std::string(Header) + row);
        Reject([&] { feed.Open(path, false); });
    }
    Write(path, "time,tempC\n0,30\n");
    Reject([&] { feed.Open(path, true); });
    Write(path, std::string(129, 'x'));
    Reject([&] { feed.Open(path, true); });
    Write(path, std::string(lv::MaxDataFileBytes + 1, 'x'));
    Reject([&] { feed.Open(path, false); });
    {
        std::ofstream output(path, std::ios::binary);
        output << Header;
        for (std::size_t i = 0; i < lv::MaxDataSamples; ++i)
            output << i << ",1," << i + 1 << ",-2.5,0\n";
    }
    feed.Open(path, false);
    CHECK(feed.Poll(double(lv::MaxDataSamples)).size() == lv::MaxDataSamples);
    Write(path, "65536,1,65537,23,0\n", true);
    Reject([&] { feed.Open(path, false); });
}
}

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) try {
#else
int main(int argc, char** argv) try {
#endif
    CHECK(argc == 3);
    const auto scratch = fs::path(argv[2]) /
        ("temperature-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    CHECK(fs::create_directories(scratch));
    Replay(argv[1]);
    Live(argv[1], scratch);
    Validation(scratch);
    fs::remove(scratch / "live.csv");
    fs::remove(scratch / "invalid.csv");
    fs::remove(scratch);
    std::cout << "temperature live input, replay and limits passed\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
