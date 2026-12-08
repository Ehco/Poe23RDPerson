#pragma once

#include "camera_memory_model.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace poe2tpc
{
// PoE 2 derives terrain/prop culling from the native camera plane. In third person the view
// is pulled back and geometry ahead of the player is culled, cutting off the forward view.
// While third person is active the culling field (float at culling_offset on the camera
// object) is raised to max(native, third_person_cull_distance); on exit the captured preimage
// bytes are restored exactly, once per session. Everything else follows camera_memory_model:
// validated offsets, no unowned writes, memory access only through CameraMemoryAccess, and
// every failure reported, never hidden.
enum class CullingResult : std::uint32_t
{
    success,       // engaged, nothing to raise (native value already covers cull_distance)
    applied,       // field raised to cull_distance
    restored,      // preimage bytes written back and verified
    invalid,       // argument or offset validation failed (no preimage was needed)
    preimage_lost  // memory access failed or the value on the field cannot be trusted;
                   // the session must not proceed as if the fix were owned
};

// Culling values above this are treated as garbage: no plausible PoE 2 cull distance reaches
// it, and a field holding one is not a field we may restore.
constexpr float culling_candidate_max = 4096.0F;

class CullingModel final
{
public:
    CullingModel() = default;

    // Captures the preimage once per session on the first call, then keeps the field at
    // max(native, cull_distance): a lower request may also undo our previous increase down to
    // the native baseline. Repeat calls are idempotent (no re-capture, no redundant write).
    // Returns applied when this call raised the field, success when the native value already
    // covered cull_distance, invalid on argument/offset validation failure, preimage_lost
    // when the field cannot be read or holds a value we cannot vouch to restore.
    [[nodiscard]] CullingResult apply(CameraMemoryAccess& access, void* camera,
        const CameraLayout& layout, std::size_t culling_offset, float cull_distance) noexcept;

    // Writes the captured preimage back exactly once per session and verifies the readback.
    // Without a captured preimage this is a no-op and reports invalid — it never claims to
    // have restored anything.
    [[nodiscard]] CullingResult restore(CameraMemoryAccess& access, void* camera,
        const CameraLayout& layout, std::size_t culling_offset) noexcept;

    // Live-probe check for the culling field: false when the field cannot be read or holds
    // a non-finite, non-positive, or oversized value.
    [[nodiscard]] bool validate_candidate(CameraMemoryAccess& access, const void* camera,
        const CameraLayout& layout, std::size_t culling_offset) noexcept;

    // True while the fix is engaged (preimage held). Cleared by a successful restore or reset.
    [[nodiscard]] bool active() const noexcept { return active_; }

    // Drops session state (new session / build swap). Nothing is written to memory.
    void reset() noexcept;

private:
    [[nodiscard]] static bool offset_usable(const CameraLayout& layout, std::size_t offset) noexcept;

    std::array<std::byte, sizeof(float)> preimage_{};
    bool preimage_valid_{false};
    bool active_{false};
    const void* owner_{};
    std::size_t owner_offset_{};
    float last_write_{};
    bool wrote_{};
};
}
