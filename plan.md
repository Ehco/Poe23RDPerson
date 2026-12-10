# Poe2Tpc — Third-Person Combat Camera Rework Plan

STATUS: ACTIVE — this file is the single source of truth for this task. If context is
compacted, resume from this plan. User directive (2026-12-04): *"the camera view isn't even
right either but the flickering is annoying, but you need to get the camera to be like a
third person combat camera akin to the 3d person poe2 mods you can find on youtube, look up
all third person poe2 videos and research their gameplay and see how it works from what you
can see and recreate its gameplay style"* — fully autonomous, no user involvement needed.

## 1. Current state (verified facts)

- Project: `C:\Users\Administrator\Hermes-Projects\active\poe2-third-person`
- Game: Path of Exile 2 Steam app 2694490, build 0.5.5h, pinned build doctrine (fail closed).
- Runtime: injected DLL `package/bin/poe2tpc_runtime.dll`, sha256
  `af838040290bd8e4e2a7d4e9c52977207fb558df27a08f542fb75f699ae83939` (368-byte stub, v5 —
  v4 `cc906c1d…` superseded; v5 = v4 + virtual-camera row apply).
  - v4 stub flow: prologue replay → spill xmm0/xmm6/xmm7 → `movabs r11, slot_base` →
    preload delta vec4 from slot 0x140 into xmm7 → stash engine truth (raw_view rows 0-3 →
    0x0A0, raw_basis rows 0-3 → 0x0E0, pos1/pos2 → 0x120/0x130) → live delta displacement
    (SSE `movups`/`addps`/`movups` on raw_view+0x30, raw_basis+0x30, and both pos vectors;
    delta_w=0 so w-components untouched) → restore spills → tail `jmp [rip+0]`. 368 bytes:
    prologue 23 + spills 24 (xmm0/6/7/1/2) + movabs 10 + delta preload 8 + stash 138 +
    vcam gate 10 (`cmp byte [r11+0x158],0` / `je +0x37`) + vcam rows 55 (6 slot loads +
    6 buffer stores, xmm0/1/2) + delta 62 + restores 24 + tail 14.
  - Fail closed: runtime pumps delta=(0,0,0) (native camera) until
    `camera_hook_snapshot` validates the stashed engine inputs are finite; invalid ⇒
    delta=0. Delta slot zeroed at install.
  - Byte-verified: unit test locks the whole encoding structurally (ALL PASS) and capstone
    disassembly confirms every block including `addps` (NOT addss) and `movups xmm7,[r11+0x140]`.
  - Slot layout: 0x140 delta vec4 (runtime-written), 0x150/0x154 yaw/pitch telemetry,
    0x158 axis_valid byte (1 = virtual camera armed). Reserved vcam slots: 0x000..0x02F
    out_view rows 0..2, 0x030..0x05F out_basis rows 0..2 (16B rows; stub loads each with
    aligned movups — single-copy atomicity).
- P3 (mouse orbit): CODE COMPLETE in v5. Stub applies out_view/out_basis rows 0..2 when
  axis_valid=1, then delta-displaces row3/pos on both branches (axis_valid=0 ⇒ native
  rows + delta from slot). Runtime pumps per tick (runtime.cpp hook branch): drains
  g_delta_x, accumulates g_orbit_yaw (yaw_radians_per_pixel, wrap ±π), rotates stashed
  engine rows 0..2 by Rz(yaw) into out_view/out_basis, computes axis_v=Rz(yaw)·axis_e and
  delta = axis_e*d_e − axis_v*d_v (d_e=150, d_v=150+400=550), fail-closed on any non-finite
  (falls to delta=0), arms via camera_hook_set_vcam (arm persists across updates —
  x86-TSO ordered stores, rows are 16B-atomic; disarming per update would inject native
  frames = flicker). camera_hook_set_delta clears axis_valid (F8 off / fail-closed).
  Cursor re-anchored to client center while orbiting (synthetic warps are
  MOUSE_MOVE_ABSOLUTE, not accumulated by the raw pump — no delta cancellation needed).
  Engine-native axis θ=45°, φ=48.72°; orbit radius d_v=550 (native 150 + pull-back 400).
