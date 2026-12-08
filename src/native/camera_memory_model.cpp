#include "camera_memory_model.h"

#include <cmath>
#include <cstring>
#include <limits>

namespace poe2tpc
{
bool valid_float(float value) noexcept
{
    return std::isfinite(value);
}

bool CameraRawSnapshot::finite(const CameraLayout& layout) const noexcept
{
    (void)layout;
    for (const auto& raw : fields)
    {
        float value{};
        std::memcpy(&value, raw.data(), sizeof(value));
        if (!valid_float(value))
        {
            return false;
        }
    }
    return true;
}

bool capture_camera_raw(CameraMemoryAccess& access, const void* camera,
    const CameraLayout& layout, CameraRawSnapshot& snapshot) noexcept
{
    if (camera == nullptr || !layout.valid())
    {
        return false;
    }
    CameraRawSnapshot scratch{};
    for (std::size_t i = 0; i < camera_field_count; ++i)
    {
        if (!access.read(camera, layout.offsets[i], scratch.fields[i].data(), sizeof(float)))
        {
            return false;
        }
    }
    // v68: the engine parks NaN/inf in unused camera fields between transitions;
    // rejecting the whole session on them meant third person could never engage.
    // The snapshot is a byte-exact preimage — NaN restores fine.
    snapshot = scratch;
    return true;
}

CameraTransactionResult write_camera_fields(CameraMemoryAccess& access, void* camera,
    const CameraLayout& layout, const std::array<float, camera_field_count>& values,
    const std::array<bool, camera_field_count>& apply, CameraWriteJournal& journal,
    bool verify) noexcept
{
    if (camera == nullptr || !layout.valid())
    {
        return CameraTransactionResult::invalid_argument;
    }
    for (std::size_t i = 0; i < camera_field_count; ++i)
    {
        if (apply[i] && !valid_float(values[i]))
        {
            return CameraTransactionResult::invalid_argument;
        }
    }
    CameraRawSnapshot preimage{};
    if (!capture_camera_raw(access, camera, layout, preimage))
    {
        return CameraTransactionResult::capture_failed;
    }
    CameraWriteJournal txn{};
    for (std::size_t i = 0; i < camera_field_count; ++i)
    {
        if (!apply[i])
        {
            continue;
        }
        ++txn.attempted;
        if (!access.write(camera, layout.offsets[i], &values[i], sizeof(float)))
        {
            // The journal keeps the honest transaction counts (attempted so far);
            // rollback facts are reported separately via the restore_* counters.
            journal.attempted = txn.attempted;
            journal.written = txn.written;
            journal.verified = txn.verified;
            const CameraTransactionResult rollback = restore_camera_raw(access, camera, layout, preimage, journal);
            return rollback == CameraTransactionResult::success
                ? CameraTransactionResult::write_failed_rolled_back
                : CameraTransactionResult::restore_failed;
        }
        ++txn.written;
        // v45: verification is optional — the engine re-owns dist/pitch on its own
        // thread, so a readback here can fail on a value we already wrote correctly.
        if (verify)
        {
            float readback{};
            if (!access.read(camera, layout.offsets[i], &readback, sizeof(readback)) ||
                std::memcmp(&readback, &values[i], sizeof(float)) != 0)
            {
                journal.attempted = txn.attempted;
                journal.written = txn.written;
                journal.verified = txn.verified;
                const CameraTransactionResult rollback = restore_camera_raw(access, camera, layout, preimage, journal);
                return rollback == CameraTransactionResult::success
                    ? CameraTransactionResult::verification_failed_rolled_back
                    : CameraTransactionResult::restore_failed;
            }
            ++txn.verified;
        }
    }
    journal.attempted = txn.attempted;
    journal.written = txn.written;
    journal.verified = txn.verified;
    return CameraTransactionResult::success;
}

CameraTransactionResult restore_camera_raw(CameraMemoryAccess& access, void* camera,
    const CameraLayout& layout, const CameraRawSnapshot& snapshot, CameraWriteJournal& journal) noexcept
{
    if (camera == nullptr || !layout.valid())
    {
        return CameraTransactionResult::restore_failed;
    }
    CameraWriteJournal txn{};
    for (std::size_t i = 0; i < camera_field_count; ++i)
    {
        ++txn.restore_attempted;
        if (!access.write(camera, layout.offsets[i], snapshot.fields[i].data(), sizeof(float)))
        {
            continue;
        }
        ++txn.restored;
        float readback{};
        if (access.read(camera, layout.offsets[i], &readback, sizeof(readback)) &&
            std::memcmp(&readback, snapshot.fields[i].data(), sizeof(float)) == 0)
        {
            ++txn.restore_verified;
        }
    }
    journal.restore_attempted = txn.restore_attempted;
    journal.restored = txn.restored;
    journal.restore_verified = txn.restore_verified;
    return txn.restored == camera_field_count && txn.restore_verified == camera_field_count
        ? CameraTransactionResult::success
        : CameraTransactionResult::restore_failed;
}

bool write_owned_float(CameraMemoryAccess& access, void* camera, std::size_t offset,
    float last_written, float current_expectation, float value, bool& yielded) noexcept
{
    yielded = false;
    if (camera == nullptr || !valid_float(value) || offset == 0 || (offset & 0x3) != 0)
    {
        return false;
    }
    float resident{};
    if (!access.read(camera, offset, &resident, sizeof(resident)))
    {
        return false;
    }
    // Ownership: our last write (or the engine clamping it, which the caller encodes as
    // current_expectation) must still be resident. Anything else and the engine or the
    // player owns the field now; we yield instead of fighting them for it.
    const bool ours = resident == last_written || resident == current_expectation;
    if (!ours)
    {
        yielded = true;
        return true;
    }
    return access.write(camera, offset, &value, sizeof(value));
}
}
