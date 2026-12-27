#pragma once

// What the options that patch the game's code need from the system. Windows has it all; Linux and macOS get the same few calls here,
// so the patches themselves are the same source. The offsets in them are those of the Windows module, which starts 64 KiB
// before the first byte of the ELF image; every option checks the code it changes against a hash before it touches it.

#ifdef _WIN32
#include <windows.h>

namespace GameCode {

struct Module {
    std::uint8_t* base = nullptr;
    std::uint32_t size = 0;
};

inline Module Find() {
    auto* base = reinterpret_cast<std::uint8_t*>(GetModuleHandleW(L"Il2cppUserAssemblies.prx.guest.prx"));
    if (base == nullptr) return {};
    return {base, reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew)->OptionalHeader.SizeOfImage};
}

// The game's modules are mapped before the first constructor runs.
inline bool Start(bool (*option)()) { return option(); }

}
#elif defined(__linux__)
#include "prx/common/LinuxGameCode.hpp"

namespace GameCode {

struct Module {
    std::uint8_t* base = nullptr;
    std::uint32_t size = 0;
};

inline Module Find() {
    Module module;
    module.base = LinuxGameCode::Find(module.size);
    return module;
}

}
#elif defined(__APPLE__)
#include "Aps5Mac.hpp"
#include <chrono>
#include <cstdint>
#include <sys/mman.h>
#include <unistd.h>

namespace GameCode {

struct Module {
    std::uint8_t* base = nullptr;
    std::uint32_t size = 0;
};

inline Module Find() {
    constexpr std::uint32_t WindowsHeaders = 0x10000;
    std::size_t bytes = 0;
    const auto base = Aps5Mac::Aps5MacGuestModule("Il2cppUserAssemblies.prx.guest.prx", &bytes);
    if (base == 0) return {};
    return {reinterpret_cast<std::uint8_t*>(base - WindowsHeaders), static_cast<std::uint32_t>(bytes + WindowsHeaders)};
}

// Constructors run while the game is still being loaded: the option starts once it is there, before its code runs.
template <bool (*Option)()>
bool StartLater() {
    Aps5Mac::Aps5MacWhenGuestLoaded([] { static_cast<void>(Option()); });
    return true;
}

}

namespace {

using DWORD = std::uint32_t;
constexpr DWORD PAGE_READWRITE = PROT_READ | PROT_WRITE, PAGE_EXECUTE_READ = PROT_READ | PROT_EXEC, PAGE_EXECUTE_READWRITE = PROT_READ | PROT_WRITE | PROT_EXEC;
constexpr DWORD MEM_COMMIT = 1, MEM_RESERVE = 2, MEM_RELEASE = 4;

struct SYSTEM_INFO {
    DWORD dwAllocationGranularity;
};

[[maybe_unused]] inline void GetSystemInfo(SYSTEM_INFO* info) { info->dwAllocationGranularity = 0x10000; }
[[maybe_unused]] inline int GetCurrentProcess() { return 0; }
[[maybe_unused]] inline bool FlushInstructionCache(int, const void*, std::size_t) { return true; }

[[maybe_unused]] inline std::uint64_t GetTickCount64() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

[[maybe_unused]] inline bool VirtualProtect(void* address, std::size_t bytes, DWORD protection, DWORD* previous) {
    const auto page = static_cast<std::uintptr_t>(::getpagesize());
    const auto begin = reinterpret_cast<std::uintptr_t>(address) & ~(page - 1);
    const auto end = (reinterpret_cast<std::uintptr_t>(address) + bytes + page - 1) & ~(page - 1);
    Aps5Mac::Region region{};
    if (!Aps5Mac::Aps5MacQueryRegion(begin, &region) || region.start > begin) return false;
    *previous = static_cast<DWORD>(region.protection);
    return ::mprotect(reinterpret_cast<void*>(begin), end - begin, static_cast<int>(protection)) == 0;
}

// At the address or not at all, anywhere for nullptr.
[[maybe_unused]] inline void* VirtualAlloc(void* address, std::size_t bytes, DWORD, DWORD protection) {
    if (address == nullptr) {
        void* block = ::mmap(nullptr, bytes, static_cast<int>(protection), MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        return block == MAP_FAILED ? nullptr : block;
    }
    void* block = Aps5Mac::Aps5MacMapExclusive(address, bytes, static_cast<int>(protection));
    return block == MAP_FAILED ? nullptr : block;
}

// Only used for a stub of one granule that did not work out.
[[maybe_unused]] inline bool VirtualFree(void* address, std::size_t, DWORD) { return ::munmap(address, 0x10000) == 0; }

}
#endif
