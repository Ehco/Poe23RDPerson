#pragma once

#include <cstdint>

namespace poe2tpc
{
enum class MouseLookArbitration : std::uint32_t
{
    ineligible, // not third person, or not foreground, or loading: the runtime takes nothing
    free_cursor, // Left Alt held or a panel/dialog is open: cursor stays free, no look
    captured // mouse delta drives camera yaw/pitch, cursor is re-anchored to the aim point
};

struct MouseLookRect
{
    long left{};
    long top{};
    long right{};
    long bottom{};
};

struct MouseLookSettings
{
    float yaw_radians_per_pixel{0.0025F};
    float pitch_radians_per_pixel{0.0025F};
    float pitch_min{0.05F};  // radians; camera never below the horizon
    float pitch_max{1.2F};   // radians; camera never fully overhead
    float aim_band_top{0.42F};    // aim point moves in this band with pitch
    float aim_band_bottom{0.58F};
    float aim_start{0.5F};
    float aim_x{0.5F};            // fixed aim point x (fraction of client width)
    bool fixed_aim{false};        // hold the cursor at aim_x/aim_start instead of pitch banding
    std::uint32_t panel_release_frames{3}; // debounce so a flickering flag does not release the cursor
};

[[nodiscard]] bool valid_mouse_look_settings(const MouseLookSettings& settings) noexcept;

struct MouseLookInput
{
    bool control_enabled{}; // third person and no faults
    bool foreground{};
    bool loading{};
    bool panel_open{};  // inventory/character/stash/skills/map/escape menu
    bool dialog_open{}; // NPC dialog / conversation
    bool alt_held{};    // Left Alt frees the cursor
    std::int32_t delta_x{};
    std::int32_t delta_y{};
    float pitch{}; // current camera pitch (radians), for aim-point placement
    MouseLookRect client{}; // current client rect, for cursor anchoring
    bool alt_toggle{}; // false = hold (default), true = toggle on press
    bool settings_open{}; // temporary UI release, never an Alt edge
};

struct MouseLookDecision
{
    MouseLookArbitration arbitration{MouseLookArbitration::ineligible};
    float yaw_delta{0.0F};
    float pitch_delta{0.0F};
    bool warp_cursor{};
    bool warp_applied{}; // client rect usable, warp screen coordinates valid
    long warp_screen_x{};
    long warp_screen_y{};
    float aim_x{0.5F}; // fraction of client width where the cursor sits
    float aim_y{0.5F}; // fraction of client height where the cursor sits
    std::uint64_t capture_edges{}; // released->captured transitions (telemetry)
};

// Per-frame input arbitration (GrimAction's model). The runtime never suppresses game input:
// it reads raw mouse deltas and re-anchors the cursor; targeting stays the game's own
// cursor-driven logic, aiming where the camera looks.
class MouseLookModel final
{
public:
    explicit MouseLookModel(MouseLookSettings settings) noexcept;

    // v88 trainer UI: live mouse-rate change without rebuilding the model.
    void set_rates(float yaw_radians_per_pixel, float pitch_radians_per_pixel) noexcept
    {
        settings_.yaw_radians_per_pixel = yaw_radians_per_pixel;
        settings_.pitch_radians_per_pixel = pitch_radians_per_pixel;
    }

    [[nodiscard]] MouseLookDecision step(const MouseLookInput& input) noexcept;
    void reset() noexcept;

    [[nodiscard]] std::uint64_t capture_edges() const noexcept { return capture_edges_; }
    [[nodiscard]] float aim_y() const noexcept { return aim_y_; }

private:
    MouseLookSettings settings_{};
    bool valid_{};
    bool captured_{};
    bool alt_was_down_{};
    bool cursor_latched_free_{};
    bool panel_{};
    std::uint32_t panel_clear_frames_{};
    float aim_y_{};
    std::uint64_t capture_edges_{};
};

// Clamps pitch to the configured band and wraps yaw. Pure helper, shared with the runtime.
[[nodiscard]] float clamp_pitch(float pitch, const MouseLookSettings& settings) noexcept;
[[nodiscard]] float wrap_yaw(float yaw) noexcept;
}
