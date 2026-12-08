#pragma once
#include <cstdint>

namespace poe2tpc
{
// Movement input axis detour on FUN_142122EA0 (RVA 0x2122EA0, pinned 0.5.5h).
// Install once at runtime init; rotation is (cos,sin) of the yaw delta between the rig camera
// view and the native 45-degree view. Identity when disabled/native.
[[nodiscard]] bool axis_hook_install(std::uintptr_t module_base) noexcept;
void axis_hook_uninstall() noexcept;
void axis_hook_set_rotation(float cos_delta, float sin_delta, bool enabled) noexcept;
[[nodiscard]] bool axis_hook_installed() noexcept;
[[nodiscard]] unsigned axis_release_samples() noexcept;
void axis_set_walk_trim(float right) noexcept;
}
