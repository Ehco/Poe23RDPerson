# Poe2Tpc v90 — handoff notes for a fresh AI (Astra)

PoE2 (Steam 0.5.5h) third-person camera mod. Engine-legal: the runtime writes the
installer camera's world-space eye offset (A triplet at cam+0x3A8/3AC/3B0) and the
engine rebuilds view+frustum from it every frame. Read `PROJECT_STATUS.md` first
(the full history), then this file for the CURRENT open problems.

## Building and running

```
cd src/native
MSYS_NO_PATHCONV=1 cmd /c "build_dll.bat > build_dll_log.txt 2>&1"   # BUILD OK
MSYS_NO_PATHCONV=1 cmd /c "test_stub.bat > test_stub_log.txt 2>&1"   # ALL STUB TESTS PASS
```
Then: kill the game (`taskkill /IM PathOfExileSteam.exe /F`), copy
`build_obj/poe2tpc_runtime.dll` → `package/bin/poe2tpc_runtime.dll`, update
`package/bin/package-manifest.json` (dll sha256 + config ini sha256) and
`package/bin/supported-builds.json` (dll_sha256). Launch via
`steam.exe -applaunch 2694490`, wait ~35s, inject:
`package/bin/Poe2Tpc.Injector.exe "<game dir>" <abs dll path> <abs ini path> <log csv>`.
Login: `PostMessage(hwnd, WM_KEYDOWN/UP, VK_RETURN)` twice, ~1.6s apart.
One inject per game run. Telemetry: `python tools/rig_probe.py status` (uses the
venv python at the path in PROJECT_STATUS.md; 44-qword export).
Passive data capture (the most valuable debugging tool here):
`python tools/motion_rec.py <pid> <seconds> <out.csv>` then FFT/segment analysis.

## What works (do not break)

- Cursor hidden (IAT hooks on user32!ShowCursor/SetCursor/SetCursorPos +
  FUN_14174B8A0 MinHook — see cursor_vis_hook.cpp). Alt shows the arrow.
- Tilt fix: view-builder detour writes (0,0,-1) into the 4th arg's first 3
  floats when roll_fix=1. (Post-rotating out_view VOIDED the camera — culling
  desync — never do that.) Currently `roll_fix=0` because a friend test
  suspected it, but it was NOT the drift cause; re-enable for the level horizon.
- Trainer F10: dark/gold panel, click a value to type exact numbers, named
  presets in `package/config/presets.ini` (Yuan preset seeded), elevation
  min/max knobs with red constraint bands on the elevation slider.
- Elevation floor -5 deg (no underground look-up), lookup_floor=0, pitch-rise
  view tilt, gimbal pitch, damping (damp_rot/xz/y), velocity kick (kick_max etc.),
  reticle = 12px pale blue-white diamond (Yuan's, measured from his video).
- True WASD mode: the GAME's config `Documents\My Games\Path of Exile 2\
  poe2_production_Config.ini` had `use_wasd_to_move=false` (click-to-move with
  auto-switching emulated WASD via virtual click targets — our axis rotation
  silently did nothing for months of debugging). Now set TRUE. Also
  `mouse_cursor_size=0.05` set there (cursor sprite ~1px).
- Atomic A write: x,y as ONE aligned 8-byte store, z as 4-byte (the engine
  reads A on its render thread; torn reads produced 950-unit eye jumps).

## Open problem 1: walk drift (the current fight)

Symptom (user): walking forward/back drifts LEFT of the character's facing;
strafing drifts forward; the pattern is "always left of the facing" and it
reappears after orbiting the camera. Minimal (~2-3 deg).

Measured facts:
- The engine's follow point (cam+0x3D8) sits at a CONSTANT world offset
  (-40,-40) from the player entity position (col+0x490). A live offset
  estimator now subtracts it in A (strafe_a=1 path in runtime.cpp). This fixed
  a LARGE part of the drift; the residual remains.
- The engine's camera forward (target@0x368 - eye) equals -A EXACTLY
  (measured 0.00 deg delta) — camera-side is aligned.
- The movement does NOT follow our rotated input floats: the axis-hook
  rotation (FUN_142122EA0 detour, axis_hook.cpp) turns the character's FACING
  (stored ints ent+0x7A38) but the user reports the WALK direction is
  independent (move_offset knob ±20 only turned the facing — though that test
  predates the true-WASD switch; RETEST the knob in true WASD mode!).
- Hypothesis to chase: the engine's WASD movement conversion uses its own
  basis with a small constant twist (the v80 experiment: +90 deg input
  rotation moved the character 137 deg — a 47-deg basis twist vs the assumed
  45). The v88 constant (yaw+135deg) + knob `move_offset_deg` (trainer knob,
  or [rig] move_offset_deg in runtime.ini) is the trim lever. Measure the
  error live: during a straight W walk, compare the velocity azimuth
  (col+0x2F8) with the camera azimuth (atan2(-A_y,-A_x)) — motion_rec.py data
  contains exactly these columns.
- Alternative hypothesis: the movement = the engine's own camera-forward
  (NOT the input) — then the engine's forward is aligned (measured) and the
  drift would be a screen-space constant from the movement conversion. The
  facing-turns-but-walk-doesn't observation supports this.

## Open problem 2: whole-world jitter/ghosting while moving

The camera (whole scene) shakes while walking. History:
- FFT of eye/m12 during stable walks showed a 1.3-2.7 Hz resonance (±100-250u)
  — traced to the old velocity dead-reckoner (integrator + slow anchor). Now a
  single-pole follower (cannot oscillate).
- Atomic A write fixed ~1000-unit torn-read jumps.
- Cursor pin fixed the engine's SetCursorPos fight.
- Still jittering after all of that. Remaining suspects: the engine's own
  per-frame camera smoothing (0.6-lerp updater) chasing our A updates; the
  (fol - raw) residual when fol != raw (entity averaging — fol was measured
  == raw in some scenes, +(-40,-40) offset in others); or the eye override
  (eye_fix=1) vs the engine's other view producers.
- Use motion_rec.py + FFT (see logs/motion*.csv analysis pattern) to measure
  after every change. The 5ms sampling catches everything.

## Known-good knowledge worth reusing

- `tools/gamedrive.py hold <vk> <ms>` drives keys but CANNOT drive the true
  WASD movement path reliably — real key-press data only (the user walking).
- Synthetic measurements of "movement direction" during click-move mode were
  garbage; several wrong calibrations shipped because of that. Verify the
  input mode first.
- runtime.cpp is CRLF; the two inis (config/ and package/config/) hold
  DIFFERENT user-tunings — patch both.
- The trainer writes runtime.ini back on slider release (bools must stay
  integer-formatted; the strict parser rejects "1.000000").
- `strafe_a` modes: 0 = A vs engine follow (v88 legacy), 1 = A vs raw player +
  fol-offset compensation (current), 2 = A vs follower.
- Docs: PROJECT_STATUS.md (everything), docs/*.md (per-topic), the skill file
  at AppData\Local\hermes\skills\game-modding\poe2-third-person\SKILL.md has
  the condensed lessons (v89/v90 sections).
