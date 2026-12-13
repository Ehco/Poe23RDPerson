# Building the Steam 1.0.0 release

Run commands from the repository root in a Windows PowerShell session.
The project includes the artwork, scene catalog and assignment report.
You can build from a clean checkout or the source ZIP.

## Requirements

- Windows x64 with the .NET Framework 4.x compiler at
  `%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe`.
- Python 3.9 or later. The build uses the standard library.
  Set `POE2TPC_PYTHON` to the full path of your interpreter if needed.
- Rust stable for `x86_64-pc-windows-msvc` with Cargo and the Windows MSVC
  linker and SDK. The first build may need to download the locked Rust dependencies.
- The optional catalog tests use Node.js 22 or later, npm and the
  original files from Steam build 27353744.

## Build

The standalone 1.0 checkout has one build entry point. Run `BUILD.cmd`.

```powershell
.\BUILD.cmd
```

This runs the locked Rust tests, builds the helper, validates the catalog and
art hashes, tests C# input, geometry, reticle drawing and recovery, and embeds the
helper, assets, release index and dependency notices in `build\Poe2Tpc-1.0.exe`.
Cargo writes to `build\cargo` unless `CARGO_TARGET_DIR` is set.

With the game closed, check the resulting launcher against the installed build.

```powershell
.\BUILD.cmd --check
```

The check prepares a disposable preview. It does not start the game or replace
the Steam index. The standalone launcher also accepts `--check`. PowerShell
users can use `Start-Process -Wait -PassThru` to read its exit code.

## Extended offline verification

Keep the game closed and the original index restored. Replace the example
path with the Steam installation on the test machine.

```powershell
npm ci --prefix tools --ignore-scripts
python tools\verify_steam.py --game 'D:\SteamLibrary\steamapps\common\Path of Exile 2' --scratch 'D:\Temp'
```

Use an existing temporary directory outside the installation on the game
volume. The system temp directory is the default. `POE2_FILES` can supply
the game path. `--module` can point to an existing `pathofexile-dat` module.
The verifier rebuilds the 1.0.0 catalog, art and report outside the checkout
and compares all three byte for byte. The fixture hard-links read-only input
archives to save space. It writes its own separate index and output files.

## Package

```powershell
python tools\package_steam.py --check
```

Omit `--check` to build on a machine without the game. The script rebuilds
the launcher, packs only the listed files, checks every ZIP entry against its
source and writes three files under `dist\`.

- `Poe2Tpc-Steam-1.0.0.zip` contains a portable launcher, start script,
  controls guide and notices.
- `Poe2Tpc-Steam-1.0.0-source.zip` contains an independent project with
  build scripts, source, original art and tests.
- `SHA256SUMS.txt` lists both archive hashes.

Review [the test plan](TESTING.md) and the staged Git changes before a release.
Keep `build/`, `dist/`, local dependencies, Steam files and logs out of Git.
The package script never commits, tags, uploads or pushes.
