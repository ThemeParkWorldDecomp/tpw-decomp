# tpw-decomp

[![Join the Discord](https://img.shields.io/badge/Discord-Join_the_server-5865F2?style=for-the-badge&logo=discord&logoColor=white)](https://discord.gg/QSvugmgCwW)

**Join the Discord: [discord.gg/QSvugmgCwW](https://discord.gg/QSvugmgCwW)**

A decompilation of Sim Theme Park (AKA Theme Park World) as released for the Mac in 1999 (the 2.04b3 patch, PowerPC), into C++.

The game's own functions are here, each translated to behave exactly as the Mac build does, bugs included. The aim is a
complete, tested decompilation that is behaviour-equivalent to the original, not byte-matching: the C++ is not meant to
compile back to the same machine code, it is meant to compute the same results. Every function is checked against the
original by a differential test, which runs the original PowerPC code in an emulator beside the C++ build and compares the
results, memory writes and calls case by case.

![functions translated](https://img.shields.io/badge/functions_translated-100.00%25-2d9f4f) ![bytes translated](https://img.shields.io/badge/bytes_translated-100.00%25-2d9f4f)

Progress: 9184 functions translated and tested (100.00% of the five programs' functions), 2743.6 KB of code (100.00% of the bytes).

This is a reference: there is no launcher, no platform layer and no fix of the game's bugs here. The playable port, which
builds this repository as a submodule and lists every deliberate change it makes, is
[tpw-port](https://github.com/ThemeParkWorldDecomp/tpw-port). To play, follow its README's Quick start (Macs and Windows PCs).

## Contributing

The project is three repositories, and every change belongs in exactly one of them:

| Repository | What it holds | Pull requests |
| --- | --- | --- |
| [tpw-decomp](https://github.com/ThemeParkWorldDecomp/tpw-decomp) | The translation: the Mac program's own functions in C++, each behaving exactly as the Mac build does, bugs included, with the differential tests that check it. | None. A function that behaves differently from the Mac is reported as an issue on tpw-port. |
| [tpw-port](https://github.com/ThemeParkWorldDecomp/tpw-port) | The original game on today's Macs, Windows PCs and Linux machines: the launcher, the platform layer, the builds, and the fixes that make it run as it did on the Mac. | Welcome, by its CONTRIBUTING.md. |
| [tpw-mods](https://github.com/ThemeParkWorldDecomp/tpw-mods) | Optional changes to how the game plays, each one off until the player turns it on. tpw-port carries it as a submodule at mods/. | Welcome, by its CONTRIBUTING.md. |

The test for where a change goes: does a park play the same with it on and with it off? If it does, the change belongs in
tpw-port. If it changes the rules, the money, the visitors, the staff, the rides, the advisor, the game's content, what a
control does or the save files, it belongs in tpw-mods, even as a setting that is off by default.

One exception: an option the original game already had in its .sam data files belongs in tpw-port, even when it
changes how a park plays, as long as it offers only the values the original accepts and its default is the original's.
Players set it in the launcher or a game menu, never by editing a .sam file.

Two additions to the game's own screens. The online login panel has a "Create account" button, a sign-up popup and a
password reset ("Forgot password?"), drawn in the game's own style. The original made accounts and reset passwords on
EA's website, which is gone. It belongs in tpw-port, and with the port's fixes off the panel is the original's. And
Buy Ride's picture of a ride the Gold Edition added has a small "GOLD" badge, display only, so players can tell those
rides apart. It belongs in tpw-port too, and the launcher's Settings switch "Show Ride Badges" (on by default) turns it
off. The "PS1" badge on the PlayStation rides is the tpw-mods PlayStation rides mod's own and follows the same switch.

This repository takes no pull requests and no changes of any kind; its CONTRIBUTING.md says where each kind of change
goes.

## What you need from the game

The build needs nothing from the game. You need your own copy of the game for the tests, which run the original code out
of memory dumps of the programs and read some of the game's files.

## The working folder

The tests look for the game's files beside this repository:

    WORK/
      tpw-decomp/                      this repository
      extracted/
        disc-hfs/Theme Park Data/      the CD's data folder and its "SimTheme Park" program, the full Mac program
                                       (devtools/hfsdump.py unpacks the CD's HFS partition)
        wads/                          the game's .wad archives unpacked, one NAME.wad.d folder each (devtools/wad.py)
      ghidra/
        dumps/<program>/               memory dumps of each program ("SimTheme Park", "engine symbols shared", ...)
        staging/<program>              each program's PEF container (data fork), for the import symbol classes

TPW_DUMPS=<folder> names another dumps folder. A dump folder holds blocks.json (the memory blocks: name, start, size,
initialized, execute and the file of its bytes), the blocks' .bin files, imports.json (each import slot's address, library
and name), toc.json ({"toc": the TOC address}) and functions.json (each function's name, entry, size and labels). They were
made with Ghidra from the game's own programs; the scripts that make them are not part of this repository.

## Building and testing

Needs CMake 3.20, a C++17 compiler, Python 3 and, for the tests, the Python package unicorn (zlib, and libarchive and
liblzma for the asset readers' 7-Zip and RAR archives, are built from third_party/zlib, third_party/libarchive and
third_party/xz).

    cmake -S tpw-decomp -B build
    cmake --build build -j8
    cd tpw-decomp && TPW_SHIM=../build/libtpw_testshim.dylib python3 -I tests/difftest.py            # every module
    cd tpw-decomp && TPW_SHIM=../build/libtpw_testshim.dylib python3 -I tests/difftest.py test_Clock  # one module

Each tests/test_*.py module names the functions it covers and their addresses; the libraries it runs against are built
from cmake/units/ (one per module, the unit's own sources and the recording fakes of everything it calls in
tests/unit_*.cpp). devtools/mutate.py is the mutation check: it applies small changes to a unit's source and expects the
unit's module to catch each one.

## Host adaptations

The translation runs on a 64-bit little-endian host, so a few things are done the host's way where that does not change
what the game computes:

- Memory the game keeps in 32-bit fields: the Mac's pointers are 32 bits and the game stores them in its structures and
  files. Such memory comes from an arena in the low 4 GB (platform/arena.cpp) and is held as 32-bit offsets (Ptr32).
- Host structure sizes and offsets: where the game's code steps through a structure by the Mac's size or offset, the host
  uses the host structure's size and its field names (the Mac's offset is named in the comment).
- Byte order: data the game reads in big-endian order (files, sprite records, script records) is swapped where the Mac
  read it directly.
- Integer arithmetic wraps at 32 bits as on the PowerPC (-fwrapv), and floating point is never contracted
  (-ffp-contract=off), so the host rounds as the Mac did.
- Destructors: the Mac's derived destructors carry their base's body inlined and do not call the base destructor; C++
  always runs the base destructor after the derived one. Where that would repeat the work (the lobby's globe and island
  lists, the online park and city lists), the base's body is skipped when the derived one has already cleared its list.
- Fixed buffers past the Mac's own overruns: where the Mac's code writes past the end of a local buffer into stack space it
  no longer uses (the action recorder's text, the balance table's report text, the outbox's mail reader, the RLE loader,
  the clipper's work entries, the map zoom's pairs, the cross-section optimiser's used table), the host's buffer is large
  enough to hold the run, since the host's stack is laid out differently. The results in range are the Mac's.
- Reads of memory the Mac never set (for example the byte before an empty path in the ride signs' font folder, or the
  exit error box's uninitialised buffer) take a fixed value on the host; every defined case is the Mac's.

## Layout

    src/          the translation, one file per original source file of the game (src/FILES.md lists them; each
                  function names its original address)
    tables/       devtools/gen_game_tables.py's output
    include/      the game's classes and structures as the translation uses them, and three more files of that output
    platform/     the few host files the tests link (the arena, the C library's helpers, the pixel unpacker)
    tests/        the differential tests: difftest.py, ppcemu.py (the emulator harness), test_*.py, unit_*.cpp, shim_*.cpp
    cmake/units/  the source list of each test's library, with the definitions it builds for real (its keep list)
    devtools/     gen_game_tables.py, check_game_tables.py, mutate.py, slicer.py (the per-test copies of the src files),
                  hfsdump.py, wad.py

## See also

- [tpw-port](https://github.com/ThemeParkWorldDecomp/tpw-port): the playable port (launcher, platform layer, the port's fixes in its FIXES.md).
- [tpw-mods](https://github.com/ThemeParkWorldDecomp/tpw-mods): optional changes to how the game plays.

## License

None, on purpose. The code here is a translation of the original game's code, which belongs to its rights holder,
Electronic Arts, so no license is offered for it. None of the game's data is included: you use your own copy of the game.
The libraries in third_party/ (zlib, libarchive, XZ Utils' liblzma) keep their own licenses. The port's own code is
GPL-3.0 ([tpw-port](https://github.com/ThemeParkWorldDecomp/tpw-port)).
