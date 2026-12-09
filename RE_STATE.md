# RE_STATE — Poe23RDPerson (Poe2Tpc 0.5.5h)

Working ledger. Resume here. Last updated: 2026-12-09 (both index variants shipped + verified live; per-variant literals).

## Target & Environment

- Project: third-person camera + 13-sky palette pack mod for Path of Exile 2 (Steam 0.5.5h),
  one launcher exe. Research-only injectable; companion to
  [LocalExile2](https://github.com/Ehco/LocalExile2) (the offline PoE2 local-server project).
- Repo: <https://github.com/Ehco/Poe23RDPerson> (`main`). Working clones:
  `C:\Users\Administrator\Desktop\Poe23RDPerson-main` (user copy) and
  `C:\Users\Administrator\poe23rdperson-work\repo` (session clone).
- Workbench: <https://github.com/imm0r/PoEformance2> — the RE workbench this repo's
  camera logic is measured against; local clone `F:\Download\poe2 project\PoEformance2`.
  `schema/poe2.offsets.json` carries the WorldData camera block (FrustumCorners +0xAC,
  FrustumPlanes +0x10C, W2SMatrix +0x1A0) with drift history and invariants;
  `src/PoEformance.Game/World/CameraFrustum.cs` + `Files/CameraSight.cs` are the
  reference implementations the runtime's `world_witness.*` was ported from.
- Game (home client): `C:\Program Files (x86)\Steam\steamapps\common\Path of Exile 2`
  (Steam app 2694490). Stock index = Dec 3 revision `47c172b3...` (116,446,613 B). The dev
  machine's Dec 8 re-compressed index `88cd8911...` (122,107,222 B) is NOT on this client;
  recipe variants are keyed by index hash, so one exe serves both.
- Toolchain (verified): MSVC `C:\BuildTools` (self-located by `build_dll.bat`), .NET SDK 10,
  Rust + cargo (prepend `C:\msys64\mingw64\bin` to PATH for `dlltool` when `windows-sys`
  recompiles), Node ≥ 22 (`cd tools && npm install`), hermes venv Python
  (`uv pip install numpy opencv-python-headless Pillow` for the panorama builder).
- `src/native/build_obj/minhook.lib` is local-only: rebuild from TsudaKageyu/minhook master
  (steps in `docs/BUILDING.md`).

## Master Goals & Deliverables

1. Build from source → single-file exe + player folder. **DONE** — `BUILD.cmd`: native dll →
   injector → portable exe → friend zip → `install/` sync → `dist/` release zip.
2. Camera + skies live in game. **DONE** — "Area skies active." in the launcher log; third
   person engaged in-world; 256 weather attachments / 868 of 870 envs preset.
3. Skies on every computer (index-hash recipe variants). **DONE + verified live on this
   client** — `variants.txt` + `<indexHash>/` dirs with per-variant `literals.bin`; the release
   exe ships BOTH variants (88cd8911 + 47c172b3) and logs "Area skies active." here
   (2026-12-09). Unknown index still degrades gracefully.
4. Release-cache pruning. **DONE** — `ReleaseFiles` prunes stale
   `%LOCALAPPDATA%\Poe2Tpc\releases` dirs (lock-tolerant).
5. Professional public repo. **DONE (2026-12-08 session)** — MIT `LICENSE`, `NOTICE.md`
   (GGG/Ghidra/MinHook/npm attributions), rewritten README + regenerated banner, docs
   consolidated under `docs/` with `INDEX.md`, hygiene pass (one tracked exe; duplicate v90
   runtime dll, hb-test fixture and vendored node_modules removed from git), repo
   description set (topics PATCH silently no-ops on this token — cosmetic), release v0.5.5h refreshed with the rebuilt zip.

## Completed & Verified

- [hygiene] Root `Poe2Tpc.exe` + `Poe2Tpc-v90-smooth.zip` untracked (build outputs,
  gitignored; `BUILD.cmd` regenerates and syncs `install/`). `package/bin/poe2tpc_runtime_v90.dll`
  removed — byte-identical to `poe2tpc_runtime.dll` (manifest + `build_portable.py` updated,
  `_v90` added to the stale-version prune list). `src/launcher/hb-test drive/` fixture removed
  (unreferenced; leaked a hermes scratch path). `tools/node_modules` untracked — all three deps
  verified on npm (pathofexile-dat 16.0.1, ooz-wasm 2.0.0, pathofexile-dat-schema 8.0.0);
  lockfile committed.
- [witness] WorldData witness (PoEformance workbench logic ported into the runtime):
  `src/native/world_witness.{h,cpp}` reads the game's own camera block — FrustumCorners
  +0xAC (8×vec3 world units), FrustumPlanes +0x10C (6×16B unit INWARD normal + distance,
  planes 4/5 the near/far pair, plane 4's normal the view direction), W2SMatrix +0x1A0
  (column-major: clip.i = column i · (x,y,z,1)) — in ONE contiguous read per camera
  generation, through the same pinned chain the rig resolves (`resolve_world_data()`
  extracted from `resolve_rig_camera()`; InGameState+0x368 = WorldData). The four
  invariants are the workbench's measured ones with its tolerances: unit normals ≤1e-3
  (read gate), every corner on ≥3 planes within 1 world unit (the misalignment control:
  4 bytes off, nothing fits), the followed point inside all six, and worst corner
  off-edge < 0.5 (measured gap: honest 8.5e-6 median / 6.4e-2 worst = tearing, wrong
  reading 52.3). Followed point = rig follow +0x3D8, else the configured target fields;
  untested is reported, never guessed. Results: trace line + `Poe2TpcDbgCam` out[44..49]
  + `[witness]` ini section (optional; defaults = workbench 0.5.5 schema, so existing
  profiles get the alarm). Suite: `tests/test_world_witness.cpp` — 12 tests, all PASS
  under MSVC (synthetic agree case, misalignment control, planes-as-matrix decoy,
  unit-normal gate, player inside/outside/untested/nonfinite, 0.3-vs-0.7 tolerance
  boundary, behind-camera +inf, aspect + degenerate fallback, invalid/unreadable,
  pure helpers, config defaults/parse/rejections). DLL + portable exe rebuilt
  (exe SHA fb57da37… after the trace-path follow-up 714fb90; staged DLL hash
  matches build_obj), install/ + dist/ + friend
  zip refreshed; both runtime.ini copies pass `--check-config`. `test_models` shows
  the same 3 pre-existing failures under MSVC with and without the change (its
  reference compiler is g++/MinGW, absent on this host) — no regression.
  **UNVERIFIED IN GAME**: the witness line in trace.log on a live launch is the
  remaining check (expected `witness: agree … view=(0.4665,0.4665,0.7515)` — the
  workbench's fixed orientation across five launches).
- [docs] `CAMERA-CHANGES.txt` + `DEVELOPER-START.txt` moved to `docs/`; CAMERA-CHANGES extended
  to **47** entries (44 re-pin, 45 4K panoramas, 46 recipe variants + external skies +
  pruning, 47 sky-first render pass); `docs/PROJECT-README.md` folded into the README.
- [docs] Stale "five original skies" wording fixed everywhere (START HERE ×2, PLAYER_GUIDE ×2,
  package README, DEVELOPER-START); broken links fixed (`docs/DESIGN.md`, `PROJECT_STATUS.md`,
  `docs/OTS_RESEARCH.md`); `Start-Poe2Tpc.ps1` hotkey message corrected (F4 shoulder, not F9
  auto-swing) + manifest re-hashed; `.gitattributes` pins CRLF for bat/cmd/ini/ps1/csv/tsv/txt/vdf
  and marks binaries; `docs/INDEX.md` added.
- [2026-12-09] Sky fix + release refresh: the shipped exe carried only the 88cd8911 variant,
  so this client got stock skies ("Area skies unavailable on this asset index." at 07:53)
  despite the zip's panoramas. `prepare_area_skies.mjs`: pin assert -> optional 6th arg;
  atlas CSV falls back to the tracked in-repo copy; literals per variant. New 47c172b3 variant
  generated from this client's Bundles2 (256 attachments / 868 envs — identical assignments);
  88cd8911 variant + literals preserved byte-identical. Rebuilt on the MERGED tree (the
  WorldData-witness runtime + trace-path logging commits landed upstream mid-fix; supersedes
  fb57da37…): exe 38,427,648 B (sha 643e96dc…), runtime DLL 631,296 B, payload ships both variants. Proof run: "Area skies active.",
  patched index ae4ac976... + bundle 4fef2a0c... hash-verified, exit-restore returns stock.
  Release v0.5.5h asset re-cut + tag re-pointed at the fix; CAMERA-CHANGES #49.
- [2026-12-09 sky quality] Skies re-encoded + art swapped: five base skies from Poly Haven CC0
  HDRIs (ACES-tonemapped, graded per theme; night darkened to keep the indigo mood), Cemetery Vigil
  kept (native-4K ImageGen art), 7 variants re-derived; all 13 panoramas now native 4096×2048
  BC7_UNORM_SRGB via the vendored `tools/texconv.exe` (DirectXTex MIT). `build_pack.py`: BASE ->
  in-repo `art/`, tracked `Colour Atlas/` inputs (palette-key-dump.json + Public area palettes.csv
  rebuilt from the tracked outputs), PIN (midnight blue / violet plum -> night) + SRC extended
  (moss-olive / warm-earth-sepia -> Dreadnought) so category->sky assignments match the old pack
  exactly. 88cd8911 recipe variant dropped from `variants.txt` (stale hashes; regenerate on the dev
  machine). Proof run: "Area skies active.", patched index e7c0bbb1... + bundle 9a92e5b0...
  hash-verified, exit-restore returns stock. Final exe 38,358,016 B sha 9ebc3cc3...
- [2026-12-09 BC1 revert] The engine's sky path decodes 4bpp blocks: BC7 (dxgi 99) rendered the
  dome as multicolored static (GGG's own skies are all BC1; no BC7 reference anywhere in the
  bundle). Encoder restored to the DXT1 pass (per-mip ordered dither + seam asserts); the native
  Poly Haven art, per-theme grading and recipe stay. 47c172b3 hashes: index ae4ac976... / bundle
  77512811...; proof run "Area skies active." Final exe sha 43fba42b... texconv stays vendored
  (NOTICE) for future format work.
- [earlier, verified] Full source build passes end to end; recipe regenerated on this client
  (gate `47c172b3...` = live index); 13 panoramas 4096×2048 BC1/13-mips (5,592,572 B each,
  seam joins asserted); exe 37,795,328 B (36 MiB) with skies external; release asset matches HEAD.
- [earlier] Runtime injected live; patched index + pristine `_.index.bin.poe2tpc-sky-original`
  backup; terrain index re-scanned across 18,540 archives; every authored-distance map covered.

## In Progress & Active Hypotheses

- Nothing half-edited in code. `docs/TASK-SKY-PORTABILITY.md` Task 3 (true-4K source art for
  the 12 upscaled skies) is optional and unstarted.
- [RESOLVED 2026-12-09] Literals are NOT revision-independent: the 47c172b3 `.env` blobs
  differ from the 88cd8911 ones (fog/ssf params + JSON re-serialization; +1,256 B) and the tsv
  `L`-offsets point into them. `literals.bin` now lives in each variant dir and is staged per
  variant by `build_portable.py`.

## Planned / To-Do Queue

1. (Optional) Task 3: regenerate the 12 upscaled skies at true 4096×2048 (ImageGen/fal) →
   `build_pack.py` → `build_sky_panoramas.py` → recipe → `BUILD.cmd`.
2. (When Steam updates the client) generate a new recipe variant against the new Bundles2,
   update `config/supported-builds.json` hashes, cut a new release tag.
3. Regenerate the `88cd8911` recipe variant on the dev machine (its index lives there):
   `node tools/prepare_area_skies.mjs "C:/SteamLibrary/steamapps/common/Path of Exile 2/Bundles2" . tools/node_modules/pathofexile-dat tools/sky-inventory/sky-weathers.json ""`
   -> re-adds the variants.txt line; commit + push + re-tag.
3. (Optional) GitHub social-preview image (UI-only setting) — candidate: `docs/readme-notes.png`
   or an in-game screenshot.

## Blockers & Unknowns

- None open. (Historical: the second recipe variant was thought to need the dev machine's
  `88cd8911...` index — resolved: each machine generates its own variant from its own
  Bundles2, and both ship in the one exe since 2026-12-09.)