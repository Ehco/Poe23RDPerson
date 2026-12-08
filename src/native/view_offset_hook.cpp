#include "view_offset_hook.h"
#include "camera_pose_history.h"
#include "shoulder_aim.h"

#include "MinHook.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>

namespace poe2tpc
{
std::atomic<float> g_shoulder{0.0F};  // v88.8: set by the pump, read by the detour

namespace
{
constexpr std::uintptr_t kViewBuilderRva = 0x11B4C40;

using ViewBuilderFn = void*(__fastcall*)(void* out_view, float* eye, float* target, void* up);

ViewBuilderFn g_orig{};
std::atomic<bool> g_active{false};
std::atomic<float> g_ahead{0.0F};
std::atomic<float> g_up{0.0F};
CameraPoseHistory g_poses;
SRWLOCK g_pose_lock = SRWLOCK_INIT;
std::atomic<bool> g_installed{false};
std::atomic<bool> g_roll_fix{false};   // v90: override the engine up vector (screen tilt fix)
std::atomic<float> g_dbg_upx{0.0F};    // v90: last `up` vector the engine passed
std::atomic<float> g_dbg_upy{0.0F};
std::atomic<float> g_dbg_upz{0.0F};
std::atomic<bool> g_eye_fix{true};     // v90: override the builder's eye with our smoothed path
std::atomic<float> g_fwd_x{-1.0F};     // v90: camera forward (world XY, unit)
std::atomic<float> g_fwd_y{0.0F};
std::atomic<float> g_right_x{0.0F};    // v90: camera right (world XY, unit)
std::atomic<float> g_right_y{-1.0F};
std::atomic<bool> g_view_fwd_valid{false}; // v90: final rendered view forward
std::atomic<unsigned> g_player_views{}, g_other_views{};
std::atomic<float> g_last_gap{};
std::atomic<float> g_view_fwd_x{-1.0F};
std::atomic<float> g_view_fwd_y{0.0F};
std::uintptr_t g_target_addr{};

static void (*g_depth_step)(unsigned) noexcept = nullptr;

void* __fastcall view_builder_detour(void* out_view, float* eye, float* target, void* up)
{
    if (g_depth_step != nullptr)
    {
        g_depth_step(4);
    }
    if (!g_active.load(std::memory_order_relaxed) || eye == nullptr || target == nullptr)
    {
        return g_orig(out_view, eye, target, up);
    }

    const bool interpolate = g_eye_fix.load(std::memory_order_relaxed);
    const auto now = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    CameraPose pose{};
    AcquireSRWLockShared(&g_pose_lock);
    const bool valid = g_poses.read(now, interpolate, pose);
    ReleaseSRWLockShared(&g_pose_lock);
    if (!valid) { return g_orig(out_view, eye, target, up); }

    const float gap = std::hypot(target[0] - pose.player[0], target[1] - pose.player[1]);
    g_last_gap.store(gap, std::memory_order_relaxed);
    if (!std::isfinite(gap) || gap > 480.0F)
    {
        // This builder is shared. A view aimed elsewhere (transition, preview,
        // secondary camera) must keep its own eye, target and up vector.
        g_other_views.fetch_add(1, std::memory_order_relaxed);
        return g_orig(out_view, eye, target, up);
    }
    g_player_views.fetch_add(1, std::memory_order_relaxed);

    // The builder consumes three floats from each input. Its caller can reuse
    // those inputs for another pass. Apply framing only to this invocation.
    alignas(16) float view_eye[4] = {eye[0], eye[1], eye[2]};
    alignas(16) float view_target[4] = {pose.player[0], pose.player[1], pose.player[2]};
    if (interpolate)
    {
        for (int i = 0; i < 3; ++i) { view_eye[i] = pose.eye[i]; }
    }
    alignas(16) float vertical[4] = {0.0F, 0.0F, -1.0F};
    if (up != nullptr)
    {
        const auto* original_up = static_cast<const float*>(up);
        g_dbg_upx.store(original_up[0], std::memory_order_relaxed);
        g_dbg_upy.store(original_up[1], std::memory_order_relaxed);
        g_dbg_upz.store(original_up[2], std::memory_order_relaxed);
        if (g_roll_fix.load(std::memory_order_relaxed)) { up = vertical; }
    }

    const float dx = view_target[0] - view_eye[0];
    const float dy = view_target[1] - view_eye[1];
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len > 1e-4F && std::isfinite(len))
    {
        frame_shoulder_view(view_eye, pose.player.data(), pose.framing, view_target);
        const float vx = view_eye[0] - view_target[0];
        const float vy = view_eye[1] - view_target[1];
        const float length = std::sqrt(vx * vx + vy * vy);
        if (length > 1e-6F && std::isfinite(length))
        {
            g_view_fwd_x.store(vx / length, std::memory_order_relaxed);
            g_view_fwd_y.store(vy / length, std::memory_order_relaxed);
            g_view_fwd_valid.store(true, std::memory_order_relaxed);
        }
    }
    return g_orig(out_view, view_eye, view_target, up);
}
}

