# Notices

Poe2Tpc (this repository) is released under the MIT License — see [`LICENSE`](LICENSE).
This file records the third-party material and the attributions behind it.

## Path of Exile 2 — Grinding Gear Games

Path of Exile 2 and all related property are © Grinding Gear Games. This is a fan
project: not affiliated with, endorsed by, or made with the permission of GGG —
and it ships **no GGG game files** (no textures, models or audio from the game).

- The **13 sky panoramas** are original artwork generated with OpenAI ImageGen
  (`src/launcher/skies/art/`), plus seven recoloured palette variants derived from it.
- The **asset tables are derived data** computed from the client's own bundles:
  `skies/recipe/*` (index/bundle listings), `recipe/literals.bin` (asset edits),
  `config/terrain-fields.tsv`, `tools/sky-inventory/` and the `qa/` coverage report.
- The **camera subsystem** was reverse-engineered from the 0.5.5h client with
  **Ghidra**. The `FUN_*` / `DAT_*` identifiers and the pseudo-C support types in
  `src/native/engine_types.h` are Ghidra's auto-generated names — an analysis of the
  game's machine code, not GGG source.

## Bundled and vendored code

| Component | License | Where it lives |
|---|---|---|
| MinHook (TsudaKageyu) | 2-clause BSD-style | `src/native/MinHook.h`; the notice also rides inside the exe (`licenses/MinHook.txt`) |
| pathofexile-dat 16.0.1 (SnosMe) | MIT | dev tool only — `cd tools && npm install` |
| pathofexile-dat-schema 8.0.0 (Alexander Drozdov) | MIT | dev tool only |
| ooz-wasm 2.0.0 | GPL-3.0-or-later | dev tool only (dependency of pathofexile-dat); not shipped in the exe |
| oozextract 0.5.7 + Rust scenery deps | per crate | `poe2-scenery.exe`, embedded in the exe; per-crate license files ride along (`licenses/rust/`) |
| .NET 10 runtime, Rust std/crates | MIT and others | embedded in `Poe2Tpc.exe`; `ThirdPartyNotices.txt` rides along |

## Development credits

- Camera runtime and launcher developed with **Codex** (AI pair-programming).
- Sky artworks generated with **OpenAI ImageGen**.
- Client reverse engineering performed with **Ghidra**.

- **Poly Haven (CC0)** — the Red Vale, Dreadnought, Alpine, Coast and Night panoramas derive from the CC0 HDRIs *the_sky_is_on_fire*, *safari_sunset*, *horn-koppe_snow*, *kloppenheim_06_puresky* and *satara_night*, ACES-tonemapped to 4096×2048.
- **DirectXTex / texconv (MIT, Microsoft)** — `tools/texconv.exe` (vendored): a texture-format
  toolkit kept for future re-encodes; the shipping panoramas are BC1/DXT1 because the engine's
  sky path decodes 4bpp blocks.
