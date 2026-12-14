#pragma once

#include "core/JsonFile.h"
#include "core/Utf8.h"
#include <minvex/Math.h>
#include <minvex/Result.h>
#include <algorithm>
#include <cmath>
#include <limits>

namespace lv::detail::document {
using Json = nlohmann::json;

inline void Check(bool ok, const std::string& message) {
    if (!ok) throw std::invalid_argument(message);
}

inline void Keys(const Json& value, std::initializer_list<std::string_view> names) {
    Check(value.is_object(), "Expected an object.");
    for (auto it = value.begin(); it != value.end(); ++it)
        Check(std::ranges::find(names, it.key()) != names.end(), "Unexpected field: " + it.key());
}

inline void Header(const Json& root, std::string_view format) {
    Check(root.at("format").get<std::string>() == format && root.at("version").is_number_unsigned() &&
          root.at("version") == 1, "Unsupported document format or version.");
}

inline bool ValidText(std::string_view s, std::size_t limit) {
    return s.size() <= limit && s.find('\0') == s.npos && ValidUtf8(s);
}

inline std::string Name(const Json& value) {
    auto s = value.get<std::string>();
    Check(!s.empty() && ValidText(s, 128), "Expected a name of 1 to 128 UTF-8 bytes.");
    return s;
}

inline double Number(const Json& value) {
    Check(value.is_number(), "Expected a number.");
    auto n = value.get<double>();
    Check(std::isfinite(n), "Expected a finite number.");
    return n;
}

inline Vec3 Point(const Json& value) {
    Check(value.is_array() && value.size() == 3, "Expected three coordinates.");
    const auto coordinate = [](const Json& v) {
        auto n = Number(v);
        Check(std::abs(n) <= std::numeric_limits<float>::max(), "Coordinate out of range.");
        return static_cast<float>(n);
    };
    return {coordinate(value[0]),coordinate(value[1]),coordinate(value[2])};
}

template<class T, class F>
Result<T> File(const std::filesystem::path& path, F operation) {
    try {
        return operation();
    } catch (const Json::exception& e) {
        return Result<T>::Failure({ErrorCode::InvalidData, e.what(), {}, path});
    } catch (const std::invalid_argument& e) {
        return Result<T>::Failure({ErrorCode::InvalidData, e.what(), {}, path});
    } catch (const std::runtime_error& e) {
        return Result<T>::Failure({ErrorCode::SceneIo, e.what(), {}, path});
    }
}
} // namespace lv::detail::document
