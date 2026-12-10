# Poe2Tpc v86 — camera target, orbit pivot, mouse lock (pinned 0.5.5h)

Pinned engine: `PathOfExileSteam.exe` 78,442,840 bytes, SHA-256
`dfc10ef7e4e4411df7418779c5467d804def225e80814be6ee88f96cbd10dcca`.
Runtime v86 DLL SHA-256: `8bbcadbb578bd54f0b7cc7b5cb159c27b2df2cee8e0f52c7402d15dd3841104a`.
All addresses below are valid only for this build.

## Camera object chain (verified live)

```
module_base + 0x45EF380 -> GameState*
[GameState + 0x18]     -> camera list pointer (csl)
[csl - 0x10]           -> inner game state (igs)
[igs + 0x368]          -> WorldData*
WorldData + 0xA0       -> camera object
```

A-triplet (camera eye offset):
- `+0x3A8` A_x, `+0x3AC` A_y, `+0x3B0` A_z
- `+0x3B4/+0x3B8/+0x3BC` B triplet mirrors A; engine-derived
- Native A: `(-1000, -1000, -1610.75)`; native eye/follow documented in `RIG_ORBIT.md`
- Live relation: `eye(+0x240) = target(+0x368) + A`; `target +0x368` is the follow point and
  `+0x3D8` is the installer output copy.

Camera update path: `FUN_1401356C0` builds view rows at `+0x200`, basis at `+0x2A8`, then
calls `FUN_1411B2FD0` (installer, RVA `0x11B2FD0`) with eye/target. It uses the follow point at
`cam+0x3D8`; the engine rebuilds view and frustum from the installer camera object every frame.

### View-builder detour (v82+)

`FUN_1411B4C40` (RVA `0x11B4C40`) is a pure view-matrix builder:
`out_view, eye, target, up`. Runtime MinHook detour (source `view_offset_hook.cpp`) changes the
target pointer before the original call:

1. Anchor target XY to the **actual player position** (the engine follow point can lag or
   average nearby entities; this keeps the reticle locked to the character through full turns).
2. Add `target_ahead` along the camera's horizontal forward direction (raises the aim point and
   puts the character lower in frame).
3. Add `target_up` (normally negative because the engine uses Z-down).

The detour is gated off in native/F8-off and for non-foreground frames; it writes no game state.

Player world XY chain (verified, same as moveprobe):
`module+0x45EF378 -> wrapper; wrapper+0x358 -> l2; l2+0x48/+0x50 list -> first entity;
ent+0x188 -> q; q+8 -> l4; l4+0x98 -> col; col+0x490 = float x/y`.

## Orbit pivot + framing

Runtime writes A every tick:
```
A_x = radius*cos(elev)*cos(yaw)
A_y = radius*cos(elev)*sin(yaw)
A_z = -radius*sin(elev)
```
v85 orbit pivot:
```
A_z -= orbit_height          # raise the eye and the look-at pivot above the player
view target_up = -orbit_height
```
This makes the camera swing around a sphere **above the character's head**, not the feet; it
removes the underside-of-the-sphere curve when pitching. The default v86 framing is
`radius=500`, `elevation=8°`, `target_ahead=350`, `orbit_height=120`, ground margin 60.
Presets F5/F6/F7 select saved radius/elevation/ahead/orbit values.

The character faces the game cursor; the cursor is warped to the same fixed screen point as the
reticle (`reticle_x=0.5`, `reticle_y=0.49`), so character, cursor and reticle agree.

## Mouse / cursor

- One delta source only: `RIDEV_INPUTSINK` raw mouse input. The old WH_MOUSE_LL hook was removed
  when raw input registers; it double-counted and fed cursor-warps back into the camera.
- Horizontal inversion (`rig.invert_mouse_x=1`): mouse-right decreases camera yaw, turning the
  character/camera right. Vertical remains native.
- Fixed aim prediction is disabled in the rig path; the cursor is re-anchored to the same
  aim point as the reticle every captured frame.
- Orbit smoothing `rig.smooth=0.35` (displayed yaw/elevation lerp) damps engine follow jitter.
- Cursor hiding is re-asserted every tick: `ShowCursor(FALSE)` until negative plus a 1x1 blank
  cursor (`CreateCursor`) set with `SetCursor`. The reticle overlay is a separate layered
  click-through window; `Poe2TpcReticleOverlay` follows client rect and stays topmost.
- Left Alt releases mouse-look; cursor restoration hands back the system arrow.

## Movement input link

```
FUN_14017C420 (RVA 0x17C420) -> axes floats at +0x434/+0x438
FUN_142122EA0 (RVA 0x2122EA0) consumes axes and quantizes to player +0x7A38
```
MinHook detour (`axis_hook.cpp`) rotates axes by `g_rig_yaw + 135°`; identity when off/native.
Movement magnitude is preserved; server sees normal speed. Verified live: W follows camera
forward; rotating camera by mouse changes W/A/S/D direction.

## Ground cut-off

`rig.ground_margin=60` clamps A_z so the eye stays at least 60 world units above the follow
floor. This only guards the player-plane floor; spring-arm wall collision is still open
(`CollisionModel` exists but no validated level query is wired).

## Config keys added by v81-v86

`[rig]`
```
shoulder_offset=0.0
reticle_x=0.5
reticle_y=0.49
target_ahead=350.0
target_up=0.0
orbit_height=120.0
invert_mouse_x=1
```
`[presets]`
```
p1_dist=700 p1_pitch=0.2094 p1_ahead=250 p1_orbit=80
p2_dist=600 p2_pitch=0.1745 p2_ahead=300 p2_orbit=100
p3_dist=500 p3_pitch=0.1396 p3_ahead=350 p3_orbit=120
```
`[rig] radius=500 elevation_deg=8 swing_rate=0.10 ground_margin=60`.

## Verification (v86 live, 2026-12-06)

- Runtime chain camera selected even when auto-discovery latches a login decoy (v83 chain
  preference after discovery).
- `tp=1`, `fg=1`, rig A live at radius 500/elevation 8; view hook installed.
- Mouse turn 180°: camera orbits; player anchored target keeps character centered; reticle and
  cursor use identical fixed fractions.
- Cursor hidden (blank), overlay window exists at client center; mouse invert active.
- F8 native restore path still writes native A and disables the view detour.

## Open-source/reference design used

- Godot SpringArm3D: pivot raised above player, arm extends behind; pitch clamp; camera child.
- Unreal SpringArmComponent: `SocketOffset` and world-space `TargetOffset`; target offset above
  head for high view; camera collision pulls arm in.
- Three.js third-person camera crane: spherical pan/tilt, pointer-lock raw input, spring follow,
  raycast boom; pitch clamp; reticle-center semantics.
- Valve OTS guide: view angle and shoot angle split; camera translated without re-aiming; input
  translated to stay consistent.
- Over-the-shoulder implementations: camera translated after `lookAt`, character slides left,
  screen center remains aim point; reticle ray from screen center.

## Known limits

- Pinned build; every RVA/offset is build-specific.
- No validated engine level raycast for spring-arm/wall collision yet; ground guard only.
- `Logitech`-style raw input sensitivity is per-pixel constants below 0.05 rad/px.
