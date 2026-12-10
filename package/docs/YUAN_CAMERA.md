# The Yuan camera — findings and recreation (v88.8)

Reference: *Beating Act 2 in Third Person — Path of Exile 2* by Yuan
(https://youtu.be/Pk69-3ZnWas, strafe/boss moment at t≈5:14). Goal: make this
build's camera behave like that video, from the addresses and settings we have.

## How the video's camera behaves (observed)

1. **Over-the-shoulder, right.** The camera sits behind and to the *right* of the
   player; the player is left of centre in frame, never centred.
2. **Aim and movement are separate axes.** The camera/reticle hold the boss or
   cursor target while the character runs sideways (strafe). Turning the camera
   re-binds WASD; it never snaps the character to the reticle.
3. **The character faces its movement direction while moving** (run right = face
   right), and returns to facing the aim point when idle. It is not glued to the
   reticle while in motion.
4. **The camera follows with lag.** While the character moves, it drifts inside
   the frame and the camera catches up smoothly — no "walking in place" with a
   sliding world. This lag is most of why the video feels good.
5. **No camera swing behind movement.** During a strafe the camera does *not*
   rotate to point behind the character (that is auto-swing); it stays on the
   aim. Auto-swing is a feel option, not part of the reference look.
6. **Shoulder offset is a translation, not a yaw.** Moving the camera to the
   shoulder must not rotate the view back onto the player (no converging axis);
   the scene orientation stays put and the player simply sits off-centre.

## What the engine gives us (addresses, all pinned on build 0.5.5h)

- Camera chain: `module+0x45EF380 -> [gs+0x18] -> [csl-0x10] -> [igs+0x368] ->
  WorldData`; camera object = `WorldData+0xA0`.
- `cam+0x3A8/0x3AC/0x3B0` — the **A triplet**: world-space eye offset the engine
  rebuilds its view *and* frustum from every frame (no flicker). This is the
  only clean place to place the camera.
- `cam+0x368/0x36C/0x370` — the engine's **look target**; the view-detour hook
  adds `horizontal-forward * target_ahead + rise` on top of whatever we write
  here, which is what keeps the reticle on the aim through full camera turns.
- `cam+0x200` — view matrix; `cam+0x270/0x274` — client size. Used to project
  world points to screen fractions (reticle placement, cursor warp).
- `cam+0x240` — eye position read-out; trainer live values come from here.
- Movement: `FUN_142122EA0` hook rotates the input axes by camera yaw, so WASD
  is always camera-relative once the rig owns the camera.

## Recreation, part by part

| Video behaviour | How the build does it | Knob |
| --- | --- | --- |
| Over-shoulder right | `shoulder_offset` displaces the **eye** along the camera-right axis (v88.8: camera translation, was a view pan in v81) | trainer *shoulder offset* (default 150) |
| Reticle on aim | look target stays the follow point; view detour adds ahead/rise | *target ahead / up* |
| No yaw-converge | look target written as the (smoothed) eye itself when shoulder ≠ 0, so the detour's forward vector runs **parallel** from the shifted camera | automatic |
| Follow lag | the eye (`follow + a`) is exponentially smoothed (`follow_lag` per tick); the A triplet is written as `smoothed − follow`, so the engine eye trails the player and the character drifts in frame | `rig follow_lag` (0.06) |
| Character faces movement | while moving, the cursor is warped to a point 450 units along the smoothed move direction (EMA 0.15); idle ≥0.6 s returns it to the reticle | `rig strafe_face` (0 = cursor locked to reticle, 1 = follow move dir) |
| Cursor/reticle lock | in third person the OS cursor is pinned to the reticle's screen point every tick, so engine cursor-look adds no drift; warp fractions clamped to 6–94 % of the client so an edge projection can't throw the cursor onto the far monitors (the "big circle" walk) | `rig reticle` + warp clamps |
| No swing behind move | `auto_swing=0` by default (F9 / trainer toggles it back on) | trainer *auto-swing* |
| Reticle look | layered click-through overlay window, GDI-drawn: **chevron (default, white)**, diamond, cross, dot, ring, triangle × white/cyan/yellow/green/red/orange/magenta | trainer *reticle style / reticle colour* |

## Notes and gotchas found while building it

- **PrintWindow bursts do not capture the layered reticle or the OS cursor** —
  frame grids show the world only. Judge the reticle in-game, not in bursts.
- The engine reads movement from **window messages**; the old `hold` driver only
  set the global async key state, so strafe holds never reached PoE2 (the
  "walk-right never worked" mystery). `gamedrive.py hold` now posts
  `WM_KEYDOWN/UP` *and* sets the async state *and* focuses the game.
- Auto-enter plus a manual F8 can toggle third person straight back off; the
  test driver now polls `tp=` and presses F8 only while it reads 0.
- Unclamped edge projections of the move-direction point put the cursor on the
  other monitors and the engine's cursor-look orbited the camera (the "player
  walks in a circle" report); the 6–94 % clamp fixed it.
- Auto-swing on *plus* follow lag *plus* move-facing warp double-orbits the
  camera during strafes; the reference look wants swing off (it remains one
  F9/trainer toggle away).

## Current defaults (package/config/runtime.ini)

`radius=1000` (locked), `elevation_deg=15`, `yaw_deg=-45`, `target_ahead=350`,
`orbit_height=120`, `shoulder_offset=150`, `follow_lag=0.06`, `auto_swing=0`,
`reticle_style=0` (chevron), `reticle_colour=0` (white), `strafe_face=0`
(cursor locked to reticle; set 1 for the Yuan move-facing strafe),
`invert_mouse_x=1`, `invert_mouse_y=1`, trainer locks persist via
`[trainer_locks] lock_mask`.