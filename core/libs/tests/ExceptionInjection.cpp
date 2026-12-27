// The il2cpp collector stops a thread by raising an exception on it. A thread that is just taking a page fault must
// not be redirected: its registers came back wrong, the exception got lost, or the game crashed while loading.
// Nor may it be alerted: Windows takes a stray alert for the end of the thread's next wait and leaves the entry of that
// wait, which lies on the stack, in its list. The game then crashed at some later wait.
#include "prx/libc/include/general/VabiMacros.hpp"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <windows.h>

struct PthreadRecord;
extern "C" {
int APS5_VABI scePthreadCreate(PthreadRecord**, const void*, void* (APS5_VABI*)(void*), void*, const char*);
int APS5_VABI scePthreadJoin(PthreadRecord*, void**);
int APS5_VABI sceKernelInstallExceptionHandler(int, void*);
int APS5_VABI sceKernelRaiseException(PthreadRecord*, int);
}

static std::atomic<unsigned> handled{0};
static std::atomic<unsigned long long> faults{0};
static std::atomic<bool> stop{false}, running{false}, wrong{false};
static unsigned char* pages;
constexpr std::size_t PageBytes = 4096, PageCount = 64;

static void APS5_VABI Handler(int, void*) { ++handled; }

static std::atomic<int> waitWord{0};
static void Wait() {
    int same = waitWord;
    WaitOnAddress(&waitWord, &same, sizeof(same), 1);
}

static LONG CALLBACK Unprotect(EXCEPTION_POINTERS* info) {
    const auto address = info->ExceptionRecord->ExceptionInformation[1];
    const auto base = reinterpret_cast<ULONG_PTR>(pages);
    if (info->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || address < base || address >= base + PageBytes * PageCount) return EXCEPTION_CONTINUE_SEARCH;
    DWORD old = 0;
    VirtualProtect(reinterpret_cast<void*>(address & ~(PageBytes - 1)), PageBytes, PAGE_READWRITE, &old);
    ++faults;
    return EXCEPTION_CONTINUE_EXECUTION;
}

static void* APS5_VABI Worker(void*) {
    running = true;
    while (!stop) {
        DWORD old = 0;
        VirtualProtect(pages, PageBytes * PageCount, PAGE_READONLY, &old);
        // registers that must survive every interruption
        std::uint64_t a = 0x1111111111111111, b = 0x2222222222222222, c = 0x3333333333333333;
        for (std::size_t page = 0; page < PageCount; ++page) {
            asm volatile("movb $1, (%[p])\n\tmovl $200, %%ecx\n1:\tdecl %%ecx\n\tjnz 1b" : "+b"(a), "+D"(b), "+S"(c) : [p] "r"(pages + page * PageBytes) : "rcx", "cc", "memory");
            if (page % 16 == 0) Wait();
            if (a != 0x1111111111111111 || b != 0x2222222222222222 || c != 0x3333333333333333) wrong = true;
        }
    }
    return nullptr;
}

int main() {
    pages = static_cast<unsigned char*>(VirtualAlloc(nullptr, PageBytes * PageCount, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    AddVectoredExceptionHandler(1, &Unprotect);
    sceKernelInstallExceptionHandler(30, reinterpret_cast<void*>(&Handler));
    PthreadRecord* thread = nullptr;
    if (pages == nullptr || scePthreadCreate(&thread, nullptr, &Worker, nullptr, "worker") != 0) return 1;
    while (!running) std::this_thread::yield();
    std::thread waiter([] { while (!stop) Wait(); });
    std::thread waker([] { while (!stop) { ++waitWord; WakeByAddressAll(&waitWord); } });
    unsigned raised = 0;
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(8);
    while (std::chrono::steady_clock::now() < end) {
        const auto before = handled.load();
        if (sceKernelRaiseException(thread, 30) != 0) continue;
        ++raised;
        const auto patience = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (handled == before) {
            if (std::chrono::steady_clock::now() > patience) { std::printf("exception %u was not delivered\n", raised); std::fflush(stdout); std::_Exit(2); }
            std::this_thread::yield();
        }
    }
    stop = true;
    scePthreadJoin(thread, nullptr);
    waiter.join();
    waker.join();
    std::printf("%u exceptions over %llu faults, registers %s\n", raised, faults.load(), wrong ? "CHANGED" : "kept");
    return wrong ? 3 : 0;
}
