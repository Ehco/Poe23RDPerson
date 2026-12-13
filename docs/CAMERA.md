# Camera behavior and reference notes

The Steam 1.0.0 camera uses the local player's native follow and movement.
The launcher supplies heading, pitch, zoom and a translation for framing.
It never sends movement commands. All angles below describe the camera.

## Where the framing comes from

The original [Poe23RDPerson](https://github.com/Ehco/Poe23RDPerson) project
documents lateral translation in `docs/YUAN_CAMERA.md`. Its
`src/native/runtime.cpp`, `shoulder_aim.h`, `view_offset_hook.cpp` and
`CAMERA-CHANGES.txt` describe how the later rig kept the sight aligned while
the camera moved across the player. The saved 0.5.5 profile uses a centered
diamond, a right shoulder, a 9° starting elevation and 0.0025 radians per
mouse count. Earlier profiles also used a higher view.

Two recordings guided the Steam preset.

- [Original project footage](https://www.youtube.com/watch?v=ssDWJSOnSWA)
  shows the character slightly left of center on an ultrawide display. The
  separate sight is absent from that capture.
- [Yuan's reference at 4m18s](https://youtu.be/Pk69-3ZnWas?t=258)
  shows a sight near the center of the image with room above and to the right
  of the player. The view changes with pitch and movement.

The default aims for the higher framing in the second clip. Pitch starts
at 22° down. The player is roughly 6.2% of the screen height to the left
of the sight, about 67 pixels at 1080p. The feet are near 80% of the screen
height on level ground. These are visual targets. The videos do not establish
exact engine parameters. The old shoulder value of 62 was a world-space
distance. Steam's control is in percent of screen height so zoom and aspect
ratio have less effect on the composition.

## Geometry

At zero turn, the horizontal forward and right directions are `(1,1)` and
`(1,-1)` normalized. With heading `h`, let `a = π/4 + h`. The forward and
right unit vectors are `F = (cos a, sin a)` and `R = (sin a, -cos a)`.
The expected horizontal movement for a key combination is the normalized
sum `(W − S) F + (D − A) R`. Diagonal input has the same length as a
cardinal input. The client handles movement speed and collisions.

Pitch rotates the eye about R. The camera translates forward along F and
sideways along R. The shoulder term is absent from the movement basis.
An off-center player looking at a point under the sight can face slightly
toward it, while forward travel stays parallel to the camera. The game
decides where skills intersect terrain and which entity is targeted.

`CameraPose.Frame` estimates eye distance at the displayed zoom. For a
30° vertical field of view, the focal length in screen heights is
`1 / (2 tan 15°)`. Multiplying the desired screen fraction by view depth
and dividing by that focal length gives the lateral translation. The
forward shift places the feet near the lower fifth and is limited at low
pitch and close zoom. The sight's horizontal coordinate remains at half
the viewport width. At the default sight height, a degree of pitch moves
the sight by 0.27% of viewport height, with stops at 44% and 62.5%.

## Timing and input

- `OrbitMotion.cs` integrates relative counts once on each axis. Raw input
  takes priority over a matching cursor-position report. The gain is
  0.0025 rad/count at 100% with exponential smoothing at 22/s. F4 uses
  a critically damped spring at 24/s. A sign change in the shoulder value
  changes position only.
- `OrbitController.cs` keeps a real relative mouse on the sight. The previous
  cursor bounds are restored on release in the same window. The launcher
  relinquishes its lock on focus loss and leaves any newer external bounds
  alone. Absolute devices use position deltas. F10 edits remain separate
  from temporary mouse, wheel and shoulder input.
- `scenery/src/scenes/view.rs` creates four named camera controls for the
  local player on area entry. `SceneOrbit.cs` reads the zoom and heading
  already accepted by the scene and applies the corresponding tilt and
  translation. Using a requested future heading for translation caused a
  short sideways kick at the start of a turn.
- The live control path requires the matching session, client file, process
  and foreground window. It checks the scene layout and ownership of each
  camera control. Failure releases the pointer. These checks reduce the
  risk of stale scene data. A scene change can still race a live update.
  This is an experimental client modification.

## Scope of the port

The Steam version uses native follow, movement, zoom travel and collision
behavior. It does not reproduce every 0.5.5 trainer feature, including its
custom follow-lag tuning, terrain compensation and movement hooks. The
view can clip in tight areas. See the [test plan](TESTING.md) for what has
been measured and which comparisons still need physical input.
