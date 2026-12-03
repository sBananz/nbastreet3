# Building STREETV3NX by hand

**On Windows, you don't need this page:** the [STREETV3NX Builder](windows-guide.md) installs everything and builds the
game for you. This page is for Linux and macOS, or for building without the builder.

## What you need

| | |
|---|---|
| **Docker** | Docker Desktop on Windows and macOS (started before you build), or Docker Engine on Linux. It provides the Switch compiler: devkitPro's `devkitpro/devkita64` image, about 3 GB, downloaded on the first build. An installed devkitPro works too (`DEVKITPRO=...`). |
| **On Windows** | [MSYS2](https://www.msys2.org/). In its **UCRT64** shell: `pacman -S --needed git mingw-w64-ucrt-x86_64-python mingw-w64-ucrt-x86_64-python-capstone` |
| **On Linux or macOS** | Git, Python 3 and `capstone` (`scripts/setup.sh` sets up a virtual environment with it). |
| **Vulkan driver files** | [mesa-switch-nvk-sdk.zip](https://github.com/DevCrashDay/OpenTrickyNX/releases/download/nvk-sdk/mesa-switch-nvk-sdk.zip) from OpenTrickyNX. Unzip it and keep its `portlibs/switch` folder. Without it, the build only has the (far too slow) software renderer. |
| **The game** | Your own ***NBA Street V3* Xbox disc, NTSC (North American) release**, as files: `default.xbe` and the folders next to it (`cscripts`, `database`, `fe`, `xf`, ...). `python3 tools/extract_iso.py game.iso game` unpacks a disc image. Other regions and the PS2 / GameCube versions won't work. |

## 1. Lay out the folders

The scripts expect the toolkit next to the repository, and your game files in its `game` folder:

```
<anywhere>/
  nbastreet3/             this repository
    game/                  your game files: default.xbe + its folders
  xboxrecomp-streetv3nx/     the recompiler toolkit (step 2 creates it)
```

```bash
git clone https://github.com/sBananz/nbastreet3.git
```

The game folder can live elsewhere if you point `XBE=/path/to/default.xbe` at it.

## 2. Set up the toolkit (once)

This clones xboxrecomp v0.13.1 next to the repo as `xboxrecomp-streetv3nx` and applies `patches/xboxrecomp-local.patch`
(SSX3-recomp's runtime changes) and `patches/xboxrecomp-switch.patch` (the Switch layer and NBA Street V3's
changes):

```bash
bash scripts/setup.sh
```

On Windows, run it from the MSYS2 **UCRT64** shell, in the repository folder. It gets its own folder name because
the SSX3NX and NBASV2NX toolkits have the same Switch layer without NBA Street V3's changes: they can't share a folder.

## 3. Build

Start Docker first.

**Windows** (the batch file opens MSYS2 for you):

```powershell
$env:NVK_SDK = "C:\path\to\portlibs\switch"
.\build_switch.bat
```

**Linux or macOS:**

```bash
NVK_SDK=/path/to/portlibs/switch ./build_switch.sh
```

The script translates your `default.xbe` to C (a few minutes, only the first time) and compiles
`dist/switch/streetv3nx/STREETV3NX.nro` (10 to 30 minutes the first time, then only what changed). The output folder also
gets `NBA Street V3 env.txt` and a player `README.txt`.

| Build option | |
|---|---|
| `XBE=/path/to/default.xbe` | Your game's `default.xbe`, if it isn't in `game/`. |
| `SWITCH_JOBS=4` | Compile fewer files at once. The translated game code takes a few GB of memory per file: use this if Docker runs short of memory. |
| `SWITCH_OPTS="..."` | Extra CMake options, kept by the build folder. |
| `TK=/path/to/toolkit` | The toolkit, if it isn't `../xboxrecomp-streetv3nx`. |

In PowerShell, set these as `$env:SWITCH_JOBS = "4"`.

## 4. Copy to the SD card

1. Copy `dist/switch/streetv3nx/` to `sdmc:/switch/` on your SD card.
2. Copy your game files into a `game` folder inside it, so that `sdmc:/switch/streetv3nx/game/default.xbe` and
   `sdmc:/switch/streetv3nx/game/xf/` exist.

Then play as described in the [README](../README.md#playing).

## How it works

STREETV3NX is not an emulator: the game's own Xbox code is translated to C with
[xboxrecomp](https://github.com/sp00nznet/xboxrecomp) and compiled for the Switch's ARM CPU. The Xbox's graphics, sound
and controller hardware are reimplemented on top of Vulkan (Mesa NVK), `audout` and `hid`, through devkitPro's libnx.
The Switch runtime comes from [SSX3NX](https://github.com/sBananz/SSX3NX) and
[NBASV2NX](https://github.com/sBananz/STREETV2-NX) (the same EA engine), with the Switch platform layer from
[OpenTrickyNX](https://github.com/DevCrashDay/OpenTrickyNX). `src/streetv3_overrides.c` holds the game functions this
port replaces (button prompts, native D3D and math hot paths, the online menu entry, ...), each with a comment saying why.

The translation pipeline (`scripts/regen.sh`) parses the XBE, disassembles it, finds the functions, analyses their
calling conventions and writes C into `generated/`. `generated/` is your game's code: it is never committed or shared.
