# Open feature research

What is known about features not built yet. Finished work is in the code and
in [CHANGELOG.md](../CHANGELOG.md); engine findings are in the root
repository's `docs/portable-ops/feature-hooks.md`. Addresses are PO
ULUS-10202 1.02 ELF offsets (guest address = ELF + `0x08804000`).

## Rumble

Built for three events (`common/host/rumble.hpp`, Game > Rumble, off by
default), each rumbling every open gamepad under SDL's joystick lock:

- **Life lost.** The controlled player's actor keeps its life and maximum
  as signed halfwords at `+0xBC0` in PO and `+0xBEC` in PO+, every release.
  Once per game frame the port compares life with the frame before; a fall
  rumbles from a quarter strength for 150 ms up to full strength for 400 ms
  when a quarter of the maximum or more goes at once. A new actor or a new maximum starts over
  without rumbling. Shots, explosions, falls and blows all count, so the
  `0x80003` a soldier's hitting shot sends the player is not needed.
- **The player's shots.** The engine's round use (PO US `0x8E090`, PO+ US
  `0x98824`, found by shape in the other releases) takes a round from the
  magazine and copies the rounds loaded into the control settings, 4 bytes
  after the equipped weapon's id (PO `+0x770`, PO+ `+0x7DC`, every release);
  equipping sets the id and unequipping zeroes it. Once per game frame the
  port pulses for 70 ms when that count falls under the same id, so a
  reload or a weapon change does not. Weapons without a magazine (thrown
  ones) leave the count alone and do not pulse. When a hit lands in the
  same frame, the hit's rumble wins.
- **CQC throw start.** An actor message to the controlled player through
  the engine's message call (PO US `0x3ADB4`, PO+ US `0x428E8`, found by
  shape in the other releases), which the port wraps. In PO+ US 1.01 a
  throw starts with `0x15` carrying the CQC pair's id (it ends with `0x15`
  and 0); PO is assumed to send the same. 120 ms.

Headless boots read life 120 of 120 at PO US `st01t2` and 180 of 180 at PO+
US `trneko0100`, and the control settings with no weapon equipped (id 0)
there. The per-frame read runs at the flip, which a headless run never
reaches, so the rumble itself is untested.

The player's handler (PO+ `trneko0100 +0x40404`) passes other messages on to
its action system; the engine's action setter (`0xCB58C`: actor index in
`a0`, action numbers through `t3`, ended by -1; 733 of its 793 direct
callers pass a constant first action) remains the way to classify the
player's own actions. Next: try all three with a controller, in both
games.

## Controller prompts

Not established that the game draws controller button glyphs at all: the
fonts, codec icons, briefing menus and one mission HUD pack inspected show
text and menu art only. All 5,138 texture references in 311 PO layouts
resolve to their QAR resources, so a confirmed prompt can be replaced
through the texture-pack path once its atlas and rectangle are found. Find
an actual prompt in play first. The settings menu already shows the
connected controller's labels.

## Save states

Guest RAM is not enough: kernel threads, waits, callbacks and pending guest
calls (with `std::function` closures), open files and their positions, SAS
and decoder state (FFmpeg), the renderer's targets and textures, loaded
modules and hook state all need explicit capture and restore. Start with a
versioned snapshot at a quiet boundary (no network session, no file being
written); rewind needs a policy for disk side effects as well.

## Android

[The Android packaging script](../scripts/package-android.sh)
builds one arm64-v8a APK per game with three regional engines. [Build instructions](BUILDING.md#android)
cover the NDK, signing and disc images. Android ships in rc3 as experimental.

PO US 1.02 (ULUS-10202), port commit 05d700b, Android 15 emulator: the
70 MiB APK installed and opened its Vulkan setup screen. With a matching
disc and executable staged in app storage, it registered 189 overlay corpora
and 22,307 shared function templates, opened stereo audio at 44.1 kHz and
executed recompiled code in the title stage. In a separate loader check,
a PO+ US stage resolved all 3,925 of its template IDs on the same emulator.

The six earlier region-specific APKs passed signature and arm64 library inventory checks. On Android
15, each edition executed its recompiled title stage with Vulkan and stereo
audio. PO loaded 189 US, 205 EU and 189 JP modules. PO+ loaded 303 US, 261
EU and 261 JP modules. The shipped installers prepared the expected EBOOT
from each matching disc. These tests staged the files without menu input.

Arm64 component tests also converted Fulton assets from a PW PSP disc,
adapted US and JP PO rosters, and checked Japanese donor voices against US
discs (70 PO banks and 92 PO+ banks). Interactive picker flows remain
unverified.

The emulator used arm64 translation and SwiftShader. Physical phone GPU
timing, sustained play, and touch controls (L/R, camera drag and quick
equip) still need on-device verification.

PO US ran on a Redmi Note 11 (Snapdragon 680, Adreno 610), user,
2026-12-09: poor performance. Cause unmeasured: GPU, CPU
or the device class. Next: the F3 overlay's guest and render times there.

## Frame interpolation: moving 2D elements

The briefing's area list and the HUD showed doubles, and moving 2D elements
overshot then snapped back. Found from code and traces (PO ULUS-10202): the
list is three rows 19 px apart, every glyph its own quad, drawn top row,
bottom row, then the highlighted middle row; the leaving and the coming row
are 38 px apart, inside the 48 px pairing limit, so glyphs they share paired
across the list; a leaving row stood still while the next row slid over it;
and Prediction carried each 2D step on by half a step. PortableKit 1775ba4
carries sprites only as far as they kept moving and moves sprites without a
partner with what moves around them, clipped to the list (user, live: the
ghosting almost gone). fa7fae0 pairs sprites by the motion their
neighbours support, against what that live trace still showed (static
footer text holding the row's first glyphs, a long name's far end, glyphs
pairing by chance across rows); replayed offline, none of it remains.
Checked 2026-11-26 with PortableKit 1f49558 on a private display (lavapipe,
120 presents a second, Prediction) with scripted input and
`MGSPO_SCREENSHOT_BURST`: scrolling the briefing list up and down, singly
and three presses in twelve frames, shows no doubles, overshoot or snap
back. A step is one present with the list part way (about half a row,
rows clipped to the panel) or, when the presents fall past t 1, no
in-between at all. In that present both the leaving and the coming
highlighted row were drawn in the 50/50 mix of the red and the grey: the
colour switch wanted a channel jump above 64, and grey to red moves 42 to 60.
With the threshold at 32 (PortableKit, same day) the in-between present
shows the old row grey and the new one red, as the PSP never blends them.
The radar's north marker and outline turning with
the camera, and its noise ring while walking, show once per present. Off
switches: `MGSPO_INTERPOLATION_THROUGH_FULL_CARRY`,
`MGSPO_INTERPOLATION_NO_THROUGH_FLOW_CHECK`,
`MGSPO_INTERPOLATION_NO_THROUGH_FOLLOW`. If artifacts remain, a live session
with `MGSPO_TRACE_THROUGH=100000` prints each pair's 2D groups with their
keys, what the blend did to each (f: followed) and what it brought in.
