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
EXPECTED = "c64db2d2c98d8fa6e4353eace74dce3afe68dbdeeb15bd34f46f28cbe70c8ec0"
CASES = {"standard", "reordered", "reordered-fog", "missing-sky-material", "game-distance",
         "wrong-template", "wrong-version", "no-camera", "camera-only", "orbit-only",
         "orbit-reticle", "launcher-session"}


def check_stock(bundles):
    if any(bundles.glob("*poe2tpc*")) or sha256((bundles / "_.index.bin").read_bytes()).hexdigest() != EXPECTED:
        raise SystemExit("Expected original Steam 1.0.0 files. Close the game and restore files before testing.")


def run(*args):
    subprocess.run([str(arg) for arg in args], check=True, cwd=ROOT)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, default=os.environ.get("POE2_FILES"),
                        help="installed Steam game folder or Bundles2 directory (default POE2_FILES)")
    parser.add_argument("--module", type=Path, default=TOOLS / "node_modules/pathofexile-dat")
    parser.add_argument("--scratch", type=Path, help="an existing temporary folder on the same drive as the game")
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
    if not scratch.is_dir() or scratch.drive.lower() != bundles.drive.lower():
        parser.error("Choose --scratch on the game volume so fixture archives can be hard-linked")
    if scratch.is_relative_to(bundles.parent):
        parser.error("Use a temporary directory outside the Steam installation")
    check_stock(bundles)
    sys.path.insert(0, str(LAUNCHER))
    import build_steam10 as build

    run(sys.executable, LAUNCHER / "build_steam10.py", "--check")
    run("node", "--test", TOOLS / "test_area_environments.mjs")
    with tempfile.TemporaryDirectory(dir=scratch, prefix="poe2tpc-verify-") as directory:
        work = Path(directory)
        art = work / ART.relative_to(ROOT)
        art.mkdir(parents=True)
        shutil.copytree(ART / "panoramas", art / "panoramas")
        for graph in ("horizon.fxgraph", "panorama.fxgraph"):
            shutil.copyfile(ART / graph, art / graph)
        run("node", TOOLS / "build_scene_catalog.mjs", bundles, work, module)
        for item in (ART / "recipe/scenes-1.0.0.json", ART / "recipe/scene-art.bin",
                     ROOT / "qa/scene-assignments-1.0.0.json"):
            name = item.relative_to(ROOT)
            if item.read_bytes() != (work / name).read_bytes():
                raise ValueError(f"Regenerated file differs from {name}")
            print(f"Reproduced {name}", flush=True)
        tests = work / "Steam10Tests.exe"
        build.compile_tests(tests)
        result = work / "scenes.json"
        check_stock(bundles)
        run("node", TOOLS / "check_scene_variants.mjs", bundles, art / "recipe",
            build.TARGET / "release/poe2-scenery.exe", module, work, result, "1.0.0", tests)
        rows = json.loads(result.read_bytes())
        if {row["mode"] for row in rows} != CASES or len(rows) != len(CASES):
            raise ValueError("Incomplete scene test report")
    check_stock(bundles)
    print(f"Passed {len(CASES)} scene and recovery cases. Verified the original Steam asset index.")


if __name__ == "__main__":
    main()