- P3 mouse-orbit (v5) LIVE-REJECTED (user report, pid 40764): cursor locked + black-ish
  view — cursor re-anchor (SetCursorPos) captured the pointer game-wide; mouse orbit is
  fundamentally wrong for PoE2 (mouse is the primary gameplay input). v5-orbit runtime
  reverted in code: hook branch back to delta-only third person (v3-proven, non-black),
  g_orbit_yaw pinned 0, stub vcam branch dormant (axis_valid stays 0; the 368-byte stub
  and its tests/capstone checks are RETAINED for future safe-row experiments).
  v6 interim (delta-only revert): `8bf409044259450ae328cd96bc3b2369bd20b60536a8c3a058b5b0cfc5abd707`.
- v7 SAFE ORBIT (live now): runtime DLL `fd3d969f58209e92fa418a4369173815b8af8f391da6fe94effdd7cda93b6556`.
  Arrow-key orbit (hold LEFT/RIGHT, 0.01 rad/tick); raw_view rows 0..2 rotated by Rz(yaw)
  into out_view; out_basis = stashed rows UNCHANGED (raw_basis is a SCALE matrix —
  diag ~1.57/3.73/1.03 — rotating it is what blacked v5); delta = axis_e*150 - axis_v*550
  fail-closed behind an orthonormality gate (unit rows, |dot|<0.15, |1-norm|<0.15);
  invalid tick => g_orbit_yaw=0 + delta-only. Mouse 100% free. Injected: injector PASS.
  DEPLOY GOTCHA (bit twice, now locked in): Copy-Item to package/bin can SILENTLY fail
  while the game holds the DLL — the "DEPLOYED af838040..." echo was the STALE hash.
  ALWAYS: taskkill first, then Copy-Item, then re-hash $dst and compare to $src.
  Camera orbiting, if re-added later, must use edge-pan or modifier+mouse that releases
  instantly — NEVER raw mouse capture with cursor re-anchor (mouse = gameplay input).
- v8 (ring-instrumented, 426-byte stub): forensic ring captures [raw_view row3][applied delta]
  [rdx ptr][r8 ptr] per installer call (counter u64 @slot+0x160, 32x48B entries @slot+0x200).
  v8 CRASHED the game (wrong REX prefixes moved ring ptr into rdx; unmasked counter let
  index grow unbounded). Fixed v9 = v8 + `and r10d,0x1f` mask + correct REX (0x45/0x45/0x4F),
  runtime `fd019aa2b641f1c4917126e259af315689e997fbf44b8255ef8897ad07946a38`. Ring proven live:
  11245 calls / 40s, game stable. Gate rule for any new stub code: (1) capstone disassembly
  assertion of intended registers, (2) byte-lock test, (3) index-mask check on any buffer
  arithmetic — capstone caught the rdx/r10 mixup that byte-lock missed.
  Ring dump procedure: poll slot+0x160; when >0 the last 32 calls are in slot+0x200..0x7FF.
  NEXT: user logs in -> F8 -> stand still ~3s -> dump ring -> identify engine feedback source
  -> feedback-cancellation fix (v10).
- 2026-12-04 v10 FIX (root cause CONFIRMED + implemented): ring dump shows the engine calls
  the installer on TWO buffers per frame; buffer B receives the PREVIOUS buffer A's displaced
  camera as raw input (row3 == native + delta_true, alternating deterministically).
  Delta applied to B = second displacement -> engine clamps -> 2x-rate oscillation (flicker).
  Fix: feedback cancellation IN THE STUB - per-lane |ref - row3 + delta_true| < 0.5 detection
  (ref at slot 0x170, auto-initializes, tracks native each native call; native calls land
  ~400 away from the feedback test, impossible to confuse with movement). Feedback call =>
  delta zeroed (xorps xmm7,xmm7) => displacement applied exactly once per camera, idempotent.
  Native ref/abs-mask/eps constants at slots 0x170/0x180/0x188 (runtime-initialized at install).
  v10 stub = 487 bytes. CRASH LESSON (two crashes this round, both my encoding bugs, both
  caught by event-log offset == installer RVA): (1) modrm mod field must match displacement
  size — mod=01 with a disp32 emitted desyncs the byte stream into garbage that writes
  through the engine's own frame; (2) movmskps is 0F 50 WITHOUT 0x66 and reads the rm field's
  xmm. The byte-lock test CANNOT catch encoding errors (it asserts the same bytes the stub
  emits) - capstone semantic decode of the built stub is the only real gate and is MANDATORY
  for every stub edit. Runtime hash: a279bb211c6f8ebae697206045eb8d80c2a7b6644ae06c33288ea83585417d3b.
