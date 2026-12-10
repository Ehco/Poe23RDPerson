# Poe2Tpc rig orbit — engine-legal third-person camera

Build: Path of Exile 2 Steam **0.5.5h** (`PathOfExileSteam.exe`, 78,442,840 bytes, SHA-256 of
the engine exe `dfc10ef7e4e4411df7418779c5467d804def225e80814be6ee88f96cbd10dcca`;
launcher stub `bfae877a…`). Runtime: `poe2tpc_runtime_v79.dll`.

This is the channel that finally produces a real third-person view **without a stub, a code
patch, or a per-frame delta fight**. The camera offset lives in the installer camera object
and the engine itself rebuilds the view and the frustum from it every frame.

## The camera object chain

```
module_base + 0x45EF380   -> GameState*
[GameState* + 0x18]       -> camera list pointer (csl)
[csl - 0x10]              -> inner game state (igs)
[igs + 0x368]             -> WorldData*
WorldData + 0xA0          -> installer camera object (rcx)
```

Reads are SEH-guarded and fail closed. `WorldData + 0x98` (the immo-poe `CameraStructure`
offset) is **8 bytes before** the installer camera object on this build: reading there shows
every friend field map offset shifted by +8. `WorldData + 0xA0` aligns exactly with the
friend field map (`0x3A8=-1000`, `0x3AC=-1000`, `0x3B0=-1610.75`, `0x3C0=0.5236`, `0x3CC=1`).
Verified live 2026-12-05.

## The A triplet (the camera offset)

At the camera object:

| Offset | Meaning | Native value |
|---|---|---|
| `+0x3A8` | A_x | −1000.0 |
| `+0x3AC` | A_y | −1000.0 |
| `+0x3B0` | A_z | −1610.75 |
| `+0x3B4/+0x3B8/+0x3BC` | B triplet | mirrors A; engine-derived |
| `+0x3D8/+0x3DC/+0x3E0` | follow position (player/focus) | engine output |
| `+0x3C0..+0x3CC` | orientation pack (0.5236, 0, 0, 1) | unchanged |

Relationship (live measured):

```
follow = eye - A
A = eye - follow
```

Native: eye = (4661.09, 2802.39, −1610.75), follow = (5661.09, 3802.39, 0.0),
A = (−1000, −1000, −1610.75). The camera radius is |A| = 2143 units (engine native boom).

The engine recomputes the view matrix at `+0x200` and the six frustum planes from A each frame;
writing A is an **engine-legal** camera position move. No row stores, no installer stub, no
delta echo; render and cull stay consistent. The B triplet and the 0x3D8 follow position follow
automatically (B mirrors A).

## Orbit math

Treat the camera as a sphere around the follow point:

```
A_x = radius * cos(elevation) * cos(yaw)
A_y = radius * cos(elevation) * sin(yaw)
A_z = -radius * sin(elevation)
```

- `radius`: eye distance from the follow point (default 1074 world units).
- `elevation`: above horizon; native is about 49° (A_z −1610.75, radius 2143). We use 22° for a
  third-person angle; band 5°–70°.
- `yaw`: world XY azimuth; default −45° (camera southeast of the player).

Observed framing: with radius 1074 / elevation 22° / yaw −45° the character occupies about
13–18% of frame height and the camera sits behind the shoulder line. Increasing radius widens
the view; decreasing it closes up.

Mouse input drives yaw/elevation:

```
rig_yaw      += mouse_look_decision.yaw_delta      (radians; [mouse] yaw_radians_per_pixel)
rig_elevation += mouse_look_decision.pitch_delta    (radians; clamped to [min,max])
```

The runtime's `MouseLookModel` (same one the old field path used) supplies the deltas and the
cursor re-anchor, so targeting remains cursor-driven by the game itself. Left Alt/panels release
the cursor; mouse-look takes nothing.

## Auto-swing

The follow position at `+0x3D8` moves with the character. Each tick (when no mouse yaw is being
applied) the runtime computes the movement delta `(dx, dy)` in world XY and the behind-movement
azimuth:

```
target_yaw = atan2(-dy, -dx)
rig_yaw    = wrap(rig_yaw + shortest_delta(target_yaw - rig_yaw) * swing_rate)
```

