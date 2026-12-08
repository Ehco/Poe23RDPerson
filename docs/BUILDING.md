# Poe2Tpc — Building

## Toolchain

| Component | Tool |
|---|---|
| Runtime (`poe2tpc_runtime.dll`) | MSVC x64 from `C:\BuildTools` (`vcvars64.bat`) |
| `Poe2Tpc.Injector.exe` | .NET 10 SDK |
| `Poe2Tpc.ValidateBuild.exe` | .NET 10 SDK |

Set up the native toolchain once:

```bat
call C:\BuildTools\VC\Auxiliary\Build\vcvars64.bat
```

## Build the ValidateBuild validator

```bat
dotnet build src\Poe2Tpc.ValidateBuild -c Release
src\Poe2Tpc.ValidateBuild\bin\Release\net10.0\Poe2Tpc.ValidateBuild.exe --self-test
```

The self-test must print `PASS: self-test (...)` and exit 0.

Validate an installed client offline (never touches the game process):

```bat
src\Poe2Tpc.ValidateBuild\bin\Release\net10.0\Poe2Tpc.ValidateBuild.exe --game-root "C:\Steam\steamapps\common\Path of Exile 2" --manifest config\supported-builds.json
```

`PASS` is printed only for a build pinned in `config/supported-builds.json`; TBD (placeholder)
hashes fail closed by design — fill them from the installed client once the build has been
validated.

## Build the runtime

With `vcvars64.bat` active (run from the repository root):

```bat
cl /nologo /std:c++20 /EHsc /O2 /W4 /utf-8 /DPOE2TPC_RUNTIME_EXPORTS /D_CRT_SECURE_NO_WARNINGS ^
   src\native\*.cpp /Fe:package\bin\poe2tpc_runtime.dll /link /DLL
```

The runtime is the pure models under `src/native` plus the Win32 shell (window-subclass frame
pump, SEH-wrapped memory access, telemetry writer). No engine code is hooked — see
`docs/DESIGN.md`.

## Build the injector

```bat
dotnet build src\Poe2Tpc.Injector -c Release
```

Copy the output to `package\bin\Poe2Tpc.Injector.exe`.

## Assemble the package

1. Copy the built binaries to `package\bin\` and `config\runtime.example.ini` (the player
   copies it to `runtime.ini`).
2. Record every shipped file's SHA-256 in `package\bin\package-manifest.json` — the launcher
   verifies these hashes before running anything.
3. Releases are **immutable**: once packaged and hashed, a release is never edited in place.
   A fix ships as a new package with a new manifest.

## Test

```bat
src\Poe2Tpc.ValidateBuild\bin\Release\net10.0\Poe2Tpc.ValidateBuild.exe --self-test
```

Then against a pinned, installed client as described above — the validator must print `PASS`
for the pinned build and a plain-message failure for anything else.


## Single-file Windows release

Run `src/native/build_dll.bat` with the x64 MSVC build tools installed. Close any game session using the loose package DLL, then run `python src/launcher/build_portable.py --stage-built` from the project root. The build stages the DLL and manifests, runs discovery and preferences tests, and outputs `Poe2Tpc.exe`. Building the release uses the Windows .NET Framework x64 compiler an installed x64 .NET 10 runtime, and Rust with Cargo for the pinned scenery asset reader. The executable includes its own .NET 10 runtime for players.
