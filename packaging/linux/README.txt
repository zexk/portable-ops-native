Portable Ops Native / Portable Ops+ Native — Linux x86-64

Extract the entire archive and launch PortableOpsNative or
PortableOpsPlusNative. Keep engines/, lib/, overlays/ and fonts/ beside the program.
No compiler, source checkout or development tools are needed.
The included PNG can also be used for a desktop or Steam shortcut.

On first launch, setup asks for your disc image:
  Portable Ops:  ULUS-10202 1.02, ULES-00645 1.01 or ULJM-05193 1.02
  Portable Ops+: ULUS-10290 1.01, ULES-01003 1.00 or ULJM-05261 1.03
The installer reads the edition from the ISO.
Setup checks the image, prepares game data, then starts the game. Copying
is the default; if you choose to use the image in place, do not move it.
The archive contains native game code, but no disc image or PSP executable.

Game data, settings and saves live under your user data directory, normally:
  ~/.local/share/PortableOpsNative/<disc ID>/
  ~/.local/share/PortableOpsPlusNative/<disc ID>/
Replacing this program folder does not replace your saves.
Run the program with --install to reopen setup.

A working Vulkan graphics driver is required. BUILDINFO-*.txt files alongside
the archive record the minimum glibc version for each engine. The lowercase launcher also
raises the stack limit on systems that need it.

These are local builds. Online play remains incomplete: finding and joining
other players' games is not yet working. Portable Ops+ includes
mpo-server, an experimental server of its own (run it with --help). See licenses/ for bundled software.
