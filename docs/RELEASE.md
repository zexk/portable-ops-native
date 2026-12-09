# Releasing

`0.1.0-rc2` is the latest published release (GitHub prerelease, 2026-11-13):
PO and PO+ North American, on Linux x86-64 and Windows x64. `0.1.0-rc3` adds
the European and Japanese releases of both games and builds stage code from
shared function templates.

## Scope of rc3

| Game | Editions | Discs |
| --- | --- | --- |
| Portable Ops | `po`, `po-eu`, `po-jp` | ULUS-10202 1.02, ULES-00645 1.01, ULJM-05193 1.02 |
| Portable Ops+ | `pop`, `pop-eu`, `pop-jp` | ULUS-10290 1.01, ULES-01003 1.00, ULJM-05261 1.03 |

Linux x86-64 and Windows x64, plus experimental Android arm64 APKs (one per
game, all three regions; see the Android section in
[BUILDING.md](BUILDING.md)). macOS, 32-bit ARM and Steam Deck certification
are out of scope. Multiplayer is labelled experimental.

## Building a candidate

1. Commit everything in the port and in PortableKit; a candidate is built
   from those two revisions and nothing else. Do not publish a dirty build.
2. For each edition, in a fresh build directory, generate the main corpus,
   the stage images and the modules as [BUILDING.md](BUILDING.md) describes,
   then build. Stage code comes from `profiles/templates/`, which all
   editions share: generate every edition before building any.
3. Run `scripts/stage-sweep.py <edition> <installed data folder>` with the
   interpreter off. It checks `r_main01` during boot, and the European
   editions' `r_title` on its normal boot path. Most other stages start by redirecting
   the title request. Online maps, network and Game Sharing menus,
   `cyberval2`, `flashdemo`, several story stages, and some resident modules
   stop on that forced path. The European editions also fail to start
   `r_main02` directly. Verify those stages through their normal game
   transitions with `PSPRECOMP_NO_INTERPRETER=1`.

   PO+ US (`ULUS-10290` 1.01) reached `ntconnect`, `r_net01`,
   `ntmenu2`, and both Communications Base variants on Linux with the
   interpreter off. The + lobby loaded `n01kai`. A local ORIGINAL room
   hosted by PO US loaded `n01` on the PO+ client. Both maps used
   recompiled code at `0x08B9CC00`. The sweep stops when it redirects
   the title directly to either map, `r_net01`, or `ntmenu2`.

   PO US (`ULUS-10202` 1.02) also hosted `n01` on Linux with the
   interpreter off after building the online `ntmenu2` and `n01`
   overlays at `0x08BFA200`.

   PO+ US 1.01 reached Online Trade through `r_nettd` and ran the
   `trade` overlays at `0x08B9CC00`. On Linux, two clients with the
   interpreter off uploaded offers, exchanged three soldier records, and
   saved after downloading the results. The rosters looked the same
   because both clients offered identical records from copies of one save.
4. Package each title with `scripts/package-linux.sh po|pop` and
   `scripts/package-windows.py po|pop`, and each APK with
   `scripts/package-android.sh po|pop`. Each archive and APK includes all three regions. Packaging checks module identities
   (every overlay library and the templates library), the dependency closure,
   architectures and staged files (no PSP data, disc images, sources or
   build-machine paths).
5. Extract each archive elsewhere and verify it:
   `python3 scripts/release_audit.py --verify --stage <program folder>`.
   Record the archive's SHA-256.

A build-machine path found in a binary is fixed with compiler prefix maps
and a rebuild, never by disabling the scan. No script publishes anything or
contacts an external service.

## Known issues

- `mpo-server` stores account passwords in plain text and implements part of
  the protocol; it is not a production server.
- Setup and startup reject unknown regional executables.
- Short interpreted sequences remain when a stage starts.
- Windows builds are tested under Wine only.
- European and Japanese editions are swept headless and tried in game
  only briefly (voice discs, Game Sharing, other games' saves).
- Android: PO US ran on a Redmi Note 11 (user, 2026-12-09) with poor
  performance, cause unmeasured. Other editions ran on an emulator only;
  no phone GPU timing, touch control or sustained play checks yet.

## Per-archive acceptance

Check each archive itself, not a development build of the same platform.

- [ ] Clean machine without development tools: launch and first-run setup.
- [ ] ISO validation: all three supported regions, wrong game or version, truncated and
      modified images.
- [ ] Setup cancellation, insufficient space, copy and in-place modes.
- [ ] Paths with spaces or non-ASCII characters, a read-only program folder,
      a moved package.
- [ ] Missing or corrupt installed executable, moved ISO: actionable recovery.
- [ ] Restart skips setup; `--install` reopens it keeping settings and saves.
- [ ] New save, overwrite, several slots, reload, and PO-unit import in PO+.
- [ ] Replacing the package keeps saves and settings.
- [ ] Campaign progression, recruitment, unlocks and stage transitions.
- [ ] Long sessions: memory, audio sync, pause, focus loss, suspend.
- [ ] Keyboard, mouse, gamepads, remapping, hotplug, aiming and camera.
- [ ] HUD, subtitles, menus, movies, Fill and aspect modes, interpolation.
- [ ] More than one GPU vendor, with measured game speed and frame times.
- [ ] Every advertised multiplayer mode between machines, with disconnects.
- [ ] Open the PortableKit menu during an infrastructure match and an ad hoc
      session. Check that play and audio continue.

## Publishing

- Add the release's section to [CHANGELOG.md](../CHANGELOG.md) and paste the
  same text into the GitHub release.
- Publish the tested archives, their checksums and the FFmpeg source, and
  keep the previous release available.