- Sanctioned engine contact (ONLY one): installer hook at module RVA `0x11B2FD0`.
  The engine recomputes the camera every frame from code constants; value-level field
  writes do not survive. So all camera control flows through the installer stub delta.
- Current stub behavior: adds `delta = third_person.distance × kCameraViewAxis`
  (kCameraViewAxis = (0.4665306, 0.4665306, 0.7514641), a fixed isometric axis) to:
  - raw_view translation `rdx+0x30..0x38`
  - raw_basis translation `r8+0x30..0x38` (row 3 = camera world position)
  - raw camera position vectors `[rsp+0x1a0]` and `[rsp+0x1a8]` (packed to cam+0x240/+0x368)
- Known camera-object fields (installer output): raw_view→cam+0x200 and cam+0x2A8,
  raw_basis→cam+0x180 and cam+0x2E8, posvec1→cam+0x240, posvec2→cam+0x368.
  Engine native distance from player: 150.0 units along axis (live-verified).
  Camera block layout: pos +0x08..0x14, dist field +0x38 = 150.0, axis +0x3C..0x44
  (per runtime.ini [layout] — used by the old discovery path, not the hook path).
- Hook path currently EARLY-RETURNS before mouse look (runtime.cpp ~line 483): mouse look,
  pitch, shoulder are all dead in the hook path. That is why the view "isn't even right":
  the view is the native isometric diagonal pulled back 400 units — a zoomed-out native
  view, not a third-person camera. No mouse orbit, no character-relative framing.
- Flicker report: user reports millisecond flicker (momentary native "over the player"
  view) — persists even with all four raw buffers displaced by the 335-byte stub.
  GDI burst captures (567 frames, ~45 fps, GDI PrintWindow+GetDIBits) showed ZERO native
  reversion frames. So either GDI misses sub-frame flicker or the flicker is triggered by
  conditions my captures didn't exercise (mouse input, camera motion, panels).
- Capture method for this game (exclusive-fullscreen): GDI `PrintWindow(hwnd, hdc, 2)` +
  GetDIBits. dxcam duplication and windows-capture both fail on this game.
- venv python: `C:\Users\Administrator\AppData\Local\hermes\installs\bd3acbc64406c95b\environments\d198dea2402d411583e413c3f19d5bda\venv/Scripts/python.exe`
  (numpy, capstone, PIL). MSVC build: PowerShell wrapper calling
  `build_obj/build_runtime.cmd` → `C:\BuildTools\VC\Auxiliary\Build\vcvars64.bat`,
  canonical cl command in `docs/BUILDING.md` (`src\native\*.cpp`).
- Hotkeys: F8 = toggle third person, F9 = switch shoulder. Raw input: g_delta_x/g_delta_y
  atomics fed by the raw-input pump; `drain_mouse_delta()` consumes per tick.

## 2. Research result — target gameplay style (Yuan third-person PoE2 mod)

From Yuan's videos (Act 1 full TP playthrough, Sekhemas TP, 3 boss fights, Druid TP) and
the standard TP-mod corpus (RE recvx THIRDPERSON.md, EnhancedThirdPerson, Empress3P):

1. Camera sits BEHIND the character, character always centered and fully visible on screen.
2. Mouse movement ORBITS the camera around the character (Soulslike): mouse X = yaw,
   mouse Y = pitch, cursor captured and re-anchored to the aim point so click-targeting
   still aims where the camera looks. Panels/alt free the cursor.
3. Camera pitch is adjustable within a band (never below horizon, never fully overhead);
   default framing is a modest downward pitch looking over the character's head
   (config: pitch 0.35 rad ≈ 20°, distance 400 units).
4. Combat plays in this camera: dodge rolls and skills are seen third-person,
   cursor-based targeting unchanged.
5. Character movement stays PoE2-native click-based (transcript confirms movement was
   "modified" but targeting is engine-cursor-driven).

