# Poe2Tpc third-person camera

Open **Poe2Tpc.exe** on 64-bit Windows with the Steam edition of Path of Exile 2 installed. Choose **Log In**, then **Play** as usual. The camera starts when your character enters the world. The control guide opens alongside the game.

| Control | Action |
| --- | --- |
| F8 | Switch between third person and the native camera |
| F10 | Open or close camera settings |
| F4 | Smoothly switch shoulders. Rebind in F10 → Controls |
| Mouse | Orbit your character |
| Wheel | Zoom the shoulder camera |
| WASD | Move and strafe relative to the camera |
| Left Alt, held | Release the pointer for the game UI |

**F10 → Camera → Reset framing** restores the right-shoulder view. The starting shoulder offset is **+62**. Click a slider's value to type an exact number. The Controls tab includes the reticle and sensitivity. The Presets tab includes ten ready-made views and space for your own.

The launcher uses the running game, Steam's registered libraries and app manifest, and an all-drive fallback. It includes the required camera runtime. Open the same file again the next time you play. This release checks for Steam client **0.5.5h** before activation.

On first setup it enables WASD and cursor targeting and gives the mod the mouse wheel. It backs up an existing game preferences file before making changes. If the game is open and needs that update, the guide offers to restart it. Camera settings and the startup log live under `%LOCALAPPDATA%\Poe2Tpc`.

**F10 → Advanced → Terrain distance** increases the camera clipping distance across supported maps. The default and tested maximum are **19,800** game units. **Decoration distance** separately extends the activation of static scenery such as trees. Choose **Game** on either slider for the original setting. Start the game with the launcher to apply changes. The launcher restores the Steam archives on exit.

For the loose developer package, `Start-Poe2Tpc.ps1` starts the camera in a running game and `Stop-Poe2Tpc.ps1` restores the native camera for that session.

The one-click launcher includes the 13-sky area palette pack: 868 of the game's 870 environment definitions are preset with one of the original panoramas. It prepares the sky textures from the recipe beside your Steam installation before launching and restores the original asset index after the game exits.
