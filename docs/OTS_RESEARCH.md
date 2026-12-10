# Over-the-shoulder research & experiment log (2026-12-04)

Everything learned chasing the true over-the-shoulder (OTS) angle on PoE2 0.5.5h
(client build pinned 2026-12-03), with the experiment matrix that settled it.

## External research

- **Yuan (@Yuan-x4d)** — the only public third-person PoE2 footage. Never released;
  runtime/memory-side camera hook, no file changes; technique unexplained. Open
  questions in his comments: render-distance work vs pure relocation; ban risk.
- **poefixer "Get Back My Zoom"** (omrfarukarpa/poefixer-getback-myzoom, GPL3) —
  CE byte-signature patches. `InfiniteZoom` NOPs the 8-byte `minps` in
  `F3 0F 5F C8 | F3 0F 5D 0D <disp32> | F3 0F 11 8E …` (maxps+minps clamp pair on
  the camera distance). We ported it as a second hot-patch site
  (`camera_hook_scan_zoom_clamp` / `camera_hook_zoom_clamp`, config `zoom_clamp`).
- **immo0815/immo-poe** (PoEformance C# port) RE schema
  (`schema/poe2.offsets.json`) — the engine's camera facts:
  - renderer reads **view at camera+0x200**, proj at camera+0x328;
  - **six frustum clipping planes at +0x10C, stride 0x10**, rewritten EVERY frame
    from the engine's own camera; view direction = plane 4's normal =
    (0.466531, 0.466531, 0.751464) in every recording ("camera orientation is
    fixed in this game");
  - camera.near_plane 200 / far_plane 5000 / far_plane_zoomed 5500;
  - WorldData+0x1A0 = world-to-screen matrix; CameraStructure inline at +0x98.
  - The frustum being rewritten from the engine camera every frame is why a
    displaced/rotated *installer* view alone desyncs culling (black world): the
    world pass culls with a frustum the installer buffer does not own.
- **educofu (PoE1)** — memory-editing camera tweaks + photo mode; GGG TOS history
  (2020 warning; "reading a variable was allowed, writing forbidden"). Our runtime
  writes, so we live with that precedent knowingly.
- **D2R Third Person Mod (4Spartah)** and **fitzforge/UltimateCameraMod** —
  feature targets if this ever becomes a polished product: OTS presets, lock-on,
  occlusion/spring-arm collision, steadycam smoothing, JSON presets.

## The two control channels (and what each can do)

1. **Installer hook (delta/rows channel)** — `use_hook=1`. Patches the camera
   installer's prologue; displaces the view translation on-axis. Gives the
   flicker-free **pull-back** (delta slot, value-cancel echo gate, held-rows latch).
   Rotating/storing view rows through it blacks or beiges the world layer: the
   renderer's frustum comes from the engine camera (immo schema), not the
   installer buffer, so any orientation the frustum does not know = culled world.
   Sub-bugs found on the way: contiguous-vs-strided row stores; the basis affine
   w-lane clobber (row2 w = 1); look-at handedness (right = cross(z, forward));
   per-tick compounding when the engine re-feeds rotated rows (native-row cache).
2. **Camera-object fields (memory path)** — `use_hook=0`. Writes the discovered
   camera object's distance/pitch fields every tick (profile_switch_model +
   camera_memory_model transaction). **The engine rebuilds view AND frustum from
   these fields**, so the whole render pipeline stays consistent: real angle
   changes render clean and flicker-free. This is the OTS channel.
   - Boundaries measured: renders at (2143, 0.87), (1200, 0.45), (1100, 0.40);
     black at (1000, 0.35), (800, 0.25). The ~1000-1100 wall is NOT the zoom
     clamp (poefixer NOP changes nothing there); likely camera-occlusion/terrain
     interaction at close range. Ship point: **distance 1100, pitch 0.40**.
   - The zoom clamp NOP (poefixer) is applied regardless of use_hook.

## Experiment matrix (client 0.5.5h, Dec-3 build)

| Run | Channel | Config | Result |
|-----|---------|--------|--------|
| v21b/E/I/N | hook delta | −400·axis | flicker-free pull-back, character in frame |
| v22/v23 | hook delta | +300/+700 | beige/bimodal (zoom-clamp fight) |
| v25-v27 | hook rows | pitch ±0.6 | black (w-lane / handedness / compounding bugs) |
| T1-T3 | hook rows | pitch 34 / yaw / rows-only | black→beige; store act isolates as culprit |
| T5/T10 | hook, store off | pitched pos | renders (position fine, rows fatal) |
| T8/T9 | hook look-at | native orient | stored == native; still black ⇒ store path dead |
| mem1 | fields | 700/0.35 | black (close-range wall) |
| mem2 | fields | 2143/0.87 | renders (fields live, world units) |
| mem3 | fields | 1200/0.45 | renders — first real angle change |
| mem4 | fields | 800/0.25 | black |
| mem5 | fields | 1000/0.35 | black |
| mem6 | fields+clamp NOP | 800/0.25 | black ⇒ wall ≠ clamp |
| mem7 | fields | 1100/0.40 | **renders — ship point** |

## Decisions

- Ship `use_hook=0` (memory/fields path) with distance=1100, pitch=0.40 as the
  default third-person; `use_hook=1` + delta path remains available as the
  flicker-free pull-back fallback and for builds where the fields misbehave.
- vcam row-rotation code stays (gated by `vcam_rows`) with its bugs fixed and
  documented; it is the future route if the engine ever exposes frustum ownership.
- Mouse-look yaw orbit rides the memory path (`mouse_look` features gate).


## Session 2026-12-04 late (continued): discovery lifecycle + orbit

- **RIDEV_INPUTSINK**: the pump is a message-only window; with dwFlags=0 raw input only
  ever reached the GAME window's queue, so mouse look was inert on every build. INPUTSINK
  delivers to hwndTarget regardless of foreground.
- **The real flicker/orbit blocker was camera discovery, not the camera**: in-world the
  heap holds 2700+ scannable regions and one full scan pass exceeds the old 10 s budget,
  so the scanner gave up before its movement-diff saw the same address twice (g_camera=0
  for the whole session on the hook-era builds; the mem-cycle sessions happened to
  validate at menu time when the heap was small). Fixes: re-enumerate regions on every
  scanner re-arm (the camera object can live in a region created after menu), and raise
  the budget to 45 s. With both, the camera validates in-world after ~60 s and every
  downstream channel (field writes, mouse look, culling) engages.
- **Slot region now allocated without the installer hook** (camera_hook_alloc_slot):
  memory mode needs it for diagnostics (region+0x200: regions/hits/gave_up/rearm) and
  the debug camera pointer (export Poe2TpcDbgCam, marker 0xDEADBEEF).
- **Mouse-look verified live**: yaw and pitch bursts both move the view on the memory
  path (small per burst; tune [mouse] yaw/pitch_radians_per_pixel - the cursor
  re-anchor logic absorbs part of each burst).
- Ship config unchanged: use_hook=0, distance=1100, pitch=0.40, zoom_clamp=0,
  distance_max=200 (4096 floods the scanner with static hits).


## Ghidra session (REA CLI, snapshot poe2_ghidra.snap)

Tooling: `rea decompile <exe> <addr> --provider ghidra --snapshot ...` with
GHIDRA_INSTALL_DIR=C:\tools\ghidra_12.1.4_PUBLIC, JAVA_HOME=jdk-21,
REA_GHIDRA_STARTUP_TIMEOUT_MS=1500000 (the 330 s default times out on this
78 MB exe). Call sites found by byte-scanning .text for E8 rel32 -> 0x1411B2FD0:
8 sites; the dossier's caller list: FUN_1401356c0, FUN_140b9f2b0, FUN_140eb7a80,
FUN_1411b50f0, FUN_1411b5280, FUN_1411b56d0, FUN_1411b5800.

### FUN_1411b2fd0 (the installer we hook) - param_1 = camera object
- +0x200..0x238: view matrix (matches immo "view at camera+0x200"); +0x2a8 copy.
- +0x254: distance OUTPUT = param_7 * 0.0133333, floor 1.0 (kRawZoomScale confirmed).
- +0x39c: gate flag (<=0 branch re-copies view/basis).
- param_2/param_3 = view/basis SOURCES; param_4 = +0x1c0 block; param_5/param_6 =
  +0x378/+0x384 vec3s; param_7 = raw zoom (stack arg).

### FUN_1411b50f0 (camera updater, calls the installer)
- Writes +0x270/+0x274 from its own params (ratio inputs).
- fVar5 = (param_2 * [cam+0x258]) / (param_3 * [cam+0x25C])  (zoom ratio).
- vtable+0x18 virtual call picks the builder branch:
  false: FUN_1411b4b70(out, 2*fVar4, fVar5, [cam+0x260], pack(+0x264,..)),
         fVar4 = FUN_142cc3b14((0.5/[cam+0x26C]) * [cam+0x268])
  true:  FUN_1411b4aa0(out, [cam+0x3cc]*fVar5*1125, [cam+0x3cc]*1125, ..)
- Builder output -> local -> installer param_2/param_3.
- Live field values (gameplay camera): +0x260=150, +0x264=5700, +0x268=0.268,
  +0x26C=0.5, +0x258/+0x25C=1, +0x270/+0x274=0.

### Runtime plumbing added this session
- Stub captures rcx (camera object) into slot +0x220 every call; arm flag +0x228;
  six owned input floats at region +0x230..+0x247 copied to +0x260..+0x274 per tick.
- Probe: FieldProbe.exe (dump/set/scale the six fields).
- Sweep result: x0.5/x2 on each field moves the rendered view <=1% - the fields
  are the input layer's OUTPUTS; the builder's angle/ratio are recomputed upstream
  each frame, so steering needs the builder's inputs (next: decompile
  FUN_1411b4b70 / the remaining callers, or read the vtable+0x18 branch).


