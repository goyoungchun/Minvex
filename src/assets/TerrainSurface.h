#pragma once

#include <minvex/Terrain.h>

namespace lv::detail {

// Texture slots in a model created by MakeTerrainModel with a surface.
inline constexpr std::size_t TerrainSplatTexture = 0;
inline constexpr std::size_t FirstTerrainTileTexture = 1;
inline constexpr int TerrainPatternDimension = 128;
const ImageAsset& TerrainLayerNormal(const TerrainLayer& layer);
// Zero dimensions if all four normal strengths are zero.
std::array<int,2> TerrainNormalExtent(const TerrainSurface& surface, int limit);
void AddTerrainSurfaceTextures(ModelAsset& model, const TerrainSurface& surface);

} // namespace lv::detail
