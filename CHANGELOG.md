# Changelog

## Unreleased

- `mpo-server` security: Online Trade no longer accepts an empty session
  for an account that has not logged in since the server started. Logins
  need a fresh challenge each try, secrets are compared in constant time,
  and refused logins no longer log the password proof. Ten failed logins
  or password checks, or ten new accounts, from one address pause it for
  ten minutes. Changing or deleting a password ends the account's session.
- `mpo-server` stays responsive: a client that stops reading, or reads a
  trickle, holds the server up five seconds at most; a web request must
  arrive whole within 20 s, its headers under 8 KiB; silent game connections
  close after 10 minutes (the game's keepalive comes every 50 s); one
  address may hold 32 connections. Unknown messages log their first 64
  bytes only. Trades are saved atomically.
- `mpo-server` Cyber-Survival: the Commander's careers change the battle
  (Athlete more attacks, Doctor stronger healing, Spy weakens the
  opponents, and 18 more; PO uses the six its game sends), and so do the
  soldiers' kinds: a team all of one kind (USSR soldiers aim better,
  scientists shrug off explosives, non-combatants retreat early), the
  Commander's kind and 21 unique Commanders (Naked Snake is harder to hit,
  Jonathan cancels the first turn's attacks). All as players described
  them. PO wins take prisoners by the game's own list of unique
  characters.
- `mpo-server` Online Trade honors the **soldier type** condition: a strict
  offer for, say, KGB soldiers only trades for a KGB soldier.
