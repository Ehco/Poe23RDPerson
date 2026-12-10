# Building Poe2Tpc on Windows

## Build from the editable ZIP

Extract the entire source ZIP to a writable folder. Install Visual Studio Build Tools with Desktop development with C++, the Windows SDK, the x64 .NET 10 SDK and runtime, Rust with its MSVC toolchain, and Python 3. The build discovers the C++ toolchain with Microsoft's vswhere. Cargo fetches the dependencies pinned in Cargo.lock on its first build.

Run **BUILD.cmd** in the extracted folder. It builds the camera DLL and managed loader, updates the local camera manifest, compiles the scenery helper, and runs the Steam discovery and preferences tests. It writes the single-file player launcher and these two sharing archives beside BUILD.cmd.

| Output | Contents |
| --- | --- |
| Poe2Tpc-Friends-0.5.5h.zip | The player launcher, quick start and change list |
| Poe2Tpc-Source-0.5.5h.zip | Editable code, camera and art inputs, documentation and tests. DEVELOPER-START.txt identifies the matching player ZIP by SHA-256 |

Package paths are relative to the source folder. Steam paths are discovered on the player's computer. The player launcher includes its own .NET runtime.

## Iterate on the camera or launcher

From a Developer Command Prompt or ordinary terminal at the project root, run the following commands after a camera change.

~~~bat
src\native\build_dll.bat
python src\launcher\build_portable.py --stage-built --output-dir qa\staging
~~~

Open qa\staging\Poe2Tpc.exe to test the changes in the game. The output directory lets two local builds coexist for comparisons. After changing only the C# launcher or the scenery recipe, the second command is sufficient. To make a matching preview pair in that directory, add --friend-zip --source-zip.

## Verify changes

~~~bat
tools\test_camera.cmd
cargo test --locked --manifest-path src\launcher\scenery\Cargo.toml
~~~

The native tests cover camera geometry, both shoulders, zoom, the upward stop, input arbitration and culling state. The Rust tests cover environment edits, preserving a map's longer clipping distance, fog, and client scenery. The portable build checks Steam library discovery and preferences in temporary fixtures on two volumes when available.

AGENTS.md maps the camera, menu, assets, installer and tests to their source files. It also covers live verification and the separate stock and repacked scenery fixtures. Normal builds use the six included panoramas and recipe. To regenerate the area assignments for a new game version, check the table layouts in tools/area_environments.mjs against the public poe-tool-dev/dat-schema. The player launcher uses the prebuilt recipe offline.

## Prerequisites BUILD.cmd does not install

- **minhook.lib** — `src/native/build_obj/minhook.lib` is a local prerequisite (gitignored):
  clone TsudaKageyu/minhook (master), then `cl /c /O2 /I include /I src src\buffer.c
  src\hook.c src\trampoline.c src\hde\hde64.c` and `lib` the four objects into it.
- **dlltool** — when `windows-sys` recompiles, prepend `C:\msys64\mingw64\bin` to PATH so
  cargo's cc finds `dlltool.exe`.
- **Node tools** — `cd tools && npm install` (pathofexile-dat + ooz-wasm, pinned in the
  lockfile) before the scene-catalog or area tools.
- **Python imaging** — `uv pip install numpy opencv-python-headless Pillow` for
  `build_sky_panoramas.py` / `build_sky_textures.py`.
- **Both runtime.ini copies** — `config/` and `package/config/` hold different user tunings;
  patch both (see HANDOFF.md).
