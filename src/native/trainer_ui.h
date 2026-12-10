#pragma once

// v88 trainer UI: an in-game Win32 panel (F10) with a slider per camera knob plus a
// live read-out of the camera-object addresses the mod reads/writes. Everything the
// panel touches is a plain global/config field the pump already consumes per tick,
// so sliders apply live without a config reload or a restart.

#include <windows.h>
#include <cstdint>

namespace poe2tpc
{
namespace trainer_ui
{
bool take_view_switch() noexcept;
// Create/show/hide the trainer window. `client_w/client_h` position it inside the
// game client rect. Returns the open state after the toggle.
bool toggle(std::uintptr_t game_hwnd, int client_w, int client_h) noexcept;
bool open() noexcept;
// v88.6 lock column: a locked knob is not resynced from live state and is not
// overwritten by presets / mouse orbit / auto-swing (drag still writes it).
bool knob_locked(int id) noexcept;
// v88.7 persistence: lock set mask (bit i = knob table index i locked).
void set_lock_mask(std::uint32_t mask) noexcept;
std::uint32_t lock_mask() noexcept;
HWND hwnd() noexcept;

// Per-tick maintenance: trackbar-driven writes happen in the window proc; this
// refreshes the address read-out on a slow cadence and re-syncs slider positions
// when a preset hotkey moved a value underneath the panel. `third_person` paints
// the status chip in the title bar.
void tick(float cam_view_yaw, float cam_view_elev, bool third_person, float uphill_grade, float ground_offset) noexcept;
}
}
