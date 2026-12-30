# Changelog

## 0.1.0-rc4 (2026-12-30, prerelease)

### Fixed

- Aspect Fill on a screen narrower than the PSP's, such as the Steam Deck's
  16:10, no longer hides the scene behind a flat grey wall (#11). Characters
  keep their proportions there, and ultrawide screens still show more to the
  sides.
- Aspect Fill on ultrawide screens no longer stretches the interface (#12).
  The radar, gauges, equipment, subtitles, pause map, menus, dialogue, stage
  titles and Mission Failed screen keep their proportions over the full-width
  view. The codec during missions has bars at the sides.
- Thermal Goggles show the alarm lasers in Warhead Storage (#10).
- PO+ no longer freezes or stops at random while the right stick turns the
  camera (#13).

## 0.1.0-rc3 (2026-12-09, prerelease)

### New

- **European and Japanese editions** of both games: PO ULES-00645 1.01 and
  ULJM-05193 1.02, PO+ ULES-01003 1.00 and ULJM-05261 1.03. One package per
  game holds all three regions; setup picks the engine from the disc.
  These editions are new and have been tried in game only briefly.
- **Android** (arm64, Android 10 or later, experimental): one APK per game
  with all three regions. Choose the ISO, voice discs, PO saves and Peace
  Walker sources with the Android file picker. Starts at the PSP's
  resolution and frame rate. PO US runs on a Redmi Note 11, but slowly;
  phone performance is not yet good.
- **Language**: Game > Language.
  - European editions choose English, French, German, Italian or Spanish
    text.
  - **Choose voice disc...** takes another region's ISO of the same game,
    then **Voices** switches gameplay voices, PO's story movies, PO+'s
    opening narration and the PO+ US and JP trailer audio.
- **Quick equip** (both games, Game > Controls, off by default): a D-pad
  direction equips that inventory slot without the item wheel. Holding it,
  L drops the item and R sends it to base. The D-pad no longer turns the
  camera.
- **Difficulty** (Game > Difficulty): play at the game's own Easy, Normal or
  Extreme whatever the save was started on. Saves keep their own.
- **Rumble** (Game tab, off by default): the controller vibrates when you
  lose life, harder the more you lose, pulses with each of your shots, and
  vibrates when a CQC throw starts. Not yet tried with a controller in
  hand.
- **Recruitment** (Game > Recruitment, off by default)
  - **Virtual access points** add a new access point to each Access Point
    Scan (PO) or AP Scout (PO+), for Ethernet or no Wi-Fi nearby.
  - **e-AMUSEMENT access points** (PO+ JP) and **Retail promotion access
    points** (PO JP) cycle through the promotion networks those releases
    rewarded.
  - PO's ACCESS POINT SCAN finds the Wi-Fi networks around the computer.
  - **GPS Scan**: Network > GPS receiver > Location takes latitude and
    longitude, for example `35.68, 139.69`.
- **Other games' saves** (PO, Game tab, all off): stands in for Metal Gear
  Ac!d, Ac!d 2, the Digital Graphic Novel and a PO save named 201, so a
  cleared game gets Teliko, Venus, Zero and Gako at the title.
- **Local Cyber-Survival** (both games, Game > Cyber-Survival, on by
  default): Cyber-Survival runs on your computer. Any account ID and
  password log in and your team fights patrols. PO+ wins bring volunteers;
  PO takes prisoners. **Battles at once** fights all four battles as soon
  as you send a team. The battle report picker lists reports newest first,
  and PortableKit's Saves menu imports, exports and backs them up.
- **PO units in PO+ from any region**: Game > Choose PO save for import.
- **Discord status** (both games, Game tab, off by default): your area or
  screen, the online lobby you are in ("Online lobby - SOLID_SNAKE") and the
  time played, with the game's artwork. It talks only to the Discord app on
  the same computer.
- **Online**
  - PO plays online too, with PO+ players in ORIGINAL mode. Players of every
    region meet in one lobby; soldiers are translated between regions.
  - The Network tab is back: one player hosts, the others join, for both
    games' ad hoc modes. Not yet tried in a game.
  - **Stock rules in my games** (Network > Online games, off by default):
    players of this port play the games you host without crouchwalking, a
    field of view or detail distance above 100%, or the direct mouse
    camera. The same page lists the extras the other players in your game
    have on. In a game hosted on a PSP or in PPSSPP, players of this port
    play by stock rules. Players still on 0.1.0-rc2 skip region translation
    for a player who has extras on.
- **`mpo-server`**
  - Rooms, player lists, match statistics, leaderboards (Total and This
    Week, rule filters), player info and Vs. Rating.
  - Accounts: create in game, change password, delete.
  - **Online Trade** pairs waiting offers, keeps them across restarts,
    honors every condition (partner, LIFE, Stamina, Sense, skill, career,
    soldier type) and returns unpaired offers after seven days.
  - **Cyber-Survival**: deployments, scheduled battles, reports, prisoners,
    rankings, friend list and blacklist. The Commander's careers change the
    battle (Athlete more attacks, Doctor stronger healing, Spy weakens the
    opponents, and 18 more; PO uses the six its game sends), and so do the
    soldiers' kinds: a team all of one kind (USSR soldiers aim better,
    scientists shrug off explosives, non-combatants retreat early), the
    Commander's kind and 21 unique Commanders (Naked Snake is harder to
    hit, Jonathan cancels the first turn's attacks). All as players
    described them.
  - Counts **Data Reload** for PO+ accounts when an older save is put back.
  - Lists a room whose host allows extras with " *" after its name.
- **Ultrawide**: under Fill, screens without the 3D view (title, briefing,
  comics) keep the PSP's shape with bars. `MGSPO_STRETCH_2D=1` (PO) or
  `MGSPOP_STRETCH_2D=1` (PO+) stretches them as before.
- PPSSPP texture packs using the legacy `quick` hash, including packs that
  omit the hash setting.

### Changed

- Stage code is compiled once for every edition of both games, from shared
  function templates, so one package can carry all three regions. The
  regions share those templates and the fonts, which halves the download.
- Third-person camera
  - Yaw stops when the stick returns to its dead zone.
    `MGSPO_CAMERA_COAST=1` or `MGSPOP_CAMERA_COAST=1` restores the
    original deceleration.
  - Camera speed and mouse sensitivity apply on both axes, over a wider
    range in PO+.
  - Mouse (PO): sideways motion turns the camera by its own degrees,
    without the stick's speed limit or its lag. `MGSPO_MOUSE_VIA_STICK=1`
    restores the old path.
- Online: the game is told the address this PC's default route uses, not
  the first adapter listed, so the lobby's UPnP port mapping and joins on
  one network no longer pick a Hyper-V, Docker or VPN adapter.
- `mpo-server` security: logins need a fresh challenge each try, secrets
  are compared in constant time and refused logins no longer log the
  password proof. Ten failed logins or password checks, or ten new
  accounts, from one address pause it for ten minutes. Changing or deleting
  a password ends the account's session. Online Trade no longer accepts an
  empty session for an account that has not logged in since the server
  started.
- `mpo-server` stays responsive: a client that stops reading holds the
  server up five seconds at most; a web request must arrive whole within
  20 s, its headers under 8 KiB; silent game connections close after 10
  minutes; one address may hold 32 connections. Unknown messages log their
  first 64 bytes only. Trades are saved atomically.
- Programs carry each game's icon.

### Fixed

- Frame interpolation: moving HUD and menu elements no longer overshoot and
  snap back with Prediction, and a scrolling list's letters no longer slide
  across it or overlap the row leaving it. A list's highlight switches rows
  without a faint red afterimage between frames.
- The radar's rim and noise ring are drawn again.
- With Swap sticks in first person on, strafing with L in third person
  swapped the sticks too.
- The mouse never turned the camera, and the stick and camera keys ignored
  Camera speed in third person.
- F12 screenshots kept the FPS counter, an open menu and the "Screenshot
  saved" notice.
- The crouchwalk import's folder browser closed on an unreadable folder.
- GAME SHARING on PO's title menu hung; it now ends at once (every player
  runs the full game, so use FREE VS for the same matches).
- `mpo-server` refused passwords as PO's keyboard enters them (capitals),
  and lost the statistics of a player who left during a game's first
  round.

### Not in this release

- Native Windows testing (Windows builds are tested under Wine), good
  performance on phones, and ad hoc play between two computers.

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