## 3. The fix — architecture change (virtual camera, replaces delta-patching)

Delta-patching along one fixed axis can never produce an orbiting third-person camera and
leaves at least one engine consumer disagreeing with the shifted view (the flicker). New
model: **the runtime owns the whole camera transform; the stub copies it in wholesale.**

### 3.1 Slot layout (delta region base, 0x800 bytes, RWX, allocated at stub base+0x000)
```
0x000 out_view[16 float]    raw_view replacement (4x4)
0x040 out_basis[16 float]   raw_basis replacement (4x4)
0x080 out_pos1[3]  out_pos2[3]   camera world position for the two stack-arg vectors
0x0A0 in_view[16]           STASH of the engine's raw_view (copied BEFORE overwrite)
0x0E0 in_basis[16]          STASH of the engine's raw_basis
0x120 raw_pos1[3]  raw_pos2[3]   STASH of the raw pos vectors
0x130 enable flag (u32)     runtime sets 1 once it has written a valid out_*
0x138 yaw float  0x13C pitch float (debug/telemetry)
```

### 3.2 Stub (v4) — every installer call
1. Replay engine prologue verbatim (23 B) + xmm5/xmm6 spill.
2. Copy raw_view/raw_basis/pos1/pos2 INTO the `in_*` stash slots (engine truth, this frame).
3. If `enable == 1`: overwrite raw_view/raw_basis/pos1/pos2 FROM the `out_*` slots.
   If `enable == 0`: leave buffers untouched (native camera).
4. Restore xmm5/xmm6, tail-jmp (jmp r10, absolute, clobber-free) to installer+23.
Encoding rules (proven): REX.B `0x41` on all r8-addressed ops; `movabs r11/r10` forms
verified with capstone; spill/restore order per unit test; stub cap 2000 B, region cap check.
Unit tests extend test_camera_hook_stub.cpp (structural offsets, byte-exact asserts).

### 3.3 Runtime pump (game-thread tick, hook path)
1. F8 toggles `g_hook_third_person_active`; enable flag follows it.
2. F9 flips shoulder sign (existing profile semantics).
3. Mouse look: feed MouseLookModel (existing pure model) — raw delta, client rect,
   alt_held; captured ⇒ accumulate `yaw += dx×yaw_per_px`,
   `pitch = clamp(pitch + dy×pitch_per_px, 0.05, 1.2)`; warp cursor to aim point.
4. Read stash: engine cam_pos = in_basis row 3; player_pos = cam_pos + kCameraViewAxis × 150
   (both known constants/verified). Validate: all finite, |player−prev| ≤ 1000; reject torn
   or bad ticks (hold previous).
5. Build virtual camera (new PURE model `virtual_camera_model`):
   - axis = (cos p·cos y, cos p·sin y, sin p), y starts at native 45° so F8-on preserves
     today's pull-back look; pitch starts at config third_person.pitch (0.35).
   - forward = axis; right = normalize(cross(world_up, forward)); up = cross(forward, right).
   - camera_pos = player − axis × third_person.distance + right × (shoulder×offset_scale).
   - out_view = [right; up; forward; camera_pos]; out_basis = inverse of out_view
     (verify empirically against stashed native raw_basis: rebuild native matrix from
     known native yaw/pitch/dist and diff against in_view/in_basis — this validates the
     row convention and the basis relationship BEFORE anything goes live).
   - out_pos1 = out_pos2 = camera_pos.
6. Validation gate: matrix components finite, vectors unit-ish (|1−len| < 0.05). Only then
   write out_* and set enable=1. Culling follows automatically (installs from raw inputs).
7. Telemetry: write yaw/pitch/camera_pos to session CSV.

### 3.4 Convention verification (before any live enable)
With mouse look IDLE and F8 ON: virtual camera computed at native yaw (45°)/native pitch
(0.8515 rad)/distance 150+400 along native axis must reproduce in_view + current delta
within float tolerance. If the rebuilt matrix ≠ stashed matrix + expected delta, the
convention (row vs column, basis relationship) is wrong → fix builder offline, do NOT
guess live. This is the anti-black-screen gate (the 2026-12-04 xmm6 lesson).

## 4. Flicker strategy

