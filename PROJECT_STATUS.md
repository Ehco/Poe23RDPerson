# PoE2 Third-Person Mod — Project Status (live, updated by agent)

## Where we are (updated 2026-12-07 night — v90c CURSOR HOOK + TILT RESTORED + STRAFE LEAD)
- **Cursor finally hidden properly:** FUN_14174B8A0 decompiles to
  `SetCursorVisibility(stamp, visible)` — it writes ctx+0x38 AND calls
  ShowCursor, and the engine re-shows the cursor from its own handlers, so the
  pump-side byte write always lost the race. New `cursor_vis_hook` (MinHook,
  RVA 0x174B8A0) forces `visible=0` inside the function while third person
  owns the camera (trainer open = pass-through). Belt-and-braces: the byte
  write and the blank DAT stay.
- **Trainer cursor fixed:** the engine calls SetCursor from its own loop, and
  the blank DAT handle made the OS cursor invisible GLOBALLY — including over
  the trainer while the game had focus. The runtime now captures the engine's
  original cursor handle at init (read +0x45ED9F8 before blanking) and
  restores it whenever the cursor is shown (trainer open).
- **Tilt fix restored:** the arg-write version (force (0,0,-1) into the view
  builder's 4th arg in third person) is the one the user verified as perfect;
  the post-rotation alternative (which VOIDED the camera by desyncing the
  engine's frustum culling) is deleted. `roll_fix=1`.
- **Strafe lead:** A is computed against the player position predicted one
  render frame ahead (estimator velocity × 0.015 s) so the engine's follow
  step lands on the predicted value instead of a stale A.
- Build: BUILD OK + ALL STUB TESTS PASS + config PASS. DLL sha256
  `27e3971edf4cb064ad78fe6490faa1679ad8777e21a8339bb4a9252440f12db7`.

## Where we are (updated 2026-12-07 late — v90b STRAFE FIX V2 + TRAINER v2 + PRESETS)
- **Strafe jitter, second attempt** (user: strafing jittery vs smooth mouse):
  - Root cause chain: the engine renders `eye = its_follow + A`; its follow
    steps with the ~30 Hz server player-position updates; smoothing the eye is
    not enough because the stepped follow passes straight into the render.
  - v90a attempt (override the view-builder's `eye` arg) FOUGHT the engine's
    own recompute (view-matrix translation flapped up to 176 u/frame) — gated
    off (`eye_fix=0`), documented.
  - v90b (shipped): `A = smooth_eye - raw_player_pos` (raw entity position,
    captured in the same tick) so `eye = follow + A = smooth + (follow - player)`
    — the steps cancel; the residual is the engine's slowly-varying follow lag.
    Plus a velocity dead-reckoner (`strafe_smooth`) turning the player
    staircase into a continuous follow path for the rig geometry. Vertical A
    stays on the engine follow plane. `follow_player=1` (v88.7) had never
    actually been implemented — now it is.
  - Numeric probes of +0x240/+0x200 during movement are inconclusive (the
    engine keeps its own eye bookkeeping; the +0x200 matrix flaps during
    movement on both builds) — the user's feel verdict is the arbiter.
- **Look-up ground restraint**: `lookup_floor=0` (was 120) — the eye stops at
  the follow plane; further look-up tilts via pitch_rise, never underground.
- **Screen tilt**: the engine passes up=+X (isometric convention) to its view
  builder (diagnosed via detour telemetry: arg reads (1,0,0)). The
  post-rotation fix leveled the view (roll 0.0°) but desynced the engine's
  frustum culling → void. Gated off (`roll_fix=0`); a frustum-consistent
  version (rotate the +0x10C planes with the view) is the next approach.
- **Trainer v2 + named presets** (F10): dark/gold custom-painted panel, title
  bar with third-person status chip, preset row (dropdown + name edit +
  LOAD/SAVE/DEL). Presets live in `config/presets.ini` (trainer-owned, not
  strict-parsed); first run seeds a **"Yuan"** preset captured from the live
  tuning. LOAD applies everything (locks bypassed — explicit user intent);
  SAVE persists via the existing ini writer (bools stay integer-formatted —
  the strict parser's get_u32 rejects "1.000000").
- Build: BUILD OK + ALL STUB TESTS PASS + config PASS. DLL sha256
  `6071f1e4ef8c3e5ef6474bcf56401dc930bacf21aa53d5ecde58876766ef5482`.

## Where we are (updated 2026-12-07 late — v90 GIMBAL PITCH + CURSOR FIXES)
- **Soulslike gimbal pitch** (user request: "tilting forward/back pans too far"):
  - Pitch is now a true gimbal: `elevation_min_deg=-55` (look up) ..
    `elevation_max_deg=48` (look down; no more 70° top-down), initial 22°.
    Looking down = camera rises behind and angles down at the aim; the far-forward
    pan is killed by `target_ahead=546→220` (the view lands at the character, not
    546 units past them).
  - **Look-up tilt**: the eye may dip up to `lookup_floor=120` units below the
    follow plane; beyond that the view tilts up by raising the aim target
    (`pitch_rise = -sin(elev)*radius*0.9`, applied in the view detour AND the
    reticle-lock path) instead of digging the camera underground. Telemetry
    out[41] = pitch_rise | look_up.
  - The old derived ground-floor elevation clamp (asin(margin/radius)) is removed —
    the write-time a[2] clamps remain the real guards.
  - Trainer elevation knob range now -55..48.
- **Cursor finally hidden — three stacked bugs found and fixed:**
  1. The engine addresses were preferred-base VAs used as RVAs
     (`+0x445ED9F8`/`+0x445F17A8` ≈ 1 GB past the image) — real RVAs are
     `+0x45ED9F8` (engine default-cursor DAT) and `+0x45F17A8` (window ctx global).
  2. `g_module` is the RUNTIME DLL's handle (DllMain param), not the exe — the
     cursor functions now use `GetModuleHandleW(nullptr)` like the camera chain.
  3. `set_engine_cursor_visible(hide_cursor)` passed the HIDE flag where the
     function's parameter means VISIBLE — third person showed the sprite, native
     hid it. Call site now passes `!hide_cursor`.
  - Live-verified (pid 48628): sprite byte ctx+0x38 = 0, engine cursor DAT =
    our blank 1x1 handle, OS cursor blanked every tick; cursor position still
    drives aiming (warped to the reticle point).
- Reticle: style 1 is now a plain diamond outline (Yuan's 45°-square) and is the
  shipped default (`reticle_style=1`).
- **Video-analysis calibration (delegate vision analysis of Pk69-3ZnWas @ 5:14):**
  Yuan's reticle = hollow diamond ~7-8 px at 720p (~12 px at 1080p), 2 px stroke,
  pale blue-white RGB(183,186,204), pinned at exact screen centre (0.500, 0.500).
  His camera at that moment: ~7 m behind, 2.5-3 m high, aim depressed 15-20°,
  aim target on the ground 2-3 m past the character, player ~centre frame.
  Converted to rig numbers (1 unit ≈ 1 cm — matches walk velocity 170 u/s):
  radius 694 ✓ (user's own tuning), elevation 18° → depression ~17°, orbit_height
  60 → camera 2.7 m, target_ahead 250 → aim 2.5 m past. Applied as shipped defaults;
  reticle overlay: style 1 = 12 px diamond, palette[0] = (183,186,204), reticle_y=0.5.
- Build: BUILD OK + ALL STUB TESTS PASS + config PASS. DLL sha256
  `b87b8d7a7174b59b0f4097bb572b794c67bc00bdfd2a83a50809c3d372186b37`.

## Where we are (updated 2026-12-07 late — v89 SOULSLIKE CAMERA: DAMPING + VELOCITY KICK)
- **v89 delivers the soulslike feel layer** on top of the v79-v88 rig:
  - **Frame-rate independent damping** (exponential `1 - exp(-lambda*dt)`):
    `[rig] damp_rot=22` (rotation/aim catch-up), `damp_xz=16` (eye horizontal),
    `damp_y=8` (eye vertical — stairs/slams don't jitter the view). `damp_* = 0`
    restores the legacy per-tick lerps (`smooth`/`follow_lag`). dt measured per
    pump tick (GetTickCount64), clamped to 0.25 s on load hitches.
  - **Velocity boom kick**: player entity velocity (`col+0x2F8`, chain shared
    with `rig_player_xy`) → EMA (λ=8) → boom extension ramps from `kick_v0=60`
    to `kick_v1=420` up to `kick_max=270` units (~0.8 m at the 970-unit boom).
    **Calibrated live:** idle 0, walk cruise +84, dodge roll +220 (raw dodge
    velocity EMA-peaked ~420+). Kick scales with the collision arm (`radius =
    (rig_radius_live + kick) * arm_scale`) so wall pull-in wins in tight rooms.
  - **FOV kick: DEAD CHANNEL on 0.5.5h.** The engine rewrites cam+0x260 (zoom
    input, ÷75 → 0x254 dist_out) every frame — an external write reverted to
    native 150.0 within 20 ms. A pump-tick write would flash/FOV-jitter, so
    `kick_fov` ships 0 and must stay 0; documented, not a bug.
  - Telemetry: out[37] kick speed, out[38] kick boom, out[39] zoom base + valid,
    out[40] last dt + kick enabled (`rig_probe.py status` prints all).
- **Live verification (2026-12-07, pid 8524 & 43196):** tp=1, fg=1; rig writes
  steady; rotation damping catch-up observed as a clean exponential on a 200 px
  synthetic mouse move (Δ0.5 rad, converged ~0.4 s, no overshoot); kick curve
  measured across idle/walk/dodge and matches the configured ramp; zoom baseline
  captured (150.0) and restored on F8-off.
- Build: BUILD OK + ALL STUB TESTS PASS + config PASS. DLL sha256
  `01233708d5a1580c081d987ba03f44ea299d041df50a543cd9c59fec1be18f37`.
- **Still open (unchanged from v87):** the depth-arm probe's first full live
  run at `collision=1` (rd=1 + blk values + tight-room pull-in) — needs a game
  relaunch with `logs/v89_collision_test.ini`; the AV history on this box is
  unchanged. Ships `collision=0` by default either way.

## Where we are (updated 2026-12-07 late — v87 close-out: render-thread discovery, ship checklist)
- **Discovery moved to the render thread** (`view_offset_hook_set_depth_step`): the
  view-builder detour runs on the thread that owns the D3D12 objects; the pump thread's
  driver calls kept faulting inside nvwgf2umx/D3D12Core. With this build the client
  survived a 180 s soak at `collision=1` (earlier builds died ~20 s in).
- **Other v87 fixes this session:** `CreateFence` restored (the probe signaled a null
  fence: "Queue Signal failed E_INVALIDARG" dialog); rig auto-enter got its own
  profile path (the F8 `key_armed_` latch jammed on auto-enter edges); background F8
  edges now reach the profile model; pump thread stack 8 MB; one-time 1 MB scan chunk;
  per-object SEH in identify; incremental scan/identify budgets.
- **Ship state:** `collision=0` default (probe never completed a live run on this box);
  `docs/SHIP_CHECKLIST.md` lists what is done and the five open items before a final
  ship; package re-zipped (`dist/Poe2Tpc-v87.zip`), docs copied, manifest refreshed.
- Engine-side flakiness observed independent of the mod: `swap_chain->Present() failed`
  dialog and ~60-120 s client lifespans on this machine today, across builds.

## Where we are (updated 2026-12-07 — v87 DEPTH-BUFFER SPRING ARM, SHIPPED OFF BY DEFAULT)
- **v87 adds the spring-arm wall collision** the docs carried as the open item: the
  runtime identifies the engine's D3D12 depth resource in-process (heap-scan for
  `D3D12Core.dll` vtable pointers, `GetDesc` slot 10, largest 2D depth format wins),
  builds a READBACK pipeline (allocator/queue/fence/command list/staging), and per probe
  copies a 24x24 depth rectangle around the character, compares it with the character's
  view depth, and lets `CollisionModel` pull the boom in. `docs/DEPTH_ARM.md` holds the
  slot indices, config keys and the telemetry layout.
- **The engine runs D3D12 on 0.5.5h** (no `d3d11.dll` module in the process) — the first
  D3D11-based implementation looked for the wrong vtables; the module list and the
  remote-thread identification rounds proved the backend.
- **Known issue:** with `[features] collision=1` the game AVs 20-90 s after world entry,
  every time; the trace dies inside the identify loop right after `v87: scan done`, while
  `collision=0` soaks 3+ minutes on the identical DLL. Hardening applied (object cap,
  heap buffers, vtable sanity filter, null register slots, first-tick discovery) did not
  pin it. The arm therefore **ships off by default**; enable with `collision=1`.
- **Ship state:** runtime `poe2tpc_runtime_v87.dll`, BUILD OK + ALL STUB TESTS PASS +
  config PASS; `collision=0` soak clean (`tp=1 fg=1`, rig writes steady, no WER dumps).
  Package manifest 15 files, `dist/Poe2Tpc-v87.zip` rebuilt.
- Everything else (v86 channel: A-triplet rig, player-anchored view target, raised orbit
  pivot, inverted mouse X, raw-mouse single source, fixed cursor/reticle aim, movement
  axis detour, ground guard) is unchanged and re-verified live this session.
- **Live-input note (user):** third-person/orbit shots need the mouse bound to the game
  window (game foregrounded); otherwise the view renders as the native isometric.

## Where we are (updated 2026-12-06 — v86 CAMERA LOCK, INVERTED MOUSE, RAISED ORBIT)
- **v86 ships the player-anchored view target, raised orbit pivot, inverted mouse X, one-source raw mouse input, fixed cursor/reticle aim, movement-axis link and ground guard.** Runtime DLL hash `8bbcadbb578bd54f0b7cc7b5cb159c27b2df2cee8e0f52c7402d15dd3841104a`.
- The installer camera object chain remains `module+0x45EF380 -> [gs+0x18] -> [csl-0x10] -> [igs+0x368] -> WorldData; camera=WorldData+0xA0`. A-triplet `+0x3A8/+0x3AC/+0x3B0` is the eye offset; `+0x368/+0x3D8` are target/follow; `+0x240` is eye. Native A is `(-1000,-1000,-1610.75)`.
- **View-builder hook** RVA `0x11B4C40` anchors the view target to the real player XY (entity chain `ent+0x188 -> q; q+8 -> l4; l4+0x98 -> col; col+0x490`), shifts the aim target forward (`target_ahead`), and raises it (`target_up`/`orbit_height`). The eye is written through A; native is restored on F8-off.
- **New settings/defaults:** `radius=500`, `elevation_deg=8`, `target_ahead=350`, `orbit_height=120`, `reticle_y=0.49`, `invert_mouse_x=1`, `ground_margin=60`, `swing_rate=0.10`. F5/F6/F7 presets select saved radius/elevation/ahead/orbit values; F9 toggles auto-swing.
- **Mouse:** horizontal is inverted (mouse-right turns right); raw input is the only delta source (the old WH_MOUSE_LL double-source was removed); the cursor is warped to the same fixed aim point as the reticle and hidden every tick with a blank cursor + `ShowCursor(FALSE)`.
- **Movement:** MinHook on `FUN_142122EA0` (RVA `0x2122EA0`) rotates the axis floats by camera yaw + 135°; magnitude/speed unchanged. Verified live: W follows camera forward; mouse orbit updates direction.
- **Camera framing:** the orbit pivot is raised above the player head (`A_z -= orbit_height`), so the sphere-underside curve is gone; the camera is level behind the player; the reticle/cursor stay fixed. **Ground:** A_z is clamped against the follow floor at `ground_margin`; wall spring-arm collision remains open.
- **Live verification (v86):** chain camera selected even if auto-discovery latches a login decoy; `tp=1`, `fg=1`; 180° mouse turn keeps the player centered; cursor/overlay aligned; blank cursor; F8 native restore path intact.
- **Reference research:** Godot SpringArm3D, Unreal SpringArm `SocketOffset/TargetOffset`, Three.js camera crane, Valve OTS guide. Full technical detail/address table: `docs/CAMERA_V86.md`.
- **Package:** manifest v86, supported-builds SHA updated, config/doc/zip updated; final build copied to `package/bin/poe2tpc_runtime.dll` and `poe2tpc_runtime_v86.dll`.

## Where we are (updated 2026-12-06 — MOVEMENT INPUT CHANNEL FOUND; v80 in progress)
- **Movement input channel found:** `FUN_14017C420` (RVA 0x17C420) reads W/A/S/D; it writes a
  float axis vector at `param_1+0x434/+0x438` and calls `FUN_142122EA0` (RVA 0x2122EA0). That
  consumer quantizes the axes and stores the input ints at player entity \(+0x7A38\). Native W
  axes are `(+127.279,+127.279)` → ints `(127,127)`; A/S/D accordingly. Rotating the axes by
  camera yaw delta before the consumer makes movement camera-relative. Detailed chain and
  pinned offsets: `docs/MOVEMENT_INPUT.md`.
- **Dev proof:** MinHook detour on `FUN_142122EA0` rotating axes +90° changed input ints from
  `(127,127)` to `(-127,127)` and movement went 137° (approx 135°) at native speed. A global
  dev hook rotated input in F8-native mode too (W went left), so the production hook must gate
  on third-person + camera delta (`delta=0` in native).
- **Next:** production `[rig] move_with_camera` + `smooth` + `ground_margin` + `reticle`; add
  MinHook axis hook to runtime; gate; hide cursor in orbit; diamond reticle overlay; ground
  guard; build v80, verify live, update package/manifest/docs. Existing keytrace/axishook dev
  DLLs are not part of the package.
- **Game crashes during dev:** hardware-breakpoint debugger crash and a ctypes remote-thread
  injection at address 0 produced WER dumps on 2026-12-06; the runtime DLL itself remains
  safe. Dev keytrace/axishook MinHook injection is read-only/minimal.

## Where we are (updated 2026-12-05 — v79 RIG ORBIT SHIPS, TRUE THIRD PERSON LIVE)
- **SHIP CHANNEL: engine-legal A-triplet rig orbit.** The installer camera object has a
  writable world-space camera-offset vector at cam+0x3A8/+0x3AC/+0x3B0. The engine rebuilds
  view AND frustum from it every frame; writing it gives a real orbiting third-person camera
  with no stub, no code patch, no delta fight and no flicker. Live verified: mouse orbit,
  mouse pitch, auto-swing behind WASD movement, F8 native restore.
- Camera resolved by the pinned GameState chain: module+0x45EF380 -> [gs+0x18] ->
  [csl-0x10] -> [igs+0x368] -> WorldData; camera = WorldData+0xA0 (0xA0 not 0x98; the immo
  CameraStructure offset is 8 bytes short on this build). All reads SEH-guarded, view-row
  liveness + non-zero follow point gates.
- Runtime config `[rig]` owns radius/elevation/yaw/mouse orbit/auto-swing; `[third_person]
  write_fields=0` so the legacy +0x38 field writes do not touch the camera. Native A captured
  on entry and restored exactly on F8-off (verified (-1000,-1000,-1610.75)).
- Controls: F8 third person/native; mouse orbit + pitch; F9 auto-swing toggle. Auto-enters
  third person when the world camera is live and foreground; F8-off intent survives.
- Build v79 hash cd28fa0b984c0cfed5e7daa6c685c6a417734a38326a553a0415dc073f00267f. BUILD OK, ALL STUB
  TESTS PASS (709-byte stub still compiled; use_hook=0 so not installed), config PASS. No new crash dumps.
- Package updated: manifest (11 files), supported-builds dll hash, package/bin cleaned; README/player
  guide describe F8/F9/F5-F7/mouse orbit; screenshots and a 15 s showcase clip captured live.
- Technical detail: `docs/RIG_ORBIT.md`. Player guide updated: `docs/PLAYER_GUIDE.md`.

## Where we are (updated 2026-12-04 night+ — v42 AREA-TRANSITION GUARD, 3/3 LOGINS ALIVE)
- view_row_alive() gate on every camera-object write path (hook + memory); stale pointer
  dropped after 8 dead ticks for discovery re-validation. 3/3 login cycles alive; TP 10.4%.

## Where we are (updated 2026-12-04 night — CRASH CONTAINED, SHIP STATE VERIFIED LIVE)
- Crash bisect done: no-runtime survives login; stub era (use_hook=1, v40b..ship2) crashed
  at login (AV installer rva 0x11B36A6 twice, garbage-pointer faults twice). Suspects:
  eye store through r9 (param_4 is not an eye vec3 on every call site), final xmm0 reload,
  16B movups overrun of caller locals. Contained by shipping use_hook=0 (stub not built).
- Ship state verified live: use_hook=0 + layout 0x38 memory path, distance=1100, pitch=0.40
  => world renders fully (no beige, no black), character centered, TP toggle changes 7.6%
  of pixels, game survived login + 70 s + two toggles. Stub test: 581 B, all pass.
- Channel verdicts table + crash notes: docs/OTS_RESEARCH.md "Session 3".

## Where we are (updated 2026-12-04 evening — v39 STEADYCAM + PRESETS + LL-HOOK ORBIT)
- Steadycam lerp ([orbit] smooth=0.25): steady frame diff 7-10 -> max 0.2.
- Presets F5/F6/F7 ([presets]) verified changing the framing.
- Mouse orbit via WH_MOUSE_LL on the pump thread (WM_INPUT starved ~3%; periodic
  raw re-registration crashed - engine flake, same binary survived once).
- Ghidra (REA CLI + earlier headless dump): camera object map complete
  (+0x200 view, +0x254 dist out, +0x260 dist in, +0x270/274 screen w/h);
  engine camera = position-driven look-at => orbit = position move.

## Where we are (updated 2026-12-04 late-2 — DISCOVERY LIFECYCLE FIXED; ORBIT LIVE)
- In-world camera discovery now validates (~60 s: 45 s scan budget + region re-enumeration
  on re-arm). With it: third-person field writes, mouse-look yaw/pitch and culling all
  engage on the memory path. Ship config: use_hook=0, distance=1100, pitch=0.40.
- Mouse-look verified live (INPUTSINK on the pump window; raw input never reached it
  before). Orbit rate tunable via [mouse] *_radians_per_pixel.
- Diagnostics: Poe2TpcDbgCam export (camera ptr + marker + slot base); slot+0x200
  scanner diag (regions/hits/gave_up/rearm). See docs/OTS_RESEARCH.md "Session 2".

## Where we are (updated 2026-12-04 late — MEMORY-FIELD PATH SHIPS THE OTS ANGLE)
- **`use_hook=0` (camera-object field writes) is the shipped third-person**: the engine
  rebuilds view AND frustum from the discovered camera object's distance/pitch fields
  every tick, so real angle changes render clean and flicker-free (runMem3/6/7: max
  consecutive-frame diff 1.9). Ship config: `distance=1100, pitch=0.40`; black wall
  below ~1000-1100 (not the zoom clamp; likely close-range occlusion/terrain).
- **`use_hook=1` remains the flicker-free pull-back** (installer-hook delta channel,
  distance 400): value-cancel echo gate + held-rows latch; see v21b-v28 history.
- **Research + full experiment matrix: `docs/OTS_RESEARCH.md`** — Yuan's closed mod,
  poefixer's minps clamp port (`zoom_clamp`), immo-poe schema facts (view at
  camera+0x200, six frustum planes at +0x10C rewritten every frame from the engine
  camera, near 200 / far 5000, fixed view direction), educofu TOS precedent,
  D2R/UltimateCameraMod as feature targets, and why the installer row-store path
  blacks the world (frustum ownership) with its sub-bugs (stride, affine w-lane,
  handedness, compounding).
- vcam row-rotation code stays, gated (`vcam_rows`), bugs fixed and documented.

## Older status (2026-12-04 night — PRODUCTION HOOK INTEGRATED & LIVE-VERIFIED)
- **Installer-hook route integrated into `poe2tpc_runtime.dll` and live-verified in-game.**
  - `src/native/camera_hook.cpp` (+ `.h`): validates the 23-byte installer prologue at
    `module+0x11B2FD0`, allocates 4 KB RWX (delta slot +0x000, stub +0x800), patches the 14-byte
    `jmp [rip+0]` head. Uninstall restores the prologue byte-exactly. Fail-closed on any failure.
  - Stub applies on-axis delta `t' = t + delta*axis`, axis = (0.4665306, 0.4665306, 0.7514641).
    **Off-axis camera deltas crash the engine (c0000005) — never off-axis.** Delta read live from
    the slot (toggling needs no code patching).
  - `runtime.cpp` installs the hook when `[features] third_person=1`; sets `camera_found=1` (on
    0.5.5h the hook IS the camera channel); F8 toggles third-person (delta −distance, default 400)
    ↔ native (0). `third_person.distance=400.0` in runtime.ini.
  - Live verification (pid 632, 0.5.5h): installer head = `ff25 00000000 <target>`; delta slot =
    (-186.612, -186.612, -300.586) = -400·axis; stub head `9c 50 51 52…`; engine stable >15 min
    with third-person delta applied (the engine itself consumes the modified camera every frame).
- Host prototype (scratch host_capture/host_poke/host_poke2 .py) validated the same stub earlier
  and showed third-person pull-back/toggle visually in-world.
- Injector validator updated for 0.5.5h semantics: camera_found=1 → PASS; camera_found=0 &&
  control_writes==0 && restore_writes==0 → INERT (the old control_writes gate can't pass — it
  only ticks on the 8 ms pump, not at init).
- **F8 toggle verified live** (pid 47884, official injector PASS): delta slot flips
  0 (native) ↔ −400·axis (third person) on F8 presses; engine stable throughout.
  Pitfall: momentary synthetic key presses can fall between the 8 ms edge samples —
  hold F8 ≥50 ms when scripting the toggle (a real human press is always long enough).
- Remaining: in-world visual check — the game client idles at its login panel awaiting auth
  (client-side; clicks reach the window but the client doesn't advance). Delta is active and
  consumed by the engine every frame; the host prototype produced the visual third-person
  confirmation on the identical stub earlier.

## Black viewport post-mortem (2026-12-04, 0.5.5h) — FIXED
- Symptom: after injecting, the 3D viewport goes BLACK (2D HUD and nameplates keep
  drawing; nameplates cluster at screen center; engine stays alive). Reproduced with
  delta=0 too, so the delta value was never the problem — the STUB was.
- Root cause (capstone on the built stub caught two encoding bugs in camera_hook.cpp):
  1. `movabs` byte was 0xB9 → encodes r9, not r11. The stub wrote delta_addr into r9
     and read the delta from r11 (garbage) → engine consumed random camera translation.
  2. The xmm spill/restore modrm bytes encoded xmm5 twice (`0x2C/0x64`) instead of
     xmm5+xmm6; xmm6 is callee-saved under the MS x64 ABI, so the engine's caller saw
     a corrupted xmm6 after every installer call.
- The host prototype (keystone-generated stub) was CORRECT — the bug only existed in the
  hand-assembled C++ builder bytes. Lesson: hand-assembled stubs must be byte-verified
  with a disassembler before they touch the game.
- Fix: stub now replays the engine's full 23-byte prologue FIRST, spills xmm5/xmm6 into
  the engine's own local frame slots (F3 0F 11 2C 24 / F3 0F 11 74 24 08), delta reads
  [r11]/[r11+4]/[r11+8] (0x49 0xBB movabs r11), then restores and tail-jumps RIP-relative.
  128 bytes. Locked by src/native/tests/test_camera_hook_stub.cpp (14 byte-level asserts,
  all PASS) + the capstone disasm dump in build_obj.
- Live verification (pid 38720, fixed DLL 9cd8d6cb3981947684de215210799dacf8486d6b0b1322b596feaa30efd61231):
  world renders in third person, character walks with WASD (engine consumes the delta),
  F8 → delta slot flips to (0,0,0) native. Manifest hashes updated (3 files).

## Raw_basis delta — flicker fix (2026-12-05, pid 7272, 0.5.5h)
- User report: F8 third person framed correctly but the view flickered for milliseconds
  back to native (momentarily over the player) while moving.
- Cause: the installer receives raw_view (rdx) AND raw_basis (r8) every call and copies
  BOTH into the camera object; the delta was applied to raw_view only, so every pass
  reading the raw_basis side (cam+0x180 / cam+0x2E8) got the undisplaced camera — the
  native position flashing through.
- Fix: the stub now applies the same delta to raw_basis translation row 3
  (r8+0x30..0x38), same value, same sign (delta*axis is a world-space displacement).
- Encoding pitfall caught by the capstone pass: modrm-based access through r8 needs the
  REX.B prefix (0x41) in `F3 41 0F 10 70 disp8`; the first attempt (no 0x41) silently
  read/wrote [rax+0x30] — the engine's stack frame. The unit test (rewritten with
  structural offset math, no hardcoded block offsets) catches this class of bug; the
  old test had a latent false-PASS (math+39 matched a store modrm, not a load).
- Stub is now 193 bytes (still one 4 KB RWX alloc). Unit test: 30 asserts, all PASS.
- Live verification (pid 7272, DLL 17438a4e...): stub at 0x1d8005c0000+0x800 carries the
  new basis block; F8 (game foregrounded) flips delta slot (0,0,0) -> (-186.61,-186.61,
  -300.59); engine stable 60 s+ with delta active, slot value rock-steady (engine
  recomputes raw buffers fresh per frame; delta does not accumulate).
- HOST NOTE: synthetic F8 only registers when the game window is in the FOREGROUND
  (SetForegroundWindow first); keybd_event into a background game window is ignored.

## Feature spec (user, 2026-12-04): third person = ORBIT CAMERA
- Third person must be an orbiting camera around the player model — mouse movement
  rotates the camera 360° around the player. The delta-pullback along a FIXED axis is
  only the first stage; the axis itself must follow the orbit.
- Live status at spec time: delta-pullback works, camera frames the player correctly;
  flicker when moving (much less than the pre-fix black screen, but still present).
- Implementation route (to validate):
  1. The engine recomputes raw_view/raw_basis every frame from its own camera state.
     The fixed world-space axis (0.4665,0.4665,0.7515) is that state evaluated at yaw=45°
     (atan2(0.4665,0.4665)=45°) — so the engine has a camera-yaw variable upstream of the
     installer. FIND IT: scan for the yaw float/double near the raw-matrix producer, or
     trace callers of installer module+0x11B2FD0 (gameplay handler 0x11B5280) to the
     camera state struct.
  2. If engine camera yaw is writable: mouse input (runtime already owns raw mouse
     registration) drives yaw directly — the engine then feeds us orbit-consistent
     raw_view, and our delta (pullback) must be applied along the LIVE axis (raw_basis
     column 2), not a constant. Change delta math to: t += delta * live_axis(rdx basis).
  3. Flicker: engine-side camera smoothing may fight the offset; observe whether the
     flicker correlates with engine interpolation (t easing) and whether writing the
     engine's own camera distance (engine uses ~145/187.5) removes the fight.

## Environment facts (IMPORTANT)
- `python3` and `python` differ: only the venv python has numpy:
  `C:\Users\Administrator\AppData\Local\hermes\installs\bd3acbc64406c95b\environments\d198dea2402d411583e413c3f19d5bda\venv\Scripts\python`
- Game engine module: `PathOfExileSteam.exe`, image base 0x140000000, ~79 MB image. `.text` = 0x2e9b5ce bytes.
- The 64-bit exe `PathOfExile_x64Steam.exe` is a small launcher stub, NOT the engine.
- Character movement: **WASD** or **left-click walk** (user switched to click-to-move).
- F8 is BOTH the game's screenshot key and the mod hotkey.
- **Title/login flow: ENTER, twice — no clicks needed.** Start game → wait ~8 s → Enter
  (progresses login screen) → wait ~0.5 s → Enter again (selects the player) → wait ~4 s →
  you're in-world. Mouse clicks on the title screen are flaky; this Enter path is the
  reliable one (user-confirmed 2026-12-04).
- Relaunch game: `steam.exe -applaunch 2694490`.
- Game client: C:\Program Files (x86)\Steam\steamapps\common\Path of Exile 2\
- Injector CLI: `--status <root> <runtime>` (added), `--stop`, `--check-config`; 4-arg = full inject.
- Runtime exports (dumpbin): Poe2TpcCheckConfigFile, GetLastErrorText, GetRuntimeStatus, InitializeRemote, RequestLogicalStop, RequestLogicalStopRemote, ValidateKnownFiles.
- Runtime pump: own thread, message-only window, 8ms timer; raw mouse registered default flags (input-safe).

## Next steps (loop)
1. ptr_scan.py level-0 scan (module image qwords pointing at any candidate).
2. If zero module hits: level-2 heap scan (private RW memory, searchsorted vectorized).
3. Pick chain; validate across game restart (must resolve to moved camera fields again).
4. Add runtime config mode `camera_source=pointer_chain` (chain: base_rva + offsets) — runtime derefs,
   validates value window, fail-closed; layout offsets [layout] distance/yaw/pitch/... in runtime.ini.
5. Rebuild runtime DLL + injector; swap (game holds file while open); restart game via login->Play;
   inject; verify hooks=1, camera found, F8 third-person.

## Tried & failed (do not repeat)
- In-process scanner motion-gate: character idle -> zero validations. 4 attempts.
- ctypes host raw scans with window 10..60/±1.6: 7.2M hits useless. Tightened (18..45, pitch -1.3..-0.2): 823 raw -> 38 moved. 
- `pip install numpy` targets venv; `python3` has no numpy.
- sed `&` expansion bug when patching python lines: use python to patch python.
- json.dump on numpy.float32 raises TypeError (convert with float() first).

## Ghidra dump landed (2026-12-04, main session)
- `_ghidra/` = full Ghidra 12.1.4 headless dump of PathOfExileSteam.exe (analysis 1309 s;
  **115,195 functions** → `out/functions.csv`; installer + handler + 11 callers decompiled;
  159 constant matches). **Read `_ghidra/FINDINGS.md`** — camera-object field map, call chain,
  constants, re-run recipe.
- Headline for the orbit pivot: the installer consumes **cam+0x260** as its per-frame zoom input
  (×1/75 → +0x254; default 1.0). The mod's 0x38 field sits in FUN_1411B2DC0's +0x00..0xDC copy
  block — explains v13's "no camera movement". Orbit-axis constants (0.4665/0.7515) are **computed
  from yaw, not stored** → orbiting must drive the engine yaw state upstream of the installer.
- Per-frame updater = FUN_1401356C0 (0.6 lerp blend); projection/resize path = FUN_1411B50F0
  (screen w/h at cam+0x270/0x274).
