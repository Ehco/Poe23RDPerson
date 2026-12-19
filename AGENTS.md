# Working on the Steam 1.0 branch

Read README.md, docs/STEAM_1_0.md and docs/BUILDING.md. Run BUILD.cmd --check
with Steam's game client closed. Keep generated packages, diagnostic captures,
runtime settings, game files and build products out of source control.

SteamPatch.cs pins the verified releases and ClientLayout.cs checks the
publisher signature and startup program. SteamSession.cs
restores the pre-session asset index on exit.
The client scene code is in src/launcher/scenery/src/scenes/view.rs. Only the
local player's camera should change. The launcher must release mouse control on
focus loss. Test each axis separately before diagonal input and player movement.

Keep the pre-session asset index intact after every test. Test abnormal termination
and recovery on an isolated fixture. Check a clean build and a source export
before publishing a release.
