#include "DataBindingInternal.h"
#include "Document.h"
#include "core/ParseDecimal.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <limits>
#include <sstream>

namespace lv {
namespace {
using namespace detail::document;
constexpr std::array<std::string_view, 13> Names{
    "position.x","position.y","position.z","scale.x","scale.y","scale.z",
    "rotation.x","rotation.y","rotation.z","visible","red","green","blue"};
static_assert(std::size_t(SceneProperty::Blue) + 1 == Names.size());

std::vector<DataBinding> ReadBindings(const Json& root) {
    Keys(root, {"format","version","bindings"});
    Header(root, "MinvexDataBindings");
    const auto& entries = root.at("bindings");
    if (!entries.is_array() || entries.size() > MaxPropertyWrites)
        throw std::invalid_argument("Expected a bounded array of bindings.");
    std::vector<DataBinding> bindings;
    for (const auto& entry : entries) {
        Keys(entry, {"channel","object","property","material","scale","offset","threshold"});
        DataBinding b;
        b.Channel = entry.at("channel").get<std::string>();
        b.Target.ObjectKey = entry.at("object").get<std::string>();
        auto field = std::ranges::find(Names, entry.at("property").get<std::string>());
        if (field == Names.end()) throw std::invalid_argument("Unknown property.");
        b.Target.Property = static_cast<SceneProperty>(field - Names.begin());
        if (entry.contains("material")) {
            const auto& material = entry.at("material");
            if (!material.is_number_unsigned() || material.get<std::uint64_t>() > std::numeric_limits<std::size_t>::max())
                throw std::invalid_argument("Invalid material index.");
            b.Target.Material = material.get<std::size_t>();
        }
        if (entry.contains("scale")) b.Scale = Number(entry.at("scale"));
        if (entry.contains("offset")) b.Offset = Number(entry.at("offset"));
        if (entry.contains("threshold")) b.Threshold = Number(entry.at("threshold"));
        bindings.push_back(std::move(b));
    }
    detail::ValidateBindings(bindings);
    return bindings;
}

DataSample ReadSample(const Json& row) {
    if (!row.is_object() || !row.contains("time") || row.size() > MaxDataChannels + 1)
        throw std::invalid_argument("Expected a bounded sample with time.");
    DataSample sample;
    sample.Time = Number(row.at("time"));
    for (auto it = row.begin(); it != row.end(); ++it)
        if (it.key() != "time") sample.Values.emplace(it.key(), Number(it.value()));
    return sample;
}

DataRecording ReadJsonSamples(const Json& rows) {
    if (!rows.is_array() || rows.size() > MaxDataSamples)
        throw std::invalid_argument("Expected an array of samples.");
    DataRecording samples;
    std::size_t count = 0;
    for (const auto& row : rows) {
        auto& sample = samples.emplace_back(ReadSample(row));
        count += sample.Values.size();
        if (count > MaxDataValues) throw std::invalid_argument("Too many sample values.");
    }
    return samples;
}

std::vector<std::string_view> Split(std::string_view line, std::size_t lineNumber) {
    if (line.ends_with('\r')) line.remove_suffix(1);
    std::vector<std::string_view> fields;
    for (;;) {
        auto end = line.find(',');
        auto field = line.substr(0, end);
        if (fields.size() > MaxDataChannels || field.empty() || field.find_first_of("\"\r") != field.npos)
            throw std::invalid_argument("Invalid field or column count on CSV line " + std::to_string(lineNumber));
        fields.push_back(field);
        if (end == line.npos) return fields;
        line.remove_prefix(end + 1);
    }
}

DataRecording ReadCsv(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) throw std::runtime_error("Cannot open CSV.");
    const auto size = file.tellg();
    if (size <= 0 || size > static_cast<std::streamoff>(MaxDataFileBytes))
        throw std::invalid_argument("CSV empty or too large.");
    std::string bytes(static_cast<std::size_t>(size), '\0');
    file.seekg(0);
    if (!file.read(bytes.data(), size)) throw std::runtime_error("Incomplete CSV read.");
    std::istringstream input(std::move(bytes));
    std::string header, line;
    std::getline(input, header);
    std::string_view names(header);
    if (names.starts_with("\xef\xbb\xbf")) names.remove_prefix(3);
    const auto columns = Split(names, 1);
    if (columns.front() != "time" || columns.size() < 2)
        throw std::invalid_argument("CSV must start with time and include at least one channel.");
    DataRecording samples;
    while (std::getline(input, line)) {
        const auto lineNumber = samples.size() + 2;
        const auto fields = Split(line, lineNumber);
        if (fields.size() != columns.size() || samples.size() >= MaxDataSamples ||
            (samples.size() + 1) * (columns.size() - 1) > MaxDataValues)
            throw std::invalid_argument("Invalid row size or sample count on CSV line " + std::to_string(lineNumber));
        auto& sample = samples.emplace_back();
        for (std::size_t i = 0; i < fields.size(); ++i) {
            const auto value = detail::ParseDecimal(fields[i], std::chars_format::general);
            if (!value)
                throw std::invalid_argument("Invalid number on CSV line " + std::to_string(lineNumber));
            if (!i) sample.Time = *value;
            else if (!sample.Values.emplace(columns[i], *value).second)
                throw std::invalid_argument("Duplicate CSV channel.");
        }
    }
    return samples;
}

}

