#pragma once

#include <cstdint>

namespace poe2tpc
{
struct CollisionSettings
{
    float skin_margin{0.5F};       // keep this much clearance from geometry
    float extension_rate{12.0F};   // world units per second the arm extends back
    std::uint32_t extend_delay_frames{10}; // clear queries before extending
};

[[nodiscard]] bool valid_collision_settings(const CollisionSettings& settings) noexcept;

// Spring-arm state machine (GrimAction's model): pull in immediately on hit, hold, then
// extend back slowly after the ray stays clear. The arm length is owned by the model;
// the runtime only reads the result and writes it through the ownership overlay.
class CollisionModel final
{
public:
    explicit CollisionModel(CollisionSettings settings, float max_arm) noexcept;

    // One query result per frame: `blocked` from the engine's level raycast over the arm,
    // `delta_time` in seconds. Returns the arm length the runtime should use.
    [[nodiscard]] float step(bool query_valid, bool blocked, float delta_time) noexcept;

    [[nodiscard]] float arm() const noexcept { return arm_; }
    [[nodiscard]] float max_arm() const noexcept { return max_arm_; }
    [[nodiscard]] bool shortened() const noexcept { return shortened_; }
    [[nodiscard]] std::uint64_t hit_count() const noexcept { return hit_count_; }
    [[nodiscard]] std::uint64_t fault_count() const noexcept { return fault_count_; }

    void reset(float max_arm) noexcept;

private:
    CollisionSettings settings_{};
    float max_arm_{};
    float arm_{};
    bool shortened_{};
    std::uint32_t clear_frames_{};
    std::uint64_t hit_count_{};
    std::uint64_t fault_count_{};
};
}
