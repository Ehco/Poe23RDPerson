# Poe2Tpc • Steam 1.0 controls

**Launcher 1.0.2 · Windows x64 · Pinned Steam 1.0.0 / 1.0.0c clients · Experimental**

The launcher temporarily replaces the game's local asset index. Orbit
reads the running client and writes values to the mod's four camera settings.
[Section 7 of Grinding Gear Games' terms](https://www.pathofexile.com/legal/terms-of-use-and-privacy-policy)
restricts client and data modifications without prior written approval.
Use only where authorized. Online use can put your account at risk.
A successful file check cannot guarantee that every scene will work in game.

## After a Steam update

Let Steam finish the update and close the game. Open this launcher as usual.
**Start via Steam** verifies the pinned release files every time. For a
preview first, use **Check files**. A pinned update shows its version and
build, for example **Steam 1.0.0c (build 27491293) - pinned release**. Your
saved controls carry over. A build outside the pinned releases stops with a
reviewed-launcher message. There is no background updater or download to
enable.

- **Update pending** means Steam has more work to do. Let it finish, close
  the game and try again.
- **Optional scenery skipped** means the launcher left an unfamiliar effect
  as installed. A successful camera check still counts. The log lists the effect.
- **Signature or hash mismatch** means the launcher stopped. Check Steam's
  update status and run **Check files** again. A new certificate, a changed
  camera or a build outside the pinned releases needs a compatible launcher
  release.
- **Previous session** means the backup must be recovered first. Use
  **Restore files** with the game closed. See the recovery instructions below.

## First launch

1. Extract the whole ZIP into its own folder outside Steam. Close the game.
2. Open **`run.bat`**. In a source checkout this starts `build\Poe2Tpc-1.0.exe`.
   In a player package it starts the executable beside the script.
3. Choose **Check files**. The launcher checks the build, executables and
   asset index and creates a preview without launching the game.
4. Keep **Third person**, **WASD mouse orbit**, **Auto capture** and **Raw mouse**
   on. Choose **Diamond** and **Blue-white**. Leave **Hold Alt to free** off for
   tap-to-toggle. **Defaults** restores this profile, including scenery options.
5. The launcher closes a running game, patches it and relaunches it when it
   opens. Keep it running until it confirms restoration after the game exits.
   Set the game's own input mode to **WASD**. The launcher leaves key bindings alone.
6. Enter an area and put the pointer inside the game. The diamond appears
   at the center when orbit engages. If the pointer stays free, tap **Left Alt**.

## Play

| Input | What happens |
| --- | --- |
| W / S | Move forward / back along the horizontal camera heading |
| A / D | Strafe left / right relative to the same heading |
| Mouse left / right | Turn around the character. The horizontal aiming coordinate stays centered |
| Mouse up / down | Raise / lower the view. The sight travels vertically with pitch |
| Left Alt | Tap once for a free pointer, click normally, then tap again for orbit |
| Escape | Release the pointer for the game menu. Close the menu and tap Left Alt to resume |
| F4 | Slide the camera to the opposite shoulder. At 0% there is no offset to swap |
| Wheel | Zoom within the game’s normal travel. With raw input, keep scrolling out at the far stop to raise the limit |
| Page Up / Page Down | Reduce / extend the limit by 10 points per press, between 10% and 165% |
| F10 | Release the pointer and open camera settings. Press again to minimize |
| Alt+Tab | Release capture. Return to the game and tap Left Alt to resume |

**Zoom limit** controls the farthest view the camera will allow. If the current
view is already closer, increasing the limit may leave it there. Scroll out
to reach the new limit. A full outward notch at the stop adds 10 points.
Page Down also works with raw input off. Actual visible distance varies with
pitch and scene geometry.

## Frame the view

- **Pitch** starts at 22° below horizontal. Try 10–15° for a lower view
  with more sky, or 30–40° for a higher view of the ground. Orbit supports
  7–58°. **Yaw** is the starting turn relative to the game's usual diagonal.
- **Shoulder** starts at +6.2% of screen height. The camera moves right
  and the character appears left of the sight. Use a negative value to
  start on the left or 0 for a centered player. The range is −14% to +14%.
- **Sight Y** starts at 50% of screen height at 22° pitch. Adjust it between
  45% and 56% to set the vertical reference. Looking up raises the sight.
  Looking down lowers it. The sight stays between 44% and 62.5%.
- **Turn speed** and **Look speed** default to 100%. Adjust one axis at a time.
  **Invert X** and **Invert Y** each affect one axis. Pick a sight shape and
  color from the two menus. The small preview uses the same drawing as the game.
- **Hold Alt to free** changes the toggle to press-and-hold. **Auto capture**
  applies when an area loads. With it disabled, tap Left Alt inside the game
  after loading to start orbit.

Open **F10** to see the current view. Edits are saved as starting settings.
Minimize the panel, return to the game, and tap **Left Alt**. Changing one
setting leaves other starting values alone. F4, wheel, Page Up, Page Down
and mouse movement are temporary. **Reset view** in F10 resets camera and
mouse settings together. Change raw input, scenery and the initial enablement
of the sight between sessions.

For a camera-only setup, disable **Area skies** and **Clear fog** and set
**Terrain distance** and **Props** to 0. For a static heading, uncheck
**WASD mouse orbit** before starting. In fixed mode, **Lower view** is a
relative adjustment of 1–26° and the zoom limit ends at 100%.

## If something feels wrong

- For precise UI clicks or a second monitor, release the pointer with
  **Left Alt** first. **Escape** and switching windows also release it.
  A relative mouse uses a one-pixel cursor lock while orbit is active.
  A tablet, remote pointer or raw input failure falls back to position
  changes. Very fast swipes can reach a window edge on that path.
- The sight works best with the default game cursor in windowed or borderless
  mode. Hardware cursors, exclusive fullscreen and custom cursor packs can
  display differently. The overlay can be absent from game-only recordings.
  Choosing **Off** before launch keeps the normal cursor assets. Choosing
  **Off** during an active overlay session can leave a small fallback dot.
- The game's ground projection, target selection, obstacles and area effects
  can affect aiming or movement. In a tight space, try a steeper pitch or
  a shorter zoom limit. At long range you may see clipped or missing scenery.
- On loading, disconnect or loss of focus, orbit releases. Close any menus,
  return to an active area and tap Left Alt. If the game still has no orbit,
  check the launcher status. A mismatched client or unrecognized camera scene
  requires a compatible build.

## Close and recover

Exit the game first. Wait for the launcher to confirm that it restored and
verified the exact asset index present at the start of this session. For a normal session after that,
launch the game directly through Steam.

After an interrupted session, close the game and reopen this launcher.
Choose **Restore files** before starting again. Keep the backup, recovery
record and temporary bundle together in the game's `Bundles2` folder.
If Steam changed the index during an update, the launcher stops to preserve
the newer file. Keep the backup and check the log before attempting a repair.

Settings live in `%LOCALAPPDATA%\Poe2Tpc\Steam-1.0\view.txt`. The launcher
stores `launcher.log` alongside them. It watches new loading and connection
events from the running game in `logs\Client.txt`. Leave personal logs
out of releases.
