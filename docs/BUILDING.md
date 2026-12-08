# Building Portable Ops Native

Game code is generated locally from your ISO. Generated code, module corpora
and disc images stay out of Git and release source archives.

## Linux

The Nix development shell provides CMake, Ninja, a compiler, SDL3, Vulkan and
FFmpeg. From the repository root:

```sh
git submodule update --init --recursive
nix develop
cmake -S . -B out/po -G Ninja -DMGS_EDITION=po
cmake --build out/po --target PortableOpsNative psp_recomp -j2
out/po/bin/PortableOpsNative --install /path/to/po.iso --in-place
out/po/portablekit/psp_recomp \
    ~/.local/share/PortableOpsNative/ULUS10202/EBOOT.ELF \
    --auto profiles/po/generated
cmake -S . -B out/po
cmake --build out/po --target PortableOpsNative -j2
```

The first build has no recompiled game code. Generate the stage and module
corpora below before using it for normal play.

| Edition | CMake edition | Program | Disc |
| --- | --- | --- | --- |
| PO NA | `po` | `PortableOpsNative` | ULUS10202 |
| PO EU | `po-eu` | `PortableOpsNative` | ULES00645 |
| PO JP | `po-jp` | `PortableOpsNative` | ULJM05193 |
| PO+ NA | `pop` | `PortableOpsPlusNative` | ULUS10290 |
| PO+ EU | `pop-eu` | `PortableOpsPlusNative` | ULES01003 |
| PO+ JP | `pop-jp` | `PortableOpsPlusNative` | ULJM05261 |

Build each regional engine in its own directory. Keep development builds in
`out/<edition>/bin` for automatic dispatch between sibling builds. Windows
and Linux packages include all three engines for one game. The public entry
point selects the engine from the ISO or prepared executable.
PO+ data lives under `PortableOpsPlusNative` rather than `PortableOpsNative`.
PO EU and JP load the engine's modules and stages where PO NA does (JP) or
higher (EU: sound2 at `0x08B1A100`, stages at `0x08B7D000`), seen in headless
boots on 2026-11-19; `stage-images.py` knows each edition's base.

**Game > Language** selects a voice disc and, in European editions, the
text language the game uses at startup. Restart after changing either.
The North American and Japanese editions use their own
disc's text.

### Experimental shared engine

The default build compiles the EBOOT into direct-call units. To compare it
with a shared engine, generate each edition's registry from its decrypted
EBOOT and put its function bodies in the same pool:

```sh
cmake --build out/po --target psp_recomp
engine="$PWD/out/engine-templates"
edition=po
out/po/portablekit/psp_recomp /path/to/EBOOT.ELF --auto "$engine/$edition" 0x08804000 --elf-templates
python3 scripts/add-modules.py --pool-templates "$engine/$edition" "$engine/pool"
```

Repeat the last two commands with the matching EBOOT and edition for each
game or region to include. Pool one edition at a time. Build after pooling
the last edition so all hosts use the same library:

```sh
cmake -S . -B "out/$edition-shared" -G Ninja -DMGS_EDITION="$edition" -DMGS_ENGINE_TEMPLATES="$engine"
cmake --build "out/$edition-shared" --target PortableOpsNative
```

Use `PortableOpsPlusNative` for PO+. A fresh build directory also needs
the edition's usual stage and system-module libraries under `bin/overlays`
(building the default target builds them). On Linux the experimental build
puts `libportablekit_engine_templates.so` in `bin/lib`. Each host keeps
its own address tables; the stage template library still loads separately.

Across the six EBOOTs listed above, 36,136 edition-local template bodies
reduce to 11,114 distinct bodies. 3,323 occur in both PO and PO+ and 1,178
also occur in the stage pool. All six Linux hosts booted their title screen
with the interpreter disabled and the same 69.0 MB engine library. All
three PO regions loaded `st01t2`; all three PO+ regions loaded
`bossrush01pt`. A PO NA host given the JP registry rejected it. With
that library counted once, the six stripped hosts total 106.5 MB, compared
with 282.5 MB for the six existing stripped direct builds. These totals
exclude stage libraries and assets. Direct PO+ NA was built in Release;
the other direct builds and all shared builds used the default CMake build
type. All used `-O2` for generated engine code.

On Linux PO NA, Communications Base measured 5.85 ms of guest time per
frame with direct units and 5.80 ms with the six-edition library. Both
held 20 fps. Briefing measured 0.90 and 0.85 ms at 30 fps. These are
medians of the last six one-second samples in two 12-second runs per build
and scene, with the interpreter disabled and GCC 16.2 at `-O2`. Run-to-run
variation exceeded the difference between builds. A separate call-heavy
file lookup with eight extension comparisons took 135 ns with direct units
and 176 ns with templates.

## Stage and module code

The engine loads sound, file-system and compression modules, plus one stage
module at a time. Each loaded image needs a matching recompiled corpus;
unknown images fall back to the interpreter.

Generate stages from the disc:

