# Steam pinned release verification

Use [Building and packaging](BUILDING.md) for commands. Check each new
launcher against the two pinned releases: the original build 27353744 and
Steam 1.0.0c build 27491293. See [Camera behavior](CAMERA.md) for the input
conventions.

## Offline checks

1. Build in a clean directory. Rust tests cover camera geometry, argument
   limits, the local-player guard, asset encoding, pointer bitmaps, fog,
   terrain and prop distances. The orbit template must contain one of each
   camera node and no diagnostic logging, facing-based steering or timed loop.
2. Run the C# tests included in the build. These exercise coordinate transforms,
   capture and release, raw and absolute pointing, inversion, repeated samples,
   hotkeys, all 42 sight combinations and the launcher's recovery paths.
3. With the game closed, run `BUILD.cmd --check`. Confirm that the displayed
   build matches the installed Steam app manifest. A pending download, a
   conflicting target build, an unsigned program or a build outside the
   pinned releases must stop the check before the game files change.
4. Run `tools/verify_steam.py`. It verifies the client again, tests a moved
   layout and damaged input in memory, and checks the regenerated catalog,
   artwork and area assignments. Inspect any optional fog omissions.
5. Review all 15 integration cases. They cover normal and reordered indexes,
   invalid entries, changed camera and cursor assets, fog, missing sky material,
   native distance, incompatible recipes, fixed view, orbit, the reticle and
   session recovery. Cancelling or replacing the index during preparation
   must leave no active session. A completed session must restore its exact
   input hash. Orbit with a sight and no scenery changes needs one local
   player template and nine generated cursor bitmaps.
6. Extract the source and player packages into new folders. Verify the hashes
   against `dist/SHA256SUMS.txt`, run the player executable with `--check`
   and rebuild the source from the extracted folder with a fresh Cargo target.
7. Keep game files, logs, local preferences, recordings, calibration builds
   and diagnostic controls out of both archives and Git.

## Manual checks in an authorized environment

Start at 22° pitch, 0° yaw, 65% zoom limit, +6.2% shoulder, 50% sight height
and 100% speeds. Use WASD mode and a clear area. Change one variable at a time.

| Test | Expected result |
| --- | --- |
| Enter an area with Auto capture enabled | Orbit begins after loading. The player appears left of the center line |
| Tap Left Alt, click a local menu, tap again | The real pointer releases in place. Recapture preserves the view |
| Hold Alt with hold mode enabled | Release the pointer while held and resume on key-up |
| Turn left and right | No programmed horizontal cursor displacement. The camera turns in the requested direction |
| Look up and down | Pitch and sight height change without yaw. Reverse at both limits |
| Turn through 180° and complete a circle in each direction | No long-way reversal, sudden pan or horizon roll |
| Turn and pitch together, then reverse | Both axes respond. A quick release discards residual mouse movement |
| Press F4 twice | Side changes smoothly and returns to the starting side without rotating the camera |
| Use the wheel and Page Up / Page Down | The zoom range can extend beyond 100%. The reticle stays horizontally centered |
| Walk, strafe and reverse | Camera position follows the player. The heading does not swing behind a strafe |
| Roll while turning | The camera continues following the character |
| F10, edit a single value, minimize and recapture | Only the selected starting value changes. The new angle survives a quick release |
| Switch windows or disconnect | The cursor is free outside the game. Return to an active area and tap Left Alt |
| Exit | Launcher confirms restoration. File hashes match and no session files remain |

### Straight-line check

Find a flat stretch with a visible seam or path. Keep the mouse still and hold
W for several seconds, then S to return. Repeat with F4 on the other side and
with shoulder set to zero. Compare the direction of ground travel, allowing
for the different starting screen positions. Repeat at a quarter turn and
a diagonal. A shoulder change moves the image sideways, never the forward
axis. Check strafe and diagonal keys separately. Remove obstacles and nearby
targets as confounding factors before comparing.

## Offline pinned release results

On Steam 1.0.0c, build 27491293, the signed programs passed the publisher
checks and the pinned file hashes matched. The camera owner at 0x4c1e380 and
all nine default cursors matched. All 1,068 area assignments matched the
regenerated 1.0.0c report. The test installation had one altered optional fog
effect, which the generator skipped. The private fixture passed the 15
integration cases and restored its starting index. These checks cover
preparation and recovery. They cannot establish how movement and mouse input
feel during play on a new build.

## Original 27353744 gameplay observations

These results apply to one installation. Hardware, client updates and area
geometry can change them.

- Two 29.4-second stationary camera trials in Clearfell varied yaw, pitch,
  shoulder and zoom. The trials used repeatable test deltas in the camera
  model, then read the actual Windows pointer. At 2560 × 1080 it matched
  the sight in 18,287 and 18,338 samples. X stayed at 1280 and Y moved
  from 504 to 603. Both full turns reached about 359.96° without reversal.
- In a matched fast right turn at 140% zoom and about 32° pitch, video
  tracking estimated roughly 29 px of initial lateral error before the
  timing adjustment and under 1 px after it. This estimate is for one
  shot and a fixed ground reference. It is not a bound on all turns.
- A separate check verified Left Alt, pointer use in a game menu, recapture,
  a shoulder swap, horizontal and vertical input, extended zoom and the F10
  readout after a 15° edit. The camera followed a roll in orbit and a short walk to the
  checkpoint with the pointer free.
- A sustained physical W hold with orbit engaged remains unverified. Keyboard
  automation produced taps only. The geometry tests check the expected
  eight-direction basis across 73 headings, six pitches, seven zoom values
  and five shoulder positions. They cannot establish what happens during an
  actual held walk, a collision or a controller change.

The player build includes no camera test sequence or recording tool.
