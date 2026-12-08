#include "discovery_model.h"

#include <cmath>

namespace poe2tpc
{
bool DiscoveryModel::looks_like_camera(CameraMemoryAccess& access, const void* base,
    const CameraLayout& layout, const Window& window, float* distance) noexcept
{
    if (base == nullptr)
    {
        return false;
    }
    float values[camera_field_count]{};
    for (std::size_t i = 0; i < camera_field_count; ++i)
    {
        if (!access.read(base, layout.offsets[i], &values[i], sizeof(float)))
        {
            return false;
        }
        if (!valid_float(values[i]))
        {
            return false;
        }
    }
    if (values[field_distance] < window.distance_min || values[field_distance] > window.distance_max)
    {
        return false;
    }
    if (values[field_pitch] < window.pitch_min || values[field_pitch] > window.pitch_max)
    {
        return false;
    }
    if (distance != nullptr)
    {
        *distance = values[field_distance];
    }
    return true;
}

void DiscoveryModel::scan(const std::uintptr_t* bases, std::size_t count, CameraMemoryAccess& access,
    const CameraLayout& layout, const Window& window) noexcept
{
    if (camera_ != nullptr)
    {
        return; // validated; never re-scans
    }
    if (states_.size() < count)
    {
        states_.resize(count);
    }
    for (std::size_t i = 0; i < count && i < states_.size(); ++i)
    {
        if (states_[i].latched_off || bases[i] == 0)
        {
            continue;
        }
        float distance{};
        if (looks_like_camera(access, reinterpret_cast<const void*>(bases[i]), layout, window, &distance))
        {
            if (++states_[i].consecutive_valid >= 2)
            {
                camera_ = reinterpret_cast<void*>(bases[i]);
                accepted_offset_ = bases[i];
                return;
            }
        }
        else
        {
            ++fault_count_;
            if (states_[i].consecutive_valid == 0)
            {
                states_[i].latched_off = true; // fails the predicate on its first frame: not our camera
            }
        }
    }
}
}