The virtual camera makes every installer field self-consistent each frame — the partial-
displacement flicker class is structurally eliminated. Verification:
1. 567-frame GDI burst with mouse motion + F8 toggles; frame-diff must stay below the
   native-reversion signature (34.42 mean-pixel-diff).
2. Vision-review of any spike frames.
3. If flicker STILL occurs (user-perceived), instrument: stashed raw inputs each call +
   frame counter; hunt a second camera consumer outside the installer.

## 5. Test plan

- Unit: test_camera_hook_stub.cpp v4 (encoding, offsets, capacity 2000 B, spill/restore,
  no delta math anymore — replace/copy asserts). virtual_camera_model tests (native-repro
  identity test, pitch clamps, yaw wrap, shoulder symmetry).
- Live: build → kill game (taskkill PathOfExile*) → copy DLL → update manifest → steam
  -applaunch 2694490 → Wait-Process → inject (Start-Poe2Tpc.ps1) → F8 → verify enable=1,
  mouse orbit live (GDI captures at known mouse inputs; character stays centered; camera
  yaw follows mouse), F8-off = instant native.
- Build/run recipes: build_test.cmd / build_runtime.cmd via
  `powershell -NoProfile -File - <<'PS'  cmd /c 'C:\...\build_obj\build_runtime.cmd'`
  (git-bash `$` gets eaten — always heredoc or single-quote).
- Deploy: package/bin + manifest update, then launch (background terminal, `&` blocks
  in bash — use the background terminal facility).

## 6. Phases

- P1: slot layout + stub v4/v5 (stash/apply) — DONE, ALL STUB TESTS PASS (67+ asserts),
  capstone-verified (ALL CAPSTONE CHECKS PASS).
- P2: runtime pump rewire (mouse look + virtual camera builder + validation gate) —
  DONE (v5: g_orbit_yaw, Rz row rotation, delta = axis_e·d_e − axis_v·d_v, fail-closed).
- P3: live inject + verify (F8 on/off, mouse orbit, character centered, flicker checks) —
  v5 INJECTED pid 40764, injector PASS; in-world verification PENDING (user login).
- P4: polish — pitch default/feel, shoulder offset scale, cursor aim-band tuning,
  panel/alt handling, optional: camera auto-swing behind character (Phase D, needs
  character facing read — only if P1–P3 land clean).
- P5: docs (PLAYER_GUIDE update), immutable release package + manifest, PROJECT_STATUS.md.

## 7. Risks / doctrine

- Engine update mid-work must not redirect execution: stub copies data only, prologue
  replayed verbatim, all clobbered regs spilled and restored (xmm5/xmm6 pattern proven).
- Black-screen incident history (xmm6 ABI violation) → capstone-verify EVERY built stub
  byte-for-byte against expected encoding before touching the game; unit tests + capstone
  disasm of the live stub in memory.
- Torn reads (stub game thread vs runtime pump thread): validate everything, hold previous
  on bad data. Camera trail ≤ 1 tick; engine's own smoothing absorbs it.
- Fail closed: any validation failure ⇒ enable stays 0 (native camera), never a partial
  displacement.

## v11 (eps slot collision) + v12 (delta-only, vcam dormant) — 2026-12-03
- v10 live probe exposed slot collision: kEpsSlot=0x188 overlapped kAbsMaskSlot (16-byte vec4 at 0x180..0x18F). Runtime eps-init overwrote mask lanes 2/3 with 0x3f000000 → andps mask garbage → z-lane |e| < 0.5 spuriously → feedback branch on almost every call → delta zeroed → displacement dead, flicker persisted. FIX: kEpsSlot=0x190 + compile-time slot-map static_asserts (overlap impossible again).
- v11 live ring: feedback cancellation VERIFIED CORRECT — 16 calls DISP (delta applied once, row3 native→displaced), 16 calls ZERO (engine echoed displaced row3, delta zeroed), outputs identical. Feedback loop math closed.
- BUT axis_valid=1 with stub-written out_view row2=(0.729, 3e-43, 0, 0) — runtime vcam row computation produced garbage rotation rows; engine was served corrupt camera basis every call. v12: vcam branch disabled in runtime (delta-only doctrine + feedback cancellation; rotation 100% engine-authored). Runtime hash 2e6ea809… live pid 20312→new instance.
- Doctrine: rotation rows are NEVER stub-written until vcam row-computation bug is understood; delta-only + feedback cancellation is the safe core.

