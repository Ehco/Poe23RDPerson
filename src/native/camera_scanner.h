#pragma once

#include "camera_memory_model.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace poe2tpc
{
// Camera self-discovery: scan readable memory for the six-float camera pattern
// (distance, yaw, pitch, target_x, target_y, target_z) and accept a candidate only when
// it is present with in-window values on two consecutive frames AND at least one view
// field (yaw, pitch, target_x/y/z) changed between them. The movement test rejects
// static decoys (engine default-value arrays) that pass the value window.
//
// The scanner is pure: memory access goes through CameraMemoryAccess so it is unit
// testable against fake memory; the runtime supplies in-process reads.
//
// Two operating modes:
//   * scan_frame(): whole-scan mode, one frame per call (kept unchanged).
//   * begin()/advance(): incremental mode for the game-thread pump. begin() latches
//     the region list and value window; advance() walks the list from an internal
//     cursor, reading up to region_budget whole regions per call, and treats each
//     completed wrap of the list as the next frame for the movement diff. Two reads
//     of the same address on different passes are the two frames; re-scan cycles are
//     the frame generator.
// advance() obeys a monotonic deadline (set_time_budget_ms): once it passes, the
// scanner "gave up" — advance() returns false and stays inert, so the caller falls
// back to inert instead of scanning forever. Reads only; the scanner never writes.
class CameraScanner final
{
public:
    struct Region
    {
        std::uintptr_t base{};
        std::uintptr_t size{};
    };

    struct Window
    {
        float distance_min{1.0F};
        float distance_max{200.0F};
        float yaw_min{-3.15F};
        float yaw_max{3.15F};
        float pitch_min{-0.5F};
        float pitch_max{1.57F};
        float coord_abs_max{1.0e5F};
    };

    // Scan every region (chunked reads, fail-closed) and diff against the previous frame.
    // Returns true once a candidate is accepted; scanning stops after acceptance.
    bool scan_frame(const std::vector<Region>& regions, CameraMemoryAccess& access,
        const Window& window, std::size_t chunk_size = 1u << 20) noexcept;

    // Dependency injection for incremental mode: advance() reads through this accessor.
    // Must be set before advance() does any work; without it advance() fails closed.
    void set_access(CameraMemoryAccess& access) noexcept { access_ = &access; }

    // Incremental mode setup: stores a defensive copy of the region list and the value
    // window, resets the cursor and restarts the deadline clock.
    void begin(const std::vector<Region>& regions, const Window& window) noexcept;

    // Process up to region_budget regions from the cursor, each with a full-frame pass;
    // the movement diff runs when the cursor wraps (one completed cycle = one frame).
    // Returns true once a candidate is accepted. Returns false (and stays false once
    // expired()) after the deadline passes or when access is unavailable.
    [[nodiscard]] bool advance(std::size_t region_budget) noexcept;

    // True once the time budget set by set_time_budget_ms has elapsed since begin().
    // budget 0 means no deadline. advance() latches the give-up state once expired.
    [[nodiscard]] bool expired() const noexcept;
    std::size_t current_size() const noexcept { return current_.size(); }
    bool first_hit(float& d, float& y, float& p) const noexcept
    {
        if (current_.empty()) { d = y = p = 0.0F; return false; }
        const auto& f = current_.begin()->second;
        d = f[field_distance]; y = f[field_yaw]; p = f[field_pitch];
        return true;
    }
    void set_require_motion(bool on) noexcept { require_motion_ = on; }
    void set_time_budget_ms(std::uint64_t ms) noexcept { budget_ms_ = ms; }

    [[nodiscard]] bool done() const noexcept { return camera_ != nullptr; }
    [[nodiscard]] void* camera() const noexcept { return camera_; }

    // v36 diag: last candidate's raw fields (bit patterns) for the host probe.
    struct LastCandidate { unsigned long long dist, yaw, pitch, tx, ty, tz; unsigned long long frames_seen; };
    [[nodiscard]] const LastCandidate& last_candidate() const noexcept { return last_cand_; }
    [[nodiscard]] std::uint64_t hits_seen() const noexcept { return hits_seen_; }

    void reset() noexcept
    {
        prev_.clear();
        current_.clear();
        camera_ = nullptr;
        hits_seen_ = 0;
        regions_.clear();
        cursor_ = 0;
        gave_up_ = false;
    }

private:
    bool in_window(const float* f, const Window& w) const noexcept;
    // Accept the first address that is in-window on both passes and moved a view field.
    bool require_motion_{true};
    bool accept_moved(const std::unordered_map<std::uintptr_t, std::array<float, camera_field_count>>& hits) noexcept;
    [[nodiscard]] bool deadline_passed() const noexcept;

    std::unordered_map<std::uintptr_t, std::array<float, camera_field_count>> prev_{};
    std::unordered_map<std::uintptr_t, std::array<float, camera_field_count>> current_{};
    std::vector<Region> regions_{};
    Window window_{};
    CameraMemoryAccess* access_{nullptr};
    std::size_t cursor_{0};
    std::uint64_t start_ms_{0};
    std::uint64_t budget_ms_{0};
    bool gave_up_{false};
    std::vector<unsigned char> chunk_{};
    void* camera_{};
    LastCandidate last_cand_{};
    std::uint64_t hits_seen_{};
    std::uintptr_t resume_off_{};
};

} // namespace poe2tpc
