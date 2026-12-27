#ifndef CORE_MACOS_INCLUDE_APS5MAC_HPP
#define CORE_MACOS_INCLUDE_APS5MAC_HPP

// What the libraries need from the macOS side. Everything is implemented in libaps5mac.dylib, which the launcher links
// too, so it is in the process before main and before any other library of ours.

#include <cstddef>
#include <cstdint>
#include <pthread.h>
#include <sstream>
#include <string>

namespace Aps5Mac {

// The window libkernel's low arena hands out. It is reserved before main: macOS places its own mappings from low
// addresses upwards and would take parts of it otherwise. The kernel itself holds 0x0fc0000000 to 0x7000000000 in
// every process, so nothing of the guest can be placed there.
constexpr std::uintptr_t LowWindowStart = 0x200000000;
constexpr std::size_t LowWindowSize = 0x400000000;

struct Region {
    std::uintptr_t start = 0;
    std::uintptr_t end = 0;
    int protection = 0;
};

extern "C" {

// --- memory ---
bool Aps5MacLowWindowReserved();
// The region covering the address, or the next one above it. False when there is none.
bool Aps5MacQueryRegion(std::uintptr_t address, Region* region);
// mmap with MAP_FIXED_NOREPLACE: MAP_FAILED and EEXIST when the range is in use.
void* Aps5MacMapExclusive(void* address, std::size_t bytes, int protection);
// munmap; inside the low window the range goes back to the reservation.
int Aps5MacUnmap(void* address, std::size_t bytes);
// An unlinked shared memory object, the stand-in for memfd_create. -1 and errno on failure.
int Aps5MacMemoryFile();

// --- write watch, see WriteWatch.cpp ---
bool Aps5MacWatchAvailable();
void Aps5MacWatchRange(std::uintptr_t address, std::size_t bytes);
void Aps5MacUnwatchRange(std::uintptr_t address, std::size_t bytes);
// mprotect for guest memory, watched or not.
int Aps5MacProtectRange(std::uintptr_t address, std::size_t bytes, int protection);
// Calls written for the pages written since they were last collected.
bool Aps5MacCollectWrites(std::uintptr_t begin, std::uintptr_t end, void (*written)(void* context, std::uintptr_t begin, std::uintptr_t end), void* context);
// The readable, watched pages from the address on, up to the limit, with what the guest may do there. False when the page
// is not watched. Costs no system call.
bool Aps5MacWatchedRun(std::uintptr_t address, std::uintptr_t limit, Region* run);
// Around everything that lets the system write to guest memory: it returns EFAULT for a protected page instead of taking
// the fault. False when the range is no memory of a process, then there is nothing to end.
bool Aps5MacBeginSystemWrite(void* pointer, std::size_t bytes);
void Aps5MacEndSystemWrite(void* pointer, std::size_t bytes);
void Aps5MacWatchCounters(std::uint64_t* faults, std::uint64_t* protectedPages, std::uint64_t* reportedPages);

// --- threads ---
// Stack size of the threads the calling thread creates next, 0 for the default of 8 MiB.
void Aps5MacSetNextStackSize(std::size_t bytes);
// Runs the function on the first thread of the process and waits for it. AppKit accepts no other thread.
void Aps5MacRunOnMain(void (*function)(void*), void* argument);
// Same without waiting.
void Aps5MacPostToMain(void (*function)(void*), void* argument);

// --- guest images ---
const char* Aps5MacGuestExecutable();
// The Vulkan loader: SDL_VULKAN_LIBRARY, or vulkan/libvulkan.1.dylib next to the game, or the one of the system. The
// first call also points the loader at the driver in the same folder.
const char* Aps5MacVulkanLibrary();
void Aps5MacGuestArguments(int* count, char*** values);
void* Aps5MacOpenGuest(const char* path, bool global);
void* Aps5MacGuestSymbol(void* image, const char* name);
// Lookup over all loaded guest images, the main one first.
void* Aps5MacDefaultGuestSymbol(const char* name);
int Aps5MacCloseGuest(void* image);
const char* Aps5MacGuestError();
// Load address and size of a loaded guest image, 0 without it.
std::uintptr_t Aps5MacGuestModule(const char* name, std::size_t* bytes);
// Calls the function when all images are loaded and none of the guest's code has run, at once when that is so already.
void Aps5MacWhenGuestLoaded(void (*function)());
// 64 zeroed bytes that several libraries share (SkipDialogue.hpp).
void* Aps5MacSharedBlock();
// Path of the guest image containing the address, nullptr when it is in none.
const char* Aps5MacGuestImagePath(std::uintptr_t address);

}

// The process's regions in the format of /proc/self/maps. Guest images carry their path, nothing else has a name.
std::string ProcessMapsText();
inline std::istringstream ProcessMaps() { return std::istringstream(ProcessMapsText()); }

inline bool ThreadStack(void** base, std::size_t* bytes) {
    const auto self = pthread_self();
    auto* top = static_cast<char*>(pthread_get_stackaddr_np(self));
    const auto size = pthread_get_stacksize_np(self);
    if (top == nullptr || size == 0) return false;
    *base = top - size;
    *bytes = size;
    return true;
}

}

#endif
