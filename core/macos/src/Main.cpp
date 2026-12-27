#include "CrashReport.hpp"
#include "GuestImages.hpp"
#include "Threads.hpp"
#include <cstdio>
#include <exception>
#include <sys/resource.h>
#include <sys/sysctl.h>

namespace {

// Every piece of direct memory is a file of its own. A program started from the Finder may have 256 open files, one
// started from a terminal usually many more.
void RaiseOpenFileLimit() {
    int most = 0;
    std::size_t bytes = sizeof(most);
    if (::sysctlbyname("kern.maxfilesperproc", &most, &bytes, nullptr, 0) != 0 || most <= 0) most = 10240;
    rlimit limit{};
    if (::getrlimit(RLIMIT_NOFILE, &limit) != 0) return;
    const auto wanted = limit.rlim_max == RLIM_INFINITY || limit.rlim_max > static_cast<rlim_t>(most) ? static_cast<rlim_t>(most) : limit.rlim_max;
    if (limit.rlim_cur != RLIM_INFINITY && limit.rlim_cur >= wanted) return;
    limit.rlim_cur = wanted;
    if (::setrlimit(RLIMIT_NOFILE, &limit) != 0) std::perror("[mac] the limit of open files stays low");
}

}

// Loads the relinked game (an ELF file, the same one the Linux version runs) and starts it. See ../README.md.
int main(int count, char** values) {
    if (count < 2) {
        std::fprintf(stderr, "usage: %s app.elf [arguments]\n", values[0]);
        return 2;
    }
    RaiseOpenFileLimit();
    Aps5Mac::InstallCrashReport();
    try {
        Aps5Mac::LoadGuest(values[1], count - 1, values + 1);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "[mac] cannot load the game: %s\n", error.what());
        return 3;
    }
    Aps5Mac::ServeMainThread(&Aps5Mac::EnterGuest);
}
