#include "EnvironmentMap.h"

#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <numbers>

namespace lv {
namespace {
constexpr float Pi = std::numbers::pi_v<float>;

Vec3 operator+(Vec3 a, Vec3 b) { return {a.X+b.X,a.Y+b.Y,a.Z+b.Z}; }
Vec3 operator*(Vec3 a, float b) { return {a.X*b,a.Y*b,a.Z*b}; }
float Dot(Vec3 a, Vec3 b) { return a.X*b.X+a.Y*b.Y+a.Z*b.Z; }
Vec3 Cross(Vec3 a, Vec3 b) { return {a.Y*b.Z-a.Z*b.Y,a.Z*b.X-a.X*b.Z,a.X*b.Y-a.Y*b.X}; }
Vec3 Unit(Vec3 a) { return a*(1/std::sqrt(Dot(a,a))); }

bool ValidSize(int width, int height) {
    return width >= 2 && width <= 4096 && width % 2 == 0 && width/2 == height;
}

Vec3 Direction(int x, int y, int width, int height) {
    const float phi = (2*(x+.5f)/width-1)*Pi;
    const float theta = (y+.5f)*Pi/height;
    const float radius = std::sin(theta);
    return {radius*std::sin(phi),std::cos(theta),-radius*std::cos(phi)};
}

struct Panorama {
    int Width, Height;
    std::vector<Vec3> Pixels;

    Vec3 Sample(Vec3 direction) const {
        const float u = (.5f+std::atan2(direction.X,-direction.Z)/(2*Pi))*Width-.5f;
        const float v = std::acos(std::clamp(direction.Y,-1.f,1.f))/Pi*Height-.5f;
        const int x = static_cast<int>(std::floor(u)), y = static_cast<int>(std::floor(v));
        const auto pixel = [&](int column, int row) {
            return Pixels[std::clamp(row,0,Height-1)*Width+(column+Width)%Width];
        };
        const float fx = u-x, fy = v-y;
        return (pixel(x,y)*(1-fx)+pixel(x+1,y)*fx)*(1-fy)
             + (pixel(x,y+1)*(1-fx)+pixel(x+1,y+1)*fx)*fy;
    }
};

std::array<Vec3,9> DiffuseCoefficients(const Panorama& source) {
    std::array<Vec3,9> coefficients{};
    constexpr int width = 128, height = width/2;
    constexpr float area = 2*Pi*Pi/(width*height);
    for (int y = 0; y < height; ++y) {
        const float weight = area*std::sin((y+.5f)*Pi/height);
        for (int x = 0; x < width; ++x) {
            const auto n = Direction(x,y,width,height);
            const auto color = source.Sample(n)*weight;
            // Real SH basis, with the cosine convolution divided by pi.
            const float basis[] = {.282095f, .488603f*n.X*(2.f/3), .488603f*n.Y*(2.f/3),
                .488603f*n.Z*(2.f/3), 1.092548f*n.X*n.Y*.25f, 1.092548f*n.Y*n.Z*.25f,
                .315392f*(3*n.Y*n.Y-1)*.25f, 1.092548f*n.X*n.Z*.25f,
                .546274f*(n.X*n.X-n.Z*n.Z)*.25f};
            for (std::size_t i = 0; i < coefficients.size(); ++i) {
                coefficients[i] = coefficients[i]+color*basis[i];
            }
        }
    }
    return coefficients;
}

// Importance sample GGX once on the CPU, with V=N for the split-sum prefilter.
std::array<Vec3,64> GgxSamples(float roughness) {
    std::array<Vec3,64> samples{};
    float radicalInverse = 0;
    const float alphaSquared = std::pow(roughness,4.f);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const float phi = 2*Pi*(i+.5f)/samples.size();
        const float z = std::sqrt((1-radicalInverse)/(1+(alphaSquared-1)*radicalInverse));
        const float radius = std::sqrt(std::max(0.f,1-z*z));
        samples[i] = {radius*std::cos(phi),radius*std::sin(phi),z};
        float bit = .5f;
        while (radicalInverse >= bit) {
            radicalInverse -= bit;
            bit *= .5f;
        }
        radicalInverse += bit;
    }
    return samples;
}

Vec3 Prefilter(const Panorama& source, Vec3 normal, std::span<const Vec3> samples) {
    const auto tangent = Unit(Cross(std::abs(normal.Y)<.99f ? Vec3{0,1,0}:Vec3{1,0,0},normal));
    const auto bitangent = Cross(normal,tangent);
    Vec3 sum{};
    float total = 0;
    for (const auto half : samples) {
        const float weight = 2*half.Z*half.Z-1;
        if (weight <= 0) { continue; }
        const auto direction = (tangent*half.X+bitangent*half.Y)*(2*half.Z)+normal*weight;
        sum = sum+source.Sample(direction)*weight;
        total += weight;
    }
    return sum*(1/total);
}

EnvironmentMapHandle Bake(Panorama source) {
    auto map = std::make_shared<EnvironmentMap>();
    map->Specular.reserve(EnvironmentMap::Texels+EnvironmentMap::DetailedBaseTexels);
    map->Diffuse = DiffuseCoefficients(source);
    for (int y = 0; y < EnvironmentMap::DetailedHeight; ++y) {
        for (int x = 0; x < EnvironmentMap::DetailedWidth; ++x) {
            map->Specular.push_back(source.Sample(Direction(x,y,EnvironmentMap::DetailedWidth,EnvironmentMap::DetailedHeight)));
        }
    }
    for (int level = 0; level < EnvironmentMap::Levels-1; ++level) {
        const int width = EnvironmentMap::Width >> level;
        const int height = std::max(1,EnvironmentMap::Height >> level);
        const auto samples = GgxSamples(float(level)/(EnvironmentMap::Levels-1));
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const auto direction = Direction(x,y,width,height);
                map->Specular.push_back(level ? Prefilter(source,direction,samples):source.Sample(direction));
            }
        }
    }
    map->Specular.push_back(map->Diffuse[0]*.282095f);
    return map;
}