## v13 (field_distance drive) + v14 (caller-identity probe) — 2026-12-04
- v13 (hash bf70bbc0): drive engine's own camera-state float (field_distance, layout 0x38) = native+400 per tick while F8 on; stub delta forced 0. USER VERDICT: no camera movement, flicker GONE (delta=0 → flicker-free confirmed), charge-orb fly-back side effect after F8 (orbs anchor to cursor→world projection; cosmetic, not camera-path).
- Empirical doctrine update: displacement applied ONLY through the installer hook (or only partially) causes the flicker; the engine's per-frame double-buffered camera pipeline needs the displacement applied where BOTH consumers see it — caller identity required.
- Static E8 xref to installer RVA 0x11B2FD0 = none (indirect callers). v14: caller-RA probe in stub — RA from [rsp+0x178] (post-prologue), `4C 8B 94 24 78 01 00 00` into r10, stored `4D 89 93` (REX.WRB — 0x49/0x4B mis-encode stores rdx/rdx; capstone gate caught both, byte-lock missed them) to kCallerLastSlot=0x1C0 / kCallerNativeSlot=0x1C8 / kCallerFeedbackSlot=0x1D0.
- v14 pos1/pos2 (args at rsp+0x1A0/0x1A8): STASHED, NOT displaced (last nonzero-mod path; v13 all-zero = flicker-free). v14 delta-apply = view row3 + basis row3 only (24B). Delta restored in runtime (−400·kCameraViewAxis), vcam branch stays dormant, v13 field_distance drive removed.
- v14 gates: byte-lock ALL STUB TESTS PASS (478 bytes); capstone semantic gate: 3 caller stores decode as [r11+0x1C0/0x1C8/0x1D0], r10; RA load from [rsp+0x178]; je/jne/jmp targets in range. Build output lands in build_obj\next\ (NOT ext\ — misread earlier, don't hash package/bin before Copy-Item).
- v14 build hash 88f41eae… (deployed, see below for live readout).

## Phase 2 goal (user request 2026-12-04, after v14 lands)
Port the camera system from https://github.com/thegamerbay/gmod-rotating-third-person
(GMod Lua addon, Haydee-style over-the-shoulder camera) onto this PoE2 third-person mod:
over-the-shoulder framing, camera auto-swing/lerp behind movement, mouse orbit around
player, customizable sensitivity/offsets — implemented with this project's runtime/stub
machinery once the base camera displacement is live and stable. Read its lua/ source
for exact behavior params before implementing.

## v16 root cause + plan (recorded 2026-12-04, pre-handoff)
Flicker/reset-to-native = v10 positional feedback-cancel misfires on native calls
when the native buffer (0x30fecdb1348, delta=0) row3 lands within eps(0.5) of the
displaced cluster (0x6f113ff3f0/0x6f123ff990..., row3 == native_ref exactly, delta applied).
Live ring evidence 2026-12-04: buffer A (native) calls get delta=0; buffer B (feedback)
calls carry delta=-400*axis; native_ref slot equals buffer-A row3 exactly.
FIX v16: replace positional detection with buffer-identity detection keyed on the raw
rdx pointer: stub stashes caller rdx; runtime learns the gameplay buffer by observing
row3 movement across installer calls (displaced cluster moves with player, feedback
cluster equals native_ref); slot 0x1B8 = gameplay buffer rdx (0=undecided -> apply delta
to any buffer whose row3 matches the displaced cluster, i.e. current behavior).
Stub-edit gate: capstone-semantic-decode before patching (standing rule).
Then live-verify: buffer-A calls always delta=0, buffer-B calls delta=-400*axis, zero
zero-delta calls on the gameplay buffer for 60s+ while moving, and confirm the flicker
is gone in-game (player-visible test, report result).

## v16 identity-cancel encoding fix + live validation (2026-12-04)
ROOT CAUSE (AV PathOfExileSteam.exe.47136.dmp 03:24:00): cancel block emitted
'4C 3B 13'/'4C 89 13' — both decode on rbx ([rbx]/[rbx+0x1B0]), not [r11+disp32].
Engine hands off rbx=0xa00 -> stub deref'd 0xa00. Correct encodings (capstone+objdump
cross-verified): cmp = 49 3B 93 <0x1B0>, record = 49 89 93 <0x1B0> (REX.WXB, no SIB).
Test kCmp/kRec byte-lock updated; ALL STUB TESTS PASS (424 B); capstone semantic gate:
zero rbx refs outside the replayed prologue, rdx-direct throughout.
LIVE (PID 23108, DLL ac76b5f7fd537cec): cancel block @0x14d003e0000, channel 0x1B0
recorded (0x4f2bff370), ring ~15020 calls, delta slot = 400*axis (|delta|=400 exact),
fail-closed axis_valid=0; no crash dumps after 03:24.
Pending (user-side, per plan.md:229): login -> character select -> Play, then in-game
identity/flicker test: feedback-buffer calls delta=0, native-buffer calls delta=400*axis
on the ring, zero double-displacement while moving (F8 on).