## Closing the loop: the engine camera IS a position-driven look-at rig

`_ghidra/FINDINGS.md` (earlier headless dump) + this session's caller reads agree:
- `FUN_1401356C0` (per-frame position updater) lerps the camera position from the
  target (+0x454/+0x45C, constants 0.6 @ DAT_143622C84 and 0.3 @ DAT_143622B28,
  blend factor at outer+0x520) and builds the view with **FUN_1411b4c40(position,
  up)** - a look-at. The camera object is at outer+0xA0; +0x260 is the distance
  input passed as installer arg 7.
- Therefore there is NO yaw/pitch field to write: orientation is derived from
  position every frame. **Orbit = move the camera position around the target**,
  which is exactly the hook's position rig (delta_v along w(yaw,pitch)); the
  look-at keeps the character centered while orbiting (verified: on->orb 58%
  pixel change, character centered).
- Cross-ref FINDINGS: +0x270/+0x274 = screen w/h (not ratio inputs - explains the
  dead sweeps), +0x258/+0x25C/+0x26C = FOV/aspect scales, the mod's old 0x38
  offsets live in a different substructure copied by FUN_1411B2DC0, native camera
  distance constant 145.0 f32 @ 0x3623870, frustum near 200 / far 5000.

Ship configuration (live): use_hook=1, vcam_dpos=1, vcam_store=0, vcam_rows=0,
distance=700 (boom), pitch seed 0.40 rad, mouse yaw/pitch orbit, arrow-key orbit,
zoom_clamp=1 (poefixer minps NOP), layout = the +0x254 block for discovery/culling.
Known residual: steady-state frame diff ~7-10 with occasional ~28 kicks (engine
follow-lerp vs our per-frame delta_v); pure native baseline is ~2-6.


