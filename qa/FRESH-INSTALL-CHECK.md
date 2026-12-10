# Fresh-install check for the shared player ZIP

Windows Steam client 0.5.5h, Steam build 26744644. Tested on December 8, 2026 with DirectX 12 and a non-elevated Windows account.

## What was fresh

The test used the published player ZIP and a separate 144 GiB game directory. The files came from the local Steam installation. All 66,238 files in the test directory were read back and matched the SHA-1 hashes in the two installed Steam depot manifests. Steam started the executable in that verified copy. The mod had an empty installation folder, fresh game preferences, and an empty per-game shader cache. The existing Steam account supplied the game licence.

Player ZIP SHA-256 is 43c6bf62a77c2bab5358ebaf8e3429742fcd7c8bd6bfa8ed82d7dc780565e905.

## Results

| Check | Observed result |
| --- | --- |
| One-click install | Found Steam automatically and unpacked all 336 files. Their hashes matched the player EXE. |
| First entry into the world | Third person engaged automatically in Dreadnought Hideout after Log In and Play. F10 opened, the wheel changed distance from 1,021 to 896 and back, and F4 switched from +62 to −62 and back. |
| Fresh-install defaults | Right shoulder +62, look-up reach 3,600, distant projectile aim off, and native environmental fog. |
| Scenery | All six sky textures and 227 sky assignments were present. The terrain distance increased in 503 environment definitions. Red Vale went from 3,400 to 19,800 and Alpine Plateau went from 7,000 to 19,800. |
| Real sky rendering | Copper clouds were visible in Dreadnought with defaults. From the Red Vale waypoint, native fog nearly hid the cloud pattern. F10 → Advanced → Remove environmental fog, a normal exit, and a relaunch through the mod made the cloud layer clear in the same instance. |
| Return to stock | The mod restored the original asset index on exit. All 66,238 Steam files matched their official hashes afterward. The scenery overlay and its restoration markers were gone. |
| Cleanup | The original Steam folder, mod settings and game preferences were restored. The temporary 144 GiB copy was deleted. |

The stock-client control also logged a Steam achievement-service warning and two item-class warnings. The same messages appeared with the mod. The test did not establish Steam achievement functionality.

This was one Windows PC. Dreadnought and Red Vale were visited in the clean-install test. The Alpine result above is an installed-asset check. A previous live session on the same PC checked the snowy Alpine hideout. A fresh-download test on a friend’s PC, every map, and every combat skill are outside this run.

## Evidence

[First-run launcher](fresh-install-launcher.jpg) · [F10 defaults](fresh-install-f10.png) · [Dreadnought with default fog](fresh-install-first-world.jpg) · [Red Vale fog comparison](fresh-install-red-vale-fog-comparison.jpg)

[Installed assets](fresh-install-sky-check.json) · [Controls](fresh-install-controls.json) · [Steam files after exit](fresh-install-post-exit.json)
