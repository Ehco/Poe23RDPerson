#pragma once

#include <cstdint>

namespace poe2tpc
{
// v90 cursor-visibility hook: the engine's SetCursorVisibility (FUN_14174B8A0,
// RVA 0x174B8A0 on 0.5.5h) writes ctx+0x38 AND calls ShowCursor — the engine
// re-shows the cursor from its own handlers, so a pump-side byte write always
// loses the race. Forcing the flag inside the function itself wins it.
// Also IAT-hooks user32!ShowCursor and user32!SetCursor so the engine's direct
// calls obey the same mode (0 = normal, 1 = force-hide, 2 = force arrow).
bool cursor_vis_hook_install(std::uintptr_t module_base) noexcept;
void cursor_vis_hook_uninstall() noexcept;
void cursor_vis_hook_set_force(bool force_hidden) noexcept;
void cursor_vis_hook_set_mode(int mode) noexcept;
// v90: pin every SetCursorPos (the engine's included) to this point in mode 1.
void cursor_vis_hook_set_pin(bool on, int x, int y) noexcept;
bool cursor_vis_hook_installed() noexcept;
}
