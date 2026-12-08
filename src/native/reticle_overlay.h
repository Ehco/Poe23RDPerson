#pragma once

namespace poe2tpc
{
// Small click-through diamond reticle layered over the game client's aim point.
// aim_x/aim_y are fractions of the client width/height (the SAME values the runtime feeds
// to MouseLookModel for the cursor warp, so the cursor, reticle and character facing agree).
// Created lazily on the pump thread; call update every tick with the current game HWND and
// visibility. Failures are silent (the camera still works).
void reticle_update(void* game_window, bool visible, float aim_x, float aim_y) noexcept;
// v88.8: swap the reticle shape/colour at runtime (style: chevron, diamond, cross,
// dot, circle, triangle; colour indexes the palette). Silent when the overlay is down.
void reticle_set_style(int style, int colour) noexcept;
void reticle_destroy() noexcept;
}
