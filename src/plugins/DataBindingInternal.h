#pragma once

#include <minvex/DataBinding.h>

namespace lv::detail {
void ValidateBindings(std::span<const DataBinding> bindings);
void ValidateSample(const DataSample& sample);
void ValidateRecording(const DataRecording& recording);
} // namespace lv::detail
