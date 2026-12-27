#ifndef CORE_MACOS_SRC_HOSTEXPORTS_HPP
#define CORE_MACOS_SRC_HOSTEXPORTS_HPP

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct mach_header;

namespace Aps5Mac {

// Names of the .prx libraries a loaded library links, without their directory.
std::vector<std::string> HostDependencies(const mach_header* header);
// The exported C names of a loaded library with their addresses.
std::unordered_map<std::string, void*> HostSymbols(const mach_header* header);
// The same table under the names the guest imports. The Linux and Windows builds write these names into the libraries
// (core/libs/nid, nid_patcher); Mach-O libraries keep theirs, and this applies the same rules at load time.
std::unordered_map<std::string, void*> GuestNames(const std::unordered_map<std::string, void*>& symbols, const std::string& library, const std::unordered_set<std::string>& excluded);

}

#endif
