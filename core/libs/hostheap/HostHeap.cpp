// A faster heap for the compatibility layer.
//
// The two render threads spent a sixth of their time in the allocator of Windows. mimalloc keeps blocks per thread
// and needs a fraction of that. Only the import tables of our own libraries are pointed at it: the game, its
// heap (libc.prx) and Windows itself keep theirs. A block is always given back to the heap it came from, so it does
// not matter which side of the line frees it.
//
// APS5_SYSTEM_HEAP=1 turns it off.

#include <windows.h>
#include <psapi.h>

#include <cstdlib>
#include <cstring>
#include <malloc.h>

#include "mimalloc.h"

namespace {

void* Allocate(std::size_t bytes) { return mi_malloc(bytes); }
void* AllocateZeroed(std::size_t count, std::size_t bytes) { return mi_calloc(count, bytes); }
void* AllocateAligned(std::size_t bytes, std::size_t alignment) { return mi_malloc_aligned(bytes, alignment); }

void Free(void* block) {
    if (block == nullptr) return;
    if (mi_is_in_heap_region(block)) mi_free(block);
    else std::free(block);
}
void FreeAligned(void* block) {
    if (block == nullptr) return;
    if (mi_is_in_heap_region(block)) mi_free(block);
    else _aligned_free(block);
}
void* Reallocate(void* block, std::size_t bytes) {
    return block == nullptr || mi_is_in_heap_region(block) ? mi_realloc(block, bytes) : std::realloc(block, bytes);
}
void* ReallocateAligned(void* block, std::size_t bytes, std::size_t alignment) {
    return block == nullptr || mi_is_in_heap_region(block) ? mi_realloc_aligned(block, bytes, alignment) : _aligned_realloc(block, bytes, alignment);
}

struct Replacement {
    const char* name;
    void* function;
    bool allocates;
};
const Replacement Replacements[] = {
    {"malloc", reinterpret_cast<void*>(&Allocate), true},
    {"calloc", reinterpret_cast<void*>(&AllocateZeroed), true},
    {"_aligned_malloc", reinterpret_cast<void*>(&AllocateAligned), true},
    {"free", reinterpret_cast<void*>(&Free), false},
    {"_aligned_free", reinterpret_cast<void*>(&FreeAligned), false},
    {"realloc", reinterpret_cast<void*>(&Reallocate), false},
    {"_aligned_realloc", reinterpret_cast<void*>(&ReallocateAligned), false},
};

void PatchImports(HMODULE module, bool allocations) {
    auto* const base = reinterpret_cast<unsigned char*>(module);
    const auto* const headers = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const auto& directory = headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (directory.VirtualAddress == 0) return;
    for (auto* import = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + directory.VirtualAddress); import->Name != 0; ++import) {
        const auto* library = reinterpret_cast<const char*>(base + import->Name);
        if (_strnicmp(library, "api-ms-win-crt-", 15) != 0 && _stricmp(library, "ucrtbase.dll") != 0) continue;
        if (import->OriginalFirstThunk == 0) continue;
        const auto* names = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + import->OriginalFirstThunk);
        auto* slots = reinterpret_cast<IMAGE_THUNK_DATA*>(base + import->FirstThunk);
        for (; names->u1.AddressOfData != 0; ++names, ++slots) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            const auto* name = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name;
            for (const auto& replacement : Replacements) {
                if (std::strcmp(reinterpret_cast<const char*>(name), replacement.name) != 0 || (replacement.allocates && !allocations)) continue;
                DWORD protection = 0;
                if (!VirtualProtect(&slots->u1.Function, sizeof(slots->u1.Function), PAGE_READWRITE, &protection)) break;
                slots->u1.Function = reinterpret_cast<ULONGLONG>(replacement.function);
                VirtualProtect(&slots->u1.Function, sizeof(slots->u1.Function), protection, &protection);
                break;
            }
        }
    }
}

// Runs before the code of the libraries that depend on this one. The loader has mapped them all by then.
__attribute__((constructor)) void Install() {
    char off[4] = {};
    if (GetEnvironmentVariableA("APS5_SYSTEM_HEAP", off, sizeof(off)) != 0 && off[0] == '1') return;
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&Install), &self);
    wchar_t own[MAX_PATH] = {};
    GetModuleFileNameW(self, own, MAX_PATH);
    const wchar_t* const slash = wcsrchr(own, L'\\');
    if (slash == nullptr) return;
    const auto folder = static_cast<std::size_t>(slash - own) + 1;
    HMODULE modules[1024];
    DWORD bytes = 0;
    if (!EnumProcessModules(GetCurrentProcess(), modules, sizeof(modules), &bytes)) return;
    for (DWORD i = 0; i < bytes / sizeof(HMODULE) && i < 1024; ++i) {
        wchar_t path[MAX_PATH] = {};
        GetModuleFileNameW(modules[i], path, MAX_PATH);
        if (modules[i] == self || _wcsnicmp(path, own, folder) != 0 || wcschr(path + folder, L'\\') != nullptr || wcsstr(path + folder, L".guest.") != nullptr) continue;
        PatchImports(modules[i], _wcsicmp(path + folder, L"libc.prx") != 0);
    }
}

}

// The libraries refer to this, so that the loader brings the heap in.
extern "C" __declspec(dllexport) int HostHeapVersion() { return mi_version(); }
