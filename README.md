# Poe23RDPerson for Steam 1.0

A third-person camera for Path of Exile 2 on Windows x64. Launcher **1.0.1**
recognizes compatible Steam **1.0.x** hotfixes when you choose **Check files**
or **Start via Steam**. It supports the original Steam build 27353744 and
passed offline checks on **1.0.0b, build 27404403**. A compatible patch
needs no new launcher download, configuration edit or rebuild.

> **Online use can put your account at risk.** The launcher temporarily
> replaces the local asset index. Orbit also reads the running client and
> writes the mod's camera settings in that process. [Grinding Gear Games'
> terms, section 7](https://www.pathofexile.com/legal/terms-of-use-and-privacy-policy)
> restrict client and data modifications without prior written approval.
> Use only where authorized. The version checks cannot remove these risks.

## Start here

1. Extract the full player archive outside the game. From source, see
   [Building and packaging](docs/BUILDING.md).
2. Let Steam finish updating. Close Path of Exile 2, run **`run.bat`** and
   choose **Check files**. The result shows the detected version and Steam
   build. After a compatible hotfix you can go straight to **Start via Steam**.
3. For an authorized session, choose **Start via Steam**. Keep the launcher
   open until it confirms restoration after the game closes.
4. Use **WASD** in the game's input settings. The camera starts over the
   right shoulder, looking down 22°, with a 65% zoom limit. The player sits
   left of the center line. The aim diamond stays on that line.

| Control | Action |
| --- | --- |
| W, A, S, D | Move on the game's camera-relative axes |
| Mouse | Turn and change pitch independently |
| Left Alt | Tap to free the pointer, then tap again to resume orbit |
| Escape | Release the pointer for the game menu |
| F4 | Swap shoulders without changing the heading |
| Wheel | Zoom normally. Continue outward at the far stop to extend the range with raw input |
| Page Up / Page Down | Decrease / increase the zoom limit by 10 percentage points |
| F10 | Show or minimize live camera settings |

The shoulder is a sideways camera translation. It never steers the player.
With a relative mouse, the Windows pointer follows the diamond as you look
up and down. The game's own ground targeting still determines the result
of a click or skill. See [Controls and recovery](docs/STEAM_1_0.md) for
adjustments, device limits and interrupted sessions.

## How hotfixes work

The launcher checks the local Steam installation every time. The original
release retains its exact file hashes. Later builds need a matching publisher
signature on both Windows programs, a supported 1.0.x release tag, and a
single verified camera layout. The launcher checks the selected assets and
builds a preview in temporary storage before installing anything. It downloads
no code, address lists or rules. A changed layout, certificate or required
asset can still require a reviewed launcher update.

Each session records the starting index hash, backs up the index, and verifies
the restored file on exit. If Steam replaces the index during play, the
launcher keeps the backup and preserves the newer file. Orbit still checks
that the four camera settings belong to the local player. The launcher's
settings directory and key bindings are unchanged.

This is a port of the shoulder and orbit controls. Native follow, collision,
targeting and movement can feel different from 0.5.5. See [Camera design and
reference notes](docs/CAMERA.md) and the [test plan](docs/TESTING.md).

## Repository layout

| Location | Contents |
| --- | --- |
| `src/launcher/steam10/` | Windows launcher, Steam hotfix detection, recovery, camera math, input and reticle |
| `src/launcher/scenery/` | Rust scene generator and initial camera transform |
| `src/launcher/skies/` | Art, graphs and the Steam 1.0.0 catalog |
| `package/SteamLibrary.cs` | Steam library discovery |
| `src/launcher/tests/` and `qa/` | Launcher checks and scene assignments |
| `tools/` | Catalog generation, integration tests and packaging |
| `build/` and `dist/` | Generated local files excluded from Git |

See [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md) for credits.
