#include "HostExports.hpp"
#include <nid/NidResolver.hpp>
#include <cstdint>
#include <cstring>
#include <mach-o/loader.h>
#include <mach-o/nlist.h>
#include <stdexcept>

namespace Aps5Mac {
namespace {

template <class TVisitor>
void VisitCommands(const mach_header* header, TVisitor&& visit) {
    const auto* wide = reinterpret_cast<const mach_header_64*>(header);
    if (wide->magic != MH_MAGIC_64) throw std::runtime_error("library is not a 64 bit Mach-O image");
    const auto* at = reinterpret_cast<const std::uint8_t*>(wide + 1);
    for (std::uint32_t index = 0; index < wide->ncmds; ++index) {
        const auto* command = reinterpret_cast<const load_command*>(at);
        visit(command);
        at += command->cmdsize;
    }
}

}

std::vector<std::string> HostDependencies(const mach_header* header) {
    std::vector<std::string> result;
    VisitCommands(header, [&](const load_command* command) {
        if (command->cmd != LC_LOAD_DYLIB && command->cmd != LC_LOAD_WEAK_DYLIB && command->cmd != LC_REEXPORT_DYLIB) return;
        std::string name = reinterpret_cast<const char*>(command) + reinterpret_cast<const dylib_command*>(command)->dylib.name.offset;
        name = name.substr(name.find_last_of('/') + 1);
        if (name.ends_with(".prx") && name != "libaps5mac.prx") result.push_back(name);
    });
    return result;
}

std::unordered_map<std::string, void*> HostSymbols(const mach_header* header) {
    const segment_command_64* text = nullptr;
    const segment_command_64* linkedit = nullptr;
    const symtab_command* table = nullptr;
    VisitCommands(header, [&](const load_command* command) {
        if (command->cmd == LC_SYMTAB) table = reinterpret_cast<const symtab_command*>(command);
        if (command->cmd != LC_SEGMENT_64) return;
        const auto* segment = reinterpret_cast<const segment_command_64*>(command);
        if (std::strcmp(segment->segname, SEG_TEXT) == 0) text = segment;
        if (std::strcmp(segment->segname, SEG_LINKEDIT) == 0) linkedit = segment;
    });
    if (text == nullptr || linkedit == nullptr || table == nullptr) throw std::runtime_error("library has no symbol table");
    const auto slide = reinterpret_cast<std::uintptr_t>(header) - text->vmaddr;
    const auto file = slide + linkedit->vmaddr - linkedit->fileoff;
    const auto* symbols = reinterpret_cast<const nlist_64*>(file + table->symoff);
    const auto* strings = reinterpret_cast<const char*>(file + table->stroff);
    std::unordered_map<std::string, void*> result;
    for (std::uint32_t index = 0; index < table->nsyms; ++index) {
        const auto& symbol = symbols[index];
        if ((symbol.n_type & N_STAB) != 0 || (symbol.n_type & N_PEXT) != 0 || (symbol.n_type & N_EXT) == 0 || (symbol.n_type & N_TYPE) != N_SECT) continue;
        const char* name = strings + symbol.n_un.n_strx;
        if (name[0] != '_') continue;
        result.emplace(name + 1, reinterpret_cast<void*>(slide + symbol.n_value));
    }
    return result;
}

std::unordered_map<std::string, void*> GuestNames(const std::unordered_map<std::string, void*>& symbols, const std::string& library, const std::unordered_set<std::string>& excluded) {
    std::vector<std::string> names;
    names.reserve(symbols.size());
    for (const auto& [name, address] : symbols) names.push_back(name);
    std::unordered_map<std::string, void*> result;
    result.reserve(symbols.size());
    for (const auto& [name, resolved] : Nid::ResolveNids(names, library, excluded)) result.emplace(resolved, symbols.at(name));
    return result;
}

}
