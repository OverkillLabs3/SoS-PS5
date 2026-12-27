#ifndef CORE_MACOS_INCLUDE_LINK_H
#define CORE_MACOS_INCLUDE_LINK_H

// macOS has no <link.h>. The guest images are ELF files there too, loaded by core/macos, so the code that walks them
// stays the same: dl_iterate_phdr below comes from the loader and lists the main guest image first, with an empty name.

#include "prx/libc/include/specifics/linux/ElfTypes.hpp"

#define ElfW(type) Elf64_##type

static constexpr std::uint32_t PF_R = 4;

#endif
