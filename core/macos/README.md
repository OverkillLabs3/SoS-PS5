# macOS

The macOS version is x86_64 code under Rosetta 2, every library included. The pieces here are only built on macOS;
everywhere else the differences sit behind `__APPLE__` (C++) or `APPLE` (CMake).

* `libaps5mac.prx`: memory layout, memory files, threads, the first thread's jobs, guest images and crash reports. The
  libraries in `core/libs` link it.
* `sos-mac`: loads the relinked game and starts it.

## Why a loader and not Mach-O output

The relinker keeps writing the ELF files it writes for Linux, and `src/GuestImages.cpp` is their ld.so. The other way
was a third writer in `core/relinker` that produces Mach-O.

* The relinker, the preparation in `tools/sos_linux` and the converted files stay the same as on Linux, so there is one
  format to get right and Windows and Linux are not touched.
* A Mach-O image has to be signed, has 16 KiB pages for its segments and gets its thread data and its imports through
  dyld. The guest's thread data is variant II with the thread pointer at `fs:[0]`, which dyld cannot provide.
* The names of the guest's imports (NIDs) are computed from the export tables when a library is loaded. Nothing has to be
  patched into a Mach-O file, which would break its signature.
* Imports nobody provides, the order of the libraries and modules loaded late are a few lines in the loader. Linux needs
  a compiler on the player's machine for the first.

The price: debuggers do not know the guest's images, and the host's C++ runtime cannot unwind through them. The guest has
its own unwinder in `libc.prx`, and `src/CrashReport.cpp` names guest addresses.

## What macOS does differently

* GS belongs to macOS and FS cannot be set. The loader rewrites `mov reg, fs:[0]` to `mov reg, gs:[8 * key]`, the slot of
  a pthread key, in the mapped code.
* Every thread gets the guest's thread data and a stack of 8 MiB unless it asks for another size; the default of macOS is
  512 KiB. An interposed `pthread_create` does both.
* The window at 0x200000000 is reserved before the first constructor runs when it is free. Under macOS 27 it never is: dyld
  sits at its start. Guest memory then goes where macOS finds room, from low addresses up and below 0x0fc0000000.
* A program started from the Finder may open 256 files, and every piece of direct memory is one. `sos-mac` raises the limit.
* macOS wants windows and events on the first thread, so the game's main runs on a second one and the first serves jobs.
* The heap of macOS is slow for what the render threads do, more so under Rosetta. `src/HostHeap.cpp` replaces C++'s `new`
  and `delete` with mimalloc and registers it as a malloc zone, because libc++ frees some of its blocks with its own operators.
* A tile based GPU and MoltenVK want other shaders: no `NoContraction` (it becomes a call Metal may not optimize), no
  emulated lanes where a fragment does not need them (`SpirvTarget` in `core/shader/recompiler/Recompiler.hpp`).
* The game waits for the end of a frame before it sends the next. It hears of it as soon as the frame before is done and no
  results are due (`Recorder::RunLabelsAfter`), so the processor and the GPU work at the same time.
