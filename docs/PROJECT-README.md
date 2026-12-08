# Poe2Tpc third-person camera

Open **Poe2Tpc.exe** on 64-bit Windows with the Steam edition of Path of Exile 2 **0.5.5h** installed. Log in and select **Play**. The launcher finds Steam libraries on mounted drives and shows a short control guide.

For sharing, extract **Poe2Tpc-Friends-0.5.5h.zip** and open the executable inside. The one-click launcher includes five original sky panoramas and enables them for supported outdoor areas. It builds the sky files using the local Steam installation and restores the original asset index when the game closes.

**F8** switches cameras, **F10** opens settings and **F4** smoothly switches shoulders. The default right-shoulder offset is **+62**. Hold **Left Alt** to free the pointer. The mouse wheel zooms the camera.

In **F10 → Advanced**, terrain distance extends to **19,800** game units and decoration distance extends to **15 extra tiles**. Changes apply on the next game launch. The player guide covers presets, controls, settings and current limitations. [Player guide](docs/PLAYER_GUIDE.md)

## Project files

The portable launcher source is in `src/launcher`. The camera source is in `src/native`, and `package` contains the loose developer distribution. Build the camera with `src/native/build_dll.bat`, then run `python src/launcher/build_portable.py --stage-built` from the project directory. The release build refreshes the manifests and exercises Steam discovery and preferences.

The current change list and in-game test notes are in [CAMERA-CHANGES.txt](CAMERA-CHANGES.txt). The earlier camera research is preserved in [the project history](PROJECT_STATUS.md).
