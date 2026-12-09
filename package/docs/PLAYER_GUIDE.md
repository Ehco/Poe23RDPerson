# Poe2Tpc player guide

## Start the camera

Open **Poe2Tpc.exe** with the Steam edition of Path of Exile 2 installed. The launcher finds the game, starts it if necessary, and shows a small control guide. Choose **Log In**, then **Play**. Third person starts when your character enters the world. You can close the guide after it says the camera is loaded.

This build supports the 64-bit Windows Steam client **0.5.5h**. The launcher includes its required runtime. If the game needs a change to its input preferences while it is running, the launcher offers to restart it and backs up the original preferences.

## Controls

| Control | Action |
| --- | --- |
| F8 | Switch between the shoulder camera and the game's normal camera |
| F10 | Open or close camera settings |
| F4 | Ease across to the other shoulder. Change this key under F10 → Controls |
| Mouse | Orbit and pitch the camera |
| Mouse wheel | Move the camera closer or farther away |
| W, A, S, D | Move relative to the camera. Mouse orbit is independent of movement by default |
| Left Alt, held | Release the cursor to interact with the game interface |

The starting view sits over the right shoulder at **+62**. The reticle marks where the game cursor aims while mouse-look is active. Attacks retain the timing and targeting rules of the skill on your action bar.

## F10 settings

**Camera** adjusts distance, elevation and shoulder framing. Choose **Reset framing** to return to the starting view. Drag a slider or click its numeric value to enter a precise number.

**Controls** adjusts sensitivity, axis inversion and reticle appearance. Click **Swap shoulder key** and press the new key. Esc cancels and Backspace unbinds it. Leave auto-orbit off for mouse-only rotation. The pointer moves freely when the panel is open.

**Advanced → Terrain distance** sets the minimum far clipping distance for supported maps. Choose **Game** for the authored distance, or enter up to **19,800** game units. The default is 19,800. A map with a longer native distance keeps it. In the Red Vale, 9,900 revealed a missing band of forest and 19,800 revealed another row of distant trees. Increasing the test distance to 39,600 or 79,200 showed no further terrain at those viewpoints. Map boundaries and scenery streaming still determine what exists beyond the camera.

**Decoration distance** adjusts the activation range of shared scenery such as trees by up to 15 extra tiles. Both settings take effect when the launcher next starts the game. On exit, it restores the original Steam files. Floor clearance helps when looking down or zooming close to level ground. Steep slopes, ceilings and thin walls can still intersect the camera.

**Presets** includes standard, close and wide views for both shoulders, centered follow, low cinematic, high exploration and tactical overhead. Applying a built-in keeps your current orbit heading and control preferences. You can also save, recall and delete your own views. The launcher stores your camera preferences and logs under `%LOCALAPPDATA%\Poe2Tpc`.

The one-click launcher includes the 13-sky area palette pack: 868 of the game's 870 environment definitions are preset with one of the original panoramas. It prepares the sky textures from the recipe beside your Steam installation before launching and restores the original asset index after the game exits.
