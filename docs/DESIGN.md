# Poe2Tpc — Design

Poe2Tpc is a third-person camera mod for Path of Exile 2 (Steam app 2694490, DirectX 12).
It runs entirely inside the game process, injected at the player's request, and it is built
around one idea: **the mod may only do things it can undo, and it may do nothing at all
rather than guess.**

## Architecture

```
package/                     player-facing folder (immutable release)
  Start Poe2Tpc.cmd / Stop Poe2Tpc.cmd     double-click wrappers
  Start-Poe2Tpc.ps1 / Stop-Poe2Tpc.ps1     verification + launch logic
  bin/Poe2Tpc.Injector.exe                 32/64-bit host: finds the game, validates, injects
  bin/poe2tpc_runtime.dll                  the runtime (this file is the mod)
  bin/package-manifest.json                SHA-256 of every shipped file
  config/runtime.ini                       the player's settings (parsed strictly)

src/native/                  the runtime: pure models + Win32 shell
src/Poe2Tpc.Injector/        injector (loads the runtime into the running game)
src/Poe2Tpc.ValidateBuild/   offline supported-build validator (no game process touched)
config/supported-builds.json pinned client builds (SHA-256)
```

The runtime is layered so that all camera logic is **pure C++ models with no Win32 and no
game memory** (`ProfileSwitchModel`, `MouseLookModel`, `CollisionModel`, `DiscoveryModel`,
`CameraMemoryAccess` interface). The Win32 shell is thin: it feeds frames into the models and
performs reads/writes through a single `CameraMemoryAccess` implementation that wraps every
dereference in SEH. Tests fake the same interface; nothing in the models dereferences game
memory directly.

The runtime's lifecycle is a single honest phase machine (`Poe2TpcPhase` in
`poe2tpc_api.h`): `inert → validating → ready_validation_only → active`, with `stop_requested
→ stopped_resident → shutdown_pending` on the way out and `rejected_*` states for refusal.
A remote stop is *logical*: the camera is restored, observation ends, the telemetry writer is
joined with a bounded timeout, and the runtime stays resident but inactive until the game
exits. It never unloads itself, never detaches, never kills a thread.

### The frame pump: window-subclass, not engine hooks

The runtime **does not hook engine code.** It takes no detours, patches no instructions, and
replaces no vtables anywhere in `PathOfExile_x64Steam.exe` or its DLLs. Instead it subclasses the
game's own top-level window (`SetWindowSubclass`-style ownership of the window procedure) and
pumps its per-frame state from there. The subclass owns one thing — the pump — and nothing
else: it reads game state, feeds the models, and writes only the camera fields named in
`runtime.ini`. Because no engine function is intercepted, an engine update cannot silently
redirect our execution path; and when the game quits, the window goes away and the runtime
becomes inert with it. `hooks_installed` in the runtime status is reported honestly; under
this design it stays 0 for engine code.

### Fail closed, always

1. **Pinned client builds.** Before anything else, the runtime SHA-256s the installed
   `PathOfExile_x64Steam.exe` and requires an exact match against `config/supported-builds.json`
   (`Poe2TpcValidateKnownFiles`). TBD or missing hashes are refused. An unpinned client gets
   `rejected_build` — the mod refuses to load rather than run against unknown memory.
   `src/Poe2Tpc.ValidateBuild` performs the same check offline, for developers and for the
   launcher, and never touches the game process.
2. **Strict settings.** `runtime.ini` is parsed by `load_runtime_config`
   (`src/native/runtime_config.cpp`): every section/key is required, values must parse fully
   and fall inside validated ranges (`validate_runtime_config`), and a violation rejects the
   whole file — no per-key fallbacks. The launcher checks the file with the runtime's own
   parser (`--check-config`) before anything touches the game.
