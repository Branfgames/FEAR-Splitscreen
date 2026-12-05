# FEAR Splitscreen

Two player splitscreen co-op for the F.E.A.R. (2005) campaign: one copy of the game, two Xbox
controllers, the screen split in two.

This repository holds the **source code and build scripts** for the mod. To just play it, download
the release from Nexus Mods instead; you don't need anything here.

Unofficial, non-commercial fan mod, made with the F.E.A.R. Public Tools and distributed as a mod as
their documentation describes. Contains no retail game content and no SDK files. Requires your own
copy of F.E.A.R. Not endorsed by Monolith or Warner Bros.

## How it works

F.E.A.R.'s game code (the client, server and effects DLLs) ships as C++ source in Monolith's Public
Tools 1.08, which come with the Steam version of the game. The mod is that game code with changes,
rebuilt with a current compiler. The engine and `FEAR.exe` are not changed.

The SDK's code is not in this repository. Instead:

- `tools/extract_publictools.py` unpacks the Public Tools installer that comes with your game, as
  data, without running it. It checks the installer's SHA-256 first.
- `tools/port_vc143.py` makes a few one line syntax and ABI edits so the 2005 code builds with
  Visual Studio 2022.
- `tools/patch_*.py` add the splitscreen code. Each patch finds an exact line in the SDK source and
  inserts or replaces code there, and stops if a line doesn't match as expected.
- `tools/compat/` holds the mod's own code (`Split*.h`, `Split*.inl`), which the patches include.
- `tools/gen_cmake.py` turns the SDK's Visual Studio 2003 projects into a CMake + Ninja build.

The finished mod is three files (`GameClient.dll`, `GameServer.dll`, `ClientFx.fxd`) in a
`SplitScreen` folder, loaded through an extra `-archcfg` entry. See `tools/release/` for the
launcher and the player README.

## Building

### What you need

- Windows 10 or 11.
- F.E.A.R. Ultimate Shooter Edition from Steam (version 1.08). The Public Tools installer is in the
  game folder: `extras\fear_publictools_108.exe`.
- [Visual Studio 2022 Build Tools](https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio-2022)
  with the **Desktop development with C++** workload. It needs to include MSVC v143 (x86/x64),
  the C++ CMake tools for Windows (which bring CMake and Ninja) and a Windows 10/11 SDK.
  The scripts expect the default install folder,
  `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools`. With another edition or
  folder, change the `VS` line at the top of `tools\build.cmd`.
- Python 3.8 or newer on `PATH`. Nothing beyond the standard library.
- About 5 GB of free disk space.

### Steps

Run these in a Command Prompt from the repository folder.

1. Unpack the Public Tools into a new, empty `sdk` folder (takes a few minutes, about 1.9 GB):

   ```
   mkdir sdk
   python -I tools\extract_publictools.py "<your F.E.A.R. folder>\extras\fear_publictools_108.exe" --out sdk
   ```

   It should end with `verified=13656 failed=0`. Your F.E.A.R. folder is the one Steam opens with
   right click > Manage > Browse local files.

2. Build the release version of the mod:

   ```
   tools\rebuild.cmd release
   ```

   This copies `sdk\` to `src\`, applies the port and the patches, generates the CMake project in
   `build-release\` and compiles it (a couple of minutes). It prints one line per patch; a
   `'vswhere.exe' is not recognized` line from Visual Studio's setup script is harmless. When
   it's done, `echo %errorlevel%` should show `0`. The compiler output is in `logs\build.log`.
   The three files land in `release\SplitScreen\`.

3. Optional: package it like the Nexus download:

   ```
   python -I tools\make_release.py
   ```

   This writes `release\FEAR-Splitscreen-<version>.zip` and lists every file in it with its
   SHA-256.

To try your build, copy `release\SplitScreen\` and `tools\release\Play FEAR Splitscreen.bat` into
your F.E.A.R. folder and start the game with the .bat. The player README
(`tools\release\README.txt`) explains installing, controls and settings.

`tools\rebuild.cmd` without `release` makes a development build in `build\`, with the test hooks
switched on, and copies it to `game\SplitScreen\`. The test hooks only run when `FEAR_SPLIT_*`
environment variables are set, and a release build ignores them all (see
`tools\compat\vc143_compat.h`).

### Notes on the build

- The game DLLs are built with MSVC 14.x against the engine's original VC 7.1 libraries. Compiler
  switches in `gen_cmake.py` restore the old language defaults, and `compat\LTVC71String.h` gives
  the few strings that cross into the engine the old `std::string` layout.
- The release build links the C++ runtime statically, so players need no redistributable, and trims
  build machine paths out of the DLLs.
- Your build won't be byte for byte identical to the Nexus release (the linker stamps a time), but
  it's built from the same source.

## Folder layout

| Path | What it is |
|---|---|
| `tools/compat/` | The mod's own code and the compatibility headers |
| `tools/patch_*.py` | Where the mod's code hooks into the game code |
| `tools/release/` | The launcher `.bat` and the player README that go in the download |
| `sdk/`, `src/`, `build*/`, `release/`, `logs/` | Created by the build, never committed |

## License

The mod's own code and scripts in this repository are licensed under the GNU General Public License
v3.0 (see `LICENSE`). F.E.A.R., its engine and the Public Tools/SDK belong to their owners and are
not covered by this license or included here.
