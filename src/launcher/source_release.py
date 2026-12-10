"""Create the editable companion to an already verified Windows player ZIP."""
import hashlib
import json
from pathlib import Path
import re
import zipfile


def source_files(root):
    files = {
        root / name for name in (
            "AGENTS.md", "README.md", "BUILD.cmd", "CAMERA-CHANGES.txt", "docs/START HERE.txt",
            "docs/BUILDING.md", "docs/PLAYER_GUIDE.md", "package/README.md", "package/docs/PLAYER_GUIDE.md",
            "package/bin/package-manifest.json", "package/config/supported-builds.json",
            "src/native/build_dll.bat", "src/native/build_obj/minhook.lib", "tools/build_sky_textures.py",
            "tools/build_sky_panoramas.py", "tools/build_scene_catalog.mjs", "tools/check_scene_variants.mjs",
            "tools/test_camera.cmd", "tools/area_environments.mjs",
            "LICENSE", "NOTICE.md", "run.bat", "HANDOFF.md", "plan.md", "PROJECT_STATUS.md",
            "docs/INDEX.md", "docs/DEVELOPER-START.txt",
            "tools/package.json", "tools/package-lock.json",
        )
    }
    package = root / "package"
    manifest = json.loads((package / "bin/package-manifest.json").read_bytes())
    for entry in manifest["files"]:
        file = package / entry["path"]
        if file.suffix.lower() == ".exe":
            continue
        if hashlib.sha256(file.read_bytes()).hexdigest() != entry["sha256"]:
            raise ValueError(f"The developer package differs from the player manifest at {file.name}")
        files.add(file)

    for pattern in (
        "config/*.ini", "config/supported-builds.json", "src/Poe2Tpc.*/*.cs", "src/Poe2Tpc.*/*.csproj",
        "src/launcher/*.cs", "src/launcher/*.py", "src/launcher/*.ico", "src/launcher/*.manifest",
        "src/launcher/tests/*.cs", "src/launcher/scenery/Cargo.*", "src/launcher/scenery/src/*.rs",
        "src/launcher/skies/art/*.png", "src/launcher/skies/panoramas/*", "src/launcher/skies/*.fxgraph",
        "src/launcher/skies/recipe/scenes.json", "src/launcher/skies/recipe/scene-art.bin",
        "src/native/tests/test_*.cpp", "src/native/tests/win_compat*.h",
        "docs/*.md", "docs/*.txt", "tools/*.py", "tools/*.mjs", "tools/*.cmd", "tools/*.cs",
        "tools/*.json", "src/launcher/skies/textures/*",
    ):
        files.update(p for p in root.glob(pattern) if p.is_file())

    native = root / "src/native"
    build = (native / "build_dll.bat").read_text()
    compile_units = re.findall(r"\b[\w_]+\.(?:c|cpp)\b", build)
    pending = [native / name for name in compile_units] + list((native / "tests").glob("test_*.cpp"))
    visited = set()
    while pending:
        file = pending.pop().resolve()
        if file in visited:
            continue
        visited.add(file)
        files.add(file)
        for name in re.findall(r'^\s*#\s*include\s*"([^"]+)"', file.read_text(encoding="utf-8-sig"), re.M):
            header = (file.parent / name).resolve()
            if header.is_file() and header.is_relative_to(native):
                pending.append(header)
    return sorted(files)


def write_source_zip(root, final, player):
    digest = hashlib.sha256(player.read_bytes()).hexdigest()
    with zipfile.ZipFile(player) as release:
        if release.testzip() or set(release.namelist()) != {"Poe2Tpc.exe", "START HERE.txt", "CAMERA-CHANGES.txt"}:
            raise ValueError("Expected a verified three-file player release.")
        for file, entry in (("docs/START HERE.txt", "START HERE.txt"), ("CAMERA-CHANGES.txt", "CAMERA-CHANGES.txt")):
            if (root / file).read_bytes() != release.read(entry):
                raise ValueError(f"The player ZIP and developer tree disagree on {entry}")
    files = source_files(root)
    with zipfile.ZipFile(final, "x", zipfile.ZIP_DEFLATED, compresslevel=6) as archive:
        for file in files:
            if not file.is_file() or file.suffix.lower() == ".exe":
                raise ValueError(f"Invalid source package entry: {file}")
            archive.write(file, file.relative_to(root))
        archive.writestr("DEVELOPER-START.txt",
                         "Start with AGENTS.md for the project map, build commands and test instructions.\r\n"
                         "BUILD.cmd builds the player and source packages on Windows x64.\r\n\r\n"
                         f"Companion player release: {player.name}\r\nSHA-256: {digest}\r\n")
    with zipfile.ZipFile(final) as archive:
        if archive.testzip() or digest not in archive.read("DEVELOPER-START.txt").decode():
            raise ValueError("The source archive failed verification.")
        for file in files:
            if archive.read(file.relative_to(root).as_posix()) != file.read_bytes():
                raise ValueError(f"The source archive failed verification at {file.name}")