3. **Fail-closed camera discovery.** PoE 2 exports no camera singleton. Candidate addresses
   arrive from configuration (discovered offline, per pinned build, by the ValidateBuild
   scan) and each candidate must pass a live predicate — distance in window, pitch in window,
   all six fields finite — on two consecutive frames. A candidate that fails twice is latched
   off. If no candidate validates, the runtime refuses control and stays **inert**; it does
   not guess.
4. **Camera layout guard.** Offsets are validated before any write: non-zero, 4-byte aligned,
   inside a 0x4000 guard window, and no two fields aliasing each other. The culling field gets
   the same guard and may not alias a layout field.

### Ownership overlays

The mod never fights the game for a field. Every camera field is written through an
**ownership overlay**: a field may be written only if it still holds the value *we* last wrote
(or the engine's own clamp of it). If the game wrote the field behind our back, the overlay
yields control and the mod stops touching that field for the excursion. Field writes go
through `write_camera_fields`: a transaction captures a journal, writes, verifies the read-
back, and rolls back on any failure — all-or-nothing per transaction. `F8` capture/restore is
byte-exact: on entering third person the native camera state is snapshotted; on exit exactly
those bytes are restored and verified (`restore_camera_raw` reports failure, never hides it).
A world load mid-excursion changes the camera object identity — the excursion is *abandoned*
(the game restored its own bytes with the old object), never falsely "restored".

### Virtual zoom

The engine's own distance field drives targeting reach, so it is *held* at
`[virtual_zoom].engine_distance` while the camera is *drawn* at a separate visual distance
between `min` and `max`. Scrolling changes the visual distance only; targeting reach stays
stable, and every engine value the mod did not name is left alone.

### Culling fix

PoE 2 culls terrain and props against a cutoff tied to the engine's own camera distance — a
plane/distance test evaluated from the native camera position. In third person the camera is
drawn pulled back while the engine's native reach stays at its default; anything beyond the
culling cutoff — including terrain *ahead of the player* and the ground the camera itself now
hangs over — falls outside the cull volume and disappears: the familiar clipped terrain edge
in front of you. The fix is minimal and reversible: while third person is active, the runtime
writes `[culling].distance` into the camera's culling distance field (`[culling].offset`,
validated against the same guard rules and checked for aliasing against every `[layout]`
field), and when third person ends — F8, shoulder faults, session change, or stop — the
engine's original value is restored **exactly** (preimage byte, verified by read-back through
the same ownership-overlay machinery as every other write). The engine's value is never
permanently modified; the field returns to its native value the moment control ends.

### Strict settings, immutable releases

`runtime.ini` is validated before the game is touched (see Fail closed §2). Releases are
immutable: every file in `package/bin` is recorded in `package-manifest.json` with its
SHA-256 at release time, the launcher re-verifies each hash (and clears the downloaded-file
zone mark) before running anything, and a modified or damaged file stops the launcher with a
plain message. The mod never installs into the game folder, never edits game files, and never
writes to the player's `poe2_production_Config.ini`; the game's own config under
`%USERPROFILE%/Documents/My Games/Path of Exile 2/` is read-only to us.

### Telemetry

The runtime writes a session CSV (frame, phase, camera-found, write/restore counters,
mouse-look transitions). Telemetry is a gate (`[features].telemetry`) and a separate writer
thread; the logical stop joins it with a bounded timeout so "writer health" is reported
honestly — a flush that cannot complete is reported, never swallowed.

## Safety rules (summary)

| Rule | Mechanism |
|---|---|
| Fail closed | pinned SHA-256 builds; strict config; discovery refuses to guess; TBD hashes load nothing |
| No engine hooks | window-subclass frame pump; 0 engine detours; engine updates can't reroute us |
| Ownership overlays | write only fields we last wrote; yield on foreign writes; transactional rollback |
| Strict settings | every key required, ranges validated, whole-file rejection |
| Immutable releases | `package-manifest.json` SHA-256 verification; no game-folder writes |
| Honest stop | logical stop, bounded writer join, stays resident-inactive until game exit |
