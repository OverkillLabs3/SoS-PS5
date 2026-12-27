#include "prx/libc/include/general/VabiMacros.hpp"
#include <cstddef>
#include <cstdint>
#include <cstdio>

extern "C" int APS5_VABI sceKernelAllocateDirectMemory(std::int64_t, std::int64_t, std::size_t, std::size_t, int, std::int64_t*);

// Started with a soft limit of 256 open files, as a desktop starts programs with 1024. Every block is a file.
int main() {
    for (int block = 0; block < 400; ++block) {
        std::int64_t address = 0;
        const int result = sceKernelAllocateDirectMemory(0, 0x7fffffffffll, 0x4000, 0, 0, &address);
        if (result != 0) {
            std::fprintf(stderr, "block %d: 0x%08x\n", block, static_cast<unsigned>(result));
            return 1;
        }
    }
    return 0;
}
