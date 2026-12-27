#include "Aps5Mac.hpp"
#include "WriteWatch.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <sys/mman.h>
#include <unistd.h>

namespace Aps5Mac {
namespace {

bool lowWindowReserved = false;

bool InLowWindow(std::uintptr_t address, std::size_t bytes) {
    return address >= LowWindowStart && bytes <= LowWindowSize && address - LowWindowStart <= LowWindowSize - bytes;
}

// Before main and before the constructors of every other library: they link this one.
__attribute__((constructor(101))) void ReserveLowWindow() {
    auto* wanted = reinterpret_cast<void*>(LowWindowStart);
    void* result = ::mmap(wanted, LowWindowSize, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (result == wanted) {
        lowWindowReserved = true;
        return;
    }
    if (result != MAP_FAILED) ::munmap(result, LowWindowSize);
    std::fprintf(stderr, "[mac] the guest window 0x%llx+0x%llx is partly in use by macOS, guest memory goes where there is room\n", static_cast<unsigned long long>(LowWindowStart), static_cast<unsigned long long>(LowWindowSize));
}

}

extern "C" {

bool Aps5MacLowWindowReserved() { return lowWindowReserved; }

bool Aps5MacQueryRegion(std::uintptr_t address, Region* region) {
    mach_vm_address_t start = address;
    mach_vm_size_t bytes = 0;
    natural_t depth = 0;
    for (;;) {
        vm_region_submap_info_data_64_t info{};
        mach_msg_type_number_t count = VM_REGION_SUBMAP_INFO_COUNT_64;
        if (mach_vm_region_recurse(mach_task_self(), &start, &bytes, &depth, reinterpret_cast<vm_region_recurse_info_t>(&info), &count) != KERN_SUCCESS) return false;
        if (info.is_submap) {
            ++depth;
            continue;
        }
        region->start = start;
        region->end = start + bytes;
        region->protection = ((info.protection & VM_PROT_READ) ? PROT_READ : 0) | ((info.protection & VM_PROT_WRITE) ? PROT_WRITE : 0) | ((info.protection & VM_PROT_EXECUTE) ? PROT_EXEC : 0);
        if (WatchProtects(std::max<std::uintptr_t>(address, start))) region->protection |= PROT_WRITE;
        return true;
    }
}

void* Aps5MacMapExclusive(void* address, std::size_t bytes, int protection) {
    // Without MAP_FIXED the kernel takes the address when it is free and another one when it is not.
    void* result = ::mmap(address, bytes, protection, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (result == address || result == MAP_FAILED) return result;
    ::munmap(result, bytes);
    errno = EEXIST;
    return MAP_FAILED;
}

int Aps5MacUnmap(void* address, std::size_t bytes) {
    if (!lowWindowReserved || !InLowWindow(reinterpret_cast<std::uintptr_t>(address), bytes)) return ::munmap(address, bytes);
    return ::mmap(address, bytes, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0) == MAP_FAILED ? -1 : 0;
}

int Aps5MacMemoryFile() {
    char name[32];
    for (int attempt = 0; attempt < 64; ++attempt) {
        std::snprintf(name, sizeof(name), "/sos-%x-%x", static_cast<unsigned>(::getpid()), arc4random());
        const int file = ::shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
        if (file >= 0) {
            ::shm_unlink(name);
            ::fcntl(file, F_SETFD, FD_CLOEXEC);
            return file;
        }
        if (errno != EEXIST) return -1;
    }
    return -1;
}

}

std::string ProcessMapsText() {
    std::string text;
    char line[256];
    Region region;
    for (std::uintptr_t cursor = 0; Aps5MacQueryRegion(cursor, &region); cursor = region.end) {
        std::snprintf(line, sizeof(line), "%llx-%llx %c%c%cp 00000000 00:00 0", static_cast<unsigned long long>(region.start), static_cast<unsigned long long>(region.end),
            (region.protection & PROT_READ) ? 'r' : '-', (region.protection & PROT_WRITE) ? 'w' : '-', (region.protection & PROT_EXEC) ? 'x' : '-');
        text += line;
        if (const char* path = Aps5MacGuestImagePath(region.start)) {
            text += " ";
            text += path;
        }
        text += "\n";
        if (region.end <= cursor) break;
    }
    return text;
}

}
