// Which pages of guest memory were written since the last look. Linux answers that from the kernel (userfaultfd with
// PAGEMAP_SCAN) and Windows with GetWriteWatch. macOS has neither, so a page is made read-only when it is collected and
// the first write to it afterwards arrives as a fault, which opens the page and notes it.
//
// Every page has a state byte. States and protections only change together under the lock of their 4 MiB stretch, with all
// signals blocked: the guest's garbage collector stops threads with a signal, and a thread stopped while holding such a
// lock would stop everything that writes there.
#include "WriteWatch.hpp"
#include "Aps5Mac.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sched.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

namespace Aps5Mac {
namespace {

constexpr std::uintptr_t PageBytes = 4096;
constexpr std::uintptr_t LeafBytes = std::uintptr_t{1} << 32;
constexpr std::uintptr_t LeafPages = LeafBytes / PageBytes;
constexpr std::uintptr_t AddressLimit = std::uintptr_t{1} << 47;
constexpr std::uintptr_t StretchBytes = std::uintptr_t{4} << 20;

constexpr std::uint8_t Watched = 1;
constexpr std::uint8_t Written = 2;
constexpr std::uint8_t Protected = 4;
constexpr std::uint8_t Executable = 8;
// The guest itself made the page read-only, nothing to protect.
constexpr std::uint8_t Fixed = 16;
constexpr std::uint8_t Unreadable = 32;

struct Leaf {
    std::atomic<std::uint8_t> state[LeafPages];
    // How many calls into the system are writing to the page right now. It stays open for as long.
    std::atomic<std::uint8_t> pins[LeafPages];
};

std::atomic<Leaf*> leaves[AddressLimit / LeafBytes];
std::array<std::atomic_flag, 512> stretchLocks;

std::atomic<std::uint64_t> faults{0};
std::atomic<std::uint64_t> pagesProtected{0};
std::atomic<std::uint64_t> pagesReported{0};

Leaf* LeafOf(std::uintptr_t address) {
    return address < AddressLimit ? leaves[address / LeafBytes].load(std::memory_order_acquire) : nullptr;
}

Leaf* MakeLeaf(std::uintptr_t address) {
    if (Leaf* leaf = LeafOf(address)) return leaf;
    void* memory = ::mmap(nullptr, sizeof(Leaf), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (memory == MAP_FAILED) return nullptr;
    Leaf* expected = nullptr;
    if (leaves[address / LeafBytes].compare_exchange_strong(expected, static_cast<Leaf*>(memory))) return static_cast<Leaf*>(memory);
    ::munmap(memory, sizeof(Leaf));
    return expected;
}

std::uintptr_t PageOf(std::uintptr_t address) { return address % LeafBytes / PageBytes; }

class StretchLock {
public:
    explicit StretchLock(std::uintptr_t address, bool inHandler = false) : flag(stretchLocks[address / StretchBytes % stretchLocks.size()]), inHandler(inHandler) {
        if (!inHandler) {
            sigset_t all;
            sigfillset(&all);
            pthread_sigmask(SIG_SETMASK, &all, &previous);
        }
        for (unsigned spins = 0; flag.test_and_set(std::memory_order_acquire); ++spins) {
            if (spins % 64 == 63) sched_yield();
        }
    }
    ~StretchLock() {
        flag.clear(std::memory_order_release);
        if (!inHandler) pthread_sigmask(SIG_SETMASK, &previous, nullptr);
    }
    StretchLock(const StretchLock&) = delete;
    StretchLock& operator=(const StretchLock&) = delete;

private:
    std::atomic_flag& flag;
    bool inHandler;
    sigset_t previous;
};

int OpenProtection(std::uint8_t state) { return PROT_READ | PROT_WRITE | ((state & Executable) ? PROT_EXEC : 0); }
int ClosedProtection(std::uint8_t state) { return PROT_READ | ((state & Executable) ? PROT_EXEC : 0); }

// Calls action(leaf, first, last, base) for the parts of the range that lie in one stretch, under its lock.
template <class TAction>
void ForStretches(std::uintptr_t begin, std::uintptr_t end, TAction&& action) {
    while (begin < end) {
        const auto stop = std::min(end, (begin / StretchBytes + 1) * StretchBytes);
        if (Leaf* leaf = LeafOf(begin)) {
            const StretchLock lock(begin);
            action(*leaf, begin, stop);
        }
        begin = stop;
    }
}

// Runs of neighbouring pages that need the same protection become one call.
class ProtectRuns {
public:
    void Add(std::uintptr_t page, int protection) {
        if (page != stop || protection != wanted) {
            Flush();
            start = page;
            wanted = protection;
        }
        stop = page + PageBytes;
    }
    void Flush() {
        if (stop > start && ::mprotect(reinterpret_cast<void*>(start), stop - start, wanted) != 0) ok = false;
        start = stop = 0;
    }
    bool ok = true;

private:
    std::uintptr_t start = 0;
    std::uintptr_t stop = 0;
    int wanted = 0;
};

// Opens the protected pages of the range and notes them as written.
void Open(Leaf& leaf, std::uintptr_t begin, std::uintptr_t end) {
    ProtectRuns runs;
    for (auto at = begin; at < end; at += PageBytes) {
        auto& entry = leaf.state[PageOf(at)];
        const auto state = entry.load(std::memory_order_relaxed);
        if ((state & Watched) == 0 || (state & Fixed) != 0) continue;
        if (state & Protected) runs.Add(at, OpenProtection(state));
        entry.store((state & ~Protected) | Written, std::memory_order_release);
    }
    runs.Flush();
}

std::uintptr_t Down(std::uintptr_t address) { return address & ~(PageBytes - 1); }
std::uintptr_t Up(std::uintptr_t address) { return (address + PageBytes - 1) & ~(PageBytes - 1); }

bool AnyWatched(std::uintptr_t begin, std::uintptr_t end) {
    for (auto at = begin; at < end; at += PageBytes) {
        const Leaf* leaf = LeafOf(at);
        if (leaf == nullptr) {
            at = (at / LeafBytes + 1) * LeafBytes - PageBytes;
            continue;
        }
        if (leaf->state[PageOf(at)].load(std::memory_order_acquire) & Watched) return true;
    }
    return false;
}

class SystemWrite {
public:
    SystemWrite(void* pointer, std::size_t bytes) : pointer(pointer), bytes(bytes), pinned(AnyWatched(Down(reinterpret_cast<std::uintptr_t>(pointer)), Up(reinterpret_cast<std::uintptr_t>(pointer) + bytes)) && Aps5MacBeginSystemWrite(pointer, bytes)) {}
    ~SystemWrite() {
        const int error = errno;
        if (pinned) Aps5MacEndSystemWrite(pointer, bytes);
        errno = error;
    }
    SystemWrite(const SystemWrite&) = delete;
    SystemWrite& operator=(const SystemWrite&) = delete;

private:
    void* pointer;
    std::size_t bytes;
    bool pinned;
};

// The system does not take the fault, it returns EFAULT.
ssize_t Read(int file, void* buffer, std::size_t bytes) {
    const SystemWrite write(buffer, bytes);
    return ::read(file, buffer, bytes);
}

ssize_t PositionedRead(int file, void* buffer, std::size_t bytes, off_t offset) {
    const SystemWrite write(buffer, bytes);
    return ::pread(file, buffer, bytes, offset);
}

ssize_t Receive(int socket, void* buffer, std::size_t bytes, int flags) {
    const SystemWrite write(buffer, bytes);
    return ::recv(socket, buffer, bytes, flags);
}

ssize_t ReceiveFrom(int socket, void* buffer, std::size_t bytes, int flags, sockaddr* address, socklen_t* addressBytes) {
    const SystemWrite write(buffer, bytes);
    return ::recvfrom(socket, buffer, bytes, flags, address, addressBytes);
}

struct Interpose {
    const void* replacement;
    const void* original;
};
__attribute__((used, section("__DATA,__interpose"))) const Interpose interposed[] = {
    {reinterpret_cast<const void*>(&Read), reinterpret_cast<const void*>(&::read)},
    {reinterpret_cast<const void*>(&PositionedRead), reinterpret_cast<const void*>(&::pread)},
    {reinterpret_cast<const void*>(&Receive), reinterpret_cast<const void*>(&::recv)},
    {reinterpret_cast<const void*>(&ReceiveFrom), reinterpret_cast<const void*>(&::recvfrom)},
};

struct SignalStack {
    static constexpr std::size_t Bytes = 128u << 10;
    void* memory = MAP_FAILED;

    void Prepare() {
        if (memory != MAP_FAILED) return;
        memory = ::mmap(nullptr, Bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (memory == MAP_FAILED) return;
        stack_t stack{};
        stack.ss_sp = memory;
        stack.ss_size = Bytes;
        ::sigaltstack(&stack, nullptr);
    }

    ~SignalStack() {
        if (memory == MAP_FAILED) return;
        stack_t stack{};
        stack.ss_flags = SS_DISABLE;
        stack.ss_size = Bytes;
        ::sigaltstack(&stack, nullptr);
        ::munmap(memory, Bytes);
    }
};
thread_local SignalStack signalStack;

}

void PrepareSignalStack() { signalStack.Prepare(); }

bool WatchProtects(std::uintptr_t address) {
    const Leaf* leaf = LeafOf(address);
    return leaf != nullptr && (leaf->state[PageOf(address)].load(std::memory_order_acquire) & Protected) != 0;
}

bool ServeWriteFault(std::uintptr_t address) {
    Leaf* leaf = LeafOf(address);
    if (leaf == nullptr) return false;
    const auto page = Down(address);
    auto& entry = leaf->state[PageOf(page)];
    if ((entry.load(std::memory_order_acquire) & Watched) == 0) return false;
    const int error = errno;
    bool served = false;
    {
        const StretchLock lock(page, true);
        const auto state = entry.load(std::memory_order_relaxed);
        // Open already when another thread was faster. The call is repeated then, so that a page somebody else made
        // read-only cannot fault forever.
        if ((state & Watched) != 0 && (state & Fixed) == 0 && ::mprotect(reinterpret_cast<void*>(page), PageBytes, OpenProtection(state)) == 0) {
            entry.store((state & ~Protected) | Written, std::memory_order_release);
            served = true;
        }
    }
    faults.fetch_add(1, std::memory_order_relaxed);
    errno = error;
    return served;
}

extern "C" {

bool Aps5MacWatchAvailable() {
    static const bool available = std::getenv("APS5_NO_WRITE_WATCH") == nullptr;
    return available;
}

void Aps5MacWatchRange(std::uintptr_t address, std::size_t bytes) {
    if (!Aps5MacWatchAvailable() || bytes == 0 || address >= AddressLimit || bytes > AddressLimit - address) return;
    const auto begin = Up(address);
    const auto end = Down(address + bytes);
    for (auto at = begin; at < end;) {
        Region region;
        if (!Aps5MacQueryRegion(at, &region) || region.start >= end) break;
        at = std::max(at, region.start);
        const auto stop = std::min(end, region.end);
        const std::uint8_t state = Watched | Written | ((region.protection & PROT_EXEC) ? Executable : 0) | ((region.protection & PROT_WRITE) ? 0 : Fixed) | ((region.protection & PROT_READ) ? 0 : Unreadable);
        for (auto part = at; part < stop; part = (part / LeafBytes + 1) * LeafBytes) MakeLeaf(part);
        ForStretches(at, stop, [&](Leaf& leaf, std::uintptr_t first, std::uintptr_t last) {
            for (auto page = first; page < last; page += PageBytes) leaf.state[PageOf(page)].store(state, std::memory_order_release);
        });
        at = stop;
    }
}

void Aps5MacUnwatchRange(std::uintptr_t address, std::size_t bytes) {
    ForStretches(Down(address), Up(address + bytes), [&](Leaf& leaf, std::uintptr_t first, std::uintptr_t last) {
        Open(leaf, first, last);
        for (auto page = first; page < last; page += PageBytes) leaf.state[PageOf(page)].store(0, std::memory_order_release);
    });
}

int Aps5MacProtectRange(std::uintptr_t address, std::size_t bytes, int protection) {
    if (!AnyWatched(Down(address), Up(address + bytes))) return ::mprotect(reinterpret_cast<void*>(address), bytes, protection);
    int result = 0;
    int error = 0;
    for (auto begin = Down(address), end = Up(address + bytes); begin < end && result == 0;) {
        const auto stop = std::min(end, (begin / StretchBytes + 1) * StretchBytes);
        const StretchLock lock(begin);
        result = ::mprotect(reinterpret_cast<void*>(begin), stop - begin, protection);
        error = errno;
        if (Leaf* leaf = LeafOf(begin); leaf != nullptr && result == 0) {
            const std::uint8_t state = Watched | Written | ((protection & PROT_EXEC) ? Executable : 0) | ((protection & PROT_WRITE) ? 0 : Fixed) | ((protection & PROT_READ) ? 0 : Unreadable);
            for (auto page = begin; page < stop; page += PageBytes) {
                auto& entry = leaf->state[PageOf(page)];
                if (entry.load(std::memory_order_relaxed) & Watched) entry.store(state, std::memory_order_release);
            }
        }
        begin = stop;
    }
    errno = error;
    return result;
}

bool Aps5MacCollectWrites(std::uintptr_t begin, std::uintptr_t end, void (*written)(void*, std::uintptr_t, std::uintptr_t), void* context) {
    begin = Down(begin);
    end = Up(end);
    std::uint64_t reported = 0;
    std::uint64_t closed = 0;
    bool complete = true;
    while (begin < end) {
        const auto stop = std::min(end, (begin / StretchBytes + 1) * StretchBytes);
        Leaf* leaf = LeafOf(begin);
        if (leaf == nullptr) return false;
        const auto* states = reinterpret_cast<const std::uint8_t*>(&leaf->state[PageOf(begin)]);
        const auto pages = (stop - begin) / PageBytes;
        // Whoever wrote before this call noted it before the write went through, so a look without the lock is enough to
        // see that there is nothing.
        bool any = false;
        std::uintptr_t index = 0;
        for (; index < pages && !any && (reinterpret_cast<std::uintptr_t>(states + index) & 7) != 0; ++index) any = (leaf->state[PageOf(begin) + index].load(std::memory_order_acquire) & Written) != 0;
        for (; index + 8 <= pages && !any; index += 8) any = (__atomic_load_n(reinterpret_cast<const std::uint64_t*>(states + index), __ATOMIC_ACQUIRE) & 0x0202020202020202ull) != 0;
        for (; index < pages && !any; ++index) any = (leaf->state[PageOf(begin) + index].load(std::memory_order_acquire) & Written) != 0;
        if (any) {
            std::array<std::pair<std::uintptr_t, std::uintptr_t>, StretchBytes / PageBytes / 2 + 1> runs;
            std::size_t count = 0;
            {
                const StretchLock lock(begin);
                ProtectRuns protect;
                for (auto at = begin; at < stop; at += PageBytes) {
                    auto& entry = leaf->state[PageOf(at)];
                    const auto state = entry.load(std::memory_order_relaxed);
                    if ((state & Written) == 0) continue;
                    ++reported;
                    if (count != 0 && runs[count - 1].second == at) runs[count - 1].second = at + PageBytes;
                    else runs[count++] = {at, at + PageBytes};
                    if (leaf->pins[PageOf(at)].load(std::memory_order_relaxed) != 0) continue;
                    if (state & Fixed) {
                        entry.store(state & ~Written, std::memory_order_release);
                        continue;
                    }
                    ++closed;
                    protect.Add(at, ClosedProtection(state));
                    entry.store((state & ~Written) | Protected, std::memory_order_release);
                }
                protect.Flush();
                if (!protect.ok) {
                    // Rather one report too many than a write nobody sees.
                    complete = false;
                    Open(*leaf, begin, stop);
                }
            }
            for (std::size_t run = 0; run < count; ++run) written(context, runs[run].first, runs[run].second);
        }
        begin = stop;
    }
    if (reported != 0) pagesReported.fetch_add(reported, std::memory_order_relaxed);
    if (closed != 0) pagesProtected.fetch_add(closed, std::memory_order_relaxed);
    return complete;
}

bool Aps5MacWatchedRun(std::uintptr_t address, std::uintptr_t limit, Region* run) {
    const Leaf* leaf = LeafOf(address);
    if (leaf == nullptr) return false;
    constexpr std::uint8_t mask = Watched | Fixed | Unreadable;
    const auto kind = leaf->state[PageOf(address)].load(std::memory_order_acquire) & mask;
    if ((kind & (Watched | Unreadable)) != Watched) return false;
    const auto begin = Down(address);
    const auto stop = std::min(Up(limit), (begin / LeafBytes + 1) * LeafBytes);
    auto at = begin + PageBytes;
    const std::uint64_t wideMask = 0x0101010101010101ull * mask;
    const std::uint64_t wideKind = 0x0101010101010101ull * kind;
    while (at < stop) {
        const auto* entry = reinterpret_cast<const std::uint8_t*>(&leaf->state[PageOf(at)]);
        if ((reinterpret_cast<std::uintptr_t>(entry) & 7) == 0 && at + 8 * PageBytes <= stop && (__atomic_load_n(reinterpret_cast<const std::uint64_t*>(entry), __ATOMIC_ACQUIRE) & wideMask) == wideKind) {
            at += 8 * PageBytes;
            continue;
        }
        if ((leaf->state[PageOf(at)].load(std::memory_order_acquire) & mask) != kind) break;
        at += PageBytes;
    }
    run->start = begin;
    run->end = std::max(at, begin + PageBytes);
    run->protection = PROT_READ | ((kind & Fixed) ? 0 : PROT_WRITE);
    return true;
}

bool Aps5MacBeginSystemWrite(void* pointer, std::size_t bytes) {
    const auto address = reinterpret_cast<std::uintptr_t>(pointer);
    if (bytes == 0 || address >= AddressLimit || bytes > AddressLimit - address) return false;
    const auto begin = Down(address);
    const auto end = Up(address + bytes);
    for (auto part = begin; part < end; part = (part / LeafBytes + 1) * LeafBytes) {
        if (MakeLeaf(part) == nullptr) return false;
    }
    ForStretches(begin, end, [&](Leaf& leaf, std::uintptr_t first, std::uintptr_t last) {
        for (auto page = first; page < last; page += PageBytes) leaf.pins[PageOf(page)].fetch_add(1, std::memory_order_relaxed);
        Open(leaf, first, last);
    });
    return true;
}

void Aps5MacEndSystemWrite(void* pointer, std::size_t bytes) {
    const auto address = reinterpret_cast<std::uintptr_t>(pointer);
    ForStretches(Down(address), Up(address + bytes), [&](Leaf& leaf, std::uintptr_t first, std::uintptr_t last) {
        for (auto page = first; page < last; page += PageBytes) {
            leaf.pins[PageOf(page)].fetch_sub(1, std::memory_order_relaxed);
            // Written after the last collect, for all anybody knows.
            auto& entry = leaf.state[PageOf(page)];
            const auto state = entry.load(std::memory_order_relaxed);
            if ((state & Watched) != 0) entry.store(state | Written, std::memory_order_release);
        }
    });
}

void Aps5MacWatchCounters(std::uint64_t* faultCount, std::uint64_t* protectedPages, std::uint64_t* reportedPages) {
    *faultCount = faults.load(std::memory_order_relaxed);
    *protectedPages = pagesProtected.load(std::memory_order_relaxed);
    *reportedPages = pagesReported.load(std::memory_order_relaxed);
}

}

}
