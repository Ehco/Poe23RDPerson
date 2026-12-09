#pragma once

#include "camera_collision_model.h"
#include "camera_memory_model.h"
#include "mouse_look_model.h"
#include "profile_switch_model.h"
#include "world_witness.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace poe2tpc
{
// Strict settings file (GrimAction rule 5): every section/key listed below is REQUIRED,
// unknown keys, duplicate keys, or out-of-range values reject the whole file.
struct RuntimeConfig
{
    // Camera field layout (offsets into the camera object, 4-byte aligned, non-aliasing).
    CameraLayout layout{};

    ThirdPersonProfile third_person{};
    float shoulder_offset{0.8F}; // perpendicular offset magnitude for the shoulder cycle
    MouseLookSettings mouse{};
    bool alt_cursor_toggle{false}; // optional preference; existing profiles keep hold-to-release
    CollisionSettings collision{};

    // Virtual zoom: the engine's own distance drives targeting reach, so we hold a fixed
    // engine distance for reach and draw the camera at a separate visual distance.
    float virtual_zoom_engine_distance{30.0F};
    float virtual_zoom_min{6.0F};
    float virtual_zoom_max{30.0F};
    float zoom_ratio{1.14F};

    // Discovery: candidate camera addresses the runtime may scan (comma-separated hex),
    // and the value window that identifies a live camera (distance, pitch radians).
    // camera_candidates_auto selects where candidates come from: false (manual, the
    // default) trusts only the configured camera_candidates list; true (auto) lets the
    // CameraScanner enumerate process memory itself, and camera_candidates may be empty.
    bool camera_candidates_auto = false;
    std::vector<std::uintptr_t> camera_candidates{};
    bool camera_candidates_absolute = false;
    float distance_min{1.0F};
    float distance_max{200.0F};
    float pitch_radian_min{-0.5F};
    float pitch_radian_max{1.57F};

    // Feature gates.
    bool third_person_enabled{true};
    // v29 over-the-shoulder experiment gates (all optional in the ini):
    // vcam_rows  = rotate the stashed view rows (orbit/pitch);
    // vcam_pitch_deg = boom-axis tilt below the engine iso elevation;
    // vcam_dpos  = apply the position delta (player + boom*w);
    // vcam_dbasis= apply the delta to the basis row3 as well (frustum source).
    bool vcam_rows{false};
    float vcam_pitch_deg{34.0F};
    bool vcam_dpos{true};
    bool vcam_dbasis{true};
    bool vcam_store{true};
    bool vcam_lookat{false};
    bool vcam_full{false};
    float character_height{120.0F}; // world units; rig knobs are in character heights
    bool discovery_motion{true};   // v49: publish full (E',V') snapshot slots for the stub
    bool zoom_clamp{true};
    // v39 steadycam + presets
    float orbit_smooth{0.25F};
    bool orbit_reclaim{true};
    bool eye_over{true};
    bool arg_over{false};
    std::uint32_t preset1_key{0x74};
    std::uint32_t preset2_key{0x75};
    std::uint32_t preset3_key{0x76};
    float preset1_dist{700.0F}, preset1_pitch{0.40F}, preset1_yaw{0.0F};
    float preset1_ahead{0.0F}, preset1_up{0.0F}, preset1_orbit{0.0F};
    float preset2_dist{1100.0F}, preset2_pitch{0.25F}, preset2_yaw{0.0F};
    float preset2_ahead{0.0F}, preset2_up{0.0F}, preset2_orbit{0.0F};
    float preset3_dist{450.0F}, preset3_pitch{0.55F}, preset3_yaw{0.0F};
    float preset3_ahead{0.0F}, preset3_up{0.0F}, preset3_orbit{0.0F};
    bool use_hook{true};
    bool mouse_look_enabled{true};

    // Rig orbit (v77, 0.5.5h): the installer camera object carries a writable
    // camera-offset vector at +0x3A8/+0x3AC/+0x3B0 (A triplet). The engine
    // rebuilds the view AND frustum from it every frame, so writing it is an
    // engine-legal third-person orbit (no stub, no flicker). The runtime resolves
    // the camera object through the pinned GameState chain and drives the offset
    // with the mouse (yaw = orbit angle, pitch = elevation). Native A is captured
    // on entry and restored on exit/F8-off.
    bool rig_enabled{false};
    bool rig_use_chain{true};
    float rig_radius{1074.0F};              // world units, camera distance from follow point
    float rig_elevation_deg{22.0F};         // v89 gimbal pitch: + = camera above pivot (view down), - = below (view up)
    float rig_yaw_deg{-45.0F};              // initial orbit azimuth (world XY)
    float rig_elevation_min_deg{-55.0F};    // v89: soulslike pitch floor (look up)
    float rig_elevation_max_deg{48.0F};     // v89: soulslike pitch ceiling (look down, never top-down)
    float rig_lookup_floor{120.0F};         // v89: eye may descend this far below the follow plane (look-up dip)
    bool rig_mouse_orbit{true};
    bool rig_auto_swing{false};             // optional F9 movement-follow mode
    bool rig_auto_enter{true};              // enter third person when the camera validates
    float rig_swing_rate{0.08F};            // per-tick lerp toward the movement-behind yaw
    float rig_shoulder_offset{180.0F};      // v81: camera aim offset along camera-right (OTS, world units)
    float rig_follow_lag{0.06F};            // v88.8: eye smoothing per tick (0 = instant, 0.5 = very laggy)
    // v89 soulslike damping: frame-rate independent exponential decay lambdas (1/second).
    // damp_rot = rotation (mouse aim) catch-up; damp_xz = eye horizontal; damp_y = eye
    // vertical. 0 restores the legacy per-tick lerps (smooth / follow_lag).
    float rig_damp_rot{22.0F};
    float rig_damp_xz{16.0F};
    float rig_damp_y{8.0F};
    // v89 velocity kick: the boom extends up to kick_max world units as the player's
    // horizontal speed rises from kick_v0 to kick_v1 (player-entity velocity units).
    // kick_fov: experimental zoom-channel FOV kick fraction at full speed, 0 = off.
    float rig_kick_max{0.0F};
    float rig_kick_v0{2.0F};
    float rig_kick_v1{8.0F};
    float rig_kick_fov{0.0F};
    float rig_reticle_style{0.0F};          // v88.8: 0 chevron 1 diamond 2 cross 3 dot 4 ring 5 triangle
    float rig_reticle_colour{0.0F};         // v88.8: palette index, 0 = white
    float rig_strafe_face{0.0F};            // v88.8: 1 = cursor follows move dir; 0 = cursor locked to reticle
    float rig_reticle_x{0.5F};              // v81: reticle/cursor x fraction (must match the cursor warp)
    float rig_reticle_y{0.5F};              // v81: reticle/cursor y fraction (must match the cursor warp)
    float rig_target_ahead{0.0F};           // v82: view-builder target shift along camera forward (world units)
    float rig_target_up{0.0F};              // v82: view-builder target shift up (world units)
    float rig_orbit_height{0.0F};           // v85: orbit pivot raised above the follow point (world units)
    bool rig_invert_mouse_x{true};           // v85: mouse-right turns the camera/character right
    bool rig_invert_mouse_y{true};           // v88: mouse-up/down inverted (mouse-up looks down)
    bool rig_reticle_lock{false};            // v88.2: pin the aim point to the ground plane (off: felt wrong)
    bool rig_hold_unfocused{true};           // v88.3: keep third person while the game is unfocused
    bool rig_reticle_follow{false};          // v88.4: reticle/cursor locked next to the player (off: felt wrong)
    bool rig_reticle_warp_cursor{true};      // v88.5: warp the OS cursor to the locked reticle
    bool rig_follow_player{true};            // v88.7: anchor the rig follow point to the player (anti-strafe-jitter)
    float rig_strafe_smooth{1.0F};           // v90: velocity dead-reckoning on the player anchor (1 = on, 0 = raw)
    float rig_strafe_a{1.0F};                // v90: A-reference mode: 0 engine follow, 1 raw player (default), 2 estimator
    float rig_move_offset_deg{0.0F};         // v90: extra rotation on the movement axis (tunes residual drift)
    bool rig_roll_fix{false};               // v90: force world-vertical up in third person (screen-tilt fix)
    bool rig_eye_fix{true};                 // v90: override the view-builder eye with the damped path (strafe-jitter fix)
    int rig_reticle_off_x{0};                // pixel offset of the locked reticle
    int rig_reticle_off_y{0};
    std::uintptr_t rig_offset_x{0x3A8};
    std::uintptr_t rig_offset_y{0x3AC};
    std::uintptr_t rig_offset_z{0x3B0};
    std::uint32_t rig_chain_game_state_rva{0x45EF380}; // pinned 0.5.5h GameState global
    std::uintptr_t rig_chain_camera_offset{0xA0};      // WorldData + 0xA0 on this build
    bool rig_move_with_camera{true};                   // rotate movement input axes with camera yaw
    float rig_smooth{0.35F};                           // displayed yaw/elevation lerp (0,1]
    float rig_ground_margin{120.0F};                   // camera height above follow point floor
    bool rig_reticle{true};                            // center diamond overlay in third person
    // v87 depth-buffer spring arm (see depth_arm.h): probe the backbuffer depth around
    // the character and let CollisionModel pull the boom in when geometry occludes.
    float rig_collision_margin{80.0F};                 // blocked when geometry is this much closer than the character
    float rig_collision_min_radius{140.0F};            // boom floor while collision is active
    std::uint32_t rig_collision_probe_every{4};        // probe depth every N ticks
    float rig_collision_probe_fx{0.5F};                // character screen-x fraction for the depth probe
    float rig_collision_probe_fy{0.55F};               // character screen-y fraction for the depth probe
    float rig_collision_near{200.0F};                  // engine near plane (depth decode)
    float rig_collision_far{5000.0F};                  // engine far plane (depth decode)
    bool collision_enabled{false}; // requires a level query; off until one is validated
    bool telemetry_enabled{true};

    // Culling fix: while third person is active, the camera's terrain/prop culling distance
    // (field at culling_offset) is raised so the pulled-back view is not cut off ahead of the
    // player; the preimage byte is restored on exit. The culling section is optional, so the
    // default offset must itself pass validation whenever the fix is enabled by default.
    bool culling_fix_enabled{true};
    bool can_set_culling_distance() const noexcept
    {
        // The legacy distance belongs to another camera layout. On the 0.5.5h
        // orbit rig this slot varies with world position and can be negative.
        return culling_fix_enabled && !rig_enabled;
    }
    std::uintptr_t culling_offset{0x40};
    float culling_distance{120.0F};

    // WorldData witness (PoEformance workbench logic, 0.5.5 schema): the game's own
    // camera block — eight frustum corners, six clipping planes and the
    // world-to-screen matrix — lives in WorldData, which the pinned GameState chain
    // already resolves (the rig camera hangs off the very same WorldData). Once per
    // camera generation the runtime reads that block and runs the workbench's four
    // invariants: unit plane normals, every corner on at least three planes, the
    // followed point inside all six, and the corners landing on the NDC edges
    // through the matrix. Read-only; a disagreement is the drift alarm — two
    // descriptions of one camera no longer agreeing. Results go to the trace log
    // and the Poe2TpcDbgCam export (out[44..49]).
    bool witness_enabled{true};
    std::uint32_t witness_chain_game_state_rva{0x45EF380}; // same pinned 0.5.5h global the rig uses
    std::uintptr_t witness_worlddata_offset{0x368};        // InGameState -> WorldData
    std::uintptr_t witness_corners_offset{0xAC};           // FrustumCorners: 8 x vec3, world units
    std::uintptr_t witness_planes_offset{0x10C};           // FrustumPlanes: 6 x (unit inward normal + d)
    std::uintptr_t witness_plane_stride{0x10};
    std::uintptr_t witness_matrix_offset{0x1A0};           // W2SMatrix, column-major
    float terrain_distance{19800.0F};
    float decoration_level{5.0F}; // launcher scenery preset, 0 = game, 5 = 15 extra tiles
    std::uint32_t swap_shoulder_key{0x73}; // F4

    // F8/F9 hotkeys (virtual-key codes).
    std::uint32_t toggle_key{0x77}; // VK_F8
    std::uint32_t shoulder_key{0x78}; // VK_F9
    std::uint32_t trainer_key{0x79};  // VK_F10: open/close the trainer UI
};

// Parses and validates. On success returns true and fills config; on failure returns false
// and writes a human-readable reason (or empty) to error_text.
bool load_runtime_config(const wchar_t* path, RuntimeConfig& config, wchar_t* error_text, std::uint32_t capacity) noexcept;

// Validates in-memory. Returns true when every value is in range and feature dependencies
// hold (mouse look requires third person; collision requires a camera candidate list).
bool validate_runtime_config(const RuntimeConfig& config, wchar_t* error_text, std::uint32_t capacity) noexcept;
}
