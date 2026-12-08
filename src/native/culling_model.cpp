#include "culling_model.h"

#include <cmath>
#include <cstring>

namespace poe2tpc
{
bool CullingModel::offset_usable(const CameraLayout& layout, std::size_t offset) noexcept
{
    // The culling field must itself be sane: nonzero, 4-byte aligned (float), inside the
    // guard window, and it must not alias any of the six layout-owned fields — we never
    // write where another owner of the transaction model already does.
    if (offset == 0 || (offset & 0x3) != 0 || offset >= layout.object_guard_max)
    {
        return false;
    }
    for (std::size_t i = 0; i < camera_field_count; ++i)
    {
        if (layout.offsets[i] == offset)
        {
            return false;
        }
    }
    return true;
}

CullingResult CullingModel::apply(CameraMemoryAccess& access, void* camera,
    const CameraLayout& layout, std::size_t culling_offset, float cull_distance) noexcept
{
    if (camera == nullptr || !layout.valid() || !offset_usable(layout, culling_offset))
    {
        return CullingResult::invalid;
    }
    if (!valid_float(cull_distance) || cull_distance <= 0.0F || cull_distance > culling_candidate_max)
    {
        return CullingResult::invalid;
    }

    float current{};
    if (!access.read(camera, culling_offset, &current, sizeof(current)))
    {
        return CullingResult::preimage_lost;
    }

    if (active_ && (camera != owner_ || culling_offset != owner_offset_)) { reset(); }
    if (!active_)
    {
        // Capture once per session. A field holding garbage is one we could never vouch to
        // restore, so we refuse the session instead of applying — fail closed.
        if (!valid_float(current) || current <= 0.0F || current > culling_candidate_max)
        {
            return CullingResult::preimage_lost;
        }
        std::memcpy(preimage_.data(), &current, sizeof(current));
        preimage_valid_ = true;
        active_ = true;
        owner_ = camera;
        owner_offset_ = culling_offset;
    }

    float native{};
    std::memcpy(&native, preimage_.data(), sizeof(native));
    const float requested = std::fmax(native, cull_distance);
    if (current < requested || (wrote_ && current == last_write_ && current > requested))
    {
        if (!access.write(camera, culling_offset, &requested, sizeof(requested)))
        {
            return CullingResult::preimage_lost;
        }
        last_write_ = requested;
        wrote_ = true;
        return CullingResult::applied;
    }
    return CullingResult::success;
}

CullingResult CullingModel::restore(CameraMemoryAccess& access, void* camera,
    const CameraLayout& layout, std::size_t culling_offset) noexcept
{
    if (camera == nullptr || !layout.valid() || !offset_usable(layout, culling_offset))
    {
        return CullingResult::invalid;
    }
    // Nothing applied this session: honest no-op, the field was never ours.
    if (!active_ || !preimage_valid_ || camera != owner_ || culling_offset != owner_offset_)
    {
        return CullingResult::invalid;
    }

    float owned{};
    if (!wrote_)
    {
        reset();
        return CullingResult::restored;
    }
    if (!access.read(camera, culling_offset, &owned, sizeof(owned)))
    {
        return CullingResult::preimage_lost;
    }
    if (owned != last_write_)
    {
        reset(); // the scene has taken ownership since our most recent edit
        return CullingResult::success;
    }
    if (!access.write(camera, culling_offset, preimage_.data(), sizeof(float)))
    {
        // Preimage still held; caller may retry. We report rather than hide the failure.
        return CullingResult::preimage_lost;
    }
    float readback{};
    if (!access.read(camera, culling_offset, &readback, sizeof(readback)))
    {
        return CullingResult::preimage_lost;
    }
    if (std::memcmp(&readback, preimage_.data(), sizeof(readback)) != 0)
    {
        return CullingResult::preimage_lost;
    }
    reset();
    return CullingResult::restored;
}

bool CullingModel::validate_candidate(CameraMemoryAccess& access, const void* camera,
    const CameraLayout& layout, std::size_t culling_offset) noexcept
{
    if (camera == nullptr || !layout.valid() || !offset_usable(layout, culling_offset))
    {
        return false;
    }
    float current{};
    if (!access.read(camera, culling_offset, &current, sizeof(current)))
    {
        return false;
    }
    return valid_float(current) && current > 0.0F && current <= culling_candidate_max;
}

void CullingModel::reset() noexcept
{
    preimage_.fill(std::byte{0});
    preimage_valid_ = false;
    active_ = false;
    owner_ = nullptr;
    owner_offset_ = 0;
    wrote_ = false;
}
}
