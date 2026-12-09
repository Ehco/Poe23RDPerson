# RE_STATE — Poe23RDPerson (Poe2Tpc 0.5.5h)

Working ledger. Resume here. Last updated: 2026-12-08 (repo-hygiene + publish session).

## Target & Environment

- Project: third-person camera + 13-sky palette pack mod for Path of Exile 2 (Steam 0.5.5h),
  one launcher exe. Research-only injectable; companion to
  [LocalExile2](https://github.com/Ehco/LocalExile2) (the offline PoE2 local-server project).
- Repo: <https://github.com/Ehco/Poe23RDPerson> (`main`). Working clones:
  `C:\Users\Administrator\Desktop\Poe23RDPerson-main` (user copy) and
  `C:\Users\Administrator\poe23rdperson-work\repo` (session clone).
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
3. Skies on every computer (index-hash recipe variants). **DONE** — `variants.txt` +
   `<indexHash>/` recipe dirs; one exe serves every client revision; unknown index degrades
   gracefully ("Area skies unavailable on this asset index.").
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
- [docs] `CAMERA-CHANGES.txt` + `DEVELOPER-START.txt` moved to `docs/`; CAMERA-CHANGES extended
  to **47** entries (44 re-pin, 45 4K panoramas, 46 recipe variants + external skies +
  pruning, 47 sky-first render pass); `docs/PROJECT-README.md` folded into the README.
- [docs] Stale "five original skies" wording fixed everywhere (START HERE ×2, PLAYER_GUIDE ×2,
  package README, DEVELOPER-START); broken links fixed (`docs/DESIGN.md`, `PROJECT_STATUS.md`,
  `docs/OTS_RESEARCH.md`); `Start-Poe2Tpc.ps1` hotkey message corrected (F4 shoulder, not F9
  auto-swing) + manifest re-hashed; `.gitattributes` pins CRLF for bat/cmd/ini/ps1/csv/tsv/txt/vdf
  and marks binaries; `docs/INDEX.md` added.
- [earlier, verified] Full source build passes end to end; recipe regenerated on this client
  (gate `47c172b3...` = live index); 13 panoramas 4096×2048 BC1/13-mips (5,592,572 B each,
  seam joins asserted); exe 37,795,328 B (36 MiB) with skies external; release asset matches HEAD.
- [earlier] Runtime injected live; patched index + pristine `_.index.bin.poe2tpc-sky-original`
  backup; terrain index re-scanned across 18,540 archives; every authored-distance map covered.

## In Progress & Active Hypotheses

- Nothing half-edited in code. `docs/TASK-SKY-PORTABILITY.md` Task 3 (true-4K source art for
  the 12 upscaled skies) is optional and unstarted.
- [UNVERIFIED] Whether the ~675 literals edits are byte-identical across index revisions
  (assumed yes for the shared-literals design; the Dec 8 revision was described as index
  re-compression only).

## Planned / To-Do Queue

1. (Optional) Task 3: regenerate the 12 upscaled skies at true 4096×2048 (ImageGen/fal) →
   `build_pack.py` → `build_sky_panoramas.py` → recipe → `BUILD.cmd`.
2. (When Steam updates the client) generate a new recipe variant against the new Bundles2,
   update `config/supported-builds.json` hashes, cut a new release tag.
3. (Optional) GitHub social-preview image (UI-only setting) — candidate: `docs/readme-notes.png`
   or an in-game screenshot.

## Blockers & Unknowns

- None open. (Historical: the second recipe variant needed the dev machine's `88cd8911...`
  index — resolved by the variants.txt design.)