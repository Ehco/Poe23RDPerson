#pragma once

#include "camera_memory_model.h"

#include <cstdint>
#include <vector>

namespace poe2tpc
{
// Fail-closed camera discovery. PoE 2 gives us no exported camera singleton, so candidate
// addresses come from configuration (resolved by the ValidateBuild tool offline) and the
// runtime verifies each candidate live before accepting it: the object must look like a
// camera (distance in window, pitch in window, all six fields finite) on two consecutive
// frames. A candidate that fails the predicate twice is latched off. If no candidate
// validates within the grace period, the runtime refuses control and stays inert.
class DiscoveryModel final
{
public:
    struct Window
    {
        float distance_min{1.0F};
        float distance_max{200.0F};
        float pitch_min{-0.5F};
        float pitch_max{1.57F};
    };

    DiscoveryModel() = default;

    // Returns the validated camera pointer, or nullptr while unvalidated.
    [[nodiscard]] void* camera() const noexcept { return camera_; }
    [[nodiscard]] bool validated() const noexcept { return camera_ != nullptr; }
    [[nodiscard]] std::uint32_t fault_count() const noexcept { return fault_count_; }
    [[nodiscard]] std::uintptr_t accepted_offset() const noexcept { return accepted_offset_; }

    // Scans candidates once per call; each candidate needs two consecutive valid frames.
    // `base` is the camera-object base address for candidate `index`.
    void scan(const std::uintptr_t* bases, std::size_t count, CameraMemoryAccess& access,
        const CameraLayout& layout, const Window& window) noexcept;

    void reset() noexcept
    {
        camera_ = nullptr;
        fault_count_ = 0;
        accepted_offset_ = 0;
    }

private:
    struct CandidateState
    {
        std::uint32_t consecutive_valid{};
        bool latched_off{};
    };

    static bool looks_like_camera(CameraMemoryAccess& access, const void* base,
        const CameraLayout& layout, const Window& window, float* distance) noexcept;

    void* camera_{};
    std::uintptr_t accepted_offset_{};
    std::uint32_t fault_count_{};
    std::vector<CandidateState> states_{};
};
}
