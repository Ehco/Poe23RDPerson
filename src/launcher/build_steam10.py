"""Build and test the standalone Steam 1.0 camera launcher on Windows x64."""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
RUST = HERE / "scenery" / "Cargo.toml"
RECIPE = HERE / "skies" / "recipe"
CSC = Path(os.environ["WINDIR"]) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"
TARGET = Path(os.environ.get("CARGO_TARGET_DIR", ROOT / "build/cargo")).resolve()
EXE = "Poe2Tpc-1.0.exe"


SHARED = [ROOT / "package/SteamLibrary.cs", HERE / "ReleaseFiles.cs", HERE / "AreaSkyFiles.cs",
          HERE / "steam10/ViewSettings.cs", HERE / "steam10/SteamSession.cs",
          HERE / "steam10/SteamPatch.cs", HERE / "steam10/ClientLayout.cs",
          HERE / "steam10/OrbitController.cs", HERE / "steam10/OrbitMotion.cs",
          HERE / "steam10/CameraPose.cs", HERE / "steam10/SceneOrbit.cs"]
COMMON = [str(CSC), "/nologo", "/platform:x64", "/optimize+", "/utf8output", "/codepage:65001",
          "/reference:System.IO.Compression.dll"]


def compile_tests(tests):
    subprocess.run([*COMMON, "/target:exe", "/out:"+str(tests), *map(str, SHARED),
                    "/reference:System.Windows.Forms.dll", "/reference:System.Drawing.dll",
                    str(HERE / "steam10/PointerDisplay.cs"), str(HERE / "tests/Steam10Tests.cs")], check=True)


def release_env():
    # Make Rust diagnostics portable. Encoded arguments keep spaces in paths.
    env = os.environ.copy()
    flags = env.get("CARGO_ENCODED_RUSTFLAGS")
    extra = flags.split("\x1f") if flags else env.get("RUSTFLAGS", "").split()
    cargo_home = Path(env.get("CARGO_HOME", Path.home() / ".cargo")).resolve()
    for folder, label in [(Path.home(), "profile"), (cargo_home, "cargo"), (ROOT, "poe2tpc")]:
        extra.append(f"--remap-path-prefix={folder}={label}")
    env["CARGO_ENCODED_RUSTFLAGS"] = "\x1f".join(extra)
    return env


def payload():
    art = (RECIPE / "scene-art.bin").read_bytes()
    data = (RECIPE / "scenes-1.0.0.json").read_bytes()
    catalog = json.loads(data)
    if (sha256(data).hexdigest() != "27b50a64d81070383dabbab53261ed1b8cf6a2949d64fd5cbcd0d0140f44b988"
            or catalog["version"] != "1.0.0" or len(catalog["scenes"]) != 1068
            or catalog["camera"]["id"] != "353bb2634b3caa9e"
            or catalog["camera"]["sha256"] != "0a55da3a84822bd6bb48a4bd429f3ad57042b09e0b63833c4d9274a67e037480"
            or sha256(art).hexdigest() != "e04acddf860c8bed7dccd64f393ae3fbd4c8bfef7574ee9430b916f1da5ed654"):
        raise ValueError("Camera recipe or scenery artwork does not match the Steam 1.0.0 release.")
    cargo = ["--locked", "--manifest-path", str(RUST)]
    subprocess.run(["cargo", "test", *cargo, "--target-dir", str(TARGET)], check=True)
    subprocess.run(["cargo", "build", "--release", *cargo, "--target-dir", str(TARGET)],
                   check=True, env=release_env())
    files = {
        "bin/poe2-scenery.exe": (TARGET / "release" / "poe2-scenery.exe").read_bytes(),
        "skies/scenes-1.0.0.json": data,
        "skies/scene-art.bin": art,
        "licenses/Poe2Tpc.txt": (ROOT / "LICENSE").read_bytes(),
        "licenses/NOTICE.md": (ROOT / "NOTICE.md").read_bytes(),
    }
    helper = files["bin/poe2-scenery.exe"].lower()
    for folder in [ROOT, Path.home()]:
        if str(folder).encode("utf-8").lower() in helper:
            raise ValueError("A local build path remains in the release helper")
    meta = json.loads(subprocess.check_output(["cargo", "metadata", "--format-version", "1", *cargo]))
    for package in meta["packages"]:
        if package["source"]:
            for doc in Path(package["manifest_path"]).parent.iterdir():
                if doc.is_file() and doc.name.upper().startswith(("LICENSE", "LICENCE", "COPYING", "NOTICE")):
                    files[f"licenses/rust/{package['name']}-{package['version']}/{doc.name}"] = doc.read_bytes()
    return files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output-dir", type=Path, default=ROOT / "build")
    parser.add_argument("--check", action="store_true", help="run a read-only Steam asset check after packaging")
    args = parser.parse_args()
    dest = args.output_dir.resolve()
    dest.mkdir(parents=True, exist_ok=True)
    files = payload()
    with tempfile.TemporaryDirectory(dir=dest, prefix="build-1.0-") as tmp:
        work = Path(tmp)
        archive = work / "payload.zip"
        with zipfile.ZipFile(archive, "w") as bundle:
            for name, content in sorted(files.items()):
                bundle.writestr(zipfile.ZipInfo(name), content, compress_type=zipfile.ZIP_DEFLATED, compresslevel=6)
        manifest = work / "release.index"
        manifest.write_bytes("".join(f"{sha256(v).hexdigest()} {k}\n" for k,v in sorted(files.items())).encode("utf-8"))
        tests = work / "Steam10Tests.exe"
        compile_tests(tests)
        subprocess.run([str(tests)], check=True)
        built = work / EXE
        subprocess.run([*COMMON, "/target:winexe", "/out:"+str(built),
                        "/reference:System.Windows.Forms.dll", "/reference:System.Drawing.dll",
                        "/win32manifest:"+str(HERE / "launcher.manifest"), "/win32icon:"+str(HERE / "camera.ico"),
                        "/resource:"+str(archive)+",camera.zip", "/resource:"+str(manifest)+",camera.index",
                        *map(str, SHARED), str(HERE / "steam10/PointerDisplay.cs"), str(HERE / "steam10/SceneCamera.cs")], check=True)
        if args.check:
            result = subprocess.run([str(built), "--check"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            sys.stdout.reconfigure(errors="backslashreplace")
            print(result.stdout.decode("utf-8", errors="replace"))
            result.check_returncode()
        final = dest / EXE
        os.replace(built, final)
        print(f"{final} | {final.stat().st_size / 1024**2:.1f} MiB | SHA-256 {sha256(final.read_bytes()).hexdigest()}")


if __name__ == "__main__":
    main()
