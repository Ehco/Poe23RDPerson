# Steam 1.0.0 verification

Use [Building and packaging](BUILDING.md) for commands. The launcher targets
Steam build 27353744. Repeat these checks before distributing a changed build.
See [Camera behavior](CAMERA.md) for expected geometry and input conventions.

## Offline checks

1. Build in a clean directory. Rust tests cover camera geometry, argument
   limits, the local-player guard, asset encoding, pointer bitmaps, fog,
   terrain and prop distances. The orbit template must contain one of each
   camera node and no diagnostic logging, facing-based steering or timed loop.
2. Run the C# tests included in the build. These exercise coordinate transforms,
   capture and release, raw and absolute pointing, inversion, repeated samples,
   hotkeys, all 42 sight combinations and the launcher's recovery paths.
3. With the game closed, run `BUILD.cmd --check`. Check both executables
   and the asset index against the constants in `SteamSession.cs`.
4. Run `tools/verify_steam.py`. It checks the area layout, rejects unknown
   layouts, rebuilds the catalog and compares the generated artwork and
   assignment report byte for byte with the checked-in files.
5. Review all 12 integration cases. They cover normal and reordered indexes,
   fog, missing sky material, native distance, wrong template, wrong version,
   missing camera, fixed view, orbit, orbit with reticle and a complete
   apply/restore cycle. Orbit with a sight and no scenery changes must have
   one local player template and nine generated cursor bitmaps.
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

## Observations on the test installation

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
