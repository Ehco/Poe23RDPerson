#pragma once

#include "shoulder_aim.h"
#include <atomic>
#include <cstdint>

namespace poe2tpc
{
// Engine view-builder detour (FUN_1411b4c40, RVA 0x11B4C40 on 0.5.5h). The function is
// called with (out_view, eye, target, up); shifting the target forwards along the camera's
// horizontal look direction raises the aim point without moving the eye, which places the
// character lower in frame exactly like the reference third-person camera.
// v88.8 over-the-shoulder lateral shift applied inside the detour.
extern std::atomic<float> g_shoulder;

bool view_offset_hook_install(std::uintptr_t module_base) noexcept;
void view_offset_hook_uninstall() noexcept;
void view_offset_hook_set(bool active, float ahead, float up) noexcept;
void view_offset_hook_set_pose(std::int64_t time, bool valid, bool reset,
                               const float eye[3], const float player[3], const CameraFraming& framing) noexcept;
// Render-thread depth-arm step: the view builder runs on the thread that owns the
// D3D12 objects, so discovery work parked here keeps driver calls on the right
// thread (the pump thread's calls faulted inside the NVIDIA driver).
void view_offset_hook_set_depth_step(void (*fn)(unsigned) noexcept);
bool view_offset_hook_installed() noexcept;
// v90 roll fix: force the view-builder's up to world-vertical in third person,
// and expose the engine's own up argument for diagnosis.
void view_offset_hook_set_rollfix(bool on) noexcept;
void view_offset_hook_up_vector(float& x, float& y, float& z) noexcept;
void view_offset_hook_set_eyefix(bool on) noexcept;
// v90 drift fix: publish the exact camera forward/right axes (unit, world XY).
void view_offset_hook_set_axes(float fx, float fy, float rx, float ry) noexcept;
// v90 drift fix: the detour's final rendered view forward (unit, world XY).
bool view_offset_hook_view_fwd(float& x, float& y) noexcept;
struct ViewPassCounts { unsigned near_player, distant; float target_xy_gap; };
ViewPassCounts view_offset_hook_pass_counts() noexcept;
}
