# Poe2Tpc player guide

## Start the camera

Open **Poe2Tpc.exe** with the Steam edition of Path of Exile 2 installed. The launcher finds the game, starts it if necessary, and shows a small control guide. Choose **Log In**, then **Play**. Third person starts when your character enters the world. You can close the guide after it says the camera is loaded.

This build supports the 64-bit Windows Steam client **0.5.5h**. The launcher includes its required runtime. If the game needs a change to its input preferences while it is running, the launcher offers to restart it and backs up the original preferences.

## Controls

| Control | Action |
| --- | --- |
| F8 | Switch between the shoulder camera and the game's normal camera |
| F10 → Camera → Switch view | Switch cameras using the menu. PoE's default F8 binding also saves a screenshot |
| F10 | Open or close camera settings |
| F4 | Ease across to the other shoulder. Change this key under F10 → Controls |
| Mouse | Orbit and pitch the camera |
| Mouse wheel | Move the camera closer or farther away |
| W, A, S, D | Move relative to the camera. Mouse orbit is independent of movement by default |
| Left Alt | Tap to free the pointer, then tap again to aim. Select Hold under F10 > Controls for a temporary release. |

The starting view sits over the right shoulder at **+62**. By default, the game targets the point under the reticle. Attacks retain the timing and range of the skill on your action bar.

## F10 settings

**Camera** adjusts distance, elevation and shoulder framing. Raise **Look-up reach** to put the crosshair farther along level ground at the top of the orbit. The default is 3,600 game units. When you climb a slope and face uphill, the camera allows a little extra upward tilt. A skill's range still applies. Choose **Reset framing** to return to the starting view. Drag a slider or click its numeric value to enter a precise number.

Turn on **Distant projectile aim** for forward-firing skills such as Chaos Bolt. The mod picks nearer ground along the crosshair's bearing from your character. Above 3,600, the **Look-up reach** slider gradually raises the upper stop. At 4,800 you can look up to two degrees above the horizon and still give the skill a ground direction. Ground-targeted skills also land at that nearer point. Turn the option off for precise ground placement, or free the pointer with Left Alt to select a location directly.

**Controls** adjusts sensitivity, axis inversion and reticle appearance. Click **Swap shoulder key** and press the new key. Esc cancels and Backspace unbinds it. Leave auto-orbit off for mouse-only rotation. The pointer moves freely when the panel is open.

**Advanced → Terrain distance** sets the minimum far clipping distance for supported maps. Choose **Game** for the authored distance, or enter up to **19,800** game units. The default is 19,800. A map with a longer native distance keeps it. In the Red Vale, 9,900 revealed a missing band of forest and 19,800 revealed another row of distant trees. Increasing the test distance to 39,600 or 79,200 showed no further terrain at those viewpoints. Map boundaries and scenery streaming still determine what exists beyond the camera.

**Decoration distance** adjusts when trees, upper tile pieces and animated scenery appear. Its maximum adds 15 tiles to the activation range. Objects with longer native distances keep them.

Slick, Submerged Hideout, Ancestral Hideout and Corrupted Hideout inherit their terrain distance. On those four maps, settings from 3,400 through 19,800 supply the chosen distance. Smaller values keep the inherited setting.

**Remove environmental fog** clears distance fog and supported screen-space weather fog. It starts off. Fog and both distance controls take effect when the launcher next starts the game. Closing the game restores the original Steam index. Floor clearance helps on level ground. Steep slopes, ceilings and thin walls can still intersect the camera.

**Presets** includes standard, close and wide views for both shoulders, centered follow, low cinematic, high exploration and tactical overhead. Applying a built-in keeps your current orbit heading and control preferences. You can also save, recall and delete your own views. The launcher stores your camera preferences and logs under `%LOCALAPPDATA%\Poe2Tpc`.

The one-click launcher includes six original panoramas for woodlands, deserts, mountains, coasts, night scenes and volcanic skies. They work with the **Game** terrain setting as well as extended distances. Indoor sections keep their authored atmosphere. The launcher builds the scenery using your Steam installation and restores the original asset index after the game exits.

## Sky pack details

The six panoramas (red-vale, dreadnought, alpine, coast, night, ash) are 4096×2048 BC1/DXT1
equirectangular skies with full 13-mip chains, encoded by `tools/build_sky_panoramas.py` and
packed into the launcher's scene recipe by `tools/build_scene_catalog.mjs`. Every sky id is a
content hash of its name, so the same recipe resolves on any 0.5.5h install; a game update that
adds or renames environments needs a catalog rebuild (`node tools/build_scene_catalog.mjs
<Bundles2> . tools/node_modules/pathofexile-dat`). Indoor and fog-only environments keep their
authored atmosphere.
