<div align="center">

<img src="launcher/icon.jpg" alt="Splinter Cell Conviction" width="160">

# splintercell_nx

**Splinter Cell Conviction for Nintendo Switch**

An unofficial Nintendo Switch native wrapper for the 32-bit Android release of  
**Tom Clancy's Splinter Cell Conviction HD** (Gameloft, 2010).

[![Nintendo Switch](https://img.shields.io/badge/Nintendo_Switch-Homebrew-E60012?style=for-the-badge&logo=nintendoswitch&logoColor=white)](#)
[![Version](https://img.shields.io/badge/Version-0.1.0-4C8BF5?style=for-the-badge)](#)
[![Architecture](https://img.shields.io/badge/AArch32-32--bit_Native-6A1B9A?style=for-the-badge)](#)
[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg?style=for-the-badge)](LICENSE)

</div>

---

## About

`splintercell_nx` is a native wrapper that runs the 32-bit ARM Android build of **Tom Clancy's Splinter Cell Conviction HD 3.0.4** (`com.gameloft.android.GAND.GloftSCHP.ML`) on Nintendo Switch.

It loads the game's original `libschp.so` (Gameloft's build of the Irrlicht engine, OpenGL ES 1) and recreates what the game's Java side did: the OpenGL ES 1 context, the activity lifecycle, touch input, the sound player, the movies, the data folder, and the answers the game asks of a phone.

Because the Tegra X1 CPU in the Nintendo Switch natively supports 32-bit ARM (AArch32) execution, the game code runs **directly on the hardware at full native speed**, with no CPU emulation.

> [!NOTE]
> **No game code or assets are included in this repository or in the release.**  
> Users must supply their own legitimate copy of the game's APK and data folder.

---

## Features

- **Full Native Performance:** Runs natively on the Switch ARM Cortex-A57 CPU in AArch32 mode, at up to 60 frames a second (30 can be chosen). The Android version aimed at about 16; the game's clock is corrected so that its speed stays the same.
- **Hardware-Accelerated Graphics:** OpenGL ES 1 (the game's fixed-function renderer) via `mesa32` (Nouveau), drawn at the Switch's own 720p, or 1080p when docked, with the game's HUD laid out as on a 960x540 phone.
- **Touchscreen & Controller Support:** Touch works as on mobile. On a controller the sticks move and look, the buttons press the game's own HUD buttons, and menus are used with a **virtual cursor**. `buttons.txt` can change the buttons.
- **Sound:** The game's music, voices and effects (Ogg Vorbis) played through the Switch's audio output.
- **Movies:** The logo and the intro (MP4) play at the start (decoded by FFmpeg, LGPL). Any button or a touch skips one, and `movies = false` in `config.ini` turns them off.
- **Saves & HOME menu:** Progress and settings are saved in the game's own folder on the SD card; HOME and sleep pause and resume the game.
- **SaltyNX overlays:** With [SaltyNX](https://github.com/masagrator/SaltyNX) installed, the frame rate and resolution show in Status Monitor and its forks (written by the android32 runtime's `rt_saltynx.c`).
- **One NRO:** The game is a single 32-bit NRO (android32 v2): start it from Sphaira's Homebrew list, or make a HOME menu forwarder for it. Hold **+** and **−** together for a second to close it.

---

## Requirements

### For Players
- A Nintendo Switch running **Atmosphère** custom firmware.
- [Sphaira](https://github.com/NaGaa95/sphaira/releases) **1.1.3 or newer**, opened from its own forwarder (not from the Album or hbmenu): it starts 32-bit NROs.
- A copy of **Splinter Cell Conviction HD 3.0.4** for Android (`com.gameloft.android.GAND.GloftSCHP.ML`), the APK with `lib/armeabi/libschp.so` inside. The name of the APK does not matter.
- The game's data folder from an Android device: `gameloft/games/SCHP` (the APK does not contain the levels, graphics and sounds).

---

## Installation Guide

1. Download the latest release from the [Releases](../../releases) tab:
   - `splintercell_nx_0.1.0.zip`
2. Copy the `switch/splintercell_nx/` folder from the ZIP to the root of your SD card, so you get:
   ```text
   sdmc:/switch/splintercell_nx/
   ```
3. Place your APK and your game data inside that folder:
   - `splintercell_nx.nro` is already there (from the ZIP).
   - Copy your APK into `sdmc:/switch/splintercell_nx/` (the name of the apk does not matter).
   - Copy your phone's `gameloft` folder into `sdmc:/switch/splintercell_nx/` (it holds `games/SCHP/`).
4. The final folder structure on your SD card must look like:
   ```text
   sdmc:/switch/splintercell_nx/
   ├── splintercell_nx.nro
   ├── your-game.apk
   └── gameloft/
       └── games/
           └── SCHP/
               └── data/
                   ├── *.pack
                   ├── intro/
                   └── sound/
   ```
5. Launch **Sphaira** on your Switch:
   - Navigate to **Homebrew** › **Splinter Cell Conviction** and start it, or
   - choose **Install Forwarder** there and launch the game from its HOME Menu icon.

> [!NOTE]
> The NRO is a 32-bit program: hbmenu cannot start it (it closes at once), and Sphaira opened from the Album shows `Nro32NeedsForwarder`. Install a forwarder for Sphaira itself (**Homebrew** › **sphaira** › **Options** › **Install Forwarder**) and open Sphaira from that HOME Menu icon, or start the game from its own forwarder.

To close the game, hold **+** and **−** together for a second (or use HOME › Close): it saves and returns to Sphaira, or to HOME when started from a forwarder.

The first start unpacks the game's library from the APK (a few seconds, with a progress bar; again only when the APK changes).

---

## Controls

| Input | Action |
| :--- | :--- |
| **Touchscreen** | Direct touch controls (identical to the mobile version) |
| **Left Stick** | Move (menus: the cursor) |
| **Right Stick** | Look around (menus: the cursor) |
| **A** | The action button on the right: X-ray vision, take, climb... (menus: tap with the cursor) |
| **X / ZR** | Attack / fire (hold to aim) |
| **Y** | The hand or arrow that floats over a door or another thing, wherever it is on the screen |
| **ZL / B** | Aim mode, the button at the lower right (menus: B is Back) |
| **L / R** | Use the gadget box / the weapon box |
| **D-Pad ← / →** | Change weapon |
| **D-Pad ↑ / ↓** | Change gadget |
| **R3** | Show or hide the cursor while playing, to touch something on the screen (A taps) |
| **− (Minus)** | Pause menu; skips a cutscene that can be skipped |
| **+ (Plus)** | Nothing |
| **+ and − held for a second** | Close the game |

### Changing the buttons

`buttons.txt` is written to `sdmc:/switch/splintercell_nx/` on the first start, every line commented out: they are the defaults above. A line is `NAME button N` (press the HUD's button number N), `NAME icon` (the floating hand or arrow), `NAME x y` (touch that place in a 960x540 picture of the screen), `NAME x y x2 y2` (drag from one place to the other), `NAME key N` (an Android key) or `NAME off`. `JOY x y r` is the left stick on the game's move pad.

---

## Configuration

`config.ini` is written to `sdmc:/switch/splintercell_nx/` on the first start. Changes apply the next time the game starts.

<details>
<summary>All options</summary>

| Section | Option | Values |
| :--- | :--- | :--- |
| `[game]` | `language` | `en` `fr` `de` `es` `it` `ja`: the phone language the game is told |
| | `movies` | `true` (default): play the logo and the intro. `false`: skip them |
| | `frame_rate` | `60` (default), `30`, or `original` (the game's own clock at its Android pace) |
| `[sound]` | `volume` | 0 to 100 |
| `[graphics]` | `decode_textures` | `false` (default). `true`: unpack the textures first, if they look wrong |
| `[controls]` | `touch_screen` | `true` / `false` |
| | `look_speed` | 20 to 300: the right stick's speed, in percent (default 100; slower while firing) |
| | `invert_y` | `true` / `false` |
| `[display]` | `resolution` | `auto` (default: 1080 when docked at the start, else 720), `720`, `1080` |
| `[performance]` | `boost_cpu_when_loading` | CPU at 1785 MHz until the first picture |
| `[debug]` | `log_input`, `log_sound`, `log_file_access`, `gl_trace`, `log_java_calls`, `gl_selftest`, `boot_log_on_screen` | for bug reports |

</details>

If something goes wrong, `debug.log` and `crash.log` are written next to `config.ini`. For a bug report, turn on `log_input`, `log_sound` or `log_file_access` and send the log.

---

## Not in This Port

The "more games" screen, Gameloft LIVE and the web browser are switched off: the game's Java side answers as on a phone with no network.

---

## Building from Source

### Prerequisites
- Linux (Ubuntu / Debian / Linux Mint recommended), or Windows with PowerShell
- **Docker**
- Git

> [!IMPORTANT]
> **On Windows, run `git config --global core.autocrlf false` before cloning.** With `autocrlf=true` the runtime's scripts and Makefiles are checked out with CRLF line endings and do not run in the Linux container.

### Build Instructions

1. **Clone the repository with submodules:**
   ```bash
   git clone --recursive https://github.com/iqbalriz/splintercell_nx.git
   cd splintercell_nx
   ```

2. **Pull the required Docker toolchains:**
   ```bash
   docker pull ghcr.io/vita2hos/devcontainer/vita2hos
   ```

3. **Set up `libnx32`, `mesa32` and `ffmpeg32`:**
   - Compile `libnx32` next to this folder (the build looks for `../libnx32/prefix`):
     ```bash
     git clone https://github.com/aks796/libnx32.git ../libnx32
     ../libnx32/build.sh
     ```
   - Download the prebuilt `mesa32` release into `portlibs32/`:
     ```bash
     tools/get_portlibs.sh
     ```
     (On Windows: `tools\get_portlibs.ps1`.)
   - Build `ffmpeg32` (the movies; FFmpeg 7.1.1, LGPL, downloaded and checked by its script) and copy its `lib/` and `include/` into `portlibs32/` (all three libraries: `libavformat`, `libavcodec`, `libavutil`):
     ```bash
     git clone https://github.com/aks796/ffmpeg32.git ../ffmpeg32
     ../ffmpeg32/build.sh
     cp -rf ../ffmpeg32/prefix/lib ../ffmpeg32/prefix/include portlibs32/
     ```
     Without it the port builds and runs, but the movies are skipped.

4. **Compile the game NRO:**
   ```bash
   ./build.sh nro
   ```
   (On Windows: `.\build.ps1 nro`.) This makes `splintercell_nx.nro`, the 32-bit game itself.

---

## Credits & Acknowledgments

- **Gameloft** and **Ubisoft**: Creators of the game. Tom Clancy's Splinter Cell is a trademark of Ubisoft Entertainment.
- **[aks796](https://github.com/aks796)**: For the [`android32`](https://github.com/aks796/android32) runtime, [`libnx32`](https://github.com/aks796/libnx32), [`mesa32`](https://github.com/aks796/mesa32), and the [`flappybirdsfamily_nx`](https://github.com/aks796/flappybirdsfamily_nx) reference port this family of ports started from.
- **[aks796](https://github.com/aks796)** again, for [`ffmpeg32`](https://github.com/aks796/ffmpeg32) and the movie player of [`pvz_touch_nx`](https://github.com/aks796/pvz_touch_nx) (`pvz_video.c`, MIT), which `sc_video.c` is adapted from.
- **FFmpeg**: The MP4 demuxer and the MPEG-4 and AAC decoders that play the movies (LGPL v2.1+, linked statically; source at ffmpeg.org).
- **[muhilhammau](https://github.com/muhilhammau)**: For the Gameloft ports (`shadow-guardian-nx`, `tintin-nx`, `9mm-nx`, `Backstab-NX`) whose findings helped this one.
- **[masagrator](https://github.com/masagrator)**: For SaltyNX and its NX-FPS shared block, which the overlays read.
- **[StevensND](https://github.com/StevensND)**: For documenting in [`nfsmw-nx`](https://github.com/StevensND/nfsmw-nx) how a homebrew program can feed SaltyNX's overlays; the android32 runtime's `rt_saltynx.c` (GPL-3.0) is a port of that template.
- **Andy Nguyen (TheOfficialFloW) & fgsfds**: Dynamic `.so` loader implementations.
- **xerpi**: For `vita2hos`, pioneer of AArch32 native execution on Switch.
- **Switchbrew**: For `libnx` and tools.
- **ITotalJustice**: For Sphaira.
- **Sean Barrett**: For `stb_vorbis` (public domain / MIT).
- **The Irrlicht Engine** project, whose engine the game is built on.
- **Rich Geldreich**: For `miniz` (MIT), which reads the APK.

---

## License

This project's own source is licensed under the [MIT License](LICENSE). The released NRO also contains the android32 runtime's `rt_saltynx.c`, which is GPL-3.0 (a port of StevensND's nfsmw-nx SaltyNX template), so the NRO as a whole is distributed under the GPL-3.0; its full source is this repository with its `runtime` submodule.
The game is by Gameloft and Ubisoft. This project is not affiliated with or endorsed by Gameloft, Ubisoft or Nintendo.
