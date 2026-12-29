# SonsOfSparta-PS5 Native

**God of War: Sons of Sparta for PS5, running natively on Windows, with experimental versions for Linux and macOS.**

![God of War: Sons of Sparta running on Windows at 60 FPS](screenshot.jpg)

**[Download the latest version](../../releases/latest)**

> No game files are included. You need your own, legally obtained and decrypted copy: title ID `PPSA28997`, version `01.008.001`.
> Other versions, regions or repacked dumps have not been tested.

## What you get

- **Native:** the game's own code runs directly on your processor, with no CPU emulation
- **Up to 4K**, at 60 FPS, 120 FPS or without a limit
- **HDR** on Windows
- **Launcher** with every setting in one window. It updates itself, and your game files, settings and saves stay
- **Keyboard, mouse and controller** (Xbox, DualSense, DualShock), all at the same time, with quick input
- **DLC** support
- **Skip the intro, skip dialogue, reveal the full map**
- **Performance overlay** on F12 and a **cheat menu** on Insert

## How to play

### Windows

1. Download `SonsOfSparta-PS5-Native-<version>-win64.zip` and extract it anywhere.
2. Copy your own decrypted game files into the same folder as `SonsOfSparta-PS5.exe`: `eboot.bin` (or `eboot.elf`), `sce_sys`, `sce_module` and `Media`.
3. Start `Launcher.exe` and press **Play**.

Nothing has to be installed. The first start prepares the game, which takes about two minutes. Your own files are never changed. SmartScreen may warn: choose *More info*, then *Run anyway*.

### Linux

> **Experimental.** Tested on very few computers. Crashes, wrong graphics and low frame rates are possible, and other systems may not work at all.

1. Download `SonsOfSparta-PS5-<version>-x86_64.AppImage` and make it executable.
2. Start it, choose the folder with your own game files and press **Play**.

It needs glibc 2.38 or newer, a Vulkan 1.3 driver and `fuse3` (without it, start the file with `--appimage-extract-and-run`). Settings, saves and logs are in the folder `data` next to it, or in `~/.local/share/SonsOfSparta-PS5` if nothing can be written there.

Not available: HDR and the choice of button icons.

### macOS

> **Experimental.** Tested on one MacBook Air M1. Crashes, wrong graphics and low frame rates are possible, and other Macs may not work at all.

1. Download `SonsOfSparta-PS5-<version>-macos.dmg` and drag the app into your Applications folder.
2. Start it. After the first blocked start, use **System Settings**, **Privacy & Security**, **Open Anyway**.
3. Choose the folder with your own game files and press **Play**.

It needs Apple silicon, macOS 13.3 or newer and Rosetta. macOS 27 warns that a component will not open in macOS 28, because of Rosetta.

Not available: HDR, the cheat menu and the choice of button icons.

### DLC

Put the unpacked folder of your own add-on into a folder named `dlc` next to `SonsOfSparta-PS5.exe`, for example `dlc\Digital Deluxe Edition Upgrade\sce_sys\param.json`. With the AppImage the folder is `data/prepared/dlc`. The game finds it on the next start.

## Settings

| Setting | |
|---|---|
| **Frame rate** | 60 FPS (the original), 120 FPS or unlocked |
| **Render resolution** | 4K unless you change it. Choose 1440p or 1080p on a weaker graphics card: text and menus gain the most from 4K, the scenery is pixel art |
| **Window** | Windowed or borderless, F11 switches while playing |
| **HDR** | Switch HDR on in Windows first. **Normal brightness** is for ordinary white and the menus, **Highlights** for the brightest parts |
| **Button icons** | Automatic, PlayStation or Xbox |

To start without the launcher, set `show=0` in the `[launcher]` section of `launcher.ini` and start `SonsOfSparta-PS5.exe`.

## Controls

| PS5 button | Keyboard | Mouse |
|---|---|---|
| Cross | Enter / Space | |
| Circle | C | |
| Square | | Left click |
| Triangle | I | |
| L1 | Q | |
| R1 | E / Alt | |
| L2 | R | Mouse button 4 (back) |
| R2 | | Right click |
| L3 / R3 | Shift / Ctrl | |
| D-pad | Arrow keys | Mouse wheel |
| Left stick | W A S D | |
| Right stick | T F G H | |
| Options | Esc | |
| Touchpad | Backspace / Tab | |

| Key | |
|---|---|
| **F11** | Fullscreen |
| **F12** or F9 | Performance overlay; again for 1% and 0.1% lows and a graph |
| **Insert** or F10 | Cheat menu. Every cheat is off again at the next start |
| **Middle mouse button** | Mouse aiming on and off |

Your own keys go into a text file, see [INPUT_MAPPING.md](docs/user/INPUT_MAPPING.md).

## Known limits

- **The first time you play, shaders are built**, so expect short stutters and wrong looking effects until they are stored. Do not delete the folder `shader_cache`.
- The whole game has not been completed. Later areas may have missing graphics, audio problems or crashes.
- Rare crashes or freezes can still happen, mostly during the intro or while loading. Start the game again.
- Windows is tested on an NVIDIA card only, Linux on NVIDIA and one AMD system. Intel is untested everywhere.
- Windows needs version 10 or 11, 64-bit, and a graphics card with a Vulkan 1.3 driver. The game files need about 25 GB.

**Something wrong?** Open an [issue](../../issues) with your system, your graphics card and the newest file from the `logs` folder.

## Building from source

See [docs/BUILDING.md](docs/BUILDING.md) for Windows, Linux and macOS.

## License and credits

GNU General Public License version 2, see [LICENSE](LICENSE). Parts of the code come from other GPL projects and keep their notices in the source files. Based on [AnyPS5](https://github.com/boykopovar/AnyPS5).

God of War is a trademark and copyright of its owners. This project is not affiliated with or endorsed by them.
