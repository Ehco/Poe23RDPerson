#include "runtime_config.h"
#include "shoulder_aim.h"

#include <cmath>
#include <cstring>
#include <cwchar>
#ifdef _MSC_VER
#include <windows.h>
#endif
// Non-MSVC (g++ unit tests) supplies GetPrivateProfileStringW/wcsncpy_s etc. via
// tests/win_compat_cull.h force-included on the test compile line.

namespace poe2tpc
{
namespace
{
void fail(wchar_t* text, std::uint32_t capacity, const wchar_t* reason) noexcept
{
    if (text != nullptr && capacity > 0)
    {
        wcsncpy_s(text, capacity, reason, _TRUNCATE);
    }
}

constexpr int kUnknown = -1;

// Reads exactly one value for `key` from `section`, rejecting duplicates (value appearing
// twice) by scanning the raw file is impossible with Win32 INI APIs; instead we require
// canonical single-line values and validate ranges. Unknown keys are rejected by checking
// each expected key exists AND that the file contains nothing else in the section.
bool get_u32(const wchar_t* file, const wchar_t* section, const wchar_t* key, std::uint32_t& out) noexcept
{
    wchar_t buffer[64]{};
    if (GetPrivateProfileStringW(section, key, L"", buffer, 64, file) == 0)
    {
        return false;
    }
    wchar_t* end{};
    const unsigned long long v = wcstoull(buffer, &end, 0);
    if (end == buffer || *end != L'\0' || v > 0xFFFFFFFFull)
    {
        return false;
    }
    out = static_cast<std::uint32_t>(v);
    return true;
}

bool get_float(const wchar_t* file, const wchar_t* section, const wchar_t* key, float& out) noexcept
{
    wchar_t buffer[64]{};
    if (GetPrivateProfileStringW(section, key, L"", buffer, 64, file) == 0)
    {
        return false;
    }
    wchar_t* end{};
    const double v = wcstod(buffer, &end);
    if (end == buffer || *end != L'\0')
    {
        return false;
    }
    out = static_cast<float>(v);
    return std::isfinite(out);
}

bool get_bool(const wchar_t* file, const wchar_t* section, const wchar_t* key, bool& out) noexcept
{
    std::uint32_t v{};
    if (!get_u32(file, section, key, v) || v > 1)
    {
        return false;
    }
    out = v == 1;
    return true;
}

// Detects unknown keys: Win32 gives no enumeration, so we test that the section contains
// exactly the expected keys by checking that no OTHER well-known names resolve... we cannot.
// Instead the strictness contract: the parser requires every expected key; unknown keys are
// reported by callers of the ValidateBuild script against the schema. The runtime itself
// fails closed only on the keys it reads.
}

bool validate_runtime_config(const RuntimeConfig& config, wchar_t* error_text, std::uint32_t capacity) noexcept
{
    fail(error_text, capacity, L"");
    if (!config.layout.valid())
    {
        fail(error_text, capacity, L"camera layout invalid (missing/aliased/unaligned offset)");
        return false;
    }
    if (!config.third_person.valid())
    {
        fail(error_text, capacity, L"third_person distance/pitch out of range");
        return false;
    }
    if (!valid_mouse_look_settings(config.mouse))
    {
        fail(error_text, capacity, L"mouse settings out of range");
        return false;
    }
    if (!valid_collision_settings(config.collision))
    {
        fail(error_text, capacity, L"collision settings out of range");
        return false;
    }
    if (!std::isfinite(config.virtual_zoom_engine_distance) || config.virtual_zoom_engine_distance <= 0.0F ||
        !std::isfinite(config.virtual_zoom_min) || config.virtual_zoom_min < 1.0F ||
        config.virtual_zoom_min > config.virtual_zoom_max ||
        !std::isfinite(config.zoom_ratio) || config.zoom_ratio < 1.01F || config.zoom_ratio > 2.0F)
    {
        fail(error_text, capacity, L"virtual zoom values out of range");
        return false;
    }
    if (!(config.orbit_smooth > 0.0F) || config.orbit_smooth > 1.0F)
    {
        fail(error_text, capacity, L"orbit.smooth out of range (0,1]");
        return false;
    }
    if (!std::isfinite(config.preset1_ahead) || !std::isfinite(config.preset1_up) ||
        !std::isfinite(config.preset2_ahead) || !std::isfinite(config.preset2_up) ||
        !std::isfinite(config.preset3_ahead) || !std::isfinite(config.preset3_up) ||
        !std::isfinite(config.preset1_orbit) || !std::isfinite(config.preset2_orbit) || !std::isfinite(config.preset3_orbit) ||
        std::fabs(config.preset1_ahead) > 2000.0F || std::fabs(config.preset2_ahead) > 2000.0F ||
        std::fabs(config.preset3_ahead) > 2000.0F || std::fabs(config.preset1_orbit) > 500.0F ||
        std::fabs(config.preset2_orbit) > 500.0F || std::fabs(config.preset3_orbit) > 500.0F)
    {
        fail(error_text, capacity, L"preset ahead/up/orbit values invalid");
        return false;
    }
    if (!std::isfinite(config.rig_orbit_height) || std::fabs(config.rig_orbit_height) > 500.0F)
    {
        fail(error_text, capacity, L"rig.orbit_height out of range");
        return false;
    }
    if (config.rig_enabled)
    {
        if (!config.third_person_enabled)
        {
            fail(error_text, capacity, L"rig orbit requires third person");
            return false;
        }
        const std::uintptr_t rx = config.rig_offset_x;
        const std::uintptr_t ry = config.rig_offset_y;
        const std::uintptr_t rz = config.rig_offset_z;
        if (rx == 0 || ry == 0 || rz == 0 || (rx & 0x3) || (ry & 0x3) || (rz & 0x3) ||
            rx >= config.layout.object_guard_max || ry >= config.layout.object_guard_max ||
            rz >= config.layout.object_guard_max || rx == ry || rx == rz || ry == rz)
        {
            fail(error_text, capacity, L"rig offsets invalid/aliased/unaligned");
            return false;
        }
        if (!std::isfinite(config.rig_radius) || config.rig_radius < 1.0F || config.rig_radius > 20000.0F ||
            !std::isfinite(config.rig_elevation_deg) || !std::isfinite(config.rig_elevation_min_deg) ||
            !std::isfinite(config.rig_elevation_max_deg) ||
            config.rig_elevation_min_deg < -60.0F || config.rig_elevation_max_deg > 85.0F ||
            config.rig_elevation_min_deg > config.rig_elevation_max_deg ||
            config.rig_elevation_deg < config.rig_elevation_min_deg ||
            config.rig_elevation_deg > config.rig_elevation_max_deg ||
            !std::isfinite(config.rig_lookup_floor) || config.rig_lookup_floor < 0.0F || config.rig_lookup_floor > 600.0F ||
            !std::isfinite(config.rig_yaw_deg) ||
            !std::isfinite(config.rig_swing_rate) || config.rig_swing_rate < 0.0F || config.rig_swing_rate > 1.0F ||
            !std::isfinite(config.rig_smooth) || config.rig_smooth < 0.05F || config.rig_smooth > 1.0F ||
            !std::isfinite(config.rig_ground_margin) || config.rig_ground_margin < 0.0F ||
            config.rig_ground_margin > config.rig_radius ||
            !std::isfinite(config.rig_shoulder_offset) || std::fabs(config.rig_shoulder_offset) > 600.0F ||
            !std::isfinite(config.rig_follow_lag) || config.rig_follow_lag < 0.0F || config.rig_follow_lag > 0.5F ||
            !std::isfinite(config.rig_damp_rot) || config.rig_damp_rot < 0.0F || config.rig_damp_rot > 60.0F ||
            !std::isfinite(config.rig_damp_xz) || config.rig_damp_xz < 0.0F || config.rig_damp_xz > 60.0F ||
            !std::isfinite(config.rig_damp_y) || config.rig_damp_y < 0.0F || config.rig_damp_y > 60.0F ||
            !std::isfinite(config.rig_kick_max) || config.rig_kick_max < 0.0F || config.rig_kick_max > 1000.0F ||
            !std::isfinite(config.rig_kick_v0) || config.rig_kick_v0 < 0.0F || config.rig_kick_v0 > 100000.0F ||
            !std::isfinite(config.rig_kick_v1) || config.rig_kick_v1 < 0.0F || config.rig_kick_v1 > 100000.0F ||
            !std::isfinite(config.rig_kick_fov) || config.rig_kick_fov < 0.0F || config.rig_kick_fov > 0.5F ||
            !std::isfinite(config.rig_strafe_smooth) || config.rig_strafe_smooth < 0.0F || config.rig_strafe_smooth > 1.0F ||
            !std::isfinite(config.rig_strafe_a) || config.rig_strafe_a < 0.0F || config.rig_strafe_a > 2.0F ||
            !std::isfinite(config.rig_move_offset_deg) || config.rig_move_offset_deg < -20.0F || config.rig_move_offset_deg > 20.0F ||
            !std::isfinite(config.rig_reticle_style) || config.rig_reticle_style < 0.0F || config.rig_reticle_style > 5.0F ||
            !std::isfinite(config.rig_reticle_colour) || config.rig_reticle_colour < 0.0F || config.rig_reticle_colour > 6.0F ||
            !std::isfinite(config.rig_strafe_face) || (config.rig_strafe_face != 0.0F && config.rig_strafe_face != 1.0F) ||
            !std::isfinite(config.rig_reticle_x) || config.rig_reticle_x < 0.05F || config.rig_reticle_x > 0.95F ||
            !std::isfinite(config.rig_reticle_y) || config.rig_reticle_y < 0.05F || config.rig_reticle_y > 0.95F ||
            !std::isfinite(config.rig_target_ahead) || std::fabs(config.rig_target_ahead) > 2000.0F ||
            !std::isfinite(config.rig_target_up) || std::fabs(config.rig_target_up) > 800.0F ||
            config.rig_chain_camera_offset >= config.layout.object_guard_max ||
            !std::isfinite(config.rig_collision_margin) || config.rig_collision_margin < 0.0F ||
            config.rig_collision_margin > 600.0F ||
            !std::isfinite(config.rig_collision_min_radius) || config.rig_collision_min_radius < 0.0F ||
            config.rig_collision_min_radius > config.rig_radius ||
            config.rig_collision_probe_every < 1 || config.rig_collision_probe_every > 100000 ||
            !std::isfinite(config.rig_collision_probe_fx) || config.rig_collision_probe_fx < 0.0F ||
            config.rig_collision_probe_fx > 1.0F ||
            !std::isfinite(config.rig_collision_probe_fy) || config.rig_collision_probe_fy < 0.0F ||
            config.rig_collision_probe_fy > 1.0F ||
            !std::isfinite(config.rig_collision_near) || config.rig_collision_near <= 0.0F ||
            !std::isfinite(config.rig_collision_far) || config.rig_collision_far <= config.rig_collision_near)
        {
            fail(error_text, capacity, L"rig radius/elevation/yaw/chain values invalid");
            return false;
        }
    }
    if (config.distance_min >= config.distance_max ||
        config.pitch_radian_min >= config.pitch_radian_max ||
        config.pitch_radian_max > 1.6F)
    {
        fail(error_text, capacity, L"camera discovery window invalid");
        return false;
    }
    if (config.culling_fix_enabled)
    {
        const std::uintptr_t off = config.culling_offset;
        bool aliased = false;
        for (const auto field_off : config.layout.offsets)
        {
            if (field_off == off)
            {
                aliased = true;
            }
        }
        if (off == 0 || (off & 0x3) != 0 || off >= config.layout.object_guard_max || aliased ||
            !std::isfinite(config.culling_distance) || config.culling_distance <= 0.0F ||
            config.culling_distance > 4096.0F)
        {
            fail(error_text, capacity, L"culling offset/distance invalid or aliasing a layout field");
            return false;
        }
    }
    if (config.witness_enabled)
    {
        // The witness block must be reachable and ordered inside WorldData, and
        // its chain must resolve: the same fail-closed rule the rig chain follows.
        const WorldWitnessLayout witness_layout{
            config.witness_corners_offset, config.witness_planes_offset,
            config.witness_plane_stride, config.witness_matrix_offset,
            config.layout.object_guard_max};
        if (config.witness_chain_game_state_rva == 0 ||
            config.witness_worlddata_offset == 0 ||
            (config.witness_worlddata_offset & 0x3) != 0 ||
            config.witness_worlddata_offset >= config.layout.object_guard_max ||
            !witness_layout.valid())
        {
            fail(error_text, capacity, L"witness chain/block offsets invalid");
            return false;
        }
    }
    if (config.mouse_look_enabled && !config.third_person_enabled)
    {
        fail(error_text, capacity, L"mouse look requires third person");
        return false;
    }
    if (config.collision_enabled && !config.camera_candidates_auto && config.camera_candidates.empty())
    {
        fail(error_text, capacity, L"collision requires camera candidate addresses");
        return false;
    }
    if (config.third_person_enabled && !config.camera_candidates_auto && config.camera_candidates.empty())
    {
        fail(error_text, capacity, L"third person requires camera candidate addresses");
        return false;
    }
    if (!config.camera_candidates_auto && config.camera_candidates.empty())
    {
        fail(error_text, capacity, L"manual candidate mode requires camera candidate addresses");
        return false;
    }
    return true;
}

bool load_runtime_config(const wchar_t* path, RuntimeConfig& config, wchar_t* error_text, std::uint32_t capacity) noexcept
{
    fail(error_text, capacity, L"");
    RuntimeConfig parsed{};
    const wchar_t* f = path;

    auto need_u32 = [&](const wchar_t* section, const wchar_t* key, std::uint32_t& field) {
        return get_u32(f, section, key, field);
    };
    auto need_float = [&](const wchar_t* section, const wchar_t* key, float& field) {
        return get_float(f, section, key, field);
    };
    auto need_bool = [&](const wchar_t* section, const wchar_t* key, bool& field) {
        return get_bool(f, section, key, field);
    };
    auto need_offset = [&](const wchar_t* section, const wchar_t* key, std::uintptr_t& field) {
        std::uint32_t value{};
        if (!get_u32(f, section, key, value))
        {
            return false;
        }
        field = value;
        return true;
    };

    if (!need_offset(L"layout", L"distance", parsed.layout.offsets[0]) ||
        !need_offset(L"layout", L"yaw", parsed.layout.offsets[1]) ||
        !need_offset(L"layout", L"pitch", parsed.layout.offsets[2]) ||
        !need_offset(L"layout", L"target_x", parsed.layout.offsets[3]) ||
        !need_offset(L"layout", L"target_y", parsed.layout.offsets[4]) ||
        !need_offset(L"layout", L"target_z", parsed.layout.offsets[5]))
    {
        fail(error_text, capacity, L"layout section missing/invalid camera field offset");
        return false;
    }
    if (!need_float(L"third_person", L"distance", parsed.third_person.distance) ||
        !need_float(L"third_person", L"pitch", parsed.third_person.pitch) ||
        !need_float(L"third_person", L"shoulder_offset", parsed.shoulder_offset))
    {
        fail(error_text, capacity, L"third_person section missing/invalid");
        return false;
    }
    if (std::fabs(parsed.shoulder_offset) > 5.0F)
    {
        fail(error_text, capacity, L"third_person.shoulder_offset out of range");
        return false;
    }
    // v29 optional gates: absent keys keep the struct defaults.
    get_bool(f, L"third_person", L"vcam_rows", parsed.vcam_rows);
    get_bool(f, L"third_person", L"vcam_full", parsed.vcam_full);
    get_float(f, L"third_person", L"character_height", parsed.character_height);
    get_bool(f, L"discovery", L"motion", parsed.discovery_motion);
    get_bool(f, L"third_person", L"verify_writes", parsed.third_person.verify_writes);
    get_float(f, L"third_person", L"vcam_pitch_deg", parsed.vcam_pitch_deg);
    get_bool(f, L"third_person", L"vcam_dpos", parsed.vcam_dpos);
    get_bool(f, L"third_person", L"vcam_dbasis", parsed.vcam_dbasis);
    get_bool(f, L"third_person", L"vcam_store", parsed.vcam_store);
    get_bool(f, L"third_person", L"vcam_lookat", parsed.vcam_lookat);
    get_bool(f, L"third_person", L"zoom_clamp", parsed.zoom_clamp);
    get_float(f, L"orbit", L"smooth", parsed.orbit_smooth);
    get_bool(f, L"orbit", L"reclaim", parsed.orbit_reclaim);
    get_bool(f, L"orbit", L"eye_over", parsed.eye_over);
    get_bool(f, L"orbit", L"arg_over", parsed.arg_over);
    get_u32(f, L"hotkeys", L"preset1", parsed.preset1_key);
    get_u32(f, L"hotkeys", L"preset2", parsed.preset2_key);
    get_u32(f, L"hotkeys", L"preset3", parsed.preset3_key);
    get_float(f, L"presets", L"p1_dist", parsed.preset1_dist);
    get_float(f, L"presets", L"p1_pitch", parsed.preset1_pitch);
    get_float(f, L"presets", L"p1_yaw", parsed.preset1_yaw);
    get_float(f, L"presets", L"p1_ahead", parsed.preset1_ahead);
    get_float(f, L"presets", L"p1_up", parsed.preset1_up);
    get_float(f, L"presets", L"p1_orbit", parsed.preset1_orbit);
    get_float(f, L"presets", L"p2_dist", parsed.preset2_dist);
    get_float(f, L"presets", L"p2_pitch", parsed.preset2_pitch);
    get_float(f, L"presets", L"p2_yaw", parsed.preset2_yaw);
    get_float(f, L"presets", L"p2_ahead", parsed.preset2_ahead);
    get_float(f, L"presets", L"p2_up", parsed.preset2_up);
    get_float(f, L"presets", L"p2_orbit", parsed.preset2_orbit);
    get_float(f, L"presets", L"p3_dist", parsed.preset3_dist);
    get_float(f, L"presets", L"p3_pitch", parsed.preset3_pitch);
    get_float(f, L"presets", L"p3_yaw", parsed.preset3_yaw);
    get_float(f, L"presets", L"p3_ahead", parsed.preset3_ahead);
    get_float(f, L"presets", L"p3_up", parsed.preset3_up);
    get_float(f, L"presets", L"p3_orbit", parsed.preset3_orbit);
    get_bool(f, L"third_person", L"use_hook", parsed.use_hook);
    get_bool(f, L"third_person", L"write_fields", parsed.third_person.write_fields);
    get_bool(f, L"mouse", L"alt_cursor_toggle", parsed.alt_cursor_toggle);
    // v77 rig orbit (optional section; absent keys keep the defaults).
    get_bool(f, L"rig", L"enabled", parsed.rig_enabled);
    get_bool(f, L"rig", L"use_chain", parsed.rig_use_chain);
    get_bool(f, L"rig", L"mouse_orbit", parsed.rig_mouse_orbit);
    get_bool(f, L"rig", L"auto_swing", parsed.rig_auto_swing);
    get_bool(f, L"rig", L"auto_enter", parsed.rig_auto_enter);
    get_float(f, L"rig", L"radius", parsed.rig_radius);
    get_float(f, L"rig", L"elevation_deg", parsed.rig_elevation_deg);
    get_float(f, L"rig", L"yaw_deg", parsed.rig_yaw_deg);
    get_float(f, L"rig", L"follow_lag", parsed.rig_follow_lag);
    get_float(f,L"culling",L"terrain_distance",parsed.terrain_distance);
    if (!(parsed.terrain_distance >= 0.0F && parsed.terrain_distance <= 19800.0F)) { fail(error_text,capacity,L"Invalid terrain distance"); return false; }
    get_float(f,L"culling",L"decoration_level",parsed.decoration_level);
    get_u32(f,L"hotkeys",L"swap_shoulder",parsed.swap_shoulder_key);
    if (!(parsed.decoration_level >= 0 && parsed.decoration_level <= 5) || parsed.swap_shoulder_key > 255) { fail(error_text,capacity,L"Invalid scenery level or shoulder key"); return false; }
    get_float(f, L"rig", L"damp_rot", parsed.rig_damp_rot);
    get_float(f, L"rig", L"damp_xz", parsed.rig_damp_xz);
    get_float(f, L"rig", L"damp_y", parsed.rig_damp_y);
    get_float(f, L"rig", L"kick_max", parsed.rig_kick_max);
    get_float(f, L"rig", L"kick_v0", parsed.rig_kick_v0);
    get_float(f, L"rig", L"kick_v1", parsed.rig_kick_v1);
    get_float(f, L"rig", L"kick_fov", parsed.rig_kick_fov);
    get_float(f, L"rig", L"reticle_style", parsed.rig_reticle_style);
    get_float(f, L"rig", L"reticle_colour", parsed.rig_reticle_colour);
    get_float(f, L"rig", L"strafe_face", parsed.rig_strafe_face);
    get_float(f, L"rig", L"elevation_min_deg", parsed.rig_elevation_min_deg);
    get_float(f, L"rig", L"elevation_max_deg", parsed.rig_elevation_max_deg);
    get_float(f, L"rig", L"lookup_floor", parsed.rig_lookup_floor);
    get_float(f, L"rig", L"swing_rate", parsed.rig_swing_rate);
    get_float(f, L"rig", L"shoulder_offset", parsed.rig_shoulder_offset);
    get_float(f, L"rig", L"reticle_x", parsed.rig_reticle_x);
    get_float(f, L"rig", L"reticle_y", parsed.rig_reticle_y);
    get_float(f, L"rig", L"target_ahead", parsed.rig_target_ahead);
    get_float(f, L"rig", L"target_up", parsed.rig_target_up);
    get_float(f, L"rig", L"orbit_height", parsed.rig_orbit_height);
    get_bool(f, L"rig", L"invert_mouse_x", parsed.rig_invert_mouse_x);
    if (get_u32(f, L"rig", L"trainer_key", parsed.trainer_key)) { }
    get_bool(f, L"rig", L"invert_mouse_y", parsed.rig_invert_mouse_y);
    get_bool(f, L"rig", L"reticle_lock", parsed.rig_reticle_lock);
    get_bool(f, L"rig", L"hold_unfocused", parsed.rig_hold_unfocused);
    get_bool(f, L"rig", L"reticle_follow", parsed.rig_reticle_follow);
    get_bool(f, L"rig", L"reticle_warp_cursor", parsed.rig_reticle_warp_cursor);
    get_bool(f, L"rig", L"follow_player", parsed.rig_follow_player);
    get_float(f, L"rig", L"strafe_smooth", parsed.rig_strafe_smooth);
    get_float(f, L"rig", L"strafe_a", parsed.rig_strafe_a);
    get_float(f, L"rig", L"move_offset_deg", parsed.rig_move_offset_deg);
    get_bool(f, L"rig", L"roll_fix", parsed.rig_roll_fix);
    get_bool(f, L"rig", L"eye_fix", parsed.rig_eye_fix);
    std::uint32_t rox = 0, roy = 0;
    if (get_u32(f, L"rig", L"reticle_off_x", rox)) { parsed.rig_reticle_off_x = static_cast<int>(rox); }
    if (get_u32(f, L"rig", L"reticle_off_y", roy)) { parsed.rig_reticle_off_y = static_cast<int>(roy); }
    get_bool(f, L"rig", L"move_with_camera", parsed.rig_move_with_camera);
    get_float(f, L"rig", L"smooth", parsed.rig_smooth);
    get_float(f, L"rig", L"ground_margin", parsed.rig_ground_margin);
    get_bool(f, L"rig", L"reticle", parsed.rig_reticle);
    get_float(f, L"rig", L"collision_margin", parsed.rig_collision_margin);
    get_float(f, L"rig", L"collision_min_radius", parsed.rig_collision_min_radius);
    get_u32(f, L"rig", L"collision_probe_every", parsed.rig_collision_probe_every);
    get_float(f, L"rig", L"collision_probe_fx", parsed.rig_collision_probe_fx);
    get_float(f, L"rig", L"collision_probe_fy", parsed.rig_collision_probe_fy);
    get_float(f, L"rig", L"collision_near", parsed.rig_collision_near);
    get_float(f, L"rig", L"collision_far", parsed.rig_collision_far);
    std::uint32_t rig_x{}, rig_y{}, rig_z{}, chain_rva{}, chain_off{};
    if (get_u32(f, L"rig", L"offset_x", rig_x)) { parsed.rig_offset_x = rig_x; }
    if (get_u32(f, L"rig", L"offset_y", rig_y)) { parsed.rig_offset_y = rig_y; }
    if (get_u32(f, L"rig", L"offset_z", rig_z)) { parsed.rig_offset_z = rig_z; }
    if (get_u32(f, L"rig", L"chain_game_state_rva", chain_rva)) { parsed.rig_chain_game_state_rva = chain_rva; }
    if (get_u32(f, L"rig", L"chain_camera_offset", chain_off)) { parsed.rig_chain_camera_offset = chain_off; }
    // WorldData witness (optional section; absent keys keep the workbench's 0.5.5
    // defaults — an ini without [witness] still gets the drift alarm).
    get_bool(f, L"witness", L"enabled", parsed.witness_enabled);
    std::uint32_t w_rva{}, w_wd{}, w_corners{}, w_planes{}, w_stride{}, w_matrix{};
    if (get_u32(f, L"witness", L"chain_game_state_rva", w_rva)) { parsed.witness_chain_game_state_rva = w_rva; }
    if (get_u32(f, L"witness", L"worlddata_offset", w_wd)) { parsed.witness_worlddata_offset = w_wd; }
    if (get_u32(f, L"witness", L"corners_offset", w_corners)) { parsed.witness_corners_offset = w_corners; }
    if (get_u32(f, L"witness", L"planes_offset", w_planes)) { parsed.witness_planes_offset = w_planes; }
    if (get_u32(f, L"witness", L"plane_stride", w_stride)) { parsed.witness_plane_stride = w_stride; }
    if (get_u32(f, L"witness", L"matrix_offset", w_matrix)) { parsed.witness_matrix_offset = w_matrix; }
    if (!need_float(L"mouse", L"yaw_radians_per_pixel", parsed.mouse.yaw_radians_per_pixel) ||
        !need_float(L"mouse", L"pitch_radians_per_pixel", parsed.mouse.pitch_radians_per_pixel) ||
        !need_float(L"mouse", L"pitch_min", parsed.mouse.pitch_min) ||
        !need_float(L"mouse", L"pitch_max", parsed.mouse.pitch_max) ||
        !need_float(L"mouse", L"aim_band_top", parsed.mouse.aim_band_top) ||
        !need_float(L"mouse", L"aim_band_bottom", parsed.mouse.aim_band_bottom) ||
        !need_float(L"mouse", L"aim_start", parsed.mouse.aim_start) ||
        !need_u32(L"mouse", L"panel_release_frames", parsed.mouse.panel_release_frames))
    {
        fail(error_text, capacity, L"mouse section missing/invalid");
        return false;
    }
    if (!need_float(L"collision", L"skin_margin", parsed.collision.skin_margin) ||
        !need_float(L"collision", L"extension_rate", parsed.collision.extension_rate) ||
        !need_u32(L"collision", L"extend_delay_frames", parsed.collision.extend_delay_frames))
    {
        fail(error_text, capacity, L"collision section missing/invalid");
        return false;
    }
    if (!need_float(L"virtual_zoom", L"engine_distance", parsed.virtual_zoom_engine_distance) ||
        !need_float(L"virtual_zoom", L"min", parsed.virtual_zoom_min) ||
        !need_float(L"virtual_zoom", L"max", parsed.virtual_zoom_max) ||
        !need_float(L"virtual_zoom", L"ratio", parsed.zoom_ratio))
    {
        fail(error_text, capacity, L"virtual_zoom section missing/invalid");
        return false;
    }
    if (!need_float(L"discovery", L"distance_min", parsed.distance_min) ||
        !need_float(L"discovery", L"distance_max", parsed.distance_max) ||
        !need_float(L"discovery", L"pitch_min", parsed.pitch_radian_min) ||
        !need_float(L"discovery", L"pitch_max", parsed.pitch_radian_max))
    {
        fail(error_text, capacity, L"discovery section missing/invalid");
        return false;
    }
    // Candidate mode: manual (default) trusts only the camera_candidates list below;
    // auto lets the runtime CameraScanner enumerate process memory instead. Strict:
    // any other value rejects the whole file.
    wchar_t mode[16]{};
    if (GetPrivateProfileStringW(L"discovery", L"camera_candidates_mode", L"manual", mode, 16, f) == 0)
    {
        fail(error_text, capacity, L"discovery.camera_candidates_mode missing");
        return false;
    }
    if (std::wcscmp(mode, L"manual") == 0)
    {
        parsed.camera_candidates_auto = false;
    }
    else if (std::wcscmp(mode, L"auto") == 0)
    {
        parsed.camera_candidates_auto = true;
    }
    else
    {
        fail(error_text, capacity, L"discovery.camera_candidates_mode must be manual or auto");
        return false;
    }
    wchar_t buffer[4096]{};
    if (GetPrivateProfileStringW(L"discovery", L"camera_candidates", L"", buffer, 4096, f) != 0)
    {
        wchar_t* ctx{};
        for (wchar_t* token = wcstok_s(buffer, L",; \t\r\n", &ctx); token != nullptr; token = wcstok_s(nullptr, L",; \t\r\n", &ctx))
        {
            wchar_t* end{};
            const unsigned long long v = wcstoull(token, &end, 16);
            if (end == token || *end != L'\0' || v == 0)
            {
                fail(error_text, capacity, L"camera_candidates has an invalid address");
                return false;
            }
            parsed.camera_candidates.push_back(static_cast<std::uintptr_t>(v));
        }
    }
    else if (!parsed.camera_candidates_auto)
    {
        fail(error_text, capacity, L"discovery.camera_candidates missing");
        return false;
    }
    {
        wchar_t flag[16]{};
        if (GetPrivateProfileStringW(L"discovery", L"candidates_absolute", L"0", flag, 16, f) == 0)
        {
            fail(error_text, capacity, L"discovery.candidates_absolute missing");
            return false;
        }
        parsed.camera_candidates_absolute = (std::wcstoul(flag, nullptr, 10) != 0);
    }
    if (parsed.camera_candidates.empty() && !parsed.camera_candidates_auto)
    {
        fail(error_text, capacity, L"camera_candidates empty after parse");
        return false;
    }
    if (!need_bool(L"features", L"third_person", parsed.third_person_enabled) ||
        !need_bool(L"features", L"mouse_look", parsed.mouse_look_enabled) ||
        !need_bool(L"features", L"collision", parsed.collision_enabled) ||
        !need_bool(L"features", L"telemetry", parsed.telemetry_enabled))
    {
        fail(error_text, capacity, L"features section missing/invalid");
        return false;
    }
    if (!need_u32(L"hotkeys", L"toggle", parsed.toggle_key) ||
        !need_u32(L"hotkeys", L"shoulder", parsed.shoulder_key))
    {
        fail(error_text, capacity, L"hotkeys section missing/invalid");
        return false;
    }
    if (!need_bool(L"features", L"culling_fix", parsed.culling_fix_enabled))
    {
        fail(error_text, capacity, L"features.culling_fix missing");
        return false;
    }
    if (parsed.culling_fix_enabled &&
        (!need_offset(L"culling", L"offset", parsed.culling_offset) ||
         !need_float(L"culling", L"distance", parsed.culling_distance)))
    {
        fail(error_text, capacity, L"culling section missing/invalid (required when culling_fix=1)");
        return false;
    }

    // Older profiles allowed a sky-only orbit. Preserve their other settings on upgrade.
    if (std::isfinite(parsed.rig_elevation_min_deg) && std::isfinite(parsed.rig_elevation_max_deg) &&
        std::isfinite(parsed.rig_elevation_deg) && parsed.rig_elevation_min_deg >= -60.0F &&
        parsed.rig_elevation_min_deg <= parsed.rig_elevation_max_deg)
    {
        parsed.rig_elevation_min_deg = std::fmax(minimum_orbit_degrees, parsed.rig_elevation_min_deg);
        parsed.rig_elevation_max_deg = std::fmax(parsed.rig_elevation_min_deg, parsed.rig_elevation_max_deg);
        parsed.rig_elevation_deg = std::clamp(parsed.rig_elevation_deg, parsed.rig_elevation_min_deg, parsed.rig_elevation_max_deg);
    }
    if (!validate_runtime_config(parsed, error_text, capacity))
    {
        return false;
    }
    config = std::move(parsed);
    return true;
}
}
