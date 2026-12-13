# Poe23RDPerson for Steam 1.0.0

A third-person camera for Path of Exile 2 on Windows x64. This experimental
branch targets **Steam build 27353744**. Run it from its own folder. The
0.5.5 project and its configuration are independent.

> **Online use can put your account at risk.** The launcher temporarily
> replaces the local asset index. Orbit also reads the running client and
> writes the mod's camera settings in that process. [Grinding Gear Games'
> terms, section 7](https://www.pathofexile.com/legal/terms-of-use-and-privacy-policy)
> restrict client and data modifications without prior written approval.
> Use only where authorized. The version checks cannot remove these risks.

## Start here

1. Extract the full player archive outside the game. From source, see
   [Building and packaging](docs/BUILDING.md).
2. Close Path of Exile 2. Run **`run.bat`** and choose **Check files**.
   This checks the Steam build and prepares a disposable preview.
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

## What runs

The launcher verifies the Steam manifest, both executables and the original
index, then generates a temporary bundle from the local installation. It
backs up the asset index for a session and verifies the restored file on exit.
Orbit updates four local camera settings while the game has focus. It leaves
the executables on disk and the game's key bindings unchanged.

This is a port of the shoulder and orbit controls. Native follow, collision,
targeting and movement can feel different from 0.5.5. See [Camera design and
reference notes](docs/CAMERA.md) and the [test plan](docs/TESTING.md).

## Repository layout

| Location | Contents |
| --- | --- |
| `src/launcher/steam10/` | Windows launcher, Steam lifecycle, camera math, input and reticle |
| `src/launcher/scenery/` | Rust scene generator and initial camera transform |
| `src/launcher/skies/` | Art, graphs and the Steam 1.0.0 catalog |
| `package/SteamLibrary.cs` | Steam library discovery |
| `src/launcher/tests/` and `qa/` | Launcher checks and scene assignments |
| `tools/` | Catalog generation, integration tests and packaging |
| `build/` and `dist/` | Generated local files excluded from Git |

See [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md) for credits.