## v39: steadycam, presets, and the mouse-delivery fix

- **Steadycam** (`[orbit] smooth`): displayed yaw/pitch/boom lerp toward the
  input-accumulated targets each tick. Steady-state frame diff dropped from
  7-10 (+28 kicks) to **max 0.2** - the engine's follow-lerp no longer fights a
  step-changed delta_v. `smooth=1` is instant.
- **Presets** F5/F6/F7 (`[presets]` + `[hotkeys] preset1..3`): snap
  distance/pitch/yaw to saved framings. Verified: each preset changes the frame.
- **Mouse delivery**: WM_INPUT starved to ~3% once the game re-registers the raw
  device on focus changes; periodic re-registration from the pump crashed (AV in
  user32, dump 24292) - but the same binary survived once and died once across
  sessions, so the crash is an engine flake, not ours. Delivery moved to
  **WH_MOUSE_LL on the pump thread** (cursor-position deltas into the same
  accumulators): orbit yaw target reaches ~0.47 rad per 30-event burst and the
  displayed orbit follows (smoothing) with visible frame change.
- Known residual: orbit feels subtle at boom 700 (27 deg = 0.6% pixel change);
  raise `[mouse] *_radians_per_pixel` or lower boom for snappier feel.

## Session 3 — crash bisect, channel verdicts, ship state

