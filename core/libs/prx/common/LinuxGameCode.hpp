#pragma once

#ifdef __linux__
#include <atomic>
#include <cerrno>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <link.h>
#include <linux/futex.h>
#include <pthread.h>
#include <signal.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <ucontext.h>
#include <unistd.h>

// The Windows calls that the Il2cppUserAssemblies patches are written with, for Linux. Only what those patches need is here, with the
// meaning they need: every block they allocate fits one allocation granule, and all they reprotect in the game is its code.
using DWORD = std::uint32_t;
constexpr DWORD PAGE_READWRITE = PROT_READ | PROT_WRITE;
constexpr DWORD PAGE_EXECUTE_READ = PROT_READ | PROT_EXEC;
constexpr DWORD PAGE_EXECUTE_READWRITE = PROT_READ | PROT_WRITE | PROT_EXEC;
constexpr DWORD MEM_COMMIT = 1, MEM_RESERVE = 2, MEM_RELEASE = 4;
constexpr std::size_t kAllocationGranule = 0x10000;

struct SYSTEM_INFO {
    DWORD dwAllocationGranularity;
};

inline void GetSystemInfo(SYSTEM_INFO* info) { info->dwAllocationGranularity = kAllocationGranule; }

inline bool VirtualProtect(void* address, std::size_t size, DWORD protection, DWORD* previous) {
    static const auto page = static_cast<std::uintptr_t>(::sysconf(_SC_PAGESIZE));
    const auto at = reinterpret_cast<std::uintptr_t>(address);
    const std::uintptr_t begin = at & ~(page - 1), end = (at + size + page - 1) & ~(page - 1);
    if (::mprotect(reinterpret_cast<void*>(begin), end - begin, static_cast<int>(protection)) != 0) return false;
    *previous = PAGE_EXECUTE_READ;
    return true;
}

// With an address the block is there or nowhere, as on Windows.
inline void* VirtualAlloc(void* address, std::size_t size, DWORD, DWORD protection) {
    if (size > kAllocationGranule) return nullptr;
    const int fixed = address != nullptr ? MAP_FIXED_NOREPLACE : 0;
    void* const block = ::mmap(address, kAllocationGranule, static_cast<int>(protection), MAP_PRIVATE | MAP_ANONYMOUS | fixed, -1, 0);
    if (block == MAP_FAILED) return nullptr;
    if (address != nullptr && block != address) {  // a kernel without MAP_FIXED_NOREPLACE takes the address as a hint
        ::munmap(block, kAllocationGranule);
        return nullptr;
    }
    return block;
}

inline bool VirtualFree(void* block, std::size_t, DWORD) { return ::munmap(block, kAllocationGranule) == 0; }

// x86 keeps the instruction cache coherent.
inline int GetCurrentProcess() { return 0; }
inline bool FlushInstructionCache(int, const void*, std::size_t) { return true; }

inline int _strnicmp(const char* a, const char* b, std::size_t size) { return ::strncasecmp(a, b, size); }

inline std::uint64_t GetTickCount64() {
    timespec now{};
    ::clock_gettime(CLOCK_MONOTONIC, &now);
    return static_cast<std::uint64_t>(now.tv_sec) * 1000 + static_cast<std::uint64_t>(now.tv_nsec) / 1000000;
}

inline void Sleep(DWORD milliseconds) {
    timespec left{static_cast<time_t>(milliseconds / 1000), static_cast<long>(milliseconds % 1000) * 1000000};
    while (::nanosleep(&left, &left) != 0 && errno == EINTR) {}
}

