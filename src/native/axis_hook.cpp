#include "axis_hook.h"
#include "MinHook.h"

#include <atomic>
#include <cmath>
#include <cstdint>

namespace poe2tpc
{
namespace
{
using AxisFn = void(__fastcall*)(void*, float*);
AxisFn g_orig = nullptr;
void* g_target = nullptr;
bool g_installed = false;
bool g_mh_initialized = false;

struct Rotation { float c, s; };
std::atomic<Rotation> g_rotation{Rotation{0.0F, 0.0F}};
std::atomic<unsigned> g_release_samples{};
std::atomic<float> g_walk_trim{};
volatile std::uint32_t g_call_count = 0;
volatile std::uint32_t g_rotated_count = 0;

extern "C" void __fastcall axis_detour(void* player, float* axes)
{
    const auto rotation = g_rotation.load(std::memory_order_relaxed);
    alignas(16) float rotated[4]{};
    if (axes != nullptr && (rotation.c != 0.0F || rotation.s != 0.0F))
    {
        const float x = axes[0], y = axes[1];
        const bool w = (GetAsyncKeyState('W') & 0x8000) != 0;
        const bool a = (GetAsyncKeyState('A') & 0x8000) != 0;
        const bool s = (GetAsyncKeyState('S') & 0x8000) != 0;
        const bool d = (GetAsyncKeyState('D') & 0x8000) != 0;
        const int forward = static_cast<int>(w) - s;
        const int right = static_cast<int>(d) - a;
        const float length = std::hypot(x, y);
        // Native keyboard directions are eight equally spaced vectors of length 180.
        // Leave cursor targets, analog inputs and button-only actions to the game.
        const bool keyboard = std::fabs(length - 180.0F) < 2.0F &&
            (std::fabs(x) < 1.0F || std::fabs(y) < 1.0F || std::fabs(std::fabs(x) - std::fabs(y)) < 1.0F);
        const bool key_down = w || a || s || d;
        static thread_local ULONGLONG last_keyboard{};
        const auto now = GetTickCount64();
        if (keyboard && key_down)
        {
            last_keyboard = now;
            // Rotate the direction the game sampled. Resampling its sign on another
            // clock can turn the last W sample of a rapid reversal into an extra S.
            float nx = x, ny = y;
            if ((w && s) || (a && d))
            {
                nx = static_cast<float>(forward + right);
                ny = static_cast<float>(forward - right);
                const float norm = std::hypot(nx, ny);
                if (norm != 0.0F) { nx *= length / norm; ny *= length / norm; }
            }
            else if (!a && !d && w != s && std::fabs(x-y)<1.0F &&
                     !((GetAsyncKeyState(VK_LBUTTON)|GetAsyncKeyState(VK_RBUTTON))&0x8000))
            {
                const float right = g_walk_trim.load(std::memory_order_relaxed);
                if (right != 0.0F)
                {
                    nx += right * length * 0.70710678F;
                    ny -= right * length * 0.70710678F;
                    const float scale = length / std::hypot(nx, ny);
                    nx *= scale;
                    ny *= scale;
                }
            }
            rotated[0] = std::round(nx * rotation.c - ny * rotation.s);
            rotated[1] = std::round(nx * rotation.s + ny * rotation.c);
            axes = rotated;
            ++g_rotated_count;
        }
        else if (keyboard && !key_down && last_keyboard && now - last_keyboard <= 64 &&
                 !((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON)) & 0x8000))
        {
            // A queued keyboard sample after key-up used to escape rotation and move
            // along the native diagonal. All physical movement keys are now neutral.
            axes = rotated;
            g_release_samples.fetch_add(1, std::memory_order_relaxed);
        }
    }
    ++g_call_count;
    if (g_orig != nullptr)
    {
        g_orig(player, axes);
    }
}

constexpr std::uintptr_t kAxisConsumerRva = 0x2122EA0;
constexpr std::uint8_t kExpectedPrologue[8] = {0x40, 0x57, 0x48, 0x83, 0xEC, 0x50, 0x80, 0xB9};
}

bool axis_hook_install(std::uintptr_t module_base) noexcept
{
    if (g_installed)
    {
        return true;
    }
    if (module_base == 0)
    {
        return false;
    }
    // Pinned-build prologue check (fail closed; MinHook installs the actual trampoline).
    const auto* prologue = reinterpret_cast<const std::uint8_t*>(module_base + kAxisConsumerRva);
    for (std::size_t i = 0; i < sizeof(kExpectedPrologue); ++i)
    {
        if (prologue[i] != kExpectedPrologue[i])
        {
            return false;
        }
    }
    if (MH_Initialize() != MH_OK)
    {
        return false;
    }
    g_mh_initialized = true;
    g_target = reinterpret_cast<void*>(module_base + kAxisConsumerRva);
    if (MH_CreateHook(g_target, reinterpret_cast<void*>(&axis_detour),
                      reinterpret_cast<void**>(&g_orig)) != MH_OK)
    {
        MH_Uninitialize();
        g_mh_initialized = false;
        return false;
    }
    if (MH_EnableHook(g_target) != MH_OK)
    {
        MH_RemoveHook(g_target);
        MH_Uninitialize();
        g_mh_initialized = false;
        g_target = nullptr;
        return false;
    }
    g_installed = true;
    g_rotation.store({0.0F, 0.0F}, std::memory_order_relaxed);
    return true;
}

void axis_hook_uninstall() noexcept
{
    if (g_installed && g_target != nullptr)
    {
        MH_DisableHook(g_target);
        MH_RemoveHook(g_target);
    }
    if (g_mh_initialized)
    {
        MH_Uninitialize();
        g_mh_initialized = false;
    }
    g_installed = false;
    g_target = nullptr;
    g_orig = nullptr;
}

void axis_hook_set_rotation(float cos_delta, float sin_delta, bool enabled) noexcept
{
    if (enabled && std::isfinite(cos_delta) && std::isfinite(sin_delta))
    {
        g_rotation.store({cos_delta, sin_delta}, std::memory_order_relaxed);
    }
    else
    {
        g_rotation.store({0.0F, 0.0F}, std::memory_order_relaxed);
    }
}

bool axis_hook_installed() noexcept
{
    return g_installed;
}
unsigned axis_release_samples() noexcept { return g_release_samples.load(std::memory_order_relaxed); }
void axis_set_walk_trim(float right) noexcept { g_walk_trim.store(right,std::memory_order_relaxed); }
}
