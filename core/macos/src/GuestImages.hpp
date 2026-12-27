#ifndef CORE_MACOS_SRC_GUESTIMAGES_HPP
#define CORE_MACOS_SRC_GUESTIMAGES_HPP

#include <string>

namespace Aps5Mac {

// Loads the relinked executable with everything it needs. Throws std::runtime_error.
void LoadGuest(const std::string& path, int argumentCount, char** arguments);
// Runs the initialisers of the loaded modules and enters the executable, on the calling thread.
[[noreturn]] void EnterGuest();
// Gives the calling thread its copy of the guest's thread data.
void PrepareGuestThread();
// "name+0x1234" for an address in a guest image or a library, for crash reports.
std::string DescribeAddress(std::uintptr_t address);

}

#endif
