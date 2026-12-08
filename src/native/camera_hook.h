#pragma once

#include <cstddef>
#include <cstdint>

namespace poe2tpc
{
// In-process camera installer hook (poe2tpc_runtime.dll runs inside the game).
//
// v4: the engine recomputes raw_view/raw_basis every frame and installs them through
// a shared installer. We prepend a stub (14-byte absolute jump) that per call:
//   1. stashes the engine's raw inputs into the slot region (engine truth this frame,
//      for the runtime's validation gate and telemetry);
//   2. applies the runtime's delta live to the raw buffers (v3-proven live semantics:
//      delta is player-position-independent, so runtime updates once per tick stay
//      exact every installer call).
// Fail closed: delta stays (0,0,0) - native camera - until the runtime validates the
// stashed inputs and sets it. Prologue byte mismatch, allocation failure, or patch
// failure leave the game untouched. Uninstall restores the original bytes exactly.

// Module-relative RVA of the camera installer for the pinned build.
constexpr std::uintptr_t kCameraInstallerRva = 0x11B2FD0;

// The engine's fixed view axis (unit vector, world space). The native camera sits
// player_pos - kNativeCameraDistance * axis and looks along axis.
constexpr float kCameraViewAxis[3] = {0.4665306f, 0.4665306f, 0.7514641f};
constexpr float kNativeCameraDistance = 150.0F;
// v17: the caller's raw distance input (installer [rsp+0x1B0]) maps to world distance
// by the engine constant 0.0133333 (installer 0x11b3249: mulss raw, [rip+0x246f6ab];
// raw 11250 * 0.0133333 = 150 = native camera distance, capstone-verified).
constexpr float kRawZoomScale = 1.0F / 75.0F; // = 0.0133333, the engine's own constant

// Slot layout inside the RWX region base:
//   0x000..0x09F reserved (virtual-camera matrices live here when wholesale
//   replacement replaces live delta)
//   0x0A0 in_view[16]     stash of the engine's raw_view (this frame)
//   0x0E0 in_basis[16]    stash of the engine's raw_basis (this frame; row 3 =
//                         camera world position)
//   0x120 in_pos1[4]      stash of the engine's pos1 vector
//   0x130 in_pos2[4]      stash of the engine's pos2 vector
//   0x140 delta[4]        live displacement (0,0,0,0) = native camera (vec4; w is
//                         always 0 - SSE vector add)
//   0x150 yaw (f32), 0x154 pitch (f32)  telemetry
constexpr std::uintptr_t kSlotInView = 0x0A0;
constexpr std::uintptr_t kSlotInBasis = 0x0E0;
constexpr std::uintptr_t kSlotInPos1 = 0x120;
constexpr std::uintptr_t kSlotInPos2 = 0x130;
constexpr std::uintptr_t kSlotDelta = 0x140;
constexpr std::uintptr_t kSlotYaw = 0x150;
constexpr std::uintptr_t kSlotPitch = 0x154;

// Validates the installer prologue bytes at module_base+kCameraInstallerRva and
// installs the hook. Returns false (game untouched) on any mismatch or failure.
bool camera_hook_install(std::uintptr_t module_base) noexcept;
bool camera_hook_install_caller(std::uintptr_t module_base) noexcept;
void camera_hook_uninstall_caller() noexcept;
const unsigned char* camera_hook_slot_base_ptr() noexcept;
void poe2tpc_trace(const char* what) noexcept;
void poe2tpc_trace_set(void (*fn)(const char*) noexcept) noexcept;
extern std::uint32_t g_hook_call_site_rva;

// Reads the per-frame engine inputs stashed by the stub. Returns false if the hook is
// not live. The data is written by the game thread while the runtime pump reads it
// (torn reads possible - validate everything).
bool camera_hook_snapshot(float* in_view, float* in_basis, float* in_pos1, float* in_pos2) noexcept;

// Writes the live displacement. delta = 0 (native camera) until the runtime validates.
void camera_hook_set_delta(const float delta[3]) noexcept;

// Virtual camera (P3 orbit): the runtime rotates the stashed engine rows into
// out_view/out_basis (12 floats each, rows 0..2) and computes
// delta = axis_e*d_e - axis_v*d_v; the stub applies rows live (axis_valid gate)
// and displaces row3/pos with delta. Arming: axis_valid=1 once all three are
// written; camera_hook_set_delta clears it (native fallback / fail-closed).
void camera_hook_set_vcam(const float* out_view, const float* out_basis, const float* delta) noexcept;
// v23 debug bytes at region+0x1F0/+0x1F1: host probes read the tick gates live.
void camera_hook_set_debug(int rot_ok, int vcam_ok) noexcept;
void camera_hook_set_dbasis(int on) noexcept;
void camera_hook_set_dbg_ptr(void* ptr) noexcept;
void* camera_hook_slot_base() noexcept;
bool camera_hook_alloc_slot() noexcept;
void camera_hook_set_diag(unsigned long long a, unsigned long long b, unsigned long long c, unsigned long long d) noexcept;
bool camera_hook_zoom_clamp(int on) noexcept;
bool camera_hook_scan_zoom_clamp(std::uintptr_t module_base) noexcept;
bool camera_hook_vcam_active() noexcept;

// Telemetry: current runtime yaw/pitch (informational only).
void camera_hook_set_angles(float yaw, float pitch) noexcept;

// v17 engine distance override: value written into the CALLER's raw camera-distance
// slot ([rsp+0x1B0] at installer entry; engine computes zoom = raw * 0.0133333,
// floor 1.0). raw_tp = 0 => caller value untouched (native camera). Engine-legal:
// this is the engine's own zoom channel, the same one scroll uses.
void camera_hook_set_raw_tp(float raw_tp) noexcept;

// True when the hook is live.
bool camera_hook_installed() noexcept;

// Restores the original prologue and releases the stub region.
void camera_hook_uninstall() noexcept;

namespace hook_detail
{
// Byte-assembly of the stub (unit-testable). Writes the stub to `out` (capacity
// >= 512 required) and returns its length, or 0 if the capacity is insufficient.
std::size_t build_stub(std::uint8_t* out, std::size_t capacity, std::uint64_t slot_addr, std::uint64_t landing) noexcept;

// Original installer prologue (23 bytes), for validation/restore.
const std::uint8_t* camera_hook_prologue() noexcept;
} // namespace hook_detail
} // namespace poe2tpc