## PIVOT v17 (2026-12-04, user decision): engine camera-state path — argument displacement CLOSED
USER OBSERVATION (post-close): current v16 = normal native camera disjointed ~5 char-spaces
NE of the player, no third person, flashing strongly reduced. Mechanism explained: stub
displaces the RENDER input buffer while the engine's own camera state keeps native values —
exactly the wrong-layer signature predicted by doctrine. v16 argument displacement is CLOSED
as an approach (kept only as infrastructure: ring/probe/slots).
DECISION: pivot to the engine's own camera-state fields (engine-legal third person).
v13 evidence to rebuild on: field_distance (layout 0x38) drive => no movement but flicker
GONE; charge-orb anchor side effect. Open questions before any new code:
 1. Was 0x38 actually read per-frame by the engine, or cached/clamped at call time?
 2. Caller code (v14 RA probe slots 0x1C0-0x1D0) — disassemble installer callers to find
    where distance is consumed/clamped; engine zoom is 2 discrete levels (Config.ini
    zoom_in/zoom_out keybinds = events, not a float field).
 3. Re-run v13-style drive WITH identity-cancel active (v16 infra) so no flicker confounds
    the experiment; value sweep: 150 (native), native+1..+400 (clamp test).

## v17 breakthrough: the engine HAS a raw distance channel (caller-stack float)
Static xref of installer 0x11B2FD0 (E8/E9, whole .text): 8 direct callers — the earlier
"none (indirect callers)" finding was WRONG. Every caller: installer(this=camera_object, ...),
camera state layout: 0x260=dist float (float32), 0x2a8..0x318=matrices, 0x1c0=engine basis.
Installer reads [rsp+0x1B0] = caller's distance INPUT at 0x11b3237:
    movss xmm0,[rsp+0x1b0] ; comiss 0 -> jbe default -> mulss 0.0133333 -> [rdi+0x254]=zoom.
i.e. the engine computes its own camera state FROM the caller's float each call. v13 failed
(field 0x38 write) because it fed the engine a value while the engine's own pipeline then
recomputed from the caller float anyway — the caller-float is the true input.
V17 PLAN: stub (F8 on) overwrites the caller float at [rsp+0x1b0] with a runtime-provided
third-person raw value. Engine then computes its own state = displaced camera (engine-legal
zoom-out, same channel as scroll). Native distance 150 => raw=1000 (1000*0.15=150);
third-person raw=2667 => distance 400. Delta math for the buffer displacement stays
on-axis: delta = raw*0.15 - 150, computed from the slot; v16 identity-cancel stays active
so feedback buffer never double-displaces.

## v17 build: engine distance-channel override (2026-12-04)
DLL 88cf28dc091b9447. Stub 442B: raw_tp override block at stub+0x50
(mov eax,[r11+0x1F0]; test; jz native; mov [rsp+0x1B0],eax). ALL STUB TESTS PASS (442).
Runtime: raw_tp = (native 150 + validated delta magnitude) / 0.0133333 (engine constant
at installer 0x11b3249; raw 11250 = native 150), clamped >= native, 0 = native when F8
off or adapter refuses. raw_tp slot zero-init at install => inert until armed.
LIVE TEST (user login): F8 on -> engine itself computes third-person state; verify
view distance grows to config third_person.distance (400 => raw 41250) AND the disjointed
rendering is GONE (engine state == render input). If distance doesn't scale 1:1 with
0.0133333, calibrate kRawZoomScale from the live delta-slot measurement (one read).

