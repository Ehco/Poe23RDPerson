# Poe2Tpc — Building

## Toolchain

| Component | Tool |
|---|---|
| Camera runtime (`poe2tpc_runtime.dll`) | MSVC x64 — `C:\BuildTools`, self-located by `src/native/build_dll.bat` via vswhere |
| `Poe2Tpc.Injector.exe`, `Poe2Tpc.ValidateBuild.exe` | .NET 10 SDK |
| `Poe2Tpc.exe` (single-file launcher) | x64 .NET Framework `csc.exe` (in-box) + a bundled .NET 10 runtime |
| `poe2-scenery.exe` (Rust asset helper) | Rust + Cargo, MSVC toolchain |
| Sky / terrain tools | Node ≥ 22 (`cd tools && npm install`) and Python 3 |

## One-time machine prerequisites

1. **MinHook link library.** `build_dll.bat` links `src/native/build_obj/minhook.lib`, which is
   gitignored. Clone [TsudaKageyu/minhook](https://github.com/TsudaKageyu/minhook) (master's
   `include/MinHook.h` matches the pinned header) and build it from the clone root:

   ```bat
   cl /c /O2 /I include /I src src\buffer.c src\hook.c src\trampoline.c src\hde\hde64.c
   lib buffer.obj hook.obj trampoline.obj hde64.obj /out:<repo>\src\native\build_obj\minhook.lib
   ```

2. **dlltool for Cargo.** Prepend the MSYS2 mingw64 bin (`C:\msys64\mingw64\bin`) to PATH so
   `cc` finds `dlltool.exe` whenever `windows-sys` recompiles the scenery helper. A warm
   `src/native/build_obj/scenery` target dir does not need it.
3. **Node tools.** `cd tools && npm install` (pathofexile-dat + ooz-wasm + schema; the
   lockfile is committed). Python side: `uv pip install numpy opencv-python-headless Pillow`
   into your venv for `tools/build_sky_panoramas.py`.

## Build the ValidateBuild validator

```bat
dotnet build src\Poe2Tpc.ValidateBuild -c Release
src\Poe2Tpc.ValidateBuild\bin\Release\net10.0\Poe2Tpc.ValidateBuild.exe --self-test
```

The self-test must print `PASS: self-test (...)` and exit 0. Validate an installed client
offline (never touches the game process):

```bat
src\Poe2Tpc.ValidateBuild\bin\Release\net10.0\Poe2Tpc.ValidateBuild.exe --game-root "C:\Steam\steamapps\common\Path of Exile 2" --manifest config\supported-builds.json
```

`PASS` is printed only for a build pinned in `config/supported-builds.json`; TBD (placeholder)
hashes fail closed by design — fill them from the installed client once the build has been
validated.

## Build the camera runtime

Run `src\native\build_dll.bat` (it self-locates Visual Studio, compiles the `src/native`
sources with `/Brepro` for byte-identical rebuilds and links `build_obj\minhook.lib`):

```bat
src\native\build_dll.bat
```

Output: `src/native/build_obj/poe2tpc_runtime.dll`. The runtime is the pure models under
`src/native` plus the Win32 shell (window-subclass frame pump, SEH-wrapped memory access,
telemetry writer). No engine code is linked in — the camera subsystem is recompiled from
Ghidra analysis of the pinned client (see `NOTICE.md`).

## Build the injector

```bat
dotnet build src\Poe2Tpc.Injector -c Release
```

`BUILD.cmd` copies the output to `package\bin\`.

## Assemble the release

`BUILD.cmd` from the repo root runs the whole chain:

1. `build_dll.bat` — the camera runtime.
2. `dotnet build` — the injector, copied into `package\bin\`.
3. `python src/launcher/build_portable.py --stage-built --friend-zip` — stages the runtime
   DLL into `package/bin`, re-hashes `package-manifest.json`, verifies every manifest hash,
   runs the PortableTests suite, and writes the single-file `Poe2Tpc.exe` (repo root — it
   embeds its .NET 10 runtime, the injector, the camera runtime, the Rust scenery helper, the
   terrain index and the sky recipe) plus `Poe2Tpc-Friends-0.5.5h.zip`.
4. Syncs the exe into the tracked player folder `install\Poe2Tpc\` and writes
   `dist\Poe2Tpc-0.5.5h-windows.zip` — the release archive (the player folder zipped).

The tracked `install/Poe2Tpc/` folder and the GitHub release asset must always match; refresh
both before tagging. Releases are otherwise **immutable**: once packaged and hashed, a release
is never edited in place — a fix ships as a new build with a new manifest.

## Test

```bat
src\Poe2Tpc.ValidateBuild\bin\Release\net10.0\Poe2Tpc.ValidateBuild.exe --self-test
```

Then against a pinned, installed client as described above — the validator must print `PASS`
for the pinned build and a plain-message failure for anything else.

## Sky art pipeline

`build_pack.py` (variants/CSVs) -> `tools/build_sky_panoramas.py` (BC1/DXT1 via Pillow — the engine's sky path decodes 4bpp blocks; a BC7 experiment rendered as static, see CAMERA-CHANGES #51; `tools/texconv.exe` (DirectXTex, MIT) is vendored for format work) -> `tools/prepare_area_skies.mjs` (recipe) -> `BUILD.cmd`. All 13 source PNGs are native 4096×2048; the encoder asserts format, 13 mips and the wrap seam (±1/255).
