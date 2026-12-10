# Third-party notices

Poe2Tpc is a fan project for Path of Exile 2. It ships no GGG game files: the sky panoramas are
original artwork and the asset tables are derived from the client's own bundle data.

- **Grinding Gear Games** — Path of Exile 2, the game this injectable mod modifies.
- **Ghidra** — the camera subsystem was reverse-engineered with Ghidra; the `FUN_`/`DAT_`
  identifiers and the `engine_types.h` pseudo-C types are Ghidra artifacts, not GGG source.
- **PoEformance2 workbench** ([imm0r/PoEformance2](https://github.com/imm0r/PoEformance2)) —
  the camera logic is measured against its WorldData camera-block invariants.
- **MinHook** ([TsudaKageyu](https://github.com/TsudaKageyu/minhook)) — API hooking; BSD-style
  header, with the license text shipped inside the launcher payload.
- **pathofexile-dat** ([SnosMe](https://github.com/SnosMe/poe-dat-viewer)) and **ooz-wasm** —
  bundle indexing and ooz decompression (MIT).
- **OpenAI ImageGen** — the original sky artworks.