## Standing session rules (added 2026-12-04, user directives — follow these every session)
1. LOGIN IS NOT USER-GATED. At the login screen press Enter, wait ~1.5s, press Enter
   again; the game loads into the world automatically. F8 is also agent-operable —
   the agent drives login and F8 itself; never ask the user to do it.
2. NEVER STEAL THE USER'S INPUT FOCUS. Do not use SendInput/SendKeys-style global
   input, SetForegroundWindow, window activation, or any UI automation that can pull
   focus away from the user's own applications mid-keystroke. The user had to
   re-click chat boxes repeatedly because of this (2026-12-04). If a step truly needs
   synthetic input, use background-sent input (PostMessage to the game window) or
   pause and ask — but prefer verifying via memory dumps/logs, not live input.

## v17g raw_tp channel — live-verified (2026-12-04)
- ROOT CAUSE of v17c instant crashes: the raw_tp block's xmm4 RESTORE emitted
  `41 0F 10 A4 24 B0 01 00 00` (movss's byte tail) instead of `41 0F 10 A3 d0 01 00 00`
  (movups xmm4,[r11+0x1D0]) — a 1-byte shift; the engine resumed decode mid-instruction
  and AV'd. Fix in camera_hook.cpp (restore line) + test constants (kRawTpRt -> A3).
- Control test (raw_tp block #if 0, stub 434 B): game stable => pre-v17 machinery fine;
  raw_tp block was the sole fault.
- v17g: stub.bin rebuilt (473 B), ALL STUB TESTS PASS, DLL e45ed477258bc835 deployed.
  Live process 53888: head@base+0x11B2FD0 patched (FF 25 thunk), stub raw_tp block on
  disk matches stub.bin byte-for-byte, raw_tp=41250 armed, delta=(-186.6,-186.6,-300.6),
  game alive >90 s past injection through login — channel executes crash-free.
- NOTE: delta = -(150+400)/… uses third_person.distance=400 (config), not a 1/75-scale
  mismatch; raw_tp=41250 = (150+400)/(1/75)=41250 ✓ engine computes camera itself.
- Verification flow that works agent-side: launch -> wait pid -> inject (4 args) ->
  PostMessage WM_KEYDOWN VK_RETURN x2 (1.5 s apart) to game hwnd -> game loads into world.
  F8 toggling via synthetic input does NOT work (runtime pumps GetAsyncKeyState);
  hook defaults to third_person=true at install, so no F8 needed for raw_tp arming.

## v79 — A-TRIPLET RIG ORBIT (2026-12-05, SHIP)
- **True third-person camera achieved without a stub/patch.** The installer camera object's
  A triplet at +0x3A8/+0x3AC/+0x3B0 is a world-space camera offset from the follow point
  (+0x3D8); the engine rebuilds view AND frustum from it every frame. Writing it orbits the
  camera around the character; render/cull stay consistent, no flicker.
- Camera chain (pinned 0.5.5h): module+0x45EF380 -> [gs+0x18] -> [csl-0x10] ->
  [igs+0x368] -> WorldData; camera = WorldData+0xA0. (0xA0 vs immo 0x98 = 8-byte shift;
  friend field map offsets align at 0xA0.) All reads SEH-guarded; view-row norm gate.
- Runtime `[rig]`: radius 1074, elevation 22°, yaw −45°; mouse yaw/pitch from MouseLookModel
  deltas; auto-swing from follow-position movement (target atan2(-dy,-dx), lerp 0.08);
  F8 toggle; F9 auto-swing toggle. `write_fields=0` skips legacy layout writes.
- Native A captured on entry / restored on F8-off (verified -1000,-1000,-1610.75); auto-enter
  with foreground gate; F8-off intent suppresses auto re-entry.
- Live verified: mouse orbit, mouse pitch, WASD move auto-swing (A rotated -45° to ~-135°),
  native restore. Build v79; BUILD OK, ALL STUB TESTS PASS; config PASS. No new crash dumps.
- Details: docs/RIG_ORBIT.md; player guide + package README updated.
