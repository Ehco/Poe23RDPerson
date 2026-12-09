# AGENTS.md — editing Poe23RDPerson

Orientation for AI assistants. The human-readable story is in `README.md` and `docs/`;
this file is the operational map.

## Repo map

| Path | Role |
|---|---|
| `src/native/` | C++ camera/culling/mouse-look runtime (the dll the launcher injects). Tests in `src/native/tests/`, built by `build_dll.bat`. `world_witness.*` reads the game's own WorldData camera block (frustum corners/planes + W2S matrix) once per area — the PoEformance workbench's four invariants as a drift alarm; `[witness]` in runtime.ini. |
| `src/launcher/` | C# launcher (Steam discovery, asset patching, trainer UI) + `build_portable.py`. |
| `src/launcher/skies/` | The 13-sky palette pack: `art/` PNGs, `panoramas/` DDS+headers, `recipe/` generated index/bundle tsvs + hashes, `build_pack.py`, palette CSVs, `PALETTE-PACK.md`. |
| `tools/` | Node pipelines: `prepare_area_skies.mjs` (weather→sky preset), `build_terrain_index.mjs`, `build_sky_panoramas.py`, `build_sky_textures.py`, `sky-inventory/` (870-env inventory), `node_modules/pathofexile-dat` (bundle index lib). |
| `config/`, `package/config/` | `runtime.ini` defaults, `supported-builds.json`, `terrain-fields.tsv`. |
| `qa/` | `sky-area-coverage.json` (weather→sky→env count), sky QA jsons. Source of truth for presets. |
| `install/Poe2Tpc/` | The self-contained download folder (exe + user settings + skies). |

## Environment facts (this machine)

- Game bundles: `C:/SteamLibrary/steamapps/common/Path of Exile 2/Bundles2`
  (`_.index.bin`, pristine copy `_.index.bin.poe2tpc-sky-original`).
- User settings: `%LOCALAPPDATA%/Poe2Tpc/settings/runtime.ini`; released sky bundles cached
  per recipe hash in `%LOCALAPPDATA%/Poe2Tpc/releases/<hash>`.
- Node interpreters: any `node` on PATH; for Python use the Hermes tools python
  (`.../hermes/tools/python-3.14.9+.../python.exe`) with `PYTHONPATH=<scratch>/sky-cv`
  for `cv2`/`numpy`/`pillow`, or the documents venv for `openpyxl`.
- Git identity for commits here: `Ehco <ehco@users.noreply.github.com>`.

## Commands that work (exact)

```bash
# camera dll (from bash: wrap in cmd because of the .bat)
cmd.exe /d /c build_dll.bat                      # run inside src/native

# launcher portable build
python src/launcher/build_portable.py --stage-built

# sky recipe + coverage (cwd = repo root)
node tools/prepare_area_skies.mjs "C:/SteamLibrary/steamapps/common/Path of Exile 2/Bundles2" . tools/node_modules/pathofexile-dat tools/sky-inventory/sky-weathers.json ""

# palette variants + guide
python src/launcher/skies/build_pack.py
```

## Pitfalls (all hit before, all real)

- Panoramic DDS are BC1/`DXGI 72`: PIL cannot open them; decode raw with
  `Image.frombytes('RGBA',(2048,1024),data[148:],'bcn',1)` after asserting `DX10` at byte 84.
- `area-skybox.csv` is CRLF with quoted fields containing commas — parse with a quote-aware
  splitter and trim, never `split(',')`.
- The index's `pathRepsBundle` is compressed: decompress before `getDirContent`; dir struct
  offset is at **+8** (not +4); child dirs come back as full paths.
- Const/TDZ in the mjs: declare helpers (`norm`, `STRIP`, `stemOf`, `WB`) before first use.
- Two `.env` files are malformed JSON (`p3_3_boss_blizzard`, `incursion_main_atziriboss`) —
  the recipe skips them with try/catch; keep it that way.
- Recipe application is hash-gated: the launcher rebuilds only when `hashes.txt[0]` matches
  the live index; after editing the recipe, the game must relaunch.

## Standing design rules

- **Detail lives in the TOP half** of every panorama — the lower half is barely seen in game.
- **Don't invent palettes**: areas with no atlas evidence stay uncoloured/unassigned rather
  than borrowing a similar area's colour.
- Shared weather attachments resolve by **owner rule** (env whose stem equals the weather
  stem, after stripping `_boat/_alt/_ao/_we/...`), else majority vote; orphans get the
  synthetic `poe2tpc_base` weather with the red-vale base sky.
- Keep `qa/sky-area-coverage.json` regenerated in the same commit as any recipe change.

## Deeper references

- Skill `poe2-third-person` (Hermes skills dir) carries the full working notes: terrain
  distance/culling, Alt-cursor toggle test matrix, hideout pop-in findings, atlas pipeline.
- **PoEformance2 workbench** (`F:\Download\poe2 project\PoEformance2`, github imm0r):
  the RE authority for game memory — `schema/poe2.offsets.json` (offsets + invariants +
  drift history), `CameraFrustum.cs`/`CameraSight.cs` (frustum/matrix logic the witness
  ports), `SceneLight.cs` (the game's light + sky-rotation arithmetic). Read it before
  theorising about a field.
- `docs/PROJECT-README.md`, `CAMERA-CHANGES.txt`, `DEVELOPER-START.txt` for history.
