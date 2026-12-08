# Poe23RDPerson

Third-person camera + area skies mod for **Path of Exile 2** (Steam, build 0.5.5h).
One launcher exe: soulslike third-person camera, trainer settings, and a 13-sky palette pack
preset across every one of the game's 870 environment definitions.

<p align="center"><span style="color:#8250df;">This program was made because we saw others making similar projects but nobody had made it public so we made it ourselves, please feel free to do any work or suggestions on the program and we hope you enjoy the program</span></p>

<div align="center" style="border:2px solid #e5484d;border-radius:10px;padding:16px 22px;margin:14px 0;">
  <strong style="color:#e5484d;font-size:1.18em;">This mod was not made with permission of GGG and we do not promise the safety of anybody who uses it but we do use it ourselves if that says anything</strong>
</div>

## Install and play (download a folder)

Grab the [`install/Poe2Tpc/`](install/Poe2Tpc) folder — it is self-contained:

| File | What it is |
|---|---|
| `Poe2Tpc.exe` | The launcher/player exe. Finds your Steam library, builds/patches the sky + terrain assets, starts the game, restores the stock index on exit. |
| `config/runtime.ini` | The current trainer settings (camera layout, third-person values, terrain/decoration distance, Alt-cursor behaviour). |
| `config/runtime.defaults.ini`, `supported-builds.json`, `terrain-fields.tsv` | Factory defaults, supported client builds, terrain field map. |
| `skies/` | All 13 sky panoramas (5 originals, Cemetery Vigil, 7 palette variants) as 4096×2048 PNG art + 2048×1024 DDS/headers + the recipe and colour-atlas CSVs. |
| `START HERE.txt` | In-game controls and first-run notes. |

Run `Poe2Tpc.exe`, log in, press Play. **F8** toggles third person, **F10** opens settings,
**F4** switches shoulders, hold/left-tap **Alt** frees the pointer (hold or toggle in
F10 → Controls). Settings and logs live in `%LOCALAPPDATA%\Poe2Tpc`.

## Skies

Every area environment is preset with one of the 13 pack skies via a colour-atlas join
(area id → colour category → sky), with owner/majority resolution for shared weather
attachments and a red-vale base sky for orphans (login screens, encounters).
Coverage: **256 weather attachments / 868 of 870 environments**. See
[skies/PALETTE-PACK.md](src/launcher/skies/PALETTE-PACK.md) and the atlas in
[qa/](qa/) plus [docs/](docs/).

## Build from source

- Camera dll: `src/native/build_dll.bat` (run via `cmd.exe /d /c` from the repo root).
- Launcher: `python src/launcher/build_portable.py --stage-built`.
- Sky recipe: `node tools/prepare_area_skies.mjs "<Bundles2>" "." "tools/node_modules/pathofexile-dat" "tools/sky-inventory/sky-weathers.json" ""`
  (regenerates `src/launcher/skies/recipe/`, `qa/sky-area-coverage.json`).
- Palette variants: `python src/launcher/skies/build_pack.py`.

## Contributing (human or AI)

- [AGENTS.md](AGENTS.md) — everything an AI editor needs: repo map, exact commands,
  environment paths, known pitfalls and the standing design rules.
- [docs/PLAYER_GUIDE.md](docs/PLAYER_GUIDE.md), [docs/BUILDING.md](docs/BUILDING.md),
  [docs/PROJECT-README.md](docs/PROJECT-README.md), [CAMERA-CHANGES.txt](CAMERA-CHANGES.txt),
  [DEVELOPER-START.txt](DEVELOPER-START.txt).
- The working history lives in the project notes; QA artefacts (`qa/*.json`) are the source
  of truth for what is preset where.

PROBE1 <font color="#8250df">purpleprobe</font>
PROBE2 <span style="color:#e5484d">redprobe</span>
PROBE3 <p style="border:1px solid red;">boxprobe</p>
