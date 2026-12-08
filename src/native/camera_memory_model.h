#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace poe2tpc
{
// The runtime's view of the fields it may touch on the game's camera object.
// PoE 2's client is updated by GGG on its own schedule; the offsets are NOT compiled in.
// They arrive from configuration (config/runtime.ini), every value is validated below, and
// the runtime refuses to write anything the config did not name. This is the fail-closed
// counterpart of GrimAction's compiled-in offset table: same rule (no unowned writes),
// different mechanism (strict validated config instead of supported-builds constants),
// because PoE 2's executable layout changes without a mod-compatible pin.
enum CameraFieldIndex : std::size_t
{
    field_distance = 0, // camera-to-target distance
    field_yaw = 1,      // horizontal rotation in radians
    field_pitch = 2,    // downward tilt in radians
    field_target_x = 3, // look-at point, world space
    field_target_y = 4,
    field_target_z = 5,
    field_count
};

constexpr std::size_t camera_field_count = field_count;

// A layout is valid when every offset is present, 4-byte aligned (fields are floats),
// within the guard window, and no two fields alias. Guard window: the runtime only ever
// dereferences camera+off with SEH, but the window rejects obviously wrong small offsets
// (header pointers) and absurd ones (far outside any plausible object) before a write.
struct CameraLayout
{
    std::array<std::uintptr_t, camera_field_count> offsets{};
    std::uintptr_t object_guard_max{0x4000};

    [[nodiscard]] bool valid() const noexcept
    {
        for (std::size_t i = 0; i < camera_field_count; ++i)
        {
            const std::uintptr_t off = offsets[i];
            if (off == 0 || (off & 0x3) != 0 || off >= object_guard_max)
            {
                return false;
            }
            for (std::size_t j = 0; j < i; ++j)
            {
                if (offsets[j] == off)
                {
                    return false; // aliasing field
                }
            }
        }
        return true;
    }
};

[[nodiscard]] bool valid_float(float value) noexcept;

// Access surface so the pure models never dereference game memory directly; tests use a
// fake with the same interface. `camera` is the resolved camera object pointer.
class CameraMemoryAccess
{
public:
    virtual ~CameraMemoryAccess() = default;
    [[nodiscard]] virtual bool read(const void* camera, std::size_t offset, void* destination, std::size_t size) noexcept = 0;
    [[nodiscard]] virtual bool write(void* camera, std::size_t offset, const void* source, std::size_t size) noexcept = 0;
};

// Transactional multi-field write with journal and rollback. All-or-nothing per transaction.
enum class CameraTransactionResult : std::uint32_t
{
    success,
    invalid_argument,
    capture_failed,
    preflight_failed,
    write_failed_rolled_back,
    verification_failed_rolled_back,
    restore_failed
};

struct CameraRawSnapshot
{
    std::array<std::array<std::byte, sizeof(float)>, camera_field_count> fields{};

    [[nodiscard]] bool finite(const CameraLayout& layout) const noexcept;
};

struct CameraWriteJournal
{
    std::uint16_t attempted{};
    std::uint16_t written{};
    std::uint16_t verified{};
    std::uint16_t restore_attempted{};
    std::uint16_t restored{};
    std::uint16_t restore_verified{};
};

[[nodiscard]] bool capture_camera_raw(CameraMemoryAccess& access, const void* camera,
    const CameraLayout& layout, CameraRawSnapshot& snapshot) noexcept;

[[nodiscard]] CameraTransactionResult write_camera_fields(CameraMemoryAccess& access, void* camera,
    const CameraLayout& layout, const std::array<float, camera_field_count>& values,
    const std::array<bool, camera_field_count>& apply, CameraWriteJournal& journal,
    bool verify = true) noexcept;

// Restores exactly the captured bytes. Verification failure is reported, never hidden.
[[nodiscard]] CameraTransactionResult restore_camera_raw(CameraMemoryAccess& access, void* camera,
    const CameraLayout& layout, const CameraRawSnapshot& snapshot, CameraWriteJournal& journal) noexcept;

// Ownership overlay (GrimAction rule 3): write a single field only if it still holds the value
// we last wrote (or the engine's clamp of it). Returns true when the field was written.
[[nodiscard]] bool write_owned_float(CameraMemoryAccess& access, void* camera, std::size_t offset,
    float last_written, float current_expectation, float value, bool& yielded) noexcept;
}
