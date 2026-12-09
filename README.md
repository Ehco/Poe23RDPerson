# Poe23RDPerson — Poe2Tpc

**Third-person camera + area skies for Path of Exile 2** — one self-contained launcher exe:
a soulslike over-the-shoulder camera, an F10 trainer, and a 13-sky palette pack preset
across 868 of the game's 870 environment definitions.

[![Release](https://img.shields.io/github/v/release/Ehco/Poe23RDPerson?sort=semver)](https://github.com/Ehco/Poe23RDPerson/releases)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
![Platform: Windows x64](https://img.shields.io/badge/platform-Windows%20x64-0078d6.svg)
![PoE2 build: 0.5.5h](https://img.shields.io/badge/PoE2%20build-0.5.5h-c9a86a.svg)

![Poe2Tpc — third-person camera and area skies for Path of Exile 2. Community note, GGG disclaimer, and a strip of all 13 sky panoramas.](docs/readme-notes.png)

## Quick start — download and play

1. Download **[Poe2Tpc-0.5.5h-windows.zip](https://github.com/Ehco/Poe23RDPerson/releases/download/v0.5.5h/Poe2Tpc-0.5.5h-windows.zip)** from the [releases page](https://github.com/Ehco/Poe23RDPerson/releases/tag/v0.5.5h).
2. Unzip it anywhere and run `Poe2Tpc\Poe2Tpc.exe`.
3. Log in, pick your character, press **Play** — third person engages in the world.

The zip is the entire program: one launcher exe (its own .NET 10 runtime, injector, camera
runtime and sky builder included) plus the 13 sky panoramas and the current settings. Nothing
is installed; the game's asset index is patched per session and restored on exit. Settings and
logs live in `%LOCALAPPDATA%\Poe2Tpc`. The same folder is tracked in this repo at
[`install/Poe2Tpc/`](install/Poe2Tpc).

| Key | Action |
|---|---|
| **F8** | Third person ↔ the game's native camera |
| **F10** | Settings trainer — camera, controls, advanced |
| **F4** | Swap shoulder (rebindable under F10 → Controls) |
| **Mouse / wheel** | Orbit and pitch / zoom |
| **W A S D** | Move relative to the camera |
| **Left Alt** | Free the pointer (hold by default; toggleable in F10 → Controls) |

## The 13-sky palette pack

![Contact sheet of all 13 sky panoramas](src/launcher/skies/palette-pack-guide.jpg)

Every area environment is preset with one of 13 native 4096×2048 BC7 panoramas — five base skies from CC0 Poly Haven HDRIs (ACES-tonemapped),
Cemetery Vigil from original ImageGen art, and seven palette variants re-derived from them — through a
colour-atlas join (area id → colour category → sky), with owner/majority resolution for shared
weather attachments and a red-vale base sky for orphans. Coverage: **256 weather attachments
across 868 of 870 environment definitions**. Full method and atlas:
[`PALETTE-PACK.md`](src/launcher/skies/PALETTE-PACK.md); QA report: [`qa/`](qa/).

## A research project — and the offline PoE2 companion

Poe23RDPerson is a **research-only injectable**. The camera subsystem was reverse-engineered
from the Path of Exile 2 0.5.5h client with Ghidra (the `FUN_`/`DAT_` identifiers in
`src/native` are Ghidra's), the runtime hooks the running game process, and the launcher
patches the asset index per session and restores the original on exit — the game is never
permanently modified.

It is built to be used alongside **[LocalExile2](https://github.com/Ehco/LocalExile2)** — my
from-scratch local server emulator for the PoE2 Steam client, the *offline Path of Exile 2*
project: you play against servers on 127.0.0.1, and this mod rides on top, giving the offline
session a soulslike camera and skies.

## Repository layout

| Path | What it is |
|---|---|
| [`install/Poe2Tpc/`](install/Poe2Tpc) | The self-contained player folder — exe, settings, skies. Identical to the release zip. |
| [`src/native/`](src/native) | C++ camera / culling / mouse-look runtime (the injected DLL) + tests. Ghidra-derived camera subsystem. |
| [`src/launcher/`](src/launcher) | C# launcher (Steam discovery, asset patching, trainer UI), the Rust scenery helper, `build_portable.py`. |
| [`src/launcher/skies/`](src/launcher/skies) | The 13-sky pack: source art, DDS panoramas, hash-keyed recipe, palette atlas, build scripts. |
| [`src/Poe2Tpc.Injector/`](src/Poe2Tpc.Injector) | .NET injector used by the loose `package/` distribution. |
| [`src/Poe2Tpc.ValidateBuild/`](src/Poe2Tpc.ValidateBuild) | Offline client validator — pins supported builds by SHA-256. |
| [`package/`](package) | Loose developer distribution: Start/Stop scripts, injector, runtime DLL, manifest. |
| [`tools/`](tools) | Node + Python pipelines: sky recipe, terrain index, panorama builder, README banner. Run `cd tools && npm install` first. |
| [`config/`](config) | Settings template + factory defaults + supported-builds manifest. |
| [`qa/`](qa) | Sky coverage report — the source of truth for what is preset where. |
| [`docs/`](docs) | Every guide — start at [`docs/INDEX.md`](docs/INDEX.md). |

## Build from source

Windows x64 with MSVC Build Tools, the .NET 10 SDK, Rust, Node ≥ 22 and Python 3 — then,
from the repo root:

```bat
BUILD.cmd
```

That compiles the camera runtime and injector, builds the Rust scenery helper, runs the
launcher tests, writes the single-file `Poe2Tpc.exe`, syncs `install/Poe2Tpc/`, and produces
the release zip in `dist/`. Step-by-step toolchain notes and one-time prerequisites
(MinHook, dlltool, npm packages): [docs/BUILDING.md](docs/BUILDING.md).

## Documentation

| Doc | Audience |
|---|---|
| [docs/INDEX.md](docs/INDEX.md) | Map of every document in the project. |
| [docs/PLAYER_GUIDE.md](docs/PLAYER_GUIDE.md) | Players — full controls, F10 settings, limitations. |
| [docs/BUILDING.md](docs/BUILDING.md) | Builders — toolchain, validation, release assembly. |
| [docs/CAMERA-CHANGES.txt](docs/CAMERA-CHANGES.txt) | The 47 changes since the supplied v90 project + live test notes. |
| [AGENTS.md](AGENTS.md) | AI editors — repo map, exact commands, pitfalls, design rules. |
| [RE_STATE.md](RE_STATE.md) | Working ledger — verified state, hypotheses, to-do queue. |

## Credits

- **[Ehco](https://github.com/Ehco)** — author: reverse engineering, camera runtime, launcher, sky pipeline.
- **[Bordddd](https://github.com/Bordddd)** — release packaging and documentation polish.
- **[ashtonkstehenson-ui](https://github.com/ashtonkstehenson-ui)** — contributions and support.

Developed with **Codex**; five sky panoramas from **Poly Haven** CC0 HDRIs (ACES-tonemapped); Cemetery Vigil generated with **OpenAI ImageGen**; client
reverse-engineered with **Ghidra**; API hooking by
[MinHook](https://github.com/TsudaKageyu/minhook) (TsudaKageyu); bundle indexing by
[pathofexile-dat](https://github.com/SnosMe/poe-dat-viewer); ooz/oozextract decompression.
Third-party notices: [NOTICE.md](NOTICE.md).

## License

MIT — see [LICENSE](LICENSE).

Path of Exile 2 is a work of [Grinding Gear Games](https://www.grindinggear.com/); this is a
fan project, not affiliated with or endorsed by GGG, and it ships no GGG game files — the
panoramas are Poly Haven CC0 / ImageGen art and the asset tables are derived from the client's own
bundle data. Not made with GGG's permission, and no safety is promised to anyone who uses it —
but we use it ourselves, if that says anything.