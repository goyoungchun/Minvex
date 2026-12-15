#pragma once

#include <minvex/DataBinding.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace stop {
struct Reading {
    double Time = 0, TempC = 0;
    std::uint64_t Session = 0, Sequence = 0, ReceivedUnixMs = 0;
};

// Single viewer thread. The PC bridge owns a new append-only file for each run.
// Replay keeps every due row, including a backlog larger than a live inbox.
class Feed {
public:
    void Open(const std::filesystem::path& csv, bool live) {
        *this = Feed{};
        if (csv.empty()) throw std::runtime_error("Missing temperature CSV path.");
        path_ = csv;
        live_ = live;
        ReadAppended();
        if (!live_) {
            if (!tail_.empty() || rows_.empty()) throw std::runtime_error("Incomplete temperature CSV.");
            file_.close();
        }
        opened_ = true;
    }

    std::vector<Reading> Poll(double elapsedSeconds) {
        if (!opened_ || !std::isfinite(elapsedSeconds) || elapsedSeconds < elapsed_)
            throw std::runtime_error("Expected an open temperature feed and a monotonic clock.");
        elapsed_ = elapsedSeconds;
        if (live_) {
            // An invalid append requires a new Open. Never publish a partial batch.
            opened_ = false;
            ReadAppended();
            opened_ = true;
            if (rows_.empty()) return {};
            const auto& latest = rows_.back();
            if (!cursor_) {
                // Consult wall time just once to age the initial backlog. A later
                // wall clock correction must never renew or expire a reading.
                using namespace std::chrono;
                const auto epoch = duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
                const double age = latest.ReceivedUnixMs && epoch > 0 &&
                    std::uint64_t(epoch) > latest.ReceivedUnixMs
                    ? double(std::uint64_t(epoch) - latest.ReceivedUnixMs) / 1000.0 : 0.0;
                now_ = latest.Time + age;
                offset_ = now_ - elapsedSeconds;
            } else {
                now_ = (std::max)(now_, elapsedSeconds + offset_);
                if (latest.Time > now_) {
                    now_ = latest.Time;
                    offset_ = now_ - elapsedSeconds;
                }
            }
        } else {
            now_ = elapsedSeconds;
        }
        const auto first = cursor_;
        while (cursor_ < rows_.size() && rows_[cursor_].Time <= now_) ++cursor_;
        return {rows_.begin() + first, rows_.begin() + cursor_};
    }

    double Now() const { return now_; }

private:
    static bool Number(std::string_view field, std::uint64_t& value) {
        const auto end = field.data() + field.size();
        const auto result = std::from_chars(field.data(), end, value);
        return result.ec == std::errc{} && result.ptr == end && value <= 9007199254740991ULL;
    }

    static bool Number(std::string_view field, double& value) {
        // Floating point from_chars is unavailable on older macOS targets.
        if (field.empty() || field.front() == '+') return false;
        std::istringstream input{std::string(field)};
        input.imbue(std::locale::classic());
        if (!(input >> std::noskipws >> value) || !input.eof() || !std::isfinite(value)) return false;
        // Some libraries round an underflowing nonzero mantissa to zero.
        return value != 0 || field.find_first_of("123456789") >= field.find_first_of("eE");
    }

    [[noreturn]] void Invalid() const {
        throw std::runtime_error("Invalid temperature CSV at line " + std::to_string(line_) + ".");
    }

    void Parse(std::string_view row) {
        ++line_;
        if (row.ends_with('\r')) row.remove_suffix(1);
        if (line_ == 1) {
            if (row != "time,session,sequence,tempC,receivedUnixMs") Invalid();
            return;
        }
        std::array<std::string_view, 5> fields;
        for (std::size_t i = 0; i < fields.size(); ++i) {
            const auto comma = row.find(',');
            if ((comma == row.npos) != (i == fields.size() - 1)) Invalid();
            fields[i] = row.substr(0, comma);
            if (comma != row.npos) row.remove_prefix(comma + 1);
        }
        Reading r;
        if (!Number(fields[0], r.Time) || !Number(fields[1], r.Session) ||
            !Number(fields[2], r.Sequence) || !Number(fields[3], r.TempC) ||
            !Number(fields[4], r.ReceivedUnixMs) || r.Time < 0 || r.Session == 0 || r.Session > 4096 ||
            r.Sequence == 0 || r.TempC < -273.15 || r.TempC > 1000) Invalid();
        if (rows_.empty()) {
            if (r.Time != 0 || r.Session != 1) Invalid();
        } else {
            const auto& last = rows_.back();
            if (r.Session < last.Session || r.Time <= last.Time ||
                (r.Session == last.Session && r.Sequence <= last.Sequence)) return;
            if (r.Session > last.Session + 1) Invalid();
        }
        if (rows_.size() == lv::MaxDataSamples) throw std::runtime_error("Temperature sample limit exceeded.");
        rows_.push_back(r);
    }

    void ReadAppended() {
        if (!file_.is_open()) {
            if (live_ && !std::filesystem::exists(path_)) return;
            if (!std::filesystem::is_regular_file(path_)) throw std::runtime_error("Expected a temperature CSV.");
            file_.open(path_, std::ios::binary);
            if (!file_) throw std::runtime_error("Cannot open temperature CSV.");
        }
        file_.seekg(0, std::ios::end);
        const std::streamoff end = file_.tellg();
        if (end < bytes_ || end > static_cast<std::streamoff>(lv::MaxDataFileBytes))
            throw std::runtime_error("Temperature CSV was truncated or exceeds the size limit.");
        if (end == bytes_) return;
        file_.seekg(bytes_);
        std::array<char, 4096> chunk;
        while (bytes_ < end) {
            const auto size = (std::min)(end - bytes_, static_cast<std::streamoff>(chunk.size()));
            if (!file_.read(chunk.data(), size)) throw std::runtime_error("Cannot read temperature CSV.");
            bytes_ += size;
            for (char c : std::string_view(chunk.data(), static_cast<std::size_t>(size))) {
                if (c == '\n') {
                    Parse(tail_);
                    tail_.clear();
                } else {
                    if (tail_.size() >= 128) throw std::runtime_error("Temperature CSV row too long.");
                    tail_ += c;
                }
            }
        }
    }

    std::filesystem::path path_;
    std::ifstream file_;
    std::string tail_;
    std::vector<Reading> rows_;
    std::streamoff bytes_ = 0;
    std::size_t cursor_ = 0, line_ = 0;
    double now_ = 0, elapsed_ = 0, offset_ = 0;
    bool live_ = false, opened_ = false;
};
} // namespace stop
