# Poe2Tpc v87 — depth-buffer spring arm (experimental, off by default)

Build: Path of Exile 2 Steam **0.5.5h**, D3D12 backend (`d3d12.dll` + `D3D12Core.dll`;
there is **no `d3d11.dll` module** in the game process — an earlier D3D11 assumption
sent the first implementation looking for the wrong vtables).

Runtime: `poe2tpc_runtime_v87.dll`. Source: `src/native/depth_arm.h/.cpp`, wired in
`runtime.cpp` (rig branch) and `runtime_config.cpp` (`[rig] collision_*`, `[features]
collision`).

## Why a depth buffer

The world entity list (the `l2+0x48/0x50` list the camera updater averages) holds the
player and nearby *entities* only — benches, rocks, walls and the terrain are static
meshes and never appear in it (live-verified: 1 entry in a hideout full of props). The
engine's click-to-move pick is not stored anywhere readable, and a remote-thread
identification round showed the D3D object vtables live in `D3D12Core.dll`. The depth
buffer is the one oracle that sees every rendered surface, so the spring arm tests it:
copy a small rectangle of the backbuffer depth around the character into a READBACK
texture and compare the nearest depth with the character's view depth.

## Discovery (fail-closed, retried from the rig branch)

`DepthArm::discover()`:

1. `GetModuleHandleW(L"d3d12.dll")` / `L"D3D12Core.dll"`; heap-scan committed private
   memory for qwords inside either module — those are vtable pointers at object+0, so
   the qword address IS the D3D12 object (cap 8192).
2. Vtable sanity filter (pure memory): slots 7 and 10 must be code pointers inside a
   D3D12 module; false candidates (data qwords) are skipped without any call.
3. `ID3D12Object::GetDevice` (slot 7) consensus pre-filter, then
   `ID3D12Resource::GetDesc` (slot 10, sret into a 4 KB heap buffer) on the survivors:
   dimension TEXTURE2D (3) and format in {R32_FLOAT 8, D24_UNORM_S8 43, D32_FLOAT 46,
   R32G8X24_TYPELESS 54, D32_FLOAT_S8X24 61}; largest area wins (shadow maps smaller).
4. Readback pipeline from the device: `CreateCommandAllocator` (9),
   `CreateCommandQueue` (8), `CreateFence` (36), `CreateCommandList` (12),
   `CreateCommittedResource` (27, READBACK heap 24x24 in the depth format), plus an
   event for the fence wait.

Slot indices / GUIDs are pinned to `d3d12.h` (SDK 10.0.22621) and listed in
`depth_arm.h`. Every vtable call passes explicit nulls in unused register slots: a
wrong-arity method must not read whatever the caller left in r8/r9 (a remote-thread
`Release` at slot 2 once destroyed engine-held objects and killed the renderer).

## Probe (every `[rig] collision_probe_every` ticks while third person)

`Reset` the allocator, `Reset` the command list, `CopyTextureRegion` (slot 16) the
rect_px depth rectangle at the character's screen fraction
(`collision_probe_fx/fy`, default 0.5/0.55) into staging, `Close`,
`ExecuteCommandLists` (10), `Signal` the fence (14), `SetEventOnCompletion` (9) +
3 ms wait, `Map` (8) / read min depth / `Unmap` (9). Decode: float formats read
directly; D24S8 reads `(packed >> 8) / 2^24`. Depth 0..1 converts to view distance with
`near*far/(far - z*(far-near))` using the engine planes (`collision_near/far`,
200/5000). `blocked = depth_view < player_view - collision_margin`, where
`player_view = row2 . player + row2.w` of the camera view matrix (cam+0x200).
`CollisionModel` then pulls the boom in (immediate) and extends it back after
`extend_delay_frames` clear probes; the rig writes
`radius = rig_radius_live * arm / max_arm`, floored at `collision_min_radius`.

Telemetry (`Poe2TpcDbgCam`): `out[32]` = arm bits | blocked, `out[33]` = probe depth
bits, `out[34]` = query count, `out[35]` = fail count | ready, `out[36]` = scanned
objects | discover phase. `rig_probe.py status` prints them as `arm/blk/dep/q/f/rd/objs/ph`.

## Config (`[rig]`, `[features]`)

```
[features] collision=0        ; 1 enables the arm (ship default 0, see below)
[rig]
collision_margin=80.0
collision_min_radius=140.0
collision_probe_every=4
collision_probe_fx=0.5
collision_probe_fy=0.55
collision_near=200.0
collision_far=5000.0
```

## Known issue (0.5.5h, D3D12, this box)

With `collision=1` the game AVs (`c0000005`, WER Application Error 1000) ~20-90 s after
world entry on earlier builds; the trace shows the death right after `v87: scan done`
and before `v87: identify done`. The faulting frame moves across layers (nvwgf2umx.dll
fixed offsets twice, D3D12Core.dll twice, ntdll heap fail-fast twice, KERNELBASE once),
so the arm races or corrupts something in the engine's D3D12 state rather than faulting
on its own code. Hardening applied across the session: 8192-object cap, heap scan
buffer (one-time 1 MB chunk), heap GetDesc buffer, vtable sanity filter (slots 7/10 must
be module code pointers), explicit nulls in unused register slots, per-object SEH
(`ident_one`), incremental scan+identify budgets, 8 MB pump stack, and discovery moved
to the render thread via the view-detour hook (`view_offset_hook_set_depth_step`).
With the render-thread build the client survived a 180 s soak at `collision=1` (earlier
builds died ~20 s in), but the probe still never completed a full run on this machine
(`rd=0`), and the engine also raises its own `swap_chain->Present() failed` dialog
independently of the arm. Until pinned, the arm ships **off by default**; enable with
`[features] collision=1`.

### Bisect log (build -> outcome)

| DLL | Change | Outcome |
|---|---|---|
| 413809 | first D3D11-based arm | 1 MB stack chunk overflowed the remote thread |
| 585c27 | heap scan chunk | still died at load |
| 72568df3 | discovery out of init | survived to world; gate never fired |
| 828f9428 | phase-gate fix | D3D12Core AV after scan |
| 47e613d8 | hardened scan + GetDevice prefilter | heap AV |
| d5010a07 | vtable sanity filter | heap AV |
| ba928fcf | fine traces | died between scan-done and identify-done |
| 88fb1749 | incremental discover | survived; identify stalled behind tp=0 |
| 16c1b39c | CreateFence restored; bg toggle edges | Queue Signal E_INVALIDARG dialog |
| faff445d | auto-enter latch fix | mode=1 observed; still AVed after scan |
| d25f87f4 | one-time scan chunk | nvwgf2umx AV |
| e730d254 | 8 MB pump stack | nvwgf2umx AV |
| c04395a3 | render-thread discovery | 180 s soak survived at collision=1; probe unfinished |

## Verification state

- BUILD OK, ALL STUB TESTS PASS, config PASS (validator caps `collision_probe_every`
  at 100000 so a probe-off bisect value is legal).
- `collision=0`: 3-minute soak, `tp=1 fg=1`, rig writes steady, no new WER dumps.
- `collision=1`: discovery reaches "scan done" (1024-8192 objects) then the engine AVs;
  probe/ready never observed live yet (`rd=0`).
- Orbit/mouse/cursor/reticle/movement/ground-guard behavior unchanged from v86.