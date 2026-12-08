#pragma once
#include <algorithm>
#include <cmath>

namespace poe2tpc
{
inline int reticle_pixel(float fraction, int extent) noexcept
{
    if (extent <= 1) return 0;
    return std::clamp(static_cast<int>(std::lround(fraction * extent)), 0, extent - 1);
}
}
