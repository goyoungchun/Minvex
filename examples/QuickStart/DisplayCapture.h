#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <stdexcept>
#include <vector>

namespace capture {

inline float LinearChannel(std::uint8_t srgb) {
    static const auto table=[] {
        std::array<float,256> values{};
        for (std::size_t i=0;i<values.size();++i) {
            const float v=static_cast<float>(i)/255.f;
            values[i]=v<=.04045f ? v/12.92f:std::pow((v+.055f)/1.055f,2.4f);
        }
        return values;
    }();
    return table[srgb];
}

inline std::uint8_t SrgbByte(std::uint8_t linear) {
    static const auto table = [] {
        std::array<std::uint8_t,256> values{};
        for (std::size_t i = 0; i < values.size(); ++i) {
            const float v = static_cast<float>(i) / 255.f;
            const float encoded = v <= .0031308f ? 12.92f*v : 1.055f*std::pow(v,1.f/2.4f)-.055f;
            values[i] = static_cast<std::uint8_t>(std::lround(255.f*encoded));
        }
        return values;
    }();
    return table[linear];
}

// NativeReadback returns linear RGBA8. Store RGB in display space for image viewers.
inline void SavePpm(const std::filesystem::path& path, int width, int height, std::span<const std::uint8_t> rgba) {
    if (width <= 0 || height <= 0 || rgba.size() != static_cast<std::size_t>(width)*height*4) {
        throw std::invalid_argument("Unexpected RGBA capture size.");
    }
    std::ofstream file(path, std::ios::binary);
    file << "P6\n" << width << ' ' << height << "\n255\n";
    std::vector<std::uint8_t> row(static_cast<std::size_t>(width)*3);
    for (int y = 0; y < height; ++y) {
        for (std::size_t i = 0; i < row.size(); i += 3) {
            row[i] = SrgbByte(rgba[0]);
            row[i+1] = SrgbByte(rgba[1]);
            row[i+2] = SrgbByte(rgba[2]);
            rgba = rgba.subspan(4);
        }
        file.write(reinterpret_cast<const char*>(row.data()), static_cast<std::streamsize>(row.size()));
    }
    file.close();
    if (!file) { throw std::runtime_error("Cannot write the capture image."); }
}
}
