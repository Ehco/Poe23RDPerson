"""Build 1.0.2 and export portable and source archives from explicit file lists."""
import argparse
from hashlib import sha256
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
DIST = ROOT / "dist"
NAME = "Poe2Tpc-Steam-1.0.2"
EXE = "Poe2Tpc-1.0.exe"
ART = "src/launcher/skies"
THEMES = ("alpine", "ash", "coast", "dreadnought", "night", "red-vale")
SOURCES = (
    ".gitattributes", ".gitignore", "AGENTS.md", "LICENSE", "NOTICE.md", "README.md",
    "BUILD.cmd", "run.bat",
    "docs/STEAM_1_0.md", "docs/BUILDING.md", "docs/TESTING.md", "docs/CAMERA.md",
    "package/SteamLibrary.cs", "qa/scene-assignments-1.0.0.json",
    "src/launcher/ReleaseFiles.cs", "src/launcher/AreaSkyFiles.cs", "src/launcher/build_steam10.py",
    "src/launcher/camera.ico", "src/launcher/launcher.manifest", "src/launcher/tests/Steam10Tests.cs",
    "src/launcher/steam10/SteamSession.cs",
    "src/launcher/steam10/SteamPatch.cs", "src/launcher/steam10/ClientLayout.cs", "src/launcher/steam10/SceneCamera.cs",
    "src/launcher/steam10/ViewSettings.cs", "src/launcher/steam10/OrbitController.cs",
    "src/launcher/steam10/CameraPose.cs", "src/launcher/steam10/SceneOrbit.cs",
    "src/launcher/steam10/OrbitMotion.cs", "src/launcher/steam10/PointerDisplay.cs",
    "src/launcher/scenery/Cargo.toml", "src/launcher/scenery/Cargo.lock",
    "src/launcher/scenery/src/main.rs", "src/launcher/scenery/src/scene_index.rs",
    "src/launcher/scenery/src/scenes.rs", "src/launcher/scenery/src/skies.rs",
    "src/launcher/scenery/src/scenes/view.rs", "src/launcher/scenery/src/scenes/pointer.rs",
    f"{ART}/horizon.fxgraph", f"{ART}/panorama.fxgraph",
    f"{ART}/recipe/scene-art.bin", f"{ART}/recipe/scenes-1.0.0.json",
    *(f"{ART}/panoramas/{theme}.dds{tail}" for theme in THEMES for tail in ("", ".header")),
    "tools/area_environments.mjs", "tools/test_area_environments.mjs",
    "tools/build_scene_catalog.mjs", "tools/check_scene_variants.mjs",
    "tools/package.json", "tools/package-lock.json", "tools/verify_steam.py", "tools/package_steam.py",
)
PORTABLE = {
    EXE: "build/" + EXE, "run.bat": "run.bat", "START HERE.md": "docs/STEAM_1_0.md",
    "LICENSE": "LICENSE", "NOTICE.md": "NOTICE.md",
}


def source(name):
    path = ROOT / name
    if not path.is_file() or path.resolve() != path or not path.is_relative_to(ROOT) or ".." in path.parts:
        raise ValueError(f"Missing or linked release file {name}")
    return path


def export(archive, folder, entries):
    paths = {folder + "/" + name: source(location) for name, location in entries.items()}
    with zipfile.ZipFile(archive, "x") as writer:
        for name, path in sorted(paths.items()):
            entry = zipfile.ZipInfo(name, date_time=(2026, 1, 1, 0, 0, 0))
            writer.writestr(entry, path.read_bytes(), compress_type=zipfile.ZIP_DEFLATED, compresslevel=6)
    with zipfile.ZipFile(archive) as reader:
        if reader.testzip() or sorted(reader.namelist()) != sorted(paths):
            raise ValueError("Archive failed integrity check")
        for name, path in paths.items():
            if reader.read(name) != path.read_bytes():
                raise ValueError(f"File changed during packaging: {name}")
    return sha256(archive.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="also check the installed game with the client closed")
    args = parser.parse_args()
    if len(set(SOURCES)) != len(SOURCES):
        raise ValueError("Duplicate source file")
    for name in SOURCES:
        source(name)
    command = [sys.executable, str(ROOT / "src/launcher/build_steam10.py")]
    subprocess.run(command + (["--check"] if args.check else []), cwd=ROOT, check=True)
    DIST.mkdir(exist_ok=True)
    if DIST.resolve() != DIST:
        raise ValueError("Use an ordinary project-local dist folder")
    with tempfile.TemporaryDirectory(prefix="release-", dir=DIST) as temp:
        player = Path(temp) / (NAME + ".zip")
        code = Path(temp) / (NAME + "-source.zip")
        hashes = [(export(player, NAME, PORTABLE), player.name),
                  (export(code, "Poe23RDPerson-1.0", {s: s for s in SOURCES}), code.name)]
        manifest = Path(temp) / "SHA256SUMS.txt"
        manifest.write_bytes("".join(f"{value}  {name}\n" for value, name in hashes).encode("ascii"))
        for path in (player, code, manifest):
            os.replace(path, DIST / path.name)
        print((DIST / manifest.name).read_text(encoding="ascii"), end="")
        print(f"Verified {len(PORTABLE)} portable files and {len(SOURCES)} source files in {DIST}")


if __name__ == "__main__":
    main()
