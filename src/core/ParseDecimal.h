#pragma once

#include <charconv>
#include <cmath>
#include <optional>
#include <string_view>
#if defined(__APPLE__)
#include <cerrno>
#include <stdexcept>
#include <string>
#include <xlocale.h>
#endif

namespace lv::detail {
// Parse the whole field using fixed (UI) or general (CSV) decimal syntax.
inline std::optional<double> ParseDecimal(std::string_view text, std::chars_format format) {
    if (text.empty()) return std::nullopt;
#if defined(__APPLE__)
    // Floating-point from_chars requires macOS 26. Keep the macOS 14 deployment target.
    // strtod_l also accepts whitespace, leading '+', hex and special values.
    const auto alphabet = format == std::chars_format::fixed ? "0123456789.-" : "0123456789.-+eE";
    if (text.front() == '+' || text.find_first_not_of(alphabet) != text.npos) return std::nullopt;
    struct NumericLocale {
        locale_t Handle = newlocale(LC_NUMERIC_MASK, "C", nullptr);
        ~NumericLocale() { if (Handle) freelocale(Handle); }
    };
    static const NumericLocale locale;
    if (!locale.Handle) throw std::runtime_error("Cannot initialize the C numeric locale.");
    const std::string field(text);
    char* end = nullptr;
    errno = 0;
    const double value = strtod_l(field.c_str(), &end, locale.Handle);
    // A representable subnormal can also set ERANGE.
    if (end != field.c_str() + field.size() || (errno == ERANGE && value == 0)) return std::nullopt;
#else
    double value = 0;
    const auto last = text.data() + text.size();
    const auto [end, error] = std::from_chars(text.data(), last, value, format);
    if (error != std::errc{} || end != last) return std::nullopt;
#endif
    if (!std::isfinite(value)) return std::nullopt;
    return value;
}
} // namespace lv::detail
