# Building and technical notes

For players the [README](../README.md) is enough. This is about building the port and starting it from source.

## Windows

You need Windows 10/11, MinGW-w64 GCC 15.2 (winlibs, `x86_64-ucrt-posix-seh`), CMake 3.20 or newer, Ninja, Git and the .NET 8 SDK (for the launcher). `g++`, `cmake`, `ninja` and `dotnet` must be on your `PATH`.

```
git clone --recursive https://github.com/OverkillLabs3/SoS-PS5.git
cd SoS-PS5
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target libs relinker SonsOfSparta-PS5
powershell -ExecutionPolicy Bypass -File tools\package.ps1 -Version 0.5.0
```

The first configure downloads prebuilt FFmpeg libraries from GitHub, so it needs internet access. The first build takes a while.

The result is `release\SonsOfSparta-PS5-Native-0.5.0-win64`, the same layout as the download. Copy your own game files next to `SonsOfSparta-PS5.exe` as the README describes.

## Linux

You need GCC with C++20, CMake 3.20 or newer, Ninja and Git. `g++`, `cmake` and `ninja` must be on your
`PATH`. Tested on Arch Linux with GCC 15.2 and an NVIDIA card on driver 615.71.09, and built with GCC 15.3 on an AMD
system (BC-250, 14 GB of memory shared with the graphics, Mesa 26.3 RADV). Intel is untested. A Vulkan 1.3
driver is required, as on Windows.

```
git clone --recursive https://github.com/OverkillLabs3/SoS-PS5.git
cd SoS-PS5
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DANYPS5_BSYMBOLIC_PRX=ON
cmake --build build --target libs relinker
```

`--recursive` matters: the tree uses submodules, including `3rdparty/imgui`.

Keep `-DANYPS5_BSYMBOLIC_PRX=ON`. It makes each host library bind references to its own exports, the way a PE
DLL does. Without it, a game that ships its own `libc.prx` interposes the host libc instead (upstream AnyPS5
issue #476). The option defaults to off.

This builds the host libraries into `build/core/libs/libs/` and the relinker into
`build/core/relinker/relinker`. FFmpeg comes from the `3rdparty/ffmpeg-core` submodule, so the recursive clone
is what fetches it.

### The AppImage

Build the launcher from `launcher/shell/posix` (it needs SDL 3 and `3rdparty/imgui`), then run this on Debian or Ubuntu
with `patchelf`, `squashfs-tools` and `curl` installed, so that the bundled Python fits the older glibc:

```
cmake -S launcher/shell/posix -B build-launcher -G Ninja -DCMAKE_BUILD_TYPE=Release -DIMGUI_DIR="$PWD/3rdparty/imgui"
cmake --build build-launcher --target launcher
tools/package-appimage.sh --version 0.5.0 --build build --launcher build-launcher/launcher --out release
```

The glibc of the machine that builds the libraries is the oldest one the AppImage runs on.

### Packages from GitHub

The workflow **Linux and macOS packages** (`.github/workflows/packages.yml`) builds the AppImage and the disk image on GitHub's
machines, without any game files. It runs for branches called `test-...` and by hand; the packages are attached to the run. A tag
`sos-v*` puts them into a draft release.

### Starting it from source

Build it as below, then:

```
python3 -m tools.sos_linux prepare --dump <game-folder> --out prepared
APS5_GC_WAIT_MS=5 python3 -m tools.sos_linux launch --out prepared
```

`prepare` converts `eboot.bin` and the bundled `sce_module` files, writes a stub library for the PS5 imports the
compatibility layer does not implement, and relinks the game. It needs Python (tested with 3.13 and 3.14) and nothing else.
`launch` opens a small text menu for the display mode and the resolution; `--headless-start` skips it.

`prepared/` (and the `shader_cache` folder inside it) is the only thing the tool writes. Give `--build <folder>` when
the build is not in `build/`. `python3 -m tools.sos_linux status` prints what a run produced, and `--dry-run` lists the
steps without touching anything. Skip intro, skip dialogue, the full map, the overlay and the cheat menu work as on
Windows; from source they are switched on with `--env SOS_SKIP_INTRO=1`, `SOS_SKIP_DIALOGUE=1`, `SOS_REVEAL_FULL_MAP=1`
and `SOS_SHOW_IN_GAME_FPS=1`.

### Two settings worth knowing

- **`APS5_GC_WAIT_MS`** sets how long a guest exception round waits for the target thread. It is read on both
  platforms, and the default is 1000 ms. A game that parks threads pays that deadline on every round, so on
  Linux start-up to the main menu measured 1,635 s at the default against 227.7 s at 100 ms, 106.4 s at 20 ms
  and 86.3 s at 5 ms. Set it to `5`.
- **`shader_cache`** is written next to the game while you play. Deleting it costs about ten minutes of shader
  recompilation on the next run and the game looks hung at `FPS: 0.05` while that happens. Keep the folder.

### Frame rate

The engine reads **`APS5_FPS_CAP`** at the first flip: a number, accepted only between 30 and 1000, for example
`APS5_FPS_CAP=120`. Unset, or outside that range, leaves the default pacing, which follows the display refresh -
59.94 Hz on a 60 Hz mode. The value is read once, so set it before starting. On Windows the same variable can be
given through `debug_env.txt` next to the launcher, whose `KEY=VALUE` lines are loaded into the environment.

## macOS

How it works is in [core/macos/README.md](../core/macos/README.md), and `packaging/macos/package.sh` makes the app and its disk image from a finished build:

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=x86_64 -DCMAKE_OSX_DEPLOYMENT_TARGET=13.3
ninja -C build aps5mac sos-mac libs relinker
SOS_VULKAN_DIR=<folder with the Vulkan loader and MoltenVK> SOS_SDL3_LIBRARY=<libSDL3.0.dylib> SOS_SDL3_INCLUDE=<folder with SDL3/SDL.h> bash packaging/macos/package.sh
```
