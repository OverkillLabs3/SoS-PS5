#include "CrashReport.hpp"
#include "Aps5Mac.hpp"
#include "GuestImages.hpp"
#include "WriteWatch.hpp"
#include <csignal>
#include <cstdio>
#include <cstring>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <sys/ucontext.h>
#include <unistd.h>

namespace Aps5Mac {
namespace {

bool ReadMemory(std::uintptr_t address, void* output, std::size_t bytes) {
    mach_vm_size_t copied = 0;
    return mach_vm_read_overwrite(mach_task_self(), address, bytes, reinterpret_cast<mach_vm_address_t>(output), &copied) == KERN_SUCCESS && copied == bytes;
}

void Report(int signal, siginfo_t* information, void* opaque) {
    if ((signal == SIGBUS || signal == SIGSEGV) && ServeWriteFault(static_cast<const ucontext_t*>(opaque)->uc_mcontext->__es.__faultvaddr)) return;
    static volatile sig_atomic_t active = 0;
    // A second crash, in here or on another thread, must not hide the first.
    std::signal(signal, SIG_DFL);
    if (active) return;
    active = 1;
    const auto& state = static_cast<const ucontext_t*>(opaque)->uc_mcontext->__ss;
    const auto& fault = static_cast<const ucontext_t*>(opaque)->uc_mcontext->__es;
    char thread[64] = {};
    pthread_getname_np(pthread_self(), thread, sizeof(thread));
    std::fprintf(stderr, "[crash] signal %d (%s) code %d address 0x%llx error 0x%x thread \"%s\"\n", signal, strsignal(signal), information->si_code, static_cast<unsigned long long>(fault.__faultvaddr), fault.__err, thread);
    std::fprintf(stderr, "[crash] rip 0x%llx %s\n", state.__rip, DescribeAddress(state.__rip).c_str());
    std::fprintf(stderr, "[crash] rax %016llx rbx %016llx rcx %016llx rdx %016llx\n", state.__rax, state.__rbx, state.__rcx, state.__rdx);
    std::fprintf(stderr, "[crash] rsi %016llx rdi %016llx rbp %016llx rsp %016llx\n", state.__rsi, state.__rdi, state.__rbp, state.__rsp);
    std::fprintf(stderr, "[crash] r8  %016llx r9  %016llx r10 %016llx r11 %016llx\n", state.__r8, state.__r9, state.__r10, state.__r11);
    std::fprintf(stderr, "[crash] r12 %016llx r13 %016llx r14 %016llx r15 %016llx\n", state.__r12, state.__r13, state.__r14, state.__r15);
    unsigned char code[16];
    if (ReadMemory(state.__rip, code, sizeof(code))) {
        std::fprintf(stderr, "[crash] code");
        for (const auto byte : code) std::fprintf(stderr, " %02x", byte);
        std::fprintf(stderr, "\n");
    }
    std::uintptr_t frame = state.__rbp;
    for (int depth = 0; depth < 32; ++depth) {
        std::uintptr_t pair[2];
        if ((frame & 7) != 0 || !ReadMemory(frame, pair, sizeof(pair)) || pair[1] == 0) break;
        std::fprintf(stderr, "[crash]   frame %2d 0x%llx %s\n", depth, static_cast<unsigned long long>(pair[1]), DescribeAddress(pair[1]).c_str());
        if (pair[0] <= frame) break;
        frame = pair[0];
    }
    // Code without frame pointers breaks the chain, so the stack itself is worth a look.
    for (int slot = 0, shown = 0; slot < 256 && shown < 24; ++slot) {
        std::uintptr_t value;
        if (!ReadMemory(state.__rsp + slot * 8, &value, sizeof(value))) break;
        if (Aps5MacGuestImagePath(value) == nullptr) continue;
        std::fprintf(stderr, "[crash]   stack +0x%03x 0x%llx %s\n", slot * 8, static_cast<unsigned long long>(value), DescribeAddress(value).c_str());
        ++shown;
    }
    std::fflush(stderr);
    ::raise(signal);
}

}

void InstallCrashReport() {
    struct sigaction action{};
    action.sa_sigaction = &Report;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    // A thread stopped by the garbage collector's signal in the middle of the watch would keep its lock.
    sigfillset(&action.sa_mask);
    PrepareSignalStack();
    for (const int signal : {SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGFPE, SIGABRT}) ::sigaction(signal, &action, nullptr);
}

}