bool view_offset_hook_install(std::uintptr_t module_base) noexcept
{
    if (g_installed.load(std::memory_order_relaxed))
    {
        return true;
    }
    void* target = reinterpret_cast<void*>(module_base + kViewBuilderRva);
    if (MH_CreateHook(target, reinterpret_cast<void*>(&view_builder_detour),
                      reinterpret_cast<void**>(&g_orig)) != MH_OK)
    {
        return false;
    }
    if (MH_EnableHook(target) != MH_OK)
    {
        return false;
    }
    g_target_addr = module_base + kViewBuilderRva;
    g_installed.store(true, std::memory_order_relaxed);
    return true;
}

void view_offset_hook_uninstall() noexcept
{
    if (!g_installed.load(std::memory_order_relaxed))
    {
        return;
    }
    MH_DisableHook(reinterpret_cast<void*>(g_target_addr));
    MH_RemoveHook(reinterpret_cast<void*>(g_target_addr));
    g_installed.store(false, std::memory_order_relaxed);
}

void view_offset_hook_set_depth_step(void (*fn)(unsigned) noexcept)
{
    g_depth_step = fn;
}

void view_offset_hook_set(bool active, float ahead, float up) noexcept
{
    g_ahead.store(ahead, std::memory_order_relaxed);
    g_up.store(up, std::memory_order_relaxed);
    g_active.store(active, std::memory_order_relaxed);
    if (!active) { g_view_fwd_valid.store(false, std::memory_order_relaxed); }
}

void view_offset_hook_set_pose(std::int64_t time, bool valid, bool reset,
                               const float eye[3], const float player[3], const CameraFraming& framing) noexcept
{
    AcquireSRWLockExclusive(&g_pose_lock);
    if (valid && std::isfinite(eye[0]) && std::isfinite(eye[1]) && std::isfinite(eye[2]) &&
        std::isfinite(player[0]) && std::isfinite(player[1]) && std::isfinite(player[2]))
    {
        g_poses.push(time, {{eye[0], eye[1], eye[2]}, {player[0], player[1], player[2]}, framing}, reset);
    }
    else { g_poses.clear(); }
    ReleaseSRWLockExclusive(&g_pose_lock);
}

// v90 roll fix: force the view-builder's up vector to world-vertical in third
// person (kills the isometric screen tilt). Also exposes the engine's up args
// for diagnosis.
void view_offset_hook_set_rollfix(bool on) noexcept
{
    g_roll_fix.store(on, std::memory_order_relaxed);
}

void view_offset_hook_up_vector(float& x, float& y, float& z) noexcept
{
    x = g_dbg_upx.load(std::memory_order_relaxed);
    y = g_dbg_upy.load(std::memory_order_relaxed);
    z = g_dbg_upz.load(std::memory_order_relaxed);
}

void view_offset_hook_set_eyefix(bool on) noexcept
{
    g_eye_fix.store(on, std::memory_order_relaxed);
}

// v90 drift fix: the pump publishes the exact camera forward/right axes the
// eye shift used; the detour shifts the look point with the same vectors.
void view_offset_hook_set_axes(float fx, float fy, float rx, float ry) noexcept
{
    g_fwd_x.store(fx, std::memory_order_relaxed);
    g_fwd_y.store(fy, std::memory_order_relaxed);
    g_right_x.store(rx, std::memory_order_relaxed);
    g_right_y.store(ry, std::memory_order_relaxed);
}

// v90 drift fix: the detour publishes the final rendered view forward here.
bool view_offset_hook_view_fwd(float& x, float& y) noexcept
{
    if (!g_view_fwd_valid.load(std::memory_order_relaxed))
    {
        return false;
    }
    x = g_view_fwd_x.load(std::memory_order_relaxed);
    y = g_view_fwd_y.load(std::memory_order_relaxed);
    return std::isfinite(x) && std::isfinite(y);
}

bool view_offset_hook_installed() noexcept
{
    return g_installed.load(std::memory_order_relaxed);
}

ViewPassCounts view_offset_hook_pass_counts() noexcept
{
    return {g_player_views.load(std::memory_order_relaxed),
            g_other_views.load(std::memory_order_relaxed),
            g_last_gap.load(std::memory_order_relaxed)};
}
}
