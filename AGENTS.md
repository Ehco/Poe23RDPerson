# Working on Poe2Tpc

This project adds a third-person camera and local environment changes to the Windows Steam release of Path of Exile 2. Start with README.md for controls and CAMERA-CHANGES.txt for player-visible changes. The supported game version and runtime fingerprint live in package/bin/supported-builds.json.

## Find the code

| Task | Start here | Follow through to |
| --- | --- | --- |
| Orbit, zoom, shoulders, collision, or aiming | src/native/runtime.cpp | shoulder_aim.h computes the camera geometry, camera_pose_history.h smooths rendered poses, screen_aim.h converts reticle coordinates to pixels |
| Mouse capture, Alt, or F10 | src/native/mouse_look_model.cpp | trainer_ui.cpp, runtime_config.cpp and package/config/runtime.defaults.ini |
| Steam discovery and player settings | package/SteamLibrary.cs | src/launcher/LaunchCamera.cs and CameraPreferences.cs |
| Player guide window | src/launcher/Program.cs | docs/START HERE.txt and docs/PLAYER_GUIDE.md |
| Terrain, sky assignment, and environmental fog | tools/build_scene_catalog.mjs | tools/area_environments.mjs joins area names, environment variants and Atlas biomes. src/launcher/scenery/src/scenes.rs edits the local assets and scene_index.rs resolves the installed index |
| Artwork and texture encoding | src/launcher/skies/art | tools/build_sky_panoramas.py encodes the textures. Under src/launcher/skies, horizon.fxgraph sets sky depth and panorama.fxgraph samples each theme. The compiled files are in panoramas and recipe |
| Applying and restoring local scenery | src/launcher/AreaSkyFiles.cs | SceneryFiles.cs owns the session and exit watcher. TerrainFiles.cs can recover backups left by earlier builds |
| Build and distribution | BUILD.cmd | src/launcher/build_portable.py and source_release.py create the matched packages |

## Build and test

Run BUILD.cmd from an extracted Windows source tree with Visual Studio C++ x64 build tools, the x64 .NET 10 SDK and runtime, Rust for MSVC, and Python 3 available. The native build uses src/native/build_obj/minhook.lib. The launcher bundle includes its own runtime for players.

The camera uses a downward-positive Z axis. In shoulder_aim.h, ground-targeted skills use the point under the reticle. Forward-firing skills can use nearer ground on the same bearing or a finite aiming point above the horizon. The player's raw Z can stay zero on raised terrain. Use the native ground-follow height to estimate the grade and the projectile's ground plane.

For a launcher-only iteration, run `python src/launcher/build_portable.py --output-dir path/to/staging` after a complete build. After native changes use `src\native\build_dll.bat` and add `--stage-built` to update the staged camera and its manifest. The portable build runs Steam library and preferences tests. Run `cargo test --locked --manifest-path src/launcher/scenery/Cargo.toml` for map transformations. Camera and input regression sources live under src/native/tests.

To reproduce the artwork pipeline, install Pillow, NumPy and OpenCV for Python and install pathofexile-dat 16.0.1 for Node.js. From the project root, run `python tools/build_sky_panoramas.py`, then `node tools/build_scene_catalog.mjs "<Steam game>/Bundles2" "." "<pathofexile-dat module directory>"`. The generated recipe contains the original art, small edits, and logical asset identifiers. The launcher reads each player's local game data to construct the scenery for that session.

The DDS body carries twelve compressed levels. Its companion header holds five uncompressed streaming previews. Check both sets for a matching horizontal join. When assigning a sky, inspect the base environment and its weather attachment. Partial boss, audio and lighting records can inherit that attachment.

The projected longitude wraps once per turn. Implicit texture sampling can choose an overly coarse mip at this boundary. panorama.fxgraph uses the finest resident level for the distant sky. To reproduce the original artifact, mark the coarser levels in a test texture and orbit the Dreadnought horizon near a heading of five degrees.

Four base perspective cameras inherit their clipping distance. The catalog marks those records with `inherited_terrain`. In scenes.rs, requests of at least 3,400 can supply their missing `far_plane`. Preserve longer authored distances and leave partial lighting and audio records alone. Red Vale at the same waypoint and heading is a useful visual control for this change.

`tools/check_scene_variants.mjs` exercises the scenery helper with a native and a reordered asset index, fog enabled, and a missing sky material. Supply the installed Bundles2 directory, recipe directory, compiled scenery helper, pathofexile-dat module directory, an existing scratch parent on the game drive, and a destination JSON for results. The fixture can be run with the game closed. Its archives share disk space with the installed sources, and its generated index and output bundle are separate files.

## Check work in the game

Start a staging build through its Poe2Tpc.exe. Choose Log In and Play, then verify third person after entering the world. Check the sky at the horizon and compare distant landmarks at matched player positions, headings, pitch, and zoom. Terrain clipping, object activation distance and weather can each affect what the player sees. Check projectile paths and damage against a visible target on both shoulders. A centered Windows cursor alone establishes only pointer placement.

Each session writes %LOCALAPPDATA%\Poe2Tpc\logs\launcher.log. It records the Steam directory, the local asset-index hash, applied map counts, and Red Vale's native and requested terrain distances. Close the game normally to verify scenery restoration before testing a new release. Keep new captures in qa while testing and retain just the clips and summaries needed to reproduce the result.
