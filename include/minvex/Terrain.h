#pragma once

#include <minvex/Asset.h>

namespace lv {

inline constexpr std::size_t MaxTerrainSamples = 262144;
struct SurveyPoint { double Easting = 0, Northing = 0, Elevation = 0; };
struct TerrainLayout {
    std::size_t Columns = 2, Rows = 2;
    double SpacingX = 1, SpacingZ = 1; // Metres between samples.
    SurveyPoint Origin{};
};
struct MountainPreset { double MaximumHeight = 20, Ruggedness = 0.65; std::uint32_t Seed = 1; };
enum class TerrainBrushMode { Raise, Lower, Smooth };
struct TerrainBrush {
    TerrainBrushMode Mode = TerrainBrushMode::Raise;
    double X = 0, Z = 0, Radius = 2, Strength = 1; // Strength in metres; [0,1] for Smooth.
};
struct TerrainContour { Vec3 Start, End; };

inline constexpr std::size_t TerrainLayerCount = 4;
inline constexpr int MaxTerrainPaintDimension = 256;
inline constexpr int MaxTerrainTileDimension = 512;
using TerrainSplatTexel = std::array<std::uint8_t,TerrainLayerCount>;
enum class TerrainTile { Grass, Soil, Gravel, Rock, Sand, Snow };
enum class TerrainSurfacePreset { Woodland, Desert, Alpine };
struct TerrainLayer {
    TerrainTile Pattern = TerrainTile::Grass;
    std::array<float,3> Tint{1,1,1}; // RGB multipliers.
    float TileMeters = 2;
    float Roughness = .8f;
    // Optional immutable sRGB RGBA tile; RGB is used, independent of its alpha.
    std::shared_ptr<const ImageAsset> Image;
    // Optional immutable linear tangent-space RGB normal tile (+Y follows increasing V).
    std::shared_ptr<const ImageAsset> NormalImage;
    float NormalStrength = 0; // [0,2]; uses the pattern's generated normal if no tile is supplied.
    float Variation = 0; // [0,1]; reduces repetition using seeded offsets and rotations.
};
struct TerrainSplatMap {
    int Width = 128, Height = 128; // Independent of the height grid; first row maps to Z=0.
    std::vector<TerrainSplatTexel> Weights; // Row-major RGBA; normalized to 255 when assigned to a grid.
};
struct TerrainSurface {
    std::array<TerrainLayer,TerrainLayerCount> Layers;
    TerrainSplatMap Splat;
};
struct TerrainSplatRules {
    double RockSlopeDegrees = 32; // Layer B reaches full coverage at this slope.
    double HighElevation = .76; // Layer A starts here as a fraction of the local height range.
    double PatchMeters = 6;
    double Noise = .26; // Maximum mixture of layer G on low, flat ground.
    std::uint32_t Seed = 1;
};
struct TerrainPaintBrush {
    std::size_t Layer = 0;
    double X = 0, Z = 0, Radius = 2, Opacity = .55; // Opacity in [0,1].
};

struct SurveyDistance { double Horizontal = 0, ElevationChange = 0, Straight = 0; };
SurveyDistance MeasureSurvey(SurveyPoint from, SurveyPoint to);

// Owned, single-caller heightfield. Local X/Z map to easting/northing and
// local Y to elevation above Origin. Samples are local heights, row-major.
class TerrainGrid {
public:
    explicit TerrainGrid(TerrainLayout layout = {}, std::span<const double> heights = {});
    const TerrainLayout& Layout() const noexcept { return layout_; }
    std::span<const double> Heights() const noexcept { return heights_; }
    double Width() const noexcept { return (layout_.Columns-1)*layout_.SpacingX; }
    double Depth() const noexcept { return (layout_.Rows-1)*layout_.SpacingZ; }
    void SetHeight(std::size_t column, std::size_t row, double height);
    void GenerateMountain(const MountainPreset& preset); // Requires at least 3 x 3 samples.
    bool ApplyBrush(const TerrainBrush& brush);
    const std::optional<TerrainSurface>& Surface() const noexcept { return surface_; }
    void SetSurface(TerrainSurface surface); // Validates layers and normalizes RGBA weights.
    void ClearSurface() noexcept { surface_.reset(); }
    void SetSurfaceLayer(std::size_t index, TerrainLayer layer);
    void SetSplatMap(TerrainSplatMap map);
    void GenerateSplatMap(const TerrainSplatRules& rules);
    bool ApplyPaint(const TerrainPaintBrush& brush);
    std::optional<SurveyPoint> Sample(double x, double z) const;
    SurveyPoint SampleTriangle(std::size_t triangle, const std::array<double,3>& barycentric) const;
    MeshData MakeMesh() const;
    std::vector<TerrainContour> Contours(double interval, std::size_t maxSegments = 65536) const;

private:
    std::array<std::size_t,3> Triangle(std::size_t triangle) const noexcept;
    SurveyPoint Survey(std::size_t triangle, const std::array<double,3>& barycentric) const;
    TerrainLayout layout_;
    std::vector<double> heights_;
    std::optional<TerrainSurface> surface_;
};

TerrainSurface MakeTerrainSurface(TerrainSurfacePreset preset, int width = 128, int height = 128);
// Makes a textured relief draft with the preset's landform and default surface rules.
TerrainGrid MakeTerrainDraft(TerrainLayout layout, TerrainSurfacePreset preset, const MountainPreset& relief = {});
TerrainSplatMap LoadTerrainSplatMap(const std::filesystem::path& png);
std::shared_ptr<const ImageAsset> LoadTerrainTile(const std::filesystem::path& png);

// CSV columns: easting,northing,elevation. Complete, regular grid; row order is free.
TerrainGrid LoadTerrainCsv(const std::filesystem::path& path);
// Grayscale PNG heightmap (8 or 16 bits). First image row maps to local Z=0.
TerrainGrid LoadTerrainHeightmap(const std::filesystem::path& path, double spacingX, double spacingZ,
                                 double heightRange, SurveyPoint origin = {});
// Deep-copy an immutable mesh/heightfield snapshot suitable for Scene::AddModel/SetModel.
ModelHandle MakeTerrainModel(const TerrainGrid& grid);

} // namespace lv