template<class Pixel>
EnvironmentMapHandle PreparePanorama(int width, int height, Pixel pixel) {
    // Accumulate large panoramas before convolution so small bright features survive downsampling.
    Panorama source{std::min(width,256),std::min(height,128),{}};
    source.Pixels.resize(source.Width*source.Height);
    std::vector<unsigned> counts(source.Pixels.size());
    const auto valid = [](float value) { return std::isfinite(value) && value >= 0 && value <= 65504; };
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto p = pixel(y*width+x);
            if (!valid(p.X) || !valid(p.Y) || !valid(p.Z)) {
                throw std::invalid_argument("Environment radiance must be finite and in [0,65504].");
            }
            const auto index = (y*source.Height/height)*source.Width+x*source.Width/width;
            source.Pixels[index] = source.Pixels[index]+p;
            ++counts[index];
        }
    }
    for (std::size_t i = 0; i < counts.size(); ++i) { source.Pixels[i] = source.Pixels[i]*(1.f/counts[i]); }
    return Bake(std::move(source));
}

} // namespace

EnvironmentMapHandle MakeEnvironmentMap(int width, int height, std::span<const Vec3> radiance) {
    if (!ValidSize(width,height) || radiance.size() != std::size_t(width)*height) {
        throw std::invalid_argument("Expected a 2:1 linear RGB panorama, 2..4096 pixels wide.");
    }
    return PreparePanorama(width,height,[radiance](std::size_t index) { return radiance[index]; });
}

Result<EnvironmentMapHandle> LoadEnvironmentMap(const std::filesystem::path& path) {
    const auto fail = [&](ErrorCode code, const char* message) {
        return Result<EnvironmentMapHandle>::Failure({code,message,"Use a 2:1 Radiance HDR panorama up to 4096 pixels wide.",path});
    };
    try {
        std::ifstream stream(path,std::ios::binary | std::ios::ate);
        if (!stream) { return fail(ErrorCode::AssetLoad,"Cannot open HDR environment."); }
        const auto size = stream.tellg();
        if (size <= 0) { return fail(ErrorCode::InvalidData,"HDR environment is empty."); }
        if (size > 64*1024*1024) { return fail(ErrorCode::InsufficientResource,"HDR environment exceeds 64 MiB."); }
        std::vector<unsigned char> bytes(static_cast<std::size_t>(size));
        stream.seekg(0);
        if (!stream.read(reinterpret_cast<char*>(bytes.data()),size)) { return fail(ErrorCode::AssetLoad,"Cannot read HDR environment."); }
        int width = 0, height = 0, components = 0;
        const int length = static_cast<int>(bytes.size());
        if (!stbi_is_hdr_from_memory(bytes.data(),length) ||
            !stbi_info_from_memory(bytes.data(),length,&width,&height,&components) || !ValidSize(width,height)) {
            return fail(ErrorCode::InvalidData,"Invalid Radiance HDR environment or unsupported dimensions.");
        }
        const std::unique_ptr<float,decltype(&stbi_image_free)> image(
            stbi_loadf_from_memory(bytes.data(),length,&width,&height,&components,3),stbi_image_free);
        if (!image) { return fail(ErrorCode::InvalidData,"Cannot decode Radiance HDR environment."); }
        return Result<EnvironmentMapHandle>::Success(PreparePanorama(width,height,[&](std::size_t index) {
            const auto* rgb = image.get()+3*index;
            return Vec3{rgb[0],rgb[1],rgb[2]};
        }));
    } catch (const std::invalid_argument&) {
        return fail(ErrorCode::InvalidData,"HDR environment contains radiance outside [0,65504].");
    } catch (const std::bad_alloc&) {
        return fail(ErrorCode::InsufficientResource,"Insufficient memory to prepare the HDR environment.");
    }
}

const EnvironmentMapHandle& detail::StudioEnvironmentMap() {
    static const auto studio = [] {
        Panorama source{128,64,{}};
        source.Pixels.reserve(source.Width*source.Height);
        const auto key = Unit({-.48f,.78f,-.52f});
        const auto fill = Unit({.78f,.31f,-.55f});
        const auto rim = Unit({.18f,.72f,.67f});
        for (int y = 0; y < source.Height; ++y) {
            for (int x = 0; x < source.Width; ++x) {
                const auto direction = Direction(x,y,source.Width,source.Height);
                const auto softbox = [&](Vec3 axis, float power) {
                    return std::pow(std::max(0.f,Dot(direction,axis)),power);
                };
                const float background = .12f+.16f*std::max(0.f,direction.Y);
                source.Pixels.push_back(Vec3{background,background,background}
                    + Vec3{3.7f,3.65f,3.55f}*softbox(key,12)
                    + Vec3{1.45f,1.55f,1.7f}*softbox(fill,6)
                    + Vec3{2.5f,2.5f,2.5f}*softbox(rim,20));
            }
        }
        return Bake(std::move(source));
    }();
    return studio;
}

} // namespace lv
