#ifndef CORE_MACOS_SRC_THREADS_HPP
#define CORE_MACOS_SRC_THREADS_HPP

namespace Aps5Mac {

// Starts the function on a thread with a large stack and serves the jobs for the first thread. Never returns.
[[noreturn]] void ServeMainThread(void (*guest)());

}

#endif
