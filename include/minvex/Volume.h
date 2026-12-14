#pragma once
#include <minvex/Visualization.h>

namespace lv {
inline constexpr std::size_t MaxVolumeSamples=4*1024*1024;
enum class VolumeAxis { X, Y, Z };
struct VolumeImage {
    ImageAsset Image; // Straight RGBA8
    Vec3 TopLeft, Right, Down; // Pixel center and step vectors in grid coordinates
};
// X fastest. Origin is the center of voxel (0,0,0). A valid grid is finite.
void ValidateVolume(const ScalarGrid& grid);
VolumeImage SliceVolume(const ScalarGrid& grid,VolumeAxis axis,unsigned index,const ColorScale& scale={});
// Orthographic front-to-back integration from the minimum axis coordinate.
VolumeImage RenderVolume(const ScalarGrid& grid,VolumeAxis axis,double extinction,const ColorScale& scale={});
// Exposed faces of cells at or above the threshold.
std::optional<MeshData> MakeVoxelSurface(const ScalarGrid& grid,float threshold);
} // namespace lv
