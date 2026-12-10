#pragma once

#include <minvex/Asset.h>

namespace lv {

class HumanAnimationPack;
using HumanAnimationPackHandle = std::shared_ptr<const HumanAnimationPack>;

// Reads Mixamo motion FBX files from one directory, ordered by filename.
// The returned data is immutable and does not need the source files after loading.
HumanAnimationPackHandle LoadHumanAnimationPack(const std::filesystem::path& directory);

// Returns the original model if it already has clips or is not a compatible humanoid.
// Otherwise returns an immutable copy with retargeted clips. Playback is opt-in.
ModelHandle WithHumanAnimations(const ModelHandle& model, const HumanAnimationPackHandle& pack);

} // namespace lv
