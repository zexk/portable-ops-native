# Open feature research

What is known about features not built yet. Finished work is in the code and
in [CHANGELOG.md](../CHANGELOG.md); engine findings are in the root
repository's `docs/portable-ops/feature-hooks.md`. Addresses are PO
ULUS-10202 1.02 ELF offsets (guest address = ELF + `0x08804000`).

## Rumble

The renderer exposes its selected controller (`VulkanRenderer::gamepad()`),
with hot-plug handled; nothing maps game events to it yet. The engine's
action setter (`0xCB58C`: actor index in `a0`, action numbers through `t3`,
ended by -1) is the starting point: 733 of its 793 direct callers pass a
constant first action. Frequency alone does not tell a shot from holding an
aim, so events need live correlation. Next: classify the callers for damage,
projectile creation and CQC transitions; rumble only on confirmed event
boundaries, stop when paused or disconnected, keep it optional.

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

Planned after the region and network work (2026-11-19). PortableKit's
Android path has shipped in another port (Yakumo): `libmain.so` from the NDK
with `-DPORTABLEKIT_ANDROID_APP=ON`, `packaging/android/build_apk.sh` (no
Gradle), overlays extracted as `libovl*.so` (the template library is
`libovl_templates.so`), touch controls, the document picker for the disc and
saves, phone defaults, a pipeline cache and performance hints. Nothing in the
port, its generated code or its templates is x86-only, and nothing is
compiled at run time.

Missing here: an NDK build per edition (the corpus and the templates compile
again for arm64), an Android packaging script with app ids, names and icons
(one APK per edition is about 250 to 300 MB, twice that once its libraries
are extracted), the Peace Walker import through the document picker (its
folder browser reads paths, which scoped storage refuses; the Master
Collection source does not apply), and Discord status hidden (no local
Discord socket). Unverified: loading overlays without host exports and the
template library on Android, PO's speed and interpolation on phone GPUs, the
touch layout for what PO uses (L/R, camera drag, quick equip's D-pad). First
step: one APK, PO US, to measure size and speed on the user's phone.

## Frame interpolation: briefing area list

Letters of the briefing's area list pop out one by one while it scrolls
with interpolation (fine at 30 fps). Every letter is its own through-mode
quad; pairing by shared motion and the bounded carry did not change it.
Next: a live scroll with `MGSPO_TRACE_THROUGH=200`, which prints both frames'
2D groups and what the blend did to each.
