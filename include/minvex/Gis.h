#pragma once
#include <minvex/Scene.h>
#include <minvex/Result.h>
#include <vector>

namespace lv {
struct GeoPoint {
    double Longitude=0, Latitude=0, Altitude=0; // WGS84 degrees, metres.
    bool operator==(const GeoPoint&) const = default;
};
struct MercatorPoint { double East=0, North=0, Altitude=0; };
struct MapPosition { double X=0, Y=0, Z=0; };
MercatorPoint ProjectMercator(GeoPoint point);
GeoPoint UnprojectMercator(MercatorPoint point);

// Local east, up, south. Horizontal ground scale is fixed at the origin latitude.
class MapFrame {
public:
    explicit MapFrame(GeoPoint origin);
    MapPosition Local(GeoPoint point) const;
    GeoPoint Geographic(MapPosition point) const;
    MapPosition Rebase(MapPosition point, const MapFrame& next) const;
private:
    MercatorPoint origin_;
    double scale_;
};

enum class GeoShape { Point, LineString, Polygon };
struct GeoFeature {
    GeoShape Shape;
    std::string Name;
    std::vector<std::vector<GeoPoint>> Paths; // Polygon outer ring then holes, closing point retained.
};
Result<std::vector<GeoFeature>> LoadGeoJson(const std::filesystem::path& path);

struct TileId { unsigned X, Y, Zoom; };
struct TileBounds { GeoPoint NorthWest, SouthEast; };
TileId TileAt(GeoPoint point, unsigned zoom);
TileBounds GetTileBounds(TileId id);
struct MapTile {
    ModelHandle Model;
    std::string Attribution; // Display this with the tile.
};
// XYZ raster, top row north. Y is a local scene height, independent of the source altitude.
MapTile MakeMapTile(const MapFrame& frame, TileId id, ImageAsset image, std::string attribution, float y=0);
} // namespace lv
