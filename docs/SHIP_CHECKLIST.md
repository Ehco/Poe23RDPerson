# Poe2Tpc ship checklist — what "complete & shippable" means here

Last updated 2026-12-07 (v87 session). The mod ships as the player package
(`package/` + `dist/Poe2Tpc-v87.zip`) for the pinned client
`PathOfExileSteam.exe` 0.5.5h (launcher SHA `dfc10ef7…`).

## 1. Core camera (v79-v86 channel) — DONE, verified

| Item | State | Evidence |
|---|---|---|
| Engine-legal orbit camera (A-triplet rig) | ship | `docs/RIG_ORBIT.md`; live tp=1 fg=1 soaks |
| Player-anchored view target (view-builder detour) | ship | `docs/CAMERA_V86.md`; 180° turn keeps character centered |
| Raised orbit pivot / level aim | ship | orbit_height=120, target_ahead=350 |
| Inverted mouse X, single raw-mouse source | ship | v86 verification |
| Fixed cursor/reticle aim + blank cursor | ship | v86 verification |
| Movement axis detour (camera-relative WASD) | ship | `docs/MOVEMENT_INPUT.md` |
| Ground guard (ground_margin) | ship | v81+ |
| F8 native restore / F9 swing / F5-F7 presets | ship | verified every session |
| Auto-enter on foreground + follow live | ship | this session: mode=1 traces with ours=1 fg=1 |
| Pinned-build doctrine (fail closed) | ship | supported-builds.json hashes |

## 2. Spring-arm wall collision (v87 depth arm) — IMPLEMENTED, ship default OFF

- Full pipeline: D3D12 discovery (heap scan, vtable sanity filter, GetDevice
  consensus, GetDesc depth-resource pick), READBACK pipeline, per-probe depth
  rectangle, CollisionModel hysteresis, radius clamp, telemetry.
- **Known issue:** with `[features] collision=1` the client AVs ~20-90 s after world
  entry on this machine (fault offsets across nvwgf2umx.dll, D3D12Core.dll, ntdll
  heap fail-fast). Hardening that did NOT pin it: 8192 cap, heap buffers, vtable
  sanity filter, null register slots, per-object SEH (`ident_one`), incremental
  scan+identify budgets, 8 MB pump stack, render-thread discovery via the view
  detour. `collision=0` soaks 3+ minutes clean on the same DLL.
- Ship default `collision=0`; enable with `[features] collision=1` once the AV is
  pinned on another machine/client.
- Probe never observed live yet (`rd=0` in every status): the arm's runtime effect
  (boom pull-in in tight rooms) is still unverified visually.

## 3. Input & feel — DONE

- Mouse orbit/pitch (foreground + mouse bound to the game window; backgrounded the
  view renders native isometric — user rule, documented in README/PLAYER_GUIDE).
- Background input path: `tools/gamedrive.py` (PostMessage keys/mouse, `hold` via
  keybd_event for pump-sampled edges); computer_use foreground SendInput for
  focus-bound input; F8 = 0x77 (F9 = 0x78/0x79 confusion cost a session hour).
- **Trainer UI (F10)**: in-game Win32 slider panel editing the live camera
  globals + address read-out; **pop-out window** (topmost, never steals the game's
  foreground); mouse-look releases over the panel or with Left Alt; game keeps
  third person while unfocused (`hold_unfocused=1`); cursor hidden for the whole
  third-person excursion; `reticle_lock=1` pins the aim to the ground plane.
  (v88/v88.2/v88.3, `trainer_ui.*`.)
- Auto-enter latch fix: rig auto-enter no longer jams the profile's `key_armed_`
  latch (separate `frame.auto_enter` path).
- Background F8 edges now reach the profile model (toggle handled before the
  foreground early-return).

## 4. Packaging — DONE each ship

- `package-manifest.json` (15 files) + `supported-builds.json` dll hash updated on
  every DLL copy; `dist/Poe2Tpc-v87.zip` rebuilt with `testzip()` clean.
- Docs copied into `package/docs/` (DEPTH_ARM, CAMERA_V86, MOVEMENT_INPUT,
  RIG_ORBIT, PLAYER_GUIDE, PROJECT_STATUS) + package README.
- Runtime exports: `Poe2TpcDbgCam` 37-qword telemetry (arm/blocked/depth/q/f/rd/
  objs/phase), `--status`, `--stop`, `--check-config` injector modes.

## 5. Open before a "final" ship

1. Pin (or quarantine) the collision=1 AV: reproduce on a second machine/client, or
   gate discovery behind a "no-D3D12-races" experiment (e.g. skip GetDesc objects
   whose vtable family is unknown).
2. Live-verify the probe in a tight room (wall pull-in visible, `blk=1`,
   `arm < max`), with the mouse bound to the game.
3. One orbit/mouse-bound capture set for the store page / README (needs foreground).
4. Client-update pass: when GGG ships a new build, re-pin chain RVAs
   (0x45EF380/0x11B4C40/0x2122EA0/0x17C420) and D3D12 slots.
5. Optional polish: wall occlusion fade, spring-arm collision radius tuning per
   area type, controller support.

## 6. Session log (2026-12-07)

- Resumed from the interrupted v86 chat: re-verified the live game (user session
  still running), config sync (p*_up keys), tools added (gamedrive, entityprobe,
  pickscan, d3dscan2, d3dgetdesc).
- Discovered the engine is D3D12 (no d3d11.dll module) after the D3D11-based first
  implementation found no depth view; ported DepthArm to D3D12 vtables.
- Bisect log for the AV (build → outcome): 413809 stack-chunk crash · 585c27 heap
  chunk, still died · 72568df3 discover-out-of-init, survived to world · 828f9428
  phase-gate fix, D3D12Core AV · 47e613d8 hardened scan, heap AV · d5010a07 vtable
  filter, heap AV · ba928fcf traces, scan-done-then-die · 88fb1749 incremental
  discover, survived (no crash in soak) but identify stalled behind tp=0 · 16c1b39c
  fence fix + background toggle · faff445d auto-enter latch fix (mode=1 observed) ·
  d25f87f4 static scan chunk, nv AV · e730d254 8 MB pump stack, nv AV · c04395a3
  render-thread discovery (final; soak pending at ship time).
- Every fix above is in the shipped DLL; the AV remains open (section 5.1).
- Final cycles: the render-thread build (c04395a3) survived a 180 s soak at
  `collision=1`; later relaunches died at the login-connection point or raised the
  engine's own `swap_chain->Present() failed` dialog (independent of the arm), so the
  probe's first full live run (rd=1, blk/dep values, tight-room pull-in capture) is
  still pending — the last open item before the "final" ship.
- Input gotchas logged: F8 = 0x77 (not 0x79 = F9); pump-sampled hotkeys need a held
  key (`tools/gamedrive.py hold <vk> <ms>` via keybd_event), instant synthetic taps
  fall between 8 ms samples; PostMessage keys work for login Enter but not for the
  pump-sampled toggle; the game must be foregrounded (mouse bound) or the view
  renders native isometric and auto-enter stays gated.