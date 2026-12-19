# Building launcher 1.0.1 for Steam 1.0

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
  files from a compatible Steam 1.0.x installation.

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

Keep the game closed and restore any previous camera session first. Replace the example
path with the Steam installation on the test machine.

```powershell
npm ci --prefix tools --ignore-scripts
python tools\verify_steam.py --game 'D:\SteamLibrary\steamapps\common\Path of Exile 2' --scratch 'D:\Temp'
```

Use an existing temporary directory outside the installation. The system
temporary directory is the default. `POE2_FILES` can supply the game path.
`--module` can point to an existing `pathofexile-dat` module.

The verifier checks the same client identity as the launcher, then runs
signature and layout tests and rebuilds the catalog in a separate directory.
The original artwork and assignment report must match byte for byte. Only
omissions from the list of optional fog attachments can differ in the catalog.
Integration tests use the **shipped** recipe, a private index and read-only
input archives. They use copies if hard links are unavailable.

For a local test fixture, copy the signed files, relevant archives and index
into a private Steam directory structure with an appropriate app manifest.
Put `fixture-only.flag` beside the copied executables. Supplying `--fixture`
to `verify_steam.py` tests that copy instead of running the installed-game
check. Keep the entire fixture out of Git and distributed packages.

## Compatibility checks

`SteamPatch.cs` reads the installed app state and pins the verified releases:
the original 27353744 exact-hash path and Steam 1.0.0c build 27491293 with its
own file hashes and camera owner. `ClientLayout.cs` verifies the Windows
signatures with cached trust data and checks the signing certificate and the
startup program. Any other build number stops the check. A publisher
certificate change or new camera implementation requires review. Never relax
the checks just to accept a new build number.

## Package

```powershell
python tools\package_steam.py --check
```

Omit `--check` to build on a machine without the game. The script rebuilds
the launcher, packs only the listed files, checks every ZIP entry against its
source and writes three files under `dist\`.

- `Poe2Tpc-Steam-1.0.2.zip` contains a portable launcher, start script,
  controls guide and notices.
- `Poe2Tpc-Steam-1.0.2-source.zip` contains an independent project with
  build scripts, source, original art and tests.
- `SHA256SUMS.txt` lists both archive hashes.

Review [the test plan](TESTING.md) and the staged Git changes before a release.
Keep `build/`, `dist/`, local dependencies, Steam files and logs out of Git.
The package script never commits, tags, uploads or pushes.