Result<std::vector<DataBinding>> LoadDataBindings(const std::filesystem::path& path) {
    return detail::document::File<std::vector<DataBinding>>(path, [&] {
        return Result<std::vector<DataBinding>>::Success(ReadBindings(detail::ReadJsonFile(path, MaxDataFileBytes)));
    });
}

Result<void> SaveDataBindings(const std::filesystem::path& path, std::span<const DataBinding> bindings) {
    return detail::document::File<void>(path, [&] {
        detail::ValidateBindings(bindings);
        auto entries = Json::array();
        for (const auto& b : bindings) {
            Json item = {{"channel", b.Channel}, {"object", b.Target.ObjectKey},
                         {"property", Names[static_cast<std::size_t>(b.Target.Property)]},
                         {"scale", b.Scale}, {"offset", b.Offset}};
            if (b.Target.Material) item["material"] = b.Target.Material;
            if (b.Threshold) item["threshold"] = *b.Threshold;
            entries.push_back(std::move(item));
        }
        detail::WriteJsonFile({{"format","MinvexDataBindings"},{"version",1},{"bindings",std::move(entries)}},
                              path, MaxDataFileBytes);
        return Result<void>::Success();
    });
}

Result<Plugin> ParseDataReplay(std::string id, std::string_view bindings, std::string_view recording) {
    return detail::document::File<Plugin>({}, [&] {
        if (bindings.size() > MaxDataFileBytes || recording.size() > MaxDataFileBytes)
            throw std::invalid_argument("Replay JSON exceeds its byte limit.");
        auto targets = ReadBindings(detail::ParseJson(bindings));
        return MakeDataReplay(std::move(id), std::move(targets), ReadJsonSamples(detail::ParseJson(recording)));
    });
}

Result<DataSample> ParseDataSample(std::string_view json) {
    return detail::document::File<DataSample>({}, [&] {
        if (json.empty() || json.size() > 16384 || json.find('\0') != json.npos)
            throw std::invalid_argument("Empty, oversized or invalid live sample.");
        auto sample = ReadSample(detail::ParseJson(json));
        detail::ValidateSample(sample);
        return Result<DataSample>::Success(std::move(sample));
    });
}

Result<DataRecording> LoadDataRecording(const std::filesystem::path& path) {
    return detail::document::File<DataRecording>(path, [&] {
        DataRecording samples;
        auto extension = path.extension().u8string();
        for (auto& c : extension) if (c >= u8'A' && c <= u8'Z') c += u8'a' - u8'A';
        if (extension == u8".csv") samples = ReadCsv(path);
        else if (extension == u8".json") samples = ReadJsonSamples(detail::ReadJsonFile(path, MaxDataFileBytes));
        else throw std::invalid_argument("Expected .csv or .json.");
        detail::ValidateRecording(samples);
        return Result<DataRecording>::Success(std::move(samples));
    });
}
} // namespace lv
