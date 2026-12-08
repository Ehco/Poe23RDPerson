#pragma once

#include "camera_memory_model.h"

#include <cstdint>

namespace poe2tpc
{
enum class ProfileMode : std::uint32_t { native, third_person };
enum class ProfileRestoreState : std::uint32_t { clean, pending, verified, impossible, abandoned };
enum class ProfileTransition : std::uint32_t { none, entered_third_person, returned_native, rejected_fault };

// Identity of the camera/game session. The runtime re-resolves the camera each frame; when
// the identity changes (world load, character switch) the previous excursion's bytes are
// gone with the old object and the profile is abandoned, not restored.
struct CameraSessionIdentity
{
    std::uintptr_t camera{};
    std::uint64_t generation{};

    [[nodiscard]] bool valid() const noexcept { return camera != 0 && generation != 0; }
    friend bool operator==(const CameraSessionIdentity&, const CameraSessionIdentity&) = default;
};

// Third-person camera target values, all plain floats in the engine's own units.
struct ThirdPersonProfile
{
    float distance{18.0F};
    float pitch{0.35F};   // radians, downward from horizontal
    float target_x{};
    float target_y{};
    float target_z{};
    // v45: the engine re-owns dist/pitch on its thread; readback verification can
    // fail on a write that landed. Optional, off for the ship path.
    bool verify_writes{true};
    // v74: rig knobs are in character heights; this converts them to world units.
    float character_height{120.0F};
    // v77: when the rig orbit channel owns the camera offset, the legacy field
    // writes (+0x38/+0x3C/+0x40/+0x44) are skipped and this model only owns the
    // native F8 toggle/state. Config [third_person] write_fields=0 selects it.
    bool write_fields{true};

    [[nodiscard]] bool valid() const noexcept
    {
        return valid_float(distance) && distance > 0.0F &&
               valid_float(pitch);
    }
};

struct ProfileFrame
{
    CameraSessionIdentity session{};
    void* camera{};
    bool foreground{};
    bool toggle_down{};
    bool auto_enter{};
    bool hold_unfocused{}; // v88.3: keep third person across focus loss // rig auto-enter edge (separate from the F8 armed latch)
    bool stop_requested{};
    bool verify_writes{true};
};

struct ProfileStepResult
{
    ProfileMode mode{};
    ProfileRestoreState restore_state{};
    ProfileTransition transition{};
    CameraTransactionResult transaction{};
    bool control_enabled{};
    bool dirty{};
    std::uint64_t control_write_count{};
    std::uint64_t restore_write_count{};
    std::uint64_t abandoned_excursion_count{};
};

// F8: capture the native camera state on entry, restore it exactly on exit.
// A world load mid-excursion abandons the excursion (the game restored its own bytes with
// the camera object); intent persists so the next valid generation re-enters third person.
class ProfileSwitchModel final
{
public:
    explicit ProfileSwitchModel(ThirdPersonProfile third_person) noexcept;

    [[nodiscard]] ProfileStepResult step(CameraMemoryAccess& access, const CameraLayout& layout,
        const ProfileFrame& frame) noexcept;

    [[nodiscard]] ProfileMode mode() const noexcept { return mode_; }
    [[nodiscard]] ProfileRestoreState restore_state() const noexcept { return restore_state_; }
    [[nodiscard]] bool dirty() const noexcept { return dirty_; }
    [[nodiscard]] std::uint64_t control_write_count() const noexcept { return control_write_count_; }
    [[nodiscard]] std::uint64_t restore_write_count() const noexcept { return restore_write_count_; }
    [[nodiscard]] std::uint64_t abandoned_excursion_count() const noexcept { return abandoned_excursion_count_; }

    unsigned long long dbg_steps{};
    unsigned long long dbg_applied{};
    unsigned long long dbg_restored{};
    unsigned long long dbg_abandoned{};
    unsigned long long dbg_rejected{};

private:
    [[nodiscard]] ProfileStepResult result(ProfileTransition transition, CameraTransactionResult transaction) const noexcept;
    [[nodiscard]] ProfileStepResult apply_third_person(CameraMemoryAccess& access, const CameraLayout& layout,
        const ProfileFrame& frame) noexcept;
    [[nodiscard]] ProfileStepResult restore_native(CameraMemoryAccess& access, const CameraLayout& layout,
        const ProfileFrame& frame) noexcept;
    void clear_session_memories() noexcept;

    ThirdPersonProfile third_person_{};
    CameraSessionIdentity session_{};
    CameraRawSnapshot native_snapshot_{};
    bool has_native_snapshot_{};
    bool third_person_requested_{};
    bool key_armed_{};
    bool dirty_{};
    bool faulted_{};
    ProfileMode mode_{ProfileMode::native};
    ProfileRestoreState restore_state_{ProfileRestoreState::clean};
    std::uint64_t control_write_count_{};
    std::uint64_t restore_write_count_{};
    std::uint64_t abandoned_excursion_count_{};
};
}
