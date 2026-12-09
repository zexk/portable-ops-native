# Portable Ops Native

Native ports of Metal Gear Solid: Portable Ops and Portable Ops+, built by
static recompilation on [PortableKit](https://github.com/zexk/PortableKit).
Linux, Windows and Android (arm64), using Vulkan and SDL3.

Work in progress. Prerelease packages are on the GitHub releases page.
[Build from source](docs/BUILDING.md) or check the [release status](docs/RELEASE.md).

## Features

- Right-stick camera, keyboard and controller bindings
- Widescreen, resolution scaling, anti-aliasing and anisotropic filtering
- Adjustable field of view, detail distance and camera speed
- Frame interpolation with latency prediction
- PPSSPP-format texture packs
- Optional Peace Walker Fulton recovery and crouchwalking in PO
- PO+ online play through SaveMGO or a private server

## Install

Requires a Vulkan-capable GPU and your own unmodified PSP ISO.

| Game | Disc | Version |
| --- | --- | --- |
| Portable Ops | ULUS-10202 | 1.02 |
| Portable Ops (Europe) | ULES-00645 | 1.01 |
| Portable Ops (Japan) | ULJM-05193 | 1.02 |
| Portable Ops+ | ULUS-10290 | 1.01 |
| Portable Ops+ (Europe) | ULES-01003 | 1.00 |
| Portable Ops+ (Japan) | ULJM-05261 | 1.03 |

On Android 10 or later, install the arm64 APK for your game, open it and
choose your ISO with the Android document picker.

Desktop installation

1. Extract the Windows or Linux package for your game.
2. Run `PortableOpsNative` or `PortableOpsPlusNative` (`.exe` on Windows).
3. Select your ISO when setup opens.

Setup detects the US, European or Japanese edition from the disc ID and
executable hash. Later launches open the last installed edition. On Android,
use “Set up game data again” to switch discs. On desktop, run with
`--install` to change discs, or pass an ISO path to use it in place and play.
Keep the bundled engines, libraries, overlays and fonts beside the executable.

Saves and settings live in the user-data folder. Replacing the program keeps
them. Create a `portable` folder beside the executable to store them there
instead. Paths and troubleshooting: [SUPPORT.md](SUPPORT.md).

## Controls and settings

Press **Esc** or **L3 + R3** to open the settings menu. Bindings are in
**Controls**, along with camera options. Graphics and interpolation are in
**Video**.

- **F3**: toggle the performance overlay
- **F11**: switch between fullscreen and a window
- **F12**: save a screenshot in the user-data folder's `screenshots/`
  (**System > Open the screenshots folder**)

**Game > Menu > Open the menu when switching away** (off by default) brings
up the pause menu when another window takes the focus.

Both games have **Game > Startup** toggles for skipping the logos and opening
movie. **Game > Controls > Analog stalking** (off by default) stalks while the
movement stick is tilted only slightly; it is checked in PO, not yet in PO+.

Third-person camera yaw stops when the camera stick returns to its dead zone.
Set `MGSPO_CAMERA_COAST=1` or `MGSPOP_CAMERA_COAST=1` to restore the
original deceleration.
Camera speed and mouse sensitivity apply on both axes of the
third-person orbit, within the stage's camera limits. PO+ uses the
extended range where the stage's orbit routines are recognized.

**Game > Controls > Quick equip** (off by default) gives the D-pad to the
four inventory slots: a direction equips that
slot without the item wheel.
Holding a direction, L drops the slot's item and R sends it to base with a
soldier who can deliver. The D-pad no longer turns the camera. Slot select,
drop, send and refusal were verified live in PO+ US 1.01 (ULUS-10290).

**Game > Difficulty** (the save's own by default) plays at the game's own
Easy, Normal or Extreme whatever the save was started on. Saves keep their
own difficulty. It applies from the next area loaded in PO, or the next
offline mission in PO+.

In PO+, **Game > Choose PO save for import** selects a Portable Ops save
folder from any supported region. Choose the folder containing
`PARAM.SFO` and `00000000.000`, then start a new game and accept the game's
unit import. The original save stays in place. **Clear PO import source**
returns to automatic discovery of same-region saves.

The Cyber-Survival battle report picker lists saved reports newest first,
with dates. **Save new report** uses the next free slot. PortableKit's
Saves menu includes archived reports in imports, exports and backups.

**Game > Other games' saves** (PO, all off) stands in for the saves of Metal
Gear Ac!d, Ac!d 2, the Digital Graphic Novel and a Portable Ops save named
201. On a PSP the title gives a special unit for each one it finds on the
memory stick (Teliko, Venus, Zero and Gako) when a cleared game is loaded;
with a toggle on, the title finds that save. The ending's own clear save does
not count: load a save made after it.

**Game > Recruitment > Virtual access points** (both games, off by default)
adds a new access point to each scan. Use it on Ethernet or when no nearby
Wi-Fi is available. Recruit through **Access Point Scan** in PO or **AP Scout**
in PO+. The game still rolls recruits and checks their conditions.

**Game > Recruitment > e-AMUSEMENT access points** (PO+ JP, off by default)
cycles through the six Konami arcade networks in AP Scout. **Retail
promotion access points** (PO JP, off by default) cycles through eight
store promotion networks in Access Point Scan. Either promotion takes the
place of the ordinary virtual access point when enabled.

**Network > GPS receiver > Location** accepts latitude and longitude in
decimal degrees, for example `35.68, 139.69`. Enter a location to use the
virtual receiver in **GPS Scan**. An empty location leaves it unplugged.

**Game > Language** selects English, French, German, Italian or Spanish
text in the European editions. Japanese text uses the Japanese edition.
**Choose voice disc…** accepts another region's ISO of the same game.
The menu also finds a compatible disc installed by another regional
build. With a voice disc available, choose which **Voices** to use and
restart. This covers compatible gameplay banks in both games, Portable
Ops' prerendered story movies, and Portable Ops+ opening narration. The
narration keeps the selected text language. The US and Japanese editions
of Portable Ops+ can also swap trailer audio. Timed in-engine cutscenes
in Portable Ops follow the installed edition.

**Game > Cyber-Survival > Local** (both games, on by default) runs
Cyber-Survival on your computer: any account ID and password log in and
your team fights patrols. In Portable Ops+ each win brings a volunteer; in
Portable Ops downed patrol soldiers can be taken prisoner. The other online
modes still use the online server. **Battles at once** fights
all four battles as soon as you send a team, so you can withdraw it right
away. Turn Local off to play Cyber-Survival on the online server.

**Game > Discord status** (both games, off by default) shows the area or screen you
are in, and the time since launch, on your Discord profile. It talks only to
the Discord app running on the same computer. It reconnects if you restart
Discord while the game stays open. Rich Presence uses the game's artwork.
For release maintainers, upload `packaging/icons/pon.png` under the asset key
`pon` for Discord application `1572696265886793871`, and
`packaging/icons/popn.png` under `popn` for application `1572696625606823976`.

**Audio > Mix** has levels for music, effects and voices, all at 100% by
default; PO adds one for cutscenes. They scale the game's own mix, under
**Audio > Master**. Grunts, radio calls and speech the game leaves unmarked
count as voices. The opening movie follows Master only.

## Peace Walker features

PO only. Both are off by default, under **Game > Peace Walker**.

- **Fulton recovery**: press Triangle beside an unconscious or prone held-up
  soldier. Snake is free after attaching the device; the soldier keeps lifting,
  so you can recover another. The capture jingle plays without the banner.
- **Crouchwalking**: move while crouched. Hold Triangle for the slower stalking
  gait; release movement to return to crouch idle. With the Mk22 out, the
  upper body uses PW's Mk.22 crouchwalk clips (outside first person); an
  older import offers the import again to add them.

Use the feature's import action to select a Peace Walker PSP ISO or Master
Collection installation folder. Then enable it and choose **Restart to apply**,
which starts the game again at the title screen. Importing assets leaves the
feature off. The source is read-only and is not needed after import. Converted
asset folders are accepted too.

## Online play

PO+ connects to SaveMGO's community server by default. The included
`mpo-server` runs a private server. To choose another server:

```sh
MGSPOP_ONLINE_SERVER=127.0.0.1:8080 ./PortableOpsPlusNative
```

Server setup: [build notes](docs/BUILDING.md#private-server).
Protocol: [server/PROTOCOL.md](server/PROTOCOL.md).

Players of this port tell each other which extras they have on:
crouchwalking, a field of view or detail distance above 100%, and the mouse
turning the camera directly. **Network > Online games** lists the other
players' extras during a game. With **Stock rules in my games** (off by
default), players of this port play the games you host without them;
detail distance returns to 100% from the next map. Players on a PSP or in
PPSSPP have none of these extras, and in a game one of them hosts, players
of this port play without them too. On the included server, a room whose
host allows extras is listed with " *" after its name.

## Known issues

- Peace Walker features and multiplayer are experimental.
- Windows builds have been tested under Wine; native Windows acceptance and
  full campaign testing are pending.
- The European and Japanese editions are new and tried in game only briefly.
- Android is experimental and tested on an emulator, not yet on a phone.
- GAME SHARING on PO's title menu ends at once: every player runs the full
  game, so use FREE VS for the same matches.

For bug reports, include the build revision (`--version`), game edition, OS,
GPU/driver and steps to reproduce. See [SUPPORT.md](SUPPORT.md).

## Build

[Source builds, stage modules and packaging](docs/BUILDING.md).
Both games have European and Japanese editions (`po-eu`, `po-jp`, `pop-eu`,
`pop-jp`), sharing their game's profile.

[Changelog](CHANGELOG.md) · [Research](docs/feature-research.md)

Original port code is MIT licensed. See [LICENSE](LICENSE) and
[third-party notices](packaging/THIRD_PARTY_NOTICES.md). Disc images and generated
game code are not included. Unofficial project, not affiliated with Konami.