`swing_rate` default 0.08. With WASD/click-to-move, moving forward makes the camera swing behind
the direction of travel (verified live: A rotated from (−45°) to about (−135°) while walking,
character stayed centered). F9 toggles auto-swing live.

## Native capture / restore

On the first third-person tick the runtime reads the current A triplet into `g_rig_native` and
sets `profile.write_fields=0`, so the legacy layout-field writes (+0x38/+0x3C/+0x40/+0x44) do
not touch the camera. On F8-off (or focus loss) the runtime writes the native A triplet back
exactly; the engine rebuilds the native view. Live verification: A restored to
(−1000, −1000, −1610.75) on F8-off.

The profile model still owns the F8 mode/state and mouse-control gate; it does not write the
legacy fields. Native capture works because F8 entry happens after the world camera is live
(`rig_follow_pos` requires a finite, non-zero follow point).

## Fail-closed guards

- Chain pointer reads are SEH-guarded; any unreadable link → fall back to discovery.
- `view_row_alive`: row 0 at `+0x200` must have norm in (0.9, 1.1).
- `rig_follow_pos`: `+0x3D8` finite and |components| > 1; keeps writes off title/login.
- Native capture/restore only on the same camera pointer; a world load re-captures.
- A values must be finite before any write.

## Why this beats the previous channels

| Channel | Position | Orientation | Render | Verdict |
|---|---|---|---|---|
| Legacy field writes (+0x38/+0x3C/+0x40) | engine-clamped | pitch/yaw only | yes | partial; distance owned |
| Installer stub delta | yes | no | flicker/void history | fallback |
| Stub handoff (eye/rows) | yes | yes | login crash history | abandoned |
| **A-triplet rig (this)** | **yes (engine-legal)** | **yes (spherical orbit)** | **clean, no stub** | **SHIP** |

## Config (`[rig]` in runtime.ini)

```
enabled=1
use_chain=1
mouse_orbit=1
auto_swing=1
auto_enter=1
radius=1074.0
elevation_deg=22.0
yaw_deg=-45.0
elevation_min_deg=5.0
elevation_max_deg=70.0
swing_rate=0.08
offset_x=0x3A8
offset_y=0x3AC
offset_z=0x3B0
chain_game_state_rva=0x45EF380
chain_camera_offset=0xA0
```

`F8` toggles third person; `F9` toggles auto-swing. Mouse orbit is foreground-only.
`F5/F6/F7` snap radius/elevation presets ([presets] p1/p2/p3) — close action, standard, wide.

## Known limits / next work

- No spring-arm wall collision yet: tight rooms clip the camera through walls. A memory raycast or
  engine sweep would need a validated level query; the old `rig.c` sweep hook is available.
- The camera chain is pinned; a game update shifts the GameState RVA and the WorldData camera
  offset. Pinned build doctrine applies.
- The old stub hook path remains compiled but is **not used** (`use_hook=0`); no patch bytes,
  no crash exposure.

## v86 addendum (2026-12-06) — target lock, raised orbit pivot, mouse inversion

- Runtime `src/native/view_offset_hook.cpp` detours `FUN_1411B4C40` (RVA `0x11B4C40`) and
  anchors the view-building target to the actual player XY (chain in `CAMERA_V86.md`), then
  shifts it forward (`target_ahead`) and vertically (`target_up`/`orbit_height`). The camera
  eye remains the A-triplet; the detour writes no game state.
- `rig.orbit_height=120` raises the orbit pivot above the player head (`A_z -= orbit_height`,
  target up = `-orbit_height`), removing the sphere-underside vertical curve. Default camera
  `radius=500`, `elevation=8°`, `target_ahead=350`.
- `rig.invert_mouse_x=1` makes mouse-right turn right; raw input is the only mouse delta
  source (the WH_MOUSE_LL duplicate was removed). The cursor is hidden with a blank cursor
  and the reticle overlay/cursor warp share `reticle_x/reticle_y` (0.5/0.49).
- Ground guard remains `ground_margin=60`; wall collision still open. Presets F5/F6/F7 carry
  radius/elevation/ahead/orbit values.
- Full address/value table: `docs/CAMERA_V86.md`.
