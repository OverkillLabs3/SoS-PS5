#ifndef CORE_MACOS_SRC_WRITEWATCH_HPP
#define CORE_MACOS_SRC_WRITEWATCH_HPP

#include <cstdint>

namespace Aps5Mac {

// For the signal handler: true when the fault was a write to a page the watch had protected and the write can be repeated.
bool ServeWriteFault(std::uintptr_t address);

// True when the page is only read-only because the watch protects it.
bool WatchProtects(std::uintptr_t address);

// A signal stack for the calling thread: its own stack may be guest memory, which the watch can protect.
void PrepareSignalStack();

}

#endif