- Discord status names the online lobby you are in ("Online lobby -
  SOLID_SNAKE"), from the server list the game reads at login.
- `mpo-server` counts **Data Reload** for PO+ accounts: each lobby save
  reports the save's serial, and one at or below the last means an older
  save was put back. Player info and the PLUS leaderboards show the count.
- **Rumble** (Game tab, off by default): the controller vibrates when you
  lose life, harder the more you lose, pulses with each of your shots, and
  vibrates when a CQC throw starts. Not yet tried with a controller in
  hand.
- Accept PPSSPP texture packs using the legacy `quick` hash, including
  packs that omit the hash setting. Match their texture keys at runtime
  and show the correct hash name in the import screen.
- Mouse camera (PO): sideways mouse motion turns the third-person camera by
  its own degrees, without the stick's speed limit or its lag.
  `MGSPO_MOUSE_VIA_STICK=1` restores the old path.
- Radar: its rim and noise ring are drawn again (2D lines were dropped).
- **Stock rules in my games** (Network > Online games, off by default):
  players of this port play the games you host without crouchwalking, a
  field of view or detail distance above 100%, or the direct mouse camera.
  The same page lists the extras the other players in your game have on.
  In a game hosted on a PSP or in PPSSPP, players of this port play by
  stock rules.
  `mpo-server` lists a room whose host allows extras with " *" after its
  name.
- Online: the game is told the address this PC's default route uses, not the
  first adapter listed. The lobby's router port mapping (UPnP) and joins
  between players on one network no longer pick a Hyper-V, Docker or VPN
  adapter's address.
  Players still on 0.1.0-rc2 skip region translation for a player who has
  extras on.
- Frame interpolation: moving HUD and menu elements no longer overshoot and
  snap back with Prediction, and a scrolling list's letters no longer slide
  across it or overlap the row leaving it. A list's highlight switches rows
  without the faint red afterimage between frames.

## 0.1.0-rc2 (2026-11-13, prerelease)

### New

- **Peace Walker features** (PO, experimental, off by default): Game > Peace
  Walker. Import from a PW PSP disc image or Master Collection folder, turn
  the feature on, then Restart to apply. The source is not needed afterwards.
  - **Fulton recovery**: Triangle beside an unconscious or held-up prone
    soldier recovers him on the spot, without the truck. Snake is free once
    the balloon is attached, so recoveries chain.
  - **Crouchwalking**: move while crouched; hold Triangle to stalk. With the
    Mk22 out, the upper body uses PW's Mk.22 clips.
- **Picture**: Video > Picture.
  - **Field of view**: 75 to 150%.
  - **Detail distance**: 100 to 400%. Full-detail soldiers and their shadows
    reach farther.
- **Frame interpolation**
  - **Prediction**: Video > Timing. Cuts the delay interpolation adds.
  - HUD, menus and fades are interpolated too.
  - **Show frames early** and **Read the controller late**: Game > Response.
    Both lower input delay.
- **Controls**
  - First-person aim follows the stick's direction instead of snapping to
    eight directions, and weapon aim turns smoothly.
  - **Analog stalking**: Game > Controls. A slight tilt stalks; the threshold
    is adjustable.
- **Sound mix**: Audio > Mix sets music, effects and voices. PO adds
  cutscenes.
- **Startup skips**: Game > Startup skips the logos and the opening movie.
- **PO units in PO+**: New Game imports them from Portable Ops Native's save,
  with a list when there are several saves. A portable folder is not read.
- **Interface**
  - **F11** switches between fullscreen and a window.
  - **F12** saves a PNG screenshot to the data folder's `screenshots/`;
    System > Open the screenshots folder.
  - **FPS only**: a small counter, under Video > Timing > Performance.
  - **Open the menu when switching away**: Game > Menu.
- **Data**
  - **Portable mode**: a `portable` folder beside the executable holds the
    data, settings and saves.
  - Each slot's previous save is kept and loaded if the newer one is broken.
  - Each run writes a log to the data folder; the previous one is kept.

### Changed

- Every stage on the disc is compiled to native code; rc1 left some to the
  interpreter.
- New players start fullscreen with Fill aspect, 4x MSAA, 16x anisotropic
  filtering, 200% detail distance, and interpolation at display rate with
  full Prediction. Existing settings are kept.
- New Game tab: Game speed, Fast loading and the menu pause switches moved
  there.
- Audio > Volume is now Audio > Master.

### Fixed

- **Disable camera follow** (was Camera follows behind) had no effect.
- PO+ online: camera and control options had no effect in the lobby and maps.
- L + D-pad left or right looped an animation with Swap sticks in first
  person on.
- Thermal goggles showed black; night vision flickered.
- Interpolation
  - Smoke-filled rooms ran at the game's frame rate.
  - Scenery at the screen edge appeared a frame late.
  - Characters showed lit on the black screen after a loading screen.
- Saves
  - Import, export and backup missed the three save slots.
  - A crash right after saving could break the save.
  - On Windows, a file held by another program failed the save.
  - An unreadable save stopped the game.
- Menu
  - Clicking a setting's name changed it instead of selecting it.
  - Folder buttons did nothing on Windows.
  - Some text described another game.
  - Greyed rows gave no reason; Restore video defaults kept the text font.
- `mpo-server`: lowercase login names were refused, and `adduser` accepted
  passwords under 6 characters, which the game rejects.

### Removed

- The Network tab (ad hoc play), until ad hoc is tested.

### Not in this release

- PO online, ad hoc play in both games, PO+ EU and JP packages.

## 0.1.0-rc1 (2026-11-08, prerelease)

- Prepared Linux x86-64 and Windows x64 packaging for North American PO and PO+.
- Reused first-run ISO setup; packages are intended to contain native game
  code and runtime dependencies, with no player-side compiler.
- Added module identity, dependency, architecture and package-content checks.
- Added package manifests, source-only CI, support and acceptance documentation.
- Removed the development shell's dependency on a private local workspace.
- Rewrote the online server in C (`mpo-server`), built with the game and
  packaged beside Portable Ops+ for Linux and Windows.
- Reduced generated-code size and generation cost, and removed unnecessary
  host exports and framework-test builds in ports.
- Added minimal Windows FFmpeg cross-builds and independent module linking.
- Confirmed gameplay smoke tests for all four local candidate archives:
  PO and PO+ on Linux through `steam-run`, and Windows builds through Wine.
- Confirmed PO+ Windows ISO copy/import, restart without setup and save
  reload under Wine, using an initially empty test data directory.
- Licensed original port code under MIT and included its license in packages.
- Recorded candidate archive hashes, source/corpus fingerprints, dependency
  notices and loader checks separately from gameplay acceptance.
- Identified six unimplemented imports affecting date formatting, dialog
  cancellation, thread wakeups and access-point scanning. Only wakeup
  cancellation is confirmed reached in the existing Wine smoke; effects on
  gameplay remain unverified.

Preliminary prerelease. Native Windows and clean-machine setup, full
gameplay coverage and multiplayer acceptance remain pending. Hardware
requirements are not final. Original port code is MIT; game and third-party code
retain separate terms.
