"""Build, run the offline Steam check and test a session in a disposable folder."""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
TOOLS = ROOT / "tools"
LAUNCHER = ROOT / "src/launcher"
ART = LAUNCHER / "skies"
CASES = {"standard", "reordered", "reordered-fog", "missing-sky-material", "game-distance",
         "wrong-template", "wrong-version", "no-camera", "camera-only", "orbit-only",
         "orbit-reticle", "launcher-session", "invalid-unrelated-row", "changed-camera", "changed-cursor"}


def check_index(bundles, expected=None):
    if any(bundles.glob("*poe2tpc*")):
        raise SystemExit("Restore the previous camera session before testing.")
    current = sha256((bundles / "_.index.bin").read_bytes()).hexdigest()
    if expected is not None and current != expected:
        raise SystemExit("The input index changed during the checks.")
    return current


def verify_catalog(source, regenerated):
    """Allow only omissions the generator already handles as optional weather."""
    baseline, local = json.loads(source), json.loads(regenerated)
    known, present = baseline.pop("fog_weather"), local.pop("fog_weather")
    if baseline != local or known == present or not present or [r for r in known if r in present] != present:
        raise ValueError("The local scene catalog changed outside optional fog attachments")
    skipped = [r["name"] for r in known if r not in present]
    print(f"Optional fog skipped on this installation ({len(skipped)}):", *skipped, flush=True)


def run(*args):
    subprocess.run([str(arg) for arg in args], check=True, cwd=ROOT)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, default=os.environ.get("POE2_FILES"),
                        help="installed Steam game folder or Bundles2 directory (default POE2_FILES)")
    parser.add_argument("--module", type=Path, default=TOOLS / "node_modules/pathofexile-dat")
    parser.add_argument("--scratch", type=Path, help="a temporary folder outside the installation, preferably on the game volume")
    parser.add_argument("--fixture", action="store_true", help="test a private, marked Steam fixture without launching a live check")
    args = parser.parse_args()
    if not args.game:
        parser.error("Set POE2_FILES or supply --game")
    game = args.game.resolve()
    bundles = game if game.name.lower() == "bundles2" else game / "Bundles2"
    module = args.module.resolve()
    if not (module / "dist/bundles.js").is_file():
        parser.error("Run npm ci --prefix tools --ignore-scripts or supply --module")
    if not shutil.which("node"):
        parser.error("Node.js is required for the extended checks")
    scratch = (args.scratch or Path(tempfile.gettempdir())).resolve()
    if not scratch.is_dir():
        parser.error("Choose an existing --scratch directory")
    if scratch.is_relative_to(bundles.parent):
        parser.error("Use a temporary directory outside the Steam installation")
    if args.fixture and not (bundles.parent / "fixture-only.flag").is_file():
        parser.error("--fixture requires a separate copied installation marked fixture-only.flag")
    original = check_index(bundles)
    sys.path.insert(0, str(LAUNCHER))
    import build_steam10 as build

    run(sys.executable, LAUNCHER / "build_steam10.py", *([] if args.fixture else ["--check"]))
    run("node", "--test", TOOLS / "test_area_environments.mjs")
    with tempfile.TemporaryDirectory(dir=scratch, prefix="poe2tpc-verify-") as directory:
        work = Path(directory)
        art = work / ART.relative_to(ROOT)
        art.mkdir(parents=True)
        shutil.copytree(ART / "panoramas", art / "panoramas")
        for graph in ("horizon.fxgraph", "panorama.fxgraph"):
            shutil.copyfile(ART / graph, art / graph)
        tests = work / "Steam10Tests.exe"
        build.compile_tests(tests)
        run(tests, "--client", bundles.parent)
        check_index(bundles, original)
        run("node", TOOLS / "build_scene_catalog.mjs", bundles, work, module, original)
        for item in (ART / "recipe/scenes-1.0.0.json", ART / "recipe/scene-art.bin",
                     ROOT / "qa/scene-assignments-1.0.0.json"):
            name = item.relative_to(ROOT)
            source, regenerated = item.read_bytes(), (work / name).read_bytes()
            if source == regenerated:
                print(f"Reproduced {name}", flush=True)
            elif item.name == "scenes-1.0.0.json":
                verify_catalog(source, regenerated)
            else:
                raise ValueError(f"Regenerated file differs from {name}")
        result = work / "scenes.json"
        check_index(bundles, original)
        run("node", TOOLS / "check_scene_variants.mjs", bundles, ART / "recipe",
            build.TARGET / "release/poe2-scenery.exe", module, work, result, "1.0.0", tests, original)
        rows = json.loads(result.read_bytes())
        if {row["mode"] for row in rows} != CASES or len(rows) != len(CASES):
            raise ValueError("Incomplete scene test report")
    check_index(bundles, original)
    print(f"Passed {len(CASES)} scene and recovery cases. Verified the pre-session Steam asset index.")


if __name__ == "__main__":
    main()
