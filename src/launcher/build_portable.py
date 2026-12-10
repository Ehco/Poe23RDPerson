"""Rebuild the one-file Windows x64 camera guide from the verified player package."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import zipfile
from source_release import write_source_zip

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
PKG = ROOT / "package"
CSC = Path(os.environ["WINDIR"]) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"


def digest(data):
    return hashlib.sha256(data).hexdigest()


def stage_built_camera():
    runtime = (ROOT / "src/native/build_obj/poe2tpc_runtime.dll").read_bytes()
    for name in ("poe2tpc_runtime.dll", "poe2tpc_runtime_v90.dll"):
        path = PKG / "bin" / name
        if not path.is_file() or path.read_bytes() != runtime:
            path.write_bytes(runtime)
    for metadata in (PKG / "bin/supported-builds.json", PKG / "config/supported-builds.json", ROOT / "config/supported-builds.json"):
        data = json.loads(metadata.read_bytes())
        if len(data["builds"]) != 1:
            raise ValueError("Select the supported client before staging a multi-build release.")
        data["builds"][0]["dll_sha256"] = digest(runtime)
        metadata.write_text(json.dumps(data,indent=2)+"\n",encoding="utf-8")
    file = PKG / "bin/package-manifest.json"
    data = json.loads(file.read_bytes())
    data["files"] = [entry for entry in data["files"] if not any(
        name in entry["path"] for name in ("_v80", "_v86", "_v88"))]
    for item in data["files"]:
        item["sha256"] = digest((PKG / item["path"]).read_bytes())
    file.write_text(json.dumps(data,indent=2)+"\n",encoding="utf-8")


def package_inputs():
    found = shutil.which("dotnet.exe")
    if not found:
        raise SystemExit("An x64 Microsoft.NETCore.App 10 runtime is required to build the release.")
    sdk = Path(os.environ.get("DOTNET_ROOT_X64", Path(found).parent))
    versions = sorted(
        (v for v in (sdk / "shared/Microsoft.NETCore.App").glob("10.*") if all(p.isdigit() for p in v.name.split("."))),
        key=lambda v: tuple(map(int, v.name.split("."))),
    )
    if not versions:
        raise SystemExit("A local .NET 10 runtime is required to build the private payload.")
    framework = versions[-1]
    fxr = sdk / "host/fxr" / framework.name
    inputs = {}
    for name in ("Poe2Tpc.Injector.dll", "Poe2Tpc.Injector.deps.json", "Poe2Tpc.Injector.runtimeconfig.json",
                 "poe2tpc_runtime.dll", "supported-builds.json"):
        inputs["bin/" + name] = (PKG / "bin" / name).read_bytes()
    inputs["config/terrain-fields.tsv"] = (PKG / "config/terrain-fields.tsv").read_bytes()
    defaults = "config/runtime.defaults.ini"
    inputs[defaults] = (PKG / defaults).read_bytes()
    pinned = json.loads(inputs["bin/supported-builds.json"])["builds"][0]
    if digest(inputs["bin/poe2tpc_runtime.dll"]) != pinned["dll_sha256"]:
        raise ValueError("The built camera DLL and the supported-build manifest differ.")
    manifest = json.loads((PKG / "bin/package-manifest.json").read_bytes())
    manifest_hashes = {item["path"]: item["sha256"] for item in manifest["files"]}
    for name, data in inputs.items():
        if manifest_hashes.get(name) != digest(data):
            raise ValueError("Player package verification failed for " + name)
    for name in ("scenes.json", "scene-art.bin"):
        inputs["skies/" + name] = (HERE / "skies/recipe" / name).read_bytes()
    for file in [sdk / "dotnet.exe", sdk / "LICENSE.txt", sdk / "ThirdPartyNotices.txt",
                 *fxr.glob("*"), *framework.rglob("*")]:
        if file.is_file():
            inputs["dotnet/" + file.relative_to(sdk).as_posix()] = file.read_bytes()
    header = (ROOT / "src/native/MinHook.h").read_text(encoding="utf-8-sig")
    inputs["licenses/MinHook.txt"] = (header[:header.index("*/")+2] + "\n").encode()
    rust = HERE / "scenery" / "Cargo.toml"
    target = ROOT / "src/native/build_obj/scenery"
    subprocess.run(["cargo", "build", "--locked", "--release", "--manifest-path", str(rust),
                    "--target-dir", str(target)], check=True)
    inputs["bin/poe2-scenery.exe"] = (target / "release/poe2-scenery.exe").read_bytes()
    metadata = json.loads(subprocess.check_output(["cargo", "metadata", "--locked", "--format-version", "1",
                                                  "--manifest-path", str(rust)]))
    for pkg in metadata["packages"]:
        if not pkg["source"]:
            continue
        directory = Path(pkg["manifest_path"]).parent
        for doc in directory.iterdir():
            if doc.is_file() and doc.name.upper().startswith(("LICENSE", "LICENCE", "COPYING", "NOTICE")):
                inputs[f"licenses/rust/{pkg['name']}-{pkg['version']}/{doc.name}"] = doc.read_bytes()
    return inputs


def loose_archive(output):
    metadata = "bin/package-manifest.json"
    manifest = json.loads((PKG / metadata).read_bytes())
    paths = [item["path"] for item in manifest["files"]]
    paths += [metadata, "config/supported-builds.json", "README.md", "docs/PLAYER_GUIDE.md"]
    final = output / "Poe2Tpc-v90-smooth.zip"
    with tempfile.TemporaryDirectory(dir=output) as scratch:
        temp = Path(scratch) / final.name
        with zipfile.ZipFile(temp, "w", zipfile.ZIP_DEFLATED) as archive:
            for path in paths:
                archive.write(PKG / path, path)
        os.replace(temp, final)


def main():
    options = argparse.ArgumentParser(description=__doc__)
    options.add_argument("--stage-built", action="store_true", help="refresh the package with the DLL built by build_dll.bat")
    options.add_argument("--friend-zip", action="store_true", help="make the single-launcher sharing archive")
    options.add_argument("--source-zip", action="store_true", help="write a matching editable source ZIP alongside the player ZIP")
    options.add_argument("--output-dir", type=Path, default=ROOT, help="directory for the launcher and ZIPs")
    args = options.parse_args()
    output = args.output_dir.resolve()
    output.mkdir(parents=True, exist_ok=True)
    if args.stage_built:
        stage_built_camera()
    inputs = package_inputs()
    with tempfile.TemporaryDirectory(dir=output, prefix="build-") as local, tempfile.TemporaryDirectory() as other:
        work = Path(local)
        common = [str(CSC), "/nologo", "/platform:x64", "/optimize+", "/utf8output", "/codepage:65001"]
        shared = [str(PKG / "SteamLibrary.cs"), str(HERE / "CameraPreferences.cs")]
        checks = work / "PortableTests.exe"
        subprocess.run(common + ["/target:exe", "/out:"+str(checks), *shared, str(HERE / "tests/PortableTests.cs")], check=True)
        subprocess.run([str(checks), str(work / "test drive"), other], check=True)
        payload = work / "payload.zip"
        with zipfile.ZipFile(payload, "w") as archive:
            for name, data in sorted(inputs.items()):
                info = zipfile.ZipInfo(name)
                archive.writestr(info, data, compress_type=zipfile.ZIP_DEFLATED, compresslevel=6)
        index = work / "release.index"
        index.write_bytes("".join(digest(data)+" "+name+"\n" for name,data in sorted(inputs.items())).encode("utf-8"))
        staged=work / "Poe2Tpc.exe"
        subprocess.run(common + ["/target:winexe", "/out:"+str(staged), "/win32manifest:"+str(HERE / "launcher.manifest"),
            "/win32icon:"+str(HERE / "camera.ico"), "/reference:System.Windows.Forms.dll", "/reference:System.Drawing.dll",
            "/reference:System.IO.Compression.dll", "/resource:"+str(payload)+",camera.zip", "/resource:"+str(index)+",camera.index",
            *shared, str(HERE / "ReleaseFiles.cs"), str(HERE / "AreaSkyFiles.cs"), str(HERE / "SceneryFiles.cs"), str(HERE / "TerrainFiles.cs"),
            str(HERE / "LaunchCamera.cs"), str(HERE / "Program.cs")],check=True)
        out = output / "Poe2Tpc.exe"
        os.replace(staged, out)
        loose_archive(output)
        print(f"{out} | {out.stat().st_size/1024**2:.1f} MiB | SHA-256 {digest(out.read_bytes())}")
        if args.friend_zip or args.source_zip:
            final = output / "Poe2Tpc-Friends-0.5.5h.zip"
            staging = work / final.name
            with zipfile.ZipFile(staging, "w", zipfile.ZIP_DEFLATED) as share:
                share.write(out, out.name)
                share.write(ROOT / "docs/START HERE.txt", "START HERE.txt")
                share.write(ROOT / "CAMERA-CHANGES.txt", "CAMERA-CHANGES.txt")
            with zipfile.ZipFile(staging) as check:
                if check.testzip() or digest(check.read(out.name)) != digest(out.read_bytes()):
                    raise ValueError("The sharing ZIP failed verification.")
            if args.source_zip:
                source = output / "Poe2Tpc-Source-0.5.5h.zip"
                source_stage = work / source.name
                write_source_zip(ROOT, source_stage, staging)
                previous_source = work / "previous-source.zip"
                if source.exists():
                    shutil.copyfile(source, previous_source)
                os.replace(source_stage, source)
                try:
                    os.replace(staging, final)
                except OSError:
                    if previous_source.exists():
                        os.replace(previous_source, source)
                    else:
                        source.unlink()
                    raise
                print(f"{source} | {source.stat().st_size/1024**2:.1f} MiB | SHA-256 {digest(source.read_bytes())}")
            else:
                os.replace(staging, final)
            print(f"{final} | {final.stat().st_size/1024**2:.1f} MiB | SHA-256 {digest(final.read_bytes())}")


if __name__ == "__main__":
    main()