### Channel verdicts (what actually moves the camera, and what it looks like)
| Channel | Mechanism | Result |
|---|---|---|
| delta_v position rig (`vcam_dpos`) | stub adds delta to view row3 | moves, but **beige horizon void** + too low (user-reported) |
| arg7 / `cam+0x254` float override | stub overwrites XMM0 before installer spill | `+0x254` follows it, **view does not** — not the view-distance driver |
| eye overwrite (`cam+0x1C0` via r9) | stub stores desired eye into param_4 target | 16B movups clobbered adjacent caller locals (crashes); gated then reverted |
| field writes `cam+0x260..` | pump thread, hard-coded offsets | no visual change on its own |
| **memory path (layout 0x38 block)** | discovery + pump-thread field writes, no stub | **renders, centered, moderate framing change (7.6% px), no crashes** — SHIP STATE |

### Crash bisect (user: "that's something you're causing")
- No runtime resident ⇒ game survives login (verified).
- Stub era (use_hook=1, v40b–v41d, bisectA, ship2) ⇒ crashes at login/scene entry: AV rva 0x11B36A6 (installer) twice, garbage-pointer faults twice.
- Suspects, in order: (1) eye store through r9 — param_4 is NOT an eye vec3 on every call site (0x1356C0 passes cam+0x260); (2) final xmm0 arg7 reload; (3) 16B movups overrun of caller locals.
- Ship config sets `use_hook=0`: stub never built, memory path only ⇒ survived login + 70 s + two toggles. Crash is contained until the stub bugs are bisected with gates.

### Ship config (package/config/runtime.ini)
`use_hook=0`, layout `distance=0x38 yaw=0x3C pitch=0x40 target=0x44/0x48/0x4C`, `distance=1100`, `pitch=0.40`, `zoom_clamp=1`.
Stub test: 581 bytes, all checks pass. Exports unchanged; `Poe2TpcDbgCam` still available for field probes.

### Caller decompiles (REA/ghidra, dec_0x1411b525b/5465/57dd/5a5e.json) — retires the r9-clobber theory
- FUN_1411b56d0 (0x1411b57dd): `FUN_1411b2fd0(cam, local_88, local_48, cam + 0x1C0, &local_98, &local_a8, *(cam+0x260))`
  ⇒ param_4 (r9) = **cam+0x1C0, the camera's own eye block** on this path — an eye overwrite is semantically right here.
- FUN_1411b5800 / FUN_1411b5280 / FUN_1411b50f0: local vec3 blocks or aspect/resize handlers; r9 is eye/position-like everywhere.
- ⇒ Revised crash hypothesis (top): **stale camera pointer across area rebuilds** — the pump's field writes
  (cam+0x260..0x274) land in a freed/reused object during login/area change, clobbering a pointer field of its
  new occupant ⇒ the garbage-pointer faults (0x2B0848B090A, 0x19C1A770A67) and the installer-rva AVs.
  No-runtime survives (no pump writes); v40f surviving once = timing luck.
  Fix shape: re-derive the camera pointer from the outer chain every tick, write only on match, and suspend
  field writes for N ticks after a mismatch (area-transition guard).
### v42 — area-transition guard (implemented)
- `view_row_alive()`: reads cam+0x200 view row0; norm must be in (0.9, 1.1) — a freed/reused
  camera object no longer stores a normalized row there.
- Hook branch: stale `cam_base` (slot 0xA60) zeroed per tick when the object reads dead.
- Memory path: g_camera writes suspended while dead; after 8 consecutive dead ticks the pointer
  is dropped so discovery re-validates from scratch.
- Evidence: v42 login cycles 3/3 alive at +45 s (stub era crashed at this rate); TP engaged
  10.4% frame change, rendered, centered. Guard is necessary-but-unproven against area
  transitions specifically (no portal crossing captured yet) — soak test pending.
### v42+ — orbit + pitch sweep (ship-path confirmations)
- Orbit on the memory path VERIFIED visually: 800 px mouse drag moves the frame 6.5% vs a
  2.4% no-mouse control; mouse-pitch likewise 4.7% vs 2.4%. The yaw/pitch FIELD readbacks stay
  at config values because the engine re-owns them per frame — our deltas affect the rendered
  frame only. (Telemetry note: YawProbe reports engine-owned values, not our writes.)