```sh
python3 scripts/stage-images.py po /path/to/po.iso out/stages-po
python3 scripts/add-modules.py po out/stages-po
cmake -S . -B out/po
cmake --build out/po -j2
```

Stages are built from function templates. `stage-images.py` writes each
image's relocated words beside it (`.relocs`: the words that change when the
stage or the engine moves), and `add-modules.py` then recompiles the image as
templates: one per function, named by a hash of its code, pooled in
`profiles/templates/` for every edition of both games. A stage's own library
keeps its functions' tables and one dispatcher; the code is in one
`templates` library beside the overlays. The same function in another stage,
at another base (PO+'s online stages), in another region or in the other
game is the same template, compiled once. The six editions' 1,402 stage
images come to 22,263 templates (a 186 MB library); each edition's own
tables are 19 to 20 MB for PO and 49 to 54 MB for PO+, where PO NA's stage
libraries alone were 684 MB before. Guest time in st01t2 is unchanged within
the noise of several runs. Run one `add-modules.py` at a time: the pool is
shared.
Images without `.relocs` (module dumps) are built as before; a stage already
built from templates stays so.

Online play keeps `r_net01` loaded, so the stages after it load higher: PO+
NA 1.01 loads `ntmenu2`, the `n*` maps and the online menus at `0x08B9CC00`
(seen live on 2026-11-13). Pass that base and the stages after the output
folder:

```sh
python3 scripts/stage-images.py pop /path/to/pop.iso out/stages-pop-online 0x08B9CC00 \
    ntmenu2 n01 n01kai ... n25 editmsg browser apscan gpstest trade cyberval2
```

PO+ NA 1.01 loads `trade` and `cyberval2` at `0x08B9CC00` when their
online layouts are resident. Build both the startup and linked images at
that base. The offline sweep loads these stages at their lower address.

PO US 1.02 loads `ntmenu2` and `n01` at `0x08BFA200` when hosting an
ORIGINAL room. Generate the startup and linked images for that path:

```sh
python3 scripts/stage-images.py po /path/to/po.iso out/stages-po-online 0x08BFA200 ntmenu2 n01
python3 scripts/add-modules.py po out/stages-po-online
```

Capture other loaded modules during play, then compile the dumps:

```sh
MGSPO_DUMP_MODULES=$PWD/out/module-dumps out/po/bin/PortableOpsNative
python3 scripts/add-modules.py po out/module-dumps
cmake -S . -B out/po
cmake --build out/po -j2
```

Replace `po` with the chosen edition; PO+ environment variables use `MGSPOP_`.
Use `PSPRECOMP_NO_INTERPRETER=1` for coverage checks. It stops at any address
without recompiled code.

Stage images include PRX-relocated startup code and the code after engine
linking. `.entry` sidecars record `module_start`; `.stubs` files keep imports
out of generated code so they reach the HLE. The runtime checks image identity
at first entry and after instruction-cache flushes. `coverage=full` in generated
metadata marks a corpus with an entry for every instruction word.

Only `module_start` runs from a startup image: the engine links the stage when
it returns, then flushes the instruction cache, and the runtime identifies the
linked image. When the closure of `module_start` has no computed jumps or calls
and stays inside the image, `stage-images.py` writes it to a `.startup` sidecar
and `add-modules.py` compiles only that (`coverage=startup`). In every PO NA
1.02 and PO+ NA 1.01 stage it is the same 13 instructions, where a full corpus
of each startup image was half of the module build. Other images get full
coverage.

Module units compile at `-O1` (`PSPRECOMP_OVERLAY_OPT_LEVEL`; PortableKit's
default is `-Os`). With GCC 16.2, 12 of 13 sampled PO and PO+ units compiled
in 47 to 57 percent of the `-Os` time with 10 to 34 percent smaller objects;
the largest PO+ unit took as long. Idle in st01t2 after loading a save, guest
time was 10.25 ms per game frame at `-O1` and 10.50 at `-Os`, at 20 game
frames per second in both, within the runs' spread. A build directory keeps
its cached level until reconfigured with `-U PSPRECOMP_OVERLAY_OPT_LEVEL`.

`scripts/stage-sweep.py` boots every stage on the disc headless, with the
interpreter off, and reports any stage that stops for missing code:

```sh
python3 scripts/stage-sweep.py po /path/to/user-data/ULUS10202
```

To check a built module against its dump:

```sh
c++ -std=c++20 -Iportablekit/include \
    scripts/check-module-coverage.cpp -ldl -o out/check-module-coverage
out/check-module-coverage out/po/bin/overlays/modBASE_NAME_HASH.so \
    out/module-dumps/modBASE_NAME_HASH.bin
```

During development, build named executable and module targets. Host changes
do not require rebuilding module libraries. Keep whole-corpus builds and
coverage sweeps for release candidates.

## Packages

Generate the main and module corpora before packaging. Players receive compiled
programs and runtime dependencies; they import their ISO through setup.

Linux packages use Docker or Podman with the pinned Steam Runtime SDK:

```sh
nix develop --command scripts/package-linux.sh po
nix develop --command scripts/package-linux.sh pop
```

Each title includes its US, EU and JP engines. `all` builds both titles.
`--skip-build` repacks the existing regional stages.
Archives, checksums, build information and FFmpeg source go to
`out/release-linux-{po,pop}/dist/`.

Windows builds and ZIP packaging:
[packaging/windows/BUILDING.md](../packaging/windows/BUILDING.md).
Release checks: [RELEASE.md](RELEASE.md).

## Research stage boot

Use a copied user-data folder for direct stage boots:

```sh
MGSPO_DATA_DIR=/path/to/copied-profile \
    MGSPO_STAGE_REDIRECT=title=st11_boss out/po/bin/PortableOpsNative
```

`title=st11_boss` reaches Python; `title=st20` reaches Gene. Both were checked
on PO ULUS-10202 1.02. This uses startup state rather than a campaign checkpoint.
PO+ long-name redirects are unverified. `scripts/test-stage-redirect.cpp`
checks name selection and rejection.

## Testing

`scripts/run-headless.sh po|pop [seconds] [VAR=value...]` uses Xvfb and software
Vulkan. Screenshots go to `out/shots-<edition>/`.

Useful environment variables, with prefix `MGSPO_` or `MGSPOP_`:
`TRACE_IO`, `TRACE_MODULES`, `TRACE_AUDIO`, `TRACE_MPEG`, `DUMP_MODULES`,
`INPUT_SCRIPT`, `PERF`, `TRACE_INTERPOLATION`, `TRACE_RENDER`, `TRACE_STALLS`.
`PSPRECOMP_NO_AOT=1` runs under the interpreter for comparison.

## Private server

In PortableKit, open **Network > Dedicated server** and enter your online
server under **Custom server**. Use `host:port` when its HTTP port differs
from 80. Clear the field to use SaveMPO. Restart the game to apply changes.
The **Ad hoc server** field is for wireless play and hosted sessions.

`mpo-server` builds with the game and is packaged with PO+. It can also be built
on its own:

```sh
cc -O2 -o mpo-server server/mpo_server.c
```

Add `-lws2_32` on Windows. Start the server and point the game at it:

```sh
out/pop/bin/mpo-server --data out/server-data --web-port 8080 \
    --game ~/.local/share/PortableOpsPlusNative/ULUS10290/EBOOT.ELF
MGSPOP_ONLINE_SERVER=127.0.0.1:8080 out/pop/bin/PortableOpsPlusNative
```

Select **Create Account** in the game's online menu. You can also run
`mpo-server --data out/server-data adduser NAME PASSWORD PLAYER_NAME`
while the server is stopped. Both paths capitalize names. Login matches
account names regardless of case. One address may make ten failed logins
or password checks, or ten accounts, per ten minutes, and hold 32
connections. `--game` supplies the defaults file
required by the client. See `mpo-server --help`
for server options and [PROTOCOL.md](../server/PROTOCOL.md) for the protocol.

## Android

GitHub Actions runs the Android packager for PO and PO+ on pushes and pull
requests. Synthetic registries and overlays let CI compile all three regional
hosts, check the APK library inventory and verify signing without a game ISO.
Gameplay checks require the real generated corpora described below.

Build on Linux with JDK 17 or 21, CMake, Ninja, glslangValidator, Python 3,
make, zip, Android SDK Platform 35, Build Tools 35.0.0 and NDK r28c. First
generate all three regions' engine and module corpora for the game, and the
shared stage templates using the desktop tools above. The Android build consumes the same
sources. It produces arm64-v8a code for Android 10 (API 29) and Vulkan 1.1.

Set `ANDROID_HOME` to the SDK, `ANDROID_NDK` to the NDK and `SDL_SRC` to
the extracted SDL3 source tree pinned in `portablekit/packaging/sources.sh`.
Set `FONT_DIR` to a directory containing that file's pinned
`NotoSansCJKjp-Regular.otf` and `NotoSansCJK-LICENSE.txt`. Use absolute
paths. Run from the game checkout:

```sh
CMAKE_BUILD_PARALLEL_LEVEL=4 scripts/package-android.sh po
adb install -r out/android/po/PortableOpsNative.apk
```

Use `po` for Portable Ops or `pop` for Portable Ops+. Each APK supports the
US, European and Japanese discs. Choose the PSP ISO during setup. Its disc ID and
executable identify the edition. Later launches identify the installed executable
automatically. To switch discs, use “Set up game data again”. The package
ID and local signing key match the previous US build. To bring over saves
from a previous EU or JP test app, export them there and import them in the
combined app. PO's optional Peace Walker imports also use the
Android document picker and take a separate PW PSP ISO.
Regional voice selection copies the alternate disc to app storage. For PO+
roster import, export the PO save first, then choose its individual save
folder (containing PARAM.SFO and 00000000.000) in the Android picker.

Local builds use a test signing key kept in the edition's build directory.
Keep that key to install updates over existing saves, or set `KEYSTORE`,
`KEY_ALIAS` and `KEYSTORE_PASS` for a persistent signing key. `DEBUGGABLE=1`
enables access to the app log with `adb shell run-as`.
