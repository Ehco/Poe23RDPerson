#include "mouse_look_model.h"

#include <cmath>

namespace poe2tpc
{
namespace
{
bool usable_rect(const MouseLookRect& rect) noexcept
{
    // A minimised or zero-sized client area has nothing to aim into.
    return rect.right - rect.left >= 16 && rect.bottom - rect.top >= 16;
}

float clampf(float v, float lo, float hi) noexcept
{
    return v < lo ? lo : v > hi ? hi : v;
}
}

bool valid_mouse_look_settings(const MouseLookSettings& s) noexcept
{
    const bool fixed_ok = !s.fixed_aim ||
        (std::isfinite(s.aim_x) && s.aim_x >= 0.05F && s.aim_x <= 0.95F &&
         std::isfinite(s.aim_start) && s.aim_start >= 0.05F && s.aim_start <= 0.95F);
    return fixed_ok &&
        std::isfinite(s.yaw_radians_per_pixel) && s.yaw_radians_per_pixel > 0.0F &&
        s.yaw_radians_per_pixel <= 0.05F &&
        std::isfinite(s.pitch_radians_per_pixel) && s.pitch_radians_per_pixel > 0.0F &&
        s.pitch_radians_per_pixel <= 0.05F &&
        std::isfinite(s.pitch_min) && std::isfinite(s.pitch_max) &&
        s.pitch_min >= 0.0F && s.pitch_min < s.pitch_max && s.pitch_max <= 1.4F &&
        std::isfinite(s.aim_band_top) && std::isfinite(s.aim_band_bottom) && std::isfinite(s.aim_start) &&
        s.aim_band_top >= 0.05F && s.aim_band_bottom <= 0.95F && s.aim_band_top < s.aim_band_bottom &&
        s.aim_start >= s.aim_band_top && s.aim_start <= s.aim_band_bottom &&
        s.panel_release_frames >= 1 && s.panel_release_frames <= 60;
}

float clamp_pitch(float pitch, const MouseLookSettings& settings) noexcept
{
    if (!std::isfinite(pitch))
    {
        return settings.pitch_min;
    }
    return clampf(pitch, settings.pitch_min, settings.pitch_max);
}

float wrap_yaw(float yaw) noexcept
{
    constexpr float kTwoPi = 6.2831853071795864769F;
    if (!std::isfinite(yaw))
    {
        return 0.0F;
    }
    yaw = std::fmod(yaw, kTwoPi);
    if (yaw > 3.14159265358979323846F)
    {
        yaw -= kTwoPi;
    }
    else if (yaw < -3.14159265358979323846F)
    {
        yaw += kTwoPi;
    }
    return yaw;
}

MouseLookModel::MouseLookModel(MouseLookSettings settings) noexcept
    : settings_{settings}, valid_{valid_mouse_look_settings(settings)}, aim_y_{settings.aim_start}
{
}

void MouseLookModel::reset() noexcept
{
    captured_ = false;
    panel_ = false;
    panel_clear_frames_ = 0;
    aim_y_ = settings_.aim_start;
    alt_was_down_ = false;
    cursor_latched_free_ = false;
}

MouseLookDecision MouseLookModel::step(const MouseLookInput& input) noexcept
{
    MouseLookDecision decision{};

    // Control is off (native profile, faulted session, not in control): the runtime takes
    // nothing this frame and hands the frame back to the game untouched.
    const bool ineligible = input.loading || !input.foreground || !input.control_enabled || !valid_;
    const bool alt_pressed = input.alt_held && !alt_was_down_;
    alt_was_down_ = input.alt_held; // consume edges even while the trainer or another app has focus
    if (!input.alt_toggle || ineligible) cursor_latched_free_ = false;
    if (ineligible)
    {
        decision.arbitration = MouseLookArbitration::ineligible;
        decision.aim_y = aim_y_;
        captured_ = false;
        panel_ = false;
        panel_clear_frames_ = 0;
        return decision;
    }

    // Panel/dialog debounce (GrimAction semantics): the flags hold the cursor open until the
    // clear-frame counter matures panel_release_frames; a flag flicker resets the counter.
    // The hold only exists once the flags have been seen: a panel that was never open never
    // holds the cursor. panel_ stays true while the clear-frame counter matures so the release
    // lands one frame after the threshold.
    const bool panel_now = input.panel_open || input.dialog_open;
    if (panel_now)
    {
        panel_ = true;
        panel_clear_frames_ = 0;
    }
    else if (panel_)
    {
        if (panel_clear_frames_ < settings_.panel_release_frames)
        {
            ++panel_clear_frames_; // count clear frames
        }
        else
        {
            panel_ = false;
            panel_clear_frames_ = 0;
        }
    }

    const bool ui_free = input.settings_open || panel_;
    if (input.alt_toggle && alt_pressed && !ui_free) cursor_latched_free_ = !cursor_latched_free_;
    if (ui_free || (input.alt_toggle ? cursor_latched_free_ : input.alt_held))
    {
        decision.arbitration = MouseLookArbitration::free_cursor;
        decision.aim_y = aim_y_;
        captured_ = false;
        return decision;
    }

    if (!captured_)
    {
        captured_ = true;
        ++capture_edges_;
    }
    // Report the counter from every captured frame; it only increments on released->captured.
    decision.capture_edges = capture_edges_;
    decision.arbitration = MouseLookArbitration::captured;
    decision.yaw_delta = wrap_yaw(static_cast<float>(input.delta_x) * settings_.yaw_radians_per_pixel);
    decision.pitch_delta = static_cast<float>(input.delta_y) * settings_.pitch_radians_per_pixel;

    // Aim point placement. The fixed mode is used by the third-person rig: the OS cursor
    // and the reticle overlay must be the SAME screen point, otherwise the character (which
    // faces the game's cursor) stares away from the direction movement is sent.
    float aim_x = 0.5F;
    if (settings_.fixed_aim)
    {
        aim_y_ = settings_.aim_start;
        aim_x = settings_.aim_x;
    }
    else
    {
        // Aim point follows pitch inside the configured band: pitch_min -> band_bottom (near,
        // on the character), pitch_max -> band_top (far, up-screen). The cursor is re-anchored
        // there so the game's own cursor-based targeting aims where the camera looks.
        const float pitch_span = settings_.pitch_max - settings_.pitch_min;
        const float t = pitch_span > 0.0F ? clampf((input.pitch - settings_.pitch_min) / pitch_span, 0.0F, 1.0F) : 0.0F;
        aim_y_ = settings_.aim_band_bottom - (settings_.aim_band_bottom - settings_.aim_band_top) * t;
    }
    decision.aim_x = aim_x;
    decision.aim_y = aim_y_;

    if (usable_rect(input.client))
    {
        decision.warp_cursor = true;
        decision.warp_applied = true;
        decision.warp_screen_x = input.client.left +
            static_cast<long>(static_cast<float>(input.client.right - input.client.left) * aim_x);
        decision.warp_screen_y = input.client.top + static_cast<long>(static_cast<float>(input.client.bottom - input.client.top) * aim_y_);
    }
    return decision;
}
}