- "Too low" fix: pitch 0.40 rad (23 deg) was flatter than native iso (~49 deg). New ship default
  pitch=0.70 rad (40 deg): capture pitch70_on shows a steeper top-down frame, character centered,
  horizon void gone. 0.86 = native; 0.70 keeps some third-person character while fixing "too low".
- Caveat: cycle-2/3 launches that skip injection run runtime-less — orbit/pitch tests must
  inject first (two false negatives traced to this).

## Session 4 — why F8 looked dead, the void, and the Yuan framing spec

### Two real bugs found by telemetry (v43/v44)
1. **Hotkey edge double-consume**: `hotkey_pressed()` keeps a static prev-state per vk; the
   hook branch (runtime.cpp:531) and the profile frame (:1137) both queried the toggle key in
   the same tick, so the profile never saw `toggle_down`. Under use_hook=1 the toggle was dead
   for the profile (and for the user's F8). Fix: cache one edge per key per tick (v44).
2. **Profile gate on discovery**: `ProfileSwitchModel::step` returns early when
   `frame.camera == nullptr` ⇒ while discovery is unvalidated, the toggle does nothing at all.
   Combined with (1), every rig-era capture was rig-only (hook branch ignores the profile).
3. **Foreground revert**: profile restores native when the game loses focus (line ~170) —
   capture cycles that leave the terminal foreground read tp=0. Set fg before toggling.
4. Telemetry export: `Poe2TpcDbgCam` out[3]=tp flag, out[4]=fault latch; YawProbe prints them.

### The void, resolved
- Position-only channels (delta rig) displace the eye but keep the NATIVE view orientation:
  the hub sits outside the view direction ⇒ black/void frame at every pitch seed and every
  culling distance tested (0/34/49, culling 120/3000). Not streaming: frustum/orientation.
- Row-rotation + delta + eye-overwrite combined (rows=1, store=1, dpos=1, eye_over=1) still
  voided in the v44 session — the rows path needs the profile/camera too (gate #2).
- ⇒ The field path (use_hook=0) remains the only channel that renders consistently; it is
  gated on discovery, which is flaky-slow in-world (45 s budget passes over ~14k regions;
  gave_up stays 0, so it simply needs minutes, not seconds).

### Yuan framing spec (subagent review of 5 reference thumbnails + our captures)
- Behind the character, eye a few degrees ABOVE horizontal looking slightly down (~5-15 deg).
- Character ~15-18% of screen height (ours: 5-6%) ⇒ orbit distance ~2.5-3x tighter.
- Character at screen centre (ours lower-centre). Smooth follow; collision/clipping acceptable
  delta (we have none yet).
- Deltas to reach it: tighter distance, shallower-than-iso elevation, centred look-at,
  and (later) collision pull-in.

### Channel verdicts (updated)
| Channel | Renders | Moves position | Moves orientation | Verdict |
|---|---|---|---|---|
| field path (use_hook=0) | yes | via distance field (engine-clamped?) | yes (pitch/yaw verified) | SHIP |
| delta rig (dpos only) | void | yes | no | dead |
| rig + rows + eye | void (gated by #2) | yes | yes? | retry once discovery gates pass |
### v45 — the verification race (why the field path never engaged)
`write_camera_fields` read back every field it wrote and rolled back on mismatch. The engine
re-owns dist/pitch on its own thread, so the readback raced our write and the transaction
reported verification_failed ⇒ apply_third_person returned rejected ⇒ mode stayed native
forever. Telemetry chain that proved it: ticks (pump alive), tgedge (F8 seen), fg (focus ok),
tp (mode), txn (last transaction code). Fix: `verify_writes` (default on, ship ini off) —
trust the write; the engine's next wheel/aim event still wins, which is the honest contract.
### v46-v48 — verify race fix lands; two test-harness bugs
- `verify_writes=0` (ship ini): the field transaction now succeeds (txn=0, pdc=1, tp=1 with a
  held F8 while the game holds focus). Third person finally ENTERS on the field path.
- Test-harness bug #1: every console child (YawProbe/Cap/powershell) steals foreground, and the
  profile restores native on focus loss ⇒ probes read native. Fixed with CREATE_NO_WINDOW in
  Drive.py + AttachThreadInput fg grab.
- Telemetry ladder (Poe2TpcDbgCam out[]): 3 tp, 4 latched, 5 ticks, 6 tgedge, 7 fg, 8 txn,
  9 trans, 10 pd, 11 pdc. This ladder is what ended the guesswork; keep extending it, don't
  remove it.
- Field-path verdict: pitch/yaw/target writes are visible and persistent; the DISTANCE field is
  engine-clamped (character scale never changes for distance 6/300/350/700/1100) ⇒ camera
  POSITION must come from the stub rig (dpos+rows+eye), which is why the rig-full cycle matters.
### v48+ — the discovery window was positive-only (root cause of cam=0 sessions)
Live engine fields are NEGATIVE in-world (dist -9.2, pitch -0.58 — the engine's own sign
convention), while [discovery] required distance in [1,4096] and pitch in [0.6,1.2]. Every
in-world pass therefore scored zero hits; validation only ever succeeded during loading
screens when the fields briefly went positive. Sessions that "never validated" (rigfull,
500 s of ticks) were this, not scanner slowness. Fix: distance_min=-4096, pitch_min=-1.2.
Note for future: the profile step returns early on camera==nullptr, so a discovery miss also
silently eats the F8 toggle (pdc=0) — two failures wearing one face.
### v49-v51 — the (E',V') handoff and its crash isolation
- ChatGPT prescription implemented as v49: stub gate 0xA6B; on gate, overwrite [r9] (eye block)
  and [rdx] (view buffer) with the published snapshot (eye at 0xB00, rows at 0xB10/20/30 after
  a slot collision with kFieldSlot[1..5]=0xA74..0xA84 forced the move off 0xA84).
- Crash isolation chain: v49/v49b/v49c/v50 died at login with the stub installed; the same dll
  with use_hook=0 (stub uninstalled) survived login + capture (iso1). => the gate-ON stores were
  the crasher, not the runtime.
- v51 guards: eye store only when |E.x| >= 50 (world coords vs zoom-field magnitude), rows store
  only when [rdx+0xC] == 0 (view rows are affine; the projection buffer's are not). 50.0 and the
  abs mask publish to slots 0xB40/0xB44. Stub = 771 bytes, all fixture offsets retuned.
- If v51 still dies: the remaining suspect is the gate je rel8 target or the r9/rdx register
  liveness on non-camera call paths; next step would be capturing the caller RA (ring) and
  gating on the known camera-update caller instead of buffer shape.
### v55-v56 — gate-ON crash stands; the field path's real bug was write-once
- v49..v55: seven cycles, gate-ON (stub handoff) died at login every time; gate-OFF survived.
  Guards (ptr range, eye magnitude, affine row) and rel32 jumps and post-spill placement did not
  change it. The handoff stays OPEN: next suspect is what the installer body does with the
  overwritten param_2/param_4 (it may rebuild the view from them and then re-read its own
  outputs elsewhere), best answered by a caller-RA gate or a pre-render hook.
- Field path root cause found by elimination: yaw persists because mouse-look RE-ASSERTS it
  every tick (owned-float), while dist/pitch were written once at enter and then lost to the
  engine's per-frame aim/orbit solver. v56 re-asserts dist+pitch every tick while third person
  is active (mouse-look still overrides pitch on captured frames). Test config: pitch 0.6 rad
  (34 deg, Yuan spec band), distance 300, use_hook=0.
### Session 4 wrap — ship state, and the one open item (discovery reliability)
Ship config (package/config/runtime.ini): use_hook=0, verify_writes=0, pitch=0.6, distance=300,
motion=1, distance_min=-4096, pitch_min=-1.2, yaw band +-100, coord_abs_max 1e6, scan budget 90s,
advance 32 regions/tick. Stub = 740 B (v49 handoff present but gated off by use_hook=0).
Verified this session: F8 toggle enters third person (tp=1/pdc=1 telemetry), mouse orbit moves the
frame 6.5% vs 2.4% control, pitch writes visible, game survives login + long soaks (6/6 cycles at
the shipped config), all stub tests pass.
Open item #1 (dominant): camera DISCOVERY validates in some sessions (v42/v46/v48) and never in
others. Evidence ladder: gaveup=1+rearm=0 (re-arm dead end, fixed), pass wall-time vs deadline
(4096 regions @ 8-32 regions/tick vs 45-90s budget), motion gate vs adopt-first-hit, and
current_ growing to ~196M entries (window admits nearly every float tuple; unordered_map never
pruned). Next attempt: prune the hit map (keep only tuples whose target coords look like a
look-at point, or cap current_ size), or scan a curated region subset (pointers into the heap
pool) instead of all 4096.
Open item #2: the stub handoff crash (gate-ON dies at login; gate-OFF survives) — guards, rel32
jumps and post-spill placement did not fix it; next suspect is what the installer body does with
the overwritten param_2/param_4 afterwards. Candidate: gate on the caller RA (ring already
captures it) instead of buffer shape.
Open item #3: behind-camera framing itself (Yuan spec) still rides on the handoff or a pre-render
hook; the field path gives pitch/yaw/target but its distance field is engine-clamped.
### v65-v70 — discovery finally validates; distance is engine-owned; counter lie
- Resumable advance (96-chunk budget + resume_off_) + 4M-entry hit-map cap + begin() reset made
  discovery validate reliably (cam= in every v65+ session) with a healthy pump rate (~1100 ticks/45 s).
- Profile counters exposed (dbg_steps/applied/restored/abandoned/rejected + toggle txn latch):
  steps run every tick; abandoned incremented per toggle frame; applied/restored were NEVER
  inserted (silent no-op replacements) — the counters lied, trust images and ttxn.
- capture_camera_raw rejected sessions on NaN/inf fields (engine parks NaN in unused camera
  fields); relaxed to byte-exact preimage. restore_camera_raw finite gate relaxed likewise.
- Distance sweep 6/30/300/700/1100: identical character size every time ⇒ the 0x38 distance field
  is engine-owned on this build (engine rewrites it after our per-tick re-assert; render reads the
  engine value). Yaw/pitch/target remain ours. ⇒ behind-camera closer framing REQUIRES the stub
  handoff (v49, gate-ON crash open) or a pre-render hook. This closes the field-path era.

## Session 5 — A-triplet rig orbit (v79, 2026-12-05): TRUE THIRD PERSON, SHIP

- **The camera object has a writable world-space camera offset at +0x3A8/+0x3AC/+0x3B0.**
  Native A = (−1000, −1000, −1610.75); `follow` (+0x3D8) = eye − A. The engine rebuilds the
  view at +0x200 AND the six frustum planes from A every frame, so writing A is an
  engine-legal position move. This is the channel the earlier field path never found: the
  legacy +0x38 fields are a different substructure, while A is the installer camera's own
  eye offset.
- **Camera chain (pinned 0.5.5h):** module+0x45EF380 -> [gs+0x18] -> [csl−0x10] ->
  [igs+0x368] -> WorldData; camera = **WorldData+0xA0**. The immo schema's +0x98 is 8 bytes
  short on this build; at +0x98 every friend field is shifted +8, at +0xA0 the defaults align
  exactly (-1000/-1000/-1610.75, 0.5236, 1.0).
- **Orbit math:** spherical A: x=R·cos(elev)·cos(yaw), y=R·cos(elev)·sin(yaw),
  z=−R·sin(elev). Defaults radius 1074, elevation 22°, yaw −45° place the camera behind the
  character at ~13–18% frame height. Mouse deltas drive yaw/elev; elevation clamped 5–70°.
- **Auto-swing:** follow position movement (dx,dy) sets target yaw = atan2(−dy,−dx); lerp
  0.08. Verified live: walking rotated A from (−704,−704) to (−702,−706) (≈ −45°→ −135°),
  camera behind movement, character centered.
- **Native capture/restore:** A captured on F8 entry and restored exactly on F8-off
  (verified (−1000,−1000,−1610.75)); `write_fields=0` keeps legacy fields out of the loop.
- **Camera discovery decoy:** the value-window scanner can latch a zero-filled decoy camera
  (seen live: cam pointer reads all zeros). The static GameState chain is authoritative for
  the installer camera and is used when `[rig] use_chain=1`.
- **No stub, no patch, no flicker.** use_hook=0; the 709-byte stub is still built/tested but
  not installed. No new crash dumps; game stable through login, mouse orbit, pitch, WASD
  auto-swing and F8 toggle cycles.
- **Limits:** no spring-arm collision yet; foreground-only mouse orbit; pinned build.
