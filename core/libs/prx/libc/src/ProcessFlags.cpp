#ifndef _WIN32
#include "prx/common/ProcessFlags.hpp"

extern "C" std::uint32_t* ProcessFlags_nid_no_patch() {
    alignas(64) static std::uint32_t words[static_cast<std::uint32_t>(ProcessFlag::Count)] = {};
    return words;
}
#endif