namespace LinuxGameCode {

// The offsets in the patches are RVAs of the module as the Windows build converts it, whose image starts one 64 KB section before the
// game's own first address. The Linux build keeps the game's addresses, so the image the offsets count from starts that much earlier.
constexpr std::uintptr_t kImageHeader = 0x10000;

// The game's managed code, or null. size is the size of that image.
inline std::uint8_t* Find(std::uint32_t& size) {
    struct Module {
        std::uintptr_t base = 0;
        std::uintptr_t end = 0;
    } module;
    ::dl_iterate_phdr(
        [](dl_phdr_info* info, std::size_t, void* data) {
            constexpr const char name[] = "Il2cppUserAssemblies.prx.guest.prx";
            const char* const slash = info->dlpi_name != nullptr ? std::strrchr(info->dlpi_name, '/') : nullptr;
            if (std::strcmp(slash != nullptr ? slash + 1 : info->dlpi_name != nullptr ? info->dlpi_name : "", name) != 0) return 0;
            auto& found = *static_cast<Module*>(data);
            found.base = info->dlpi_addr;
            for (int i = 0; i < info->dlpi_phnum; ++i) {
                const auto& segment = info->dlpi_phdr[i];
                if (segment.p_type == PT_LOAD && segment.p_vaddr + segment.p_memsz > found.end) found.end = segment.p_vaddr + segment.p_memsz;
            }
            return 1;
        },
        &module);
    if (module.base < kImageHeader || module.end == 0 || module.end + kImageHeader > UINT32_MAX) return nullptr;
    size = static_cast<std::uint32_t>(module.end + kImageHeader);
    return reinterpret_cast<std::uint8_t*>(module.base - kImageHeader);
}

// Fails instead of faulting when the address is not readable.
inline bool ReadMemory(const void* address, void* value, std::size_t size) {
    const iovec local{value, size}, remote{const_cast<void*>(address), size};
    return ::process_vm_readv(::getpid(), &local, 1, &remote, 1, 0) == static_cast<ssize_t>(size);
}

// The calling thread's stack.
inline void StackBounds(std::uint64_t& low, std::uint64_t& high) {
    thread_local std::uint64_t begin = 0, end = 0;
    if (end == 0) {
        pthread_attr_t attributes;
        if (::pthread_getattr_np(::pthread_self(), &attributes) == 0) {
            void* address = nullptr;
            std::size_t size = 0;
            if (::pthread_attr_getstack(&attributes, &address, &size) == 0) {
                begin = reinterpret_cast<std::uint64_t>(address);
                end = begin + size;
            }
            ::pthread_attr_destroy(&attributes);
        }
    }
    low = begin;
    high = end;
}

// Threads are stopped by a signal whose handler records where the thread was and waits to be resumed.
constexpr std::size_t kMaxThreads = 256;

struct Parked {
    std::atomic<std::uint32_t> state{0};  // round * 4 + phase
    std::uintptr_t rip = 0, rsp = 0;
};

enum : std::uint32_t { kCalled = 0, kStopped = 1, kResumed = 2 };

struct Parking {
    Parked threads[kMaxThreads];
    std::atomic<std::uint32_t> arrived{0};
};
inline Parking parking;

inline int StopSignal() { return SIGRTMIN + 2; }

inline long Futex(std::atomic<std::uint32_t>& word, int operation, std::uint32_t value, const timespec* timeout = nullptr) {
    return ::syscall(SYS_futex, &word, operation | FUTEX_PRIVATE_FLAG, value, timeout, nullptr, 0);
}

// The value sent with the signal is round << 8 | index, so a signal that arrives after its round was given up stops nothing.
inline void OnStopSignal(int, siginfo_t* info, void* hostContext) {
    if (info->si_code != SI_QUEUE || info->si_pid != ::getpid()) return;
    const int error = errno;
    const auto value = static_cast<std::uint32_t>(info->si_value.sival_int);
    Parked& self = parking.threads[value & 0xff];
    const std::uint32_t round = (value >> 8) * 4;
    const auto& registers = static_cast<const ucontext_t*>(hostContext)->uc_mcontext.gregs;
    std::uint32_t expected = round + kCalled;
    if (self.state.load() == expected) {
        self.rip = static_cast<std::uintptr_t>(registers[REG_RIP]);
        self.rsp = static_cast<std::uintptr_t>(registers[REG_RSP]);
        if (self.state.compare_exchange_strong(expected, round + kStopped)) {
            parking.arrived.fetch_add(1);
            Futex(parking.arrived, FUTEX_WAKE, INT_MAX);
            while (self.state.load() == round + kStopped) Futex(self.state, FUTEX_WAIT, round + kStopped);
        }
    }
    errno = error;
}

// The signals a thread of this process blocks. False when the thread is gone.
inline bool BlockedSignals(pid_t thread, std::uint64_t& blocked) {
    char path[64], text[4096];
    std::snprintf(path, sizeof(path), "/proc/self/task/%d/status", static_cast<int>(thread));
    const int file = ::open(path, O_RDONLY | O_CLOEXEC);
    if (file < 0) return false;
    const ssize_t length = ::read(file, text, sizeof(text) - 1);
    ::close(file);
    if (length <= 0) return false;
    text[length] = '\0';
    const char* const line = std::strstr(text, "SigBlk:");
    if (line == nullptr) return false;
    blocked = std::strtoull(line + 7, nullptr, 16);
    return true;
}

}
#endif
