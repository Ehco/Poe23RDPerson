# PoE2 movement input channel (0.5.5h) — discovered 2026-12-06

This is the engine-legal movement direction channel found by IAT-tracing `GetKeyState` with
`keytrace.dll` and confirmed by rotating the axis vector before the consumer.

## Chain

```
FUN_14017C420 (RVA 0x17C420)          // movement input handler; reads W/A/S/D via GetKeyState
  param_1 + 0x434 / +0x438            // float axis vector (screen-space direction; native values ±127.279 at 180 units)
FUN_142122EA0 (RVA 0x2122EA0)         // axis consumer; quantizes each float via FUN_1405258B0
  param_2 pointer to float[2]         // the axis vector above
  ?player_entity + 0x7A38             // two int32 quantized input components (native W = (127,127))
```

The player entity is the first element of the world list resolved by the GameState wrapper:
`module+0x45EF378 -> wrapper -> wrapper+0x358 = l2 -> l2+0x48/+0x50 list -> first pointer = player entity`.

Player/collision offsets:
- `ent+0x188 -> q`; `q+8 -> l4`; `l4+0x98 -> col`
- `col+0x490` = player world x/y (float pair)
- `col+0x2F8` = movement velocity / desired direction (float pair; not a safe override alone)

## Axis values (native camera)

| Key | axes floats | quantized ints |
|---|---|---|
| W | (+127.279, +127.279) | (+127, +127) |
| A | (-127.279, +127.279) | (-127, +127) |
| S | (-127.279, -127.279) | (-127, -127) |
| D | (+127.279, -127.279) | (+127, -127) |
| idle | (0,0) | (0,0) |

Camera view is fixed native at 45° (native A = -1000,-1000 -> view forward 45°). The rig camera
A yaw `g_rig_yaw` rotates the view; camera forward = `g_rig_yaw + 180°`. Movement input must be
rotated by:

```
delta = wrap_yaw(g_rig_yaw + 135°)        // = (g_rig_yaw + 2.35619449 rad)
cos = cos(delta); sin = sin(delta)
axes[0]' = axes[0]*cos - axes[1]*sin
axes[1]' = axes[0]*sin + axes[1]*cos
```

For `g_rig_yaw=-45°`, delta=+90°; W axes rotate to (-127,127) and the character moves 135° in
world XY. The magnitude is preserved, so native movement speed is unchanged.

## Verified dev detour

`axishook2.dll` (MinHook) detours `FUN_142122EA0` and rotates axes by +90° globally:
- input ints changed `(127,127)` -> `(-127,127)`
- measured movement angle 137° (approx 135°) vs native 45°
- native/global hook rotates even in F8-native mode (W went left) — final must gate on
  third-person + `move_with_camera` only.

## Production implementation (v80; v86 mouse inversion)

- Hook `FUN_142122EA0` (RVA 0x2122EA0) with MinHook or a validated stub; read runtime
  `g_rig_yaw`; set `axis_cos/sin` globals each tick. When rig disabled/F8-off, identity.
- v86 adds horizontal mouse inversion (`rig.invert_mouse_x=1`): mouse-right rotates camera yaw
  negative, so held W moves in the new camera-forward direction. Movement axes still follow
  the displayed camera yaw; magnitude/speed unchanged.
- Do not overwrite `col+0x2F8` directly unless preserving magnitude; axis rotation is the
  server-safe path (input channel, normal speed).
- The movement hook is installed only when `[rig] move_with_camera=1`; fail closed if the hook
  cannot be created; target bytes pinned to 0.5.5h.
- Dev tools: `tools/keytrace` (IAT GetKeyState logger; log format `KS,vk,return,rdi`),
  `src/native/axishook.cpp` (MinHook detour). MinHook source at
  `motionblur-ls/minhook`; static lib built in `minhook/build_obj_minhook/minhook.lib`.

## Pinned build facts

- Engine `PathOfExileSteam.exe` 78,442,840 bytes; SHA-256 engine exe
  dfc10ef7e4e4411df7418779c5467d804def225e80814be6ee88f96cbd10dcca.
- Target RVAs: input handler `0x17C420`; axis consumer `0x2122EA0`; axis prologue bytes
  (file) `40 57 48 83 ec 50 80 b9 08 8c ...`.
