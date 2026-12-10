# Poe2Tpc — third-person camera + area skies for Path of Exile 2

[![Release](https://img.shields.io/github/v/release/Ehco/Poe23RDPerson?label=release)](https://github.com/Ehco/Poe23RDPerson/releases/tag/v0.5.5h)
[![License: MIT](https://img.shields.io/badge/license-MIT-green)](LICENSE)
[![Windows x64](https://img.shields.io/badge/platform-Windows%20x64-lightgrey)]()
[![PoE2 0.5.5h](https://img.shields.io/badge/game-PoE2%200.5.5h-orange)]()

![Poe2Tpc — third-person camera and area skies for Path of Exile 2. Community note, GGG disclaimer, and a strip of the six sky panoramas.](docs/readme-notes.png)

Poe2Tpc is a **research-only injectable** for Path of Exile 2 (Steam 0.5.5h, Windows x64): a
third-person camera reverse-engineered from the client with Ghidra, plus a six-sky area pack
that repaints the game's outdoor environments. It ships as one self-contained launcher exe and
pairs with [LocalExile2](https://github.com/Ehco/LocalExile2) — the offline local-server project.

## Quick start — download and play

1. Download **Poe2Tpc.exe** from the [releases page](https://github.com/Ehco/Poe23RDPerson/releases/tag/v0.5.5h) —
   one file with everything baked in. (Or grab **Poe2Tpc-Friends-0.5.5h.zip** for the exe plus the
   quick start and changelog.)
2. Run it. The launcher finds your Steam library, prepares the skies and camera, and starts the
   game. Choose **Log In**, pick your character, press **Play**.
3. Third person engages in the world. Exit the game normally and the original asset index is
   restored. Settings and logs live in `%LOCALAPPDATA%\Poe2Tpc`.

### Controls

| Control | Action |
| --- | --- |
| F8 | Shoulder camera ↔ the game's native camera |
| F10 → Camera → Switch view | Switch cameras from the menu (F8 also opens PoE's screenshot bin) |
| F10 | Camera settings, presets, controls |
| F4 | Ease across to the other shoulder (rebind under F10 → Controls) |
| Mouse / wheel | Orbit, pitch, zoom |
| W A S D | Move relative to the camera |
| Left Alt | Tap to free the pointer, tap again to aim (Hold mode under F10 → Controls) |

F10 → Camera also exposes **Look-up reach** (default 3,600; with Distant projectile aim at
4,800 forward-firing skills can aim two degrees above the horizon) and **Reset framing**.
F10 → Advanced: terrain distance (up to 19,800), decoration distance, remove environmental fog.

## Area skies — six original panoramas

Every supported outdoor environment is repainted with one of six original skies — woodlands,
deserts, mountains, coasts, night and volcanic — through a scene catalog (870 environment
records plus terrain, props and decoration) built from your own Steam install. The panoramas
are native 4096×2048 BC1/DXT1 with full 13-mip chains; every sky id is a content hash, so the
pack resolves on any 0.5.5h install without regeneration. Enclosed and fog-only areas keep
their authored atmosphere.

## Build from source

Run **BUILD.cmd** (Visual Studio Build Tools + .NET 10 + Rust + Python; full prerequisite list
in [docs/BUILDING.md](docs/BUILDING.md)). It builds the camera DLL, the managed loader, the
scenery helper and the portable launcher, runs the portable tests, and writes the Friends +
Source sharing zips beside it.

## Repository layout

| Path | Role |
| --- | --- |
| `src/native/` | C++ camera runtime (Ghidra-derived; `FUN_`/`DAT_` names are Ghidra artifacts) |
| `src/launcher/` | C# launcher + Rust scenery helper + the scene catalog |
| `src/launcher/skies/` | Sky art, panoramas, scene recipe, custom sky materials |
| `tools/` | Scene catalog, sky encoders, area tools, RE probes |
| `config/`, `package/` | Runtime settings (both tunings), player package inputs |
| `docs/`, `qa/` | Documentation + quality captures |

## Documentation

See [docs/INDEX.md](docs/INDEX.md) — the player guide, build guide, changelog
(`CAMERA-CHANGES.txt`), handoff notes, plan, status history and the camera research docs.

## Credits

- **Ehco** — author: reverse engineering, camera runtime, launcher, sky pipeline.
- **Bordddd** — release packaging and documentation polish.
- **ashtonkstehenson-ui** — contributions and support.
- **Astra (ChatGPT)** — the v90 camera line and the scene-catalog sky system.

Developed with **Codex**; sky artworks generated with **OpenAI ImageGen**; client
reverse-engineered with **Ghidra**; camera logic measured against the
[PoEformance2](https://github.com/imm0r/PoEformance2) workbench; API hooking by
[MinHook](https://github.com/TsudaKageyu/minhook); bundle indexing by
[pathofexile-dat](https://github.com/SnosMe/poe-dat-viewer); ooz/oozextract decompression.
Third-party notices: [NOTICE.md](NOTICE.md).

## License

MIT — see [LICENSE](LICENSE).

Path of Exile 2 is a work of [Grinding Gear Games](https://www.grindinggear.com/); this is a
fan project, not affiliated with or endorsed by GGG, and it ships no GGG game files — the
panoramas are original artwork and the asset tables are derived from the client's own bundle
data. Not made with GGG's permission, and no safety is promised to anyone who uses it — but we
use it ourselves, if that says anything.
