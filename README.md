<h1 align="center">nbastreet3</h1>

<p align="center">
  <b>NBA Street V3 running natively on the Nintendo Switch (STREETV3NX).</b><br>
  Widescreen, Switch controls and button prompts, built from your own Xbox copy.
</p>

<p align="center">
  <img alt="Status: playable" src="https://img.shields.io/badge/status-playable-brightgreen">
  <img alt="Platform: Nintendo Switch homebrew" src="https://img.shields.io/badge/platform-Nintendo%20Switch%20(homebrew)-e60012">
  <img alt="Target: 60 fps" src="https://img.shields.io/badge/target-60%20fps%20(NTSC)-blue">
  <a href="LICENSE"><img alt="License: GPL-3.0-only" src="https://img.shields.io/badge/license-GPL--3.0--only-green"></a>
</p>

> [!IMPORTANT]
> **You need your own copy of NBA Street V3 for the original Xbox (NTSC / North American version).** No disc image or
> game data is included: the installer reads your copy in your browser and puts its files in the package for you. Keep
> the package to yourself.

## How to get it

**👉 [Open the STREETV3NX installer](https://sbananz.github.io/STREETV3NX-installer/)**. It runs in Chrome, Edge or
Firefox on any computer. Nothing to install, and no build.

**You need:**
- Your own **NBA Street V3 for the original Xbox, NTSC version**: a disc image (`.iso`, full dump or xiso) or the
  game's files (the folder with `default.xbe`, `fe`, `xf` and the rest)
- A **Switch with custom firmware** and the Homebrew Menu, with about 7.5 GB free on the SD card

**Then:**
1. **Choose your game** on the installer page: your disc image, or the game folder. The page checks that it is the
   NTSC release.
2. **Create STREETV3NX.zip** (about 2.1 GB). It downloads straight to your computer.
3. **Extract the zip to the root of your SD card.** You get `sdmc:/switch/streetv3nx/`.

**Everything happens in your browser.** Your disc image and game files are read on your own computer and are
**never uploaded** anywhere. The page only downloads the STREETV3NX program and checks its fingerprint. It then copies
your files straight into the zip on your computer. After the first visit, it even works offline.

**Only this exact game executable works**, because STREETV3NX is translated from it:

| NTSC `default.xbe` | |
|---|---|
| SHA-256 | `6282c8239a645969244dcefcbef372b8d160e6eee032add182f806964fab1bcd` |
| SHA-1 | `d7676ac8f729c056d5b24dfda3a42aec103599f1` |
| Size | 4,595,712 bytes (title ID `45410058`) |

The PAL and Japanese releases, the PS2 and GameCube versions, and modified copies are refused, and the page tells you
which one you have.

**Updating:** on the installer page, choose your game again (only `default.xbe` is needed) and press
**Create STREETV3NX-update.zip**. It holds only the new `STREETV3NX.nro`, README and licences, so your settings and
saves stay as they are. Extract it the same way.

## Playing

On the Switch, **hold R while starting any game** to open the Homebrew Menu, then pick **NBA Street V3 (STREETV3NX)**.
(Starting it from the Album doesn't give it enough memory.)

The first start takes a few extra minutes while it sets up its emulated Xbox hard disk (about 5.2 GB) on the SD card.

> [!WARNING]
> Your saves are in `switch/streetv3nx/game/UDATA/45410058/` on the SD card. Don't delete that folder.
> To update to a new version, just replace `STREETV3NX.nro` (and `STREETV3NX.sym`).

## What's in it

- 🏀 **NBA Street V3 at the NTSC game's 60 FPS target**, with the game's hottest code paths (D3D push buffer, math,
  texture unpacking, video) rewritten natively for the Switch's CPU.
- 📺 **Widescreen**: a true 16:9 camera, so you see more of the court.
- 🎮 **Switch controls**: Switch button prompts everywhere (L / R / L+R for the Xbox Black and White buttons), a Pro
  Controller on the Controller Layout screen, all four shoulder buttons as turbo, and a stick range that matches the
  Xbox pad's.
- 💬 "Nintendo Switch" instead of "Xbox" in the save messages, and the main menu's Xbox Live entry reads **Online**
  (greyed out: there is no online play).
- 💾 **Saves, music and commentary** all work.

## Controls

| In a match | |
|---|---|
| **A** | Shoot / dunk |
| **B** | Pass |
| **X** | Random trick move |
| **Right stick** | Trick stick |
| **L R ZL ZR** | Turbo (any two together: the Xbox Black + White) |
| **Left stick** | Move |
| **+** | Pause |

Menus use **A** to confirm and **B** to go back. Joy-Cons and the Pro Controller both work.

## Settings

All the settings are in **`NBA Street V3 env.txt`** in `switch/streetv3nx/` on the SD card, each one explained. Open
it with Notepad. Popular ones:

| Setting | What it does |
|---|---|
| `RECOMP_WIDESCREEN=0` | The original 4:3 picture. |
| `RECOMP_FPS_OVERLAY=0` | Hides the frame rate in the corner (on by default). |
| `STREETV3NX_SHOULDER_TURBO=0` | Xbox-style shoulders: L / R are the Black / White buttons, ZL / ZR the triggers. |
| `STREETV3NX_PS2_CONTROLS=1` | Buttons by their Nintendo label instead of their position (A = pass, B = shoot). |
| `STREETV3NX_CPU_MHZ=1785` | Clock speeds (section 3). By default the Switch keeps its own clocks. |

To turn a setting on, remove the `#` in front of it.

## If something goes wrong

| Problem | Try |
|---|---|
| The installer refuses your game | It shows a code: your copy is not the NTSC release (see the table above), or it is damaged or modified. Include that code in a bug report. |
| The installer can't save the download | Use a normal (not private) window of Chrome, Edge or Firefox, with about 2.5 GB free on the computer. |
| "Not enough memory" on the Switch | Start it by holding R over a game, not from the Album. |
| Black screen or broken picture | `RECOMP_VK_PRESENT=0` in the settings file |
| Geometry looks wrong | `RECOMP_VSH_INDEXED=0` |
| Crackling music or commentary | `RECOMP_APU_STREAM_CUSHION_MS=120` |

More switches are in section 5 (Troubleshooting) of the settings file.

**Reporting a bug:** set `RECOMP_LOG_LEVEL=info` in the settings file, make it happen again, and
[open an issue](https://github.com/sBananz/nbastreet3/issues) with what you did, what happened, and `STREETV3NX.log`
from the SD card.

**Known issues:**
- The Controller Layout screen labels A / B the menus' way (A = Pass), while in a match the pad works by position
  (B = Pass). The table above is what the pad does.
- No online play (Xbox Live is gone).
- Not tested much yet: multiplayer with several controllers, and long campaign runs.

## Building it yourself

You don't need to: the installer has the ready-made program. To build `STREETV3NX.nro` from source anyway, see
**[docs/building.md](docs/building.md)** (Linux, macOS, Windows by hand), or use the Windows
**[STREETV3NX Builder](docs/windows-guide.md)**. building.md also explains how the port works.

## Credits and acknowledgments

nbastreet3 stands on the work of these projects and people:

| Who | What |
|---|---|
| [**sp00nznet**](https://github.com/sp00nznet) | [**xboxrecomp**](https://github.com/sp00nznet/xboxrecomp), the static recompiler and Xbox runtime this whole port is built on (MIT). Also [flatout2-sw](https://github.com/sp00nznet/flatout2-sw), whose Switch clock code the clock handling follows (MIT). |
| [**sBananz**](https://github.com/sBananz) | [**SSX3NX**](https://github.com/sBananz/SSX3NX) and [**STREETV2-NX**](https://github.com/sBananz/STREETV2-NX), the SSX 3 and NBA Street Vol. 2 Switch ports this port is built from: the Switch runtime, the Vulkan renderer, the EA engine fixes, the builder. |
| [**DevCrashDay**](https://github.com/DevCrashDay) | [**OpenTrickyNX**](https://github.com/DevCrashDay/OpenTrickyNX), the SSX Tricky Switch port. Its Switch platform layer (libnx entry, settings file, clocks, audio, input, Mesa NVK renderer work, Switch save fixes), build scripts and Windows builder were adapted for SSX3NX, NBASV2NX and this port (GPL-3.0-only). |
| [**Koen Hendriks**](https://github.com/koenhendriks) | [**SSX3-recomp**](https://github.com/koenhendriks/SSX3-recomp), the SSX 3 PC recompilation SSX3NX starts from: its renderer and runtime changes are in this port too (GPL-2.0-or-later). |
| [**xemu**](https://xemu.app) | The Xbox GPU and audio emulation that parts of the renderer and audio are adapted from (LGPL-2.1-or-later), and the accuracy reference. |
| [**devkitPro**](https://devkitpro.org/) | devkitA64, libnx and the Switch portlibs. |
| [**Mesa**](https://mesa3d.org/) | The NVK Vulkan driver, and its Switch build. |
| [Capstone](https://www.capstone-engine.org/) | Disassembly. |
| **EA Canada** | For making *NBA Street V3*. |

🤖 This port was made with AI assistance from **Claude** (Anthropic).

## Legal

- nbastreet3 / STREETV3NX is an unofficial fan project. It is not affiliated with or endorsed by Electronic Arts, the
  NBA, Microsoft or Nintendo. *NBA Street* is a trademark of Electronic Arts, the NBA and team names and logos are
  trademarks of NBA Properties, Xbox is a trademark of Microsoft, and Nintendo Switch is a trademark of Nintendo.
- **No disc image, game data, music or video is distributed**, and neither is the original game executable. You need
  your own legally obtained copy of the game. The installer reads it only inside your browser and never uploads it. The
  package it makes holds your own game files, so it is for your own use and must not be shared.
- Licences: this project is distributed under the **GNU General Public License v3.0 only** (`GPL-3.0-only`, see
  [LICENSE](LICENSE)), because it includes code from OpenTrickyNX, SSX3NX and STREETV2-NX under that licence. Code
  from SSX3-recomp was released under GPL-2.0-or-later and is used here under GPL-3.0. The xboxrecomp changes in
  `patches/` follow xboxrecomp's own licences (MIT, and LGPL-2.1-or-later for the parts adapted from xemu).
