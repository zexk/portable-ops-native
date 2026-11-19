# Portable Ops Native

Native PC ports of Metal Gear Solid: Portable Ops and Portable Ops+, built by
static recompilation on [PortableKit](https://github.com/zexk/PortableKit).
Linux and Windows, Vulkan and SDL3.

Work in progress. Public packages are not available yet.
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

1. Extract the entire package for your edition.
2. Run `PortableOpsNative` or `PortableOpsPlusNative` (`.exe` on Windows).
3. Select your ISO when setup opens.

Later launches start the game directly. Run with `--install` to reopen setup.
Keep the bundled libraries, overlays and fonts beside the executable.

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

**Game > Controls > Quick equip** (off by default; PO+ not yet checked in a
mission) gives the D-pad to the four inventory slots: a direction equips that
slot without the item wheel.
Holding a direction, L drops the slot's item and R sends it to base with a
soldier who can deliver. The D-pad no longer turns the camera.

**Game > Difficulty** (PO, the save's own by default) plays at the game's own
Easy, Normal or Extreme whatever the save was started on; Extreme no longer
needs a clear. Saves keep their own difficulty. It applies from the next
area loaded and is not yet checked in a mission.

**Game > Other games' saves** (PO, all off) stands in for the saves of Metal
Gear Ac!d, Ac!d 2, the Digital Graphic Novel and a Portable Ops save named
201. On a PSP the title gives a special unit for each one it finds on the
memory stick (Teliko, Venus, Zero and Gako) when a cleared game is loaded;
with a toggle on, the title finds that save. The ending's own clear save does
not count: load a save made after it.

**Game > e-AMUSEMENT access points** (PO+ JP, off by default) lets ACCESS
POINT SCAN find the Konami e-AMUSEMENT arcade networks the Japanese release
rewards with special soldiers, a different one each scan.

**Game > Discord status** (both games, off by default) shows the area or screen you
are in, and the time since launch, on your Discord profile. It talks only to
the Discord app running on the same computer.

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

## Known issues

- Peace Walker features and multiplayer are experimental.
- Windows builds have been tested under Wine; native Windows acceptance and
  full campaign testing are pending.
- The European and Japanese editions are new and not yet tried in game.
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
