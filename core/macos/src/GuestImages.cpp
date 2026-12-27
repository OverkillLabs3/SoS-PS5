#include "GuestImages.hpp"
#include "Aps5Mac.hpp"
#include "HostExports.hpp"
#include <nid/ExportExclusions.hpp>
#include <link.h>
#include <mach-o/dyld.h>
#include <crt_externs.h>
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

// The guest's executable and modules stay the ELF files core/relinker writes for Linux, and this is their ld.so. The
// rules for the order of the libraries and for the scope of a name are those of glibc, because the relinked files are
// arranged for them (tools/sos_linux/neededorder.py, twinscope.py).

namespace Aps5Mac {
namespace {

struct ElfHeader {
    std::uint8_t ident[16];
    std::uint16_t type, machine;
    std::uint32_t version;
    std::uint64_t entry, programOffset, sectionOffset;
    std::uint32_t flags;
    std::uint16_t headerBytes, programBytes, programCount, sectionBytes, sectionCount, sectionNames;
};
struct ElfSection {
    std::uint32_t name, type;
    std::uint64_t flags, address, offset, bytes;
    std::uint32_t link, info;
    std::uint64_t alignment, entryBytes;
};
struct ElfDynamic { std::int64_t tag; std::uint64_t value; };
struct ElfSymbol { std::uint32_t name; std::uint8_t info, other; std::uint16_t section; std::uint64_t value, bytes; };
struct ElfRela { std::uint64_t offset, info; std::int64_t addend; };

constexpr std::uint32_t SegmentDynamic = 2, SegmentTls = 7;
constexpr std::uint32_t SectionDynamicSymbols = 11;
enum DynamicTag : std::int64_t { Needed = 1, PltRelaBytes = 2, Hash = 4, Strings = 5, Symbols = 6, Rela = 7, RelaBytes = 8, Init = 12, Fini = 13, PltRela = 23, InitArray = 25, FiniArray = 26, InitArrayBytes = 27, FiniArrayBytes = 28 };
enum Relocation : std::uint32_t { None = 0, Absolute64 = 1, Relative32 = 2, GlobalData = 6, JumpSlot = 7, Relative = 8, TlsModule = 16, TlsOffset = 17, TlsPosition = 18 };

constexpr std::size_t PageBytes = 0x4000;
constexpr std::size_t ThreadControlBytes = 0x1000;
constexpr std::size_t ThreadSurplusBytes = 0x4000;

struct Image {
    std::string path;
    std::string shortName;
    bool host = false;
    bool global = false;
    bool initialised = false;
    unsigned references = 0;
    std::vector<Image*> dependencies;
    std::unordered_map<std::string, void*> exports;

    // host
    void* handle = nullptr;

    // guest
    std::uintptr_t base = 0;
    std::size_t bytes = 0;
    std::vector<Elf64_Phdr> headers;
    std::vector<std::string> needed;
    const ElfSymbol* symbols = nullptr;
    std::size_t symbolCount = 0;
    const char* strings = nullptr;
    const ElfRela* rela = nullptr;
    std::size_t relaCount = 0;
    const ElfRela* pltRela = nullptr;
    std::size_t pltRelaCount = 0;
    std::uintptr_t entry = 0, init = 0, fini = 0, initArray = 0, finiArray = 0;
    std::size_t initArrayCount = 0, finiArrayCount = 0;
    std::unordered_map<std::string, const ElfSymbol*> tlsExports;

    // thread data
    std::size_t tlsModule = 0;
    std::uintptr_t tlsTemplate = 0;
    std::size_t tlsFileBytes = 0, tlsBytes = 0, tlsAlignment = 1;
    std::size_t tlsOffset = 0;  // distance below the thread pointer, 0 when allocated per thread on first use
};

struct ThreadBlock {
    void* storage = nullptr;
    std::vector<void*> dynamic;
    int destructorPass = 0;
};

std::recursive_mutex loaderLock;
std::vector<std::unique_ptr<Image>> images;
std::vector<Image*> globalScope;
Image* mainImage = nullptr;
std::string guestExecutable;
int guestArgumentCount = 0;
std::vector<char*> guestArguments;
thread_local std::string lastError;
std::unordered_set<std::string> libcExclusions;

pthread_key_t threadKey = 0;
std::atomic<bool> threadLayoutReady{false};
std::size_t staticTlsBytes = 0;
std::vector<Image*> tlsImages;  // index is the module number less one

std::map<std::string, void*> stubs;
std::atomic<unsigned> stubReports{0};

bool Trace() {
    static const bool enabled = std::getenv("APS5_TRACE_LOADER") != nullptr;
    return enabled;
}

std::size_t AlignUp(std::size_t value, std::size_t alignment) { return (value + alignment - 1) & ~(alignment - 1); }

// --- imports nobody provides ---

extern "C" void Aps5MacReportStub(const char* name) {
    if (stubReports.fetch_add(1, std::memory_order_relaxed) < 24) std::fprintf(stderr, "[sos-stub] unimplemented NID import called: %s\n", name);
}

void* StubFor(const std::string& name) {
    if (const auto found = stubs.find(name); found != stubs.end()) return found->second;
    static std::uint8_t* cursor = nullptr;
    static std::size_t left = 0;
    constexpr std::size_t StubBytes = 48;
    if (left < StubBytes) {
        left = 0x10000;
        cursor = static_cast<std::uint8_t*>(::mmap(nullptr, left, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
        if (cursor == MAP_FAILED) throw std::runtime_error("cannot map memory for import stubs");
    }
    const char* text = ::strdup(name.c_str());
    const auto report = reinterpret_cast<std::uint64_t>(&Aps5MacReportStub);
    std::uint8_t* at = cursor;
    const auto put = [&](std::initializer_list<int> values) { for (const int value : values) *at++ = static_cast<std::uint8_t>(value); };
    const auto put64 = [&](std::uint64_t value) { std::memcpy(at, &value, 8); at += 8; };
    put({0x55, 0x48, 0x89, 0xe5, 0x48, 0x83, 0xe4, 0xf0});              // push rbp; mov rbp, rsp; and rsp, -16
    put({0x48, 0xbf}); put64(reinterpret_cast<std::uint64_t>(text));     // mov rdi, name
    put({0x48, 0xb8}); put64(report);                                    // mov rax, report
    put({0xff, 0xd0, 0x31, 0xc0, 0xc9, 0xc3});                           // call rax; xor eax, eax; leave; ret
    void* result = cursor;
    cursor += StubBytes;
    left -= StubBytes;
    stubs.emplace(name, result);
    return result;
}

// --- thread data ---

void ReleaseThreadBlock(void* pointer);

struct ThreadControl {
    void* self;
    ThreadBlock* block;
};

ThreadControl* CurrentControl() { return static_cast<ThreadControl*>(pthread_getspecific(threadKey)); }

ThreadControl* CreateThreadControl() {
    auto block = std::make_unique<ThreadBlock>();
    const std::size_t total = staticTlsBytes + ThreadControlBytes;
    if (::posix_memalign(&block->storage, PageBytes, AlignUp(total, PageBytes)) != 0) throw std::runtime_error("cannot allocate guest thread data");
    std::memset(block->storage, 0, AlignUp(total, PageBytes));
    // The storage starts on a page and staticTlsBytes is a multiple of every alignment, so the thread pointer is too.
    auto* pointer = static_cast<std::uint8_t*>(block->storage) + staticTlsBytes;
    for (const Image* image : tlsImages) {
        if (image->tlsOffset != 0) std::memcpy(pointer - image->tlsOffset, reinterpret_cast<const void*>(image->tlsTemplate), image->tlsFileBytes);
    }
    auto* control = reinterpret_cast<ThreadControl*>(pointer);
    control->self = control;
    control->block = block.release();
    pthread_setspecific(threadKey, control);
    return control;
}

void ReleaseThreadBlock(void* pointer) {
    auto* control = static_cast<ThreadControl*>(pointer);
    // Destructors of other keys and of thread_local objects can still reach guest code: go in the last round.
    if (++control->block->destructorPass < PTHREAD_DESTRUCTOR_ITERATIONS) {
        pthread_setspecific(threadKey, pointer);
        return;
    }
    for (void* data : control->block->dynamic) std::free(data);
    void* storage = control->block->storage;
    delete control->block;
    std::free(storage);
}

struct TlsIndex { std::uint64_t module, offset; };

void* GuestTlsAddress(const TlsIndex* index) {
    auto* control = CurrentControl();
    if (control == nullptr) control = CreateThreadControl();
    const Image* image;
    if (index->module == 0 || index->module > tlsImages.size()) {
        std::fprintf(stderr, "[mac] thread data of unknown module %llu\n", static_cast<unsigned long long>(index->module));
        std::abort();
    }
    image = tlsImages[index->module - 1];
    if (image->tlsOffset != 0) return reinterpret_cast<std::uint8_t*>(control) - image->tlsOffset + index->offset;
    auto& dynamic = control->block->dynamic;
    if (dynamic.size() < index->module) dynamic.resize(index->module, nullptr);
    void*& data = dynamic[index->module - 1];
    if (data == nullptr) {
        if (::posix_memalign(&data, std::max<std::size_t>(image->tlsAlignment, 16), std::max<std::size_t>(image->tlsBytes, 16)) != 0) std::abort();
        std::memset(data, 0, image->tlsBytes);
        std::memcpy(data, reinterpret_cast<const void*>(image->tlsTemplate), image->tlsFileBytes);
    }
    return static_cast<std::uint8_t*>(data) + index->offset;
}

// GS belongs to macOS and FS cannot be set, so the guest's `mov reg, fs:[0]` becomes `mov reg, gs:[8 * key]`: the
// slot of a pthread key, which holds the thread pointer. Both forms have the same length.
void RewriteThreadPointerLoads(Image& image) {
    std::size_t rewritten = 0;
    for (const auto& header : image.headers) {
        if (header.p_type != PT_LOAD || (header.p_flags & PF_X) == 0) continue;
        auto* at = reinterpret_cast<std::uint8_t*>(image.base + header.p_vaddr);
        auto* end = at + header.p_filesz;
        while (end - at >= 9 && (at = static_cast<std::uint8_t*>(std::memchr(at, 0x64, end - at - 8))) != nullptr) {
            const std::uint32_t slot = static_cast<std::uint32_t>(threadKey) * 8;
            static constexpr std::uint8_t zero[4] = {};
            if ((at[1] == 0x48 || at[1] == 0x4c) && at[2] == 0x8b && (at[3] & 0xc7) == 0x04 && at[4] == 0x25 && std::memcmp(at + 5, zero, 4) == 0) {
                at[0] = 0x65;
                std::memcpy(at + 5, &slot, 4);
                ++rewritten;
                at += 9;
            } else {
                ++at;
            }
        }
    }
    if (rewritten != 0 || Trace()) std::fprintf(stderr, "[mac] %s: %zu thread pointer loads rewritten\n", image.shortName.c_str(), rewritten);
}

// --- mapping ---

Image* FindByPath(const std::string& path) {
    for (const auto& image : images) if (image->path == path) return image.get();
    return nullptr;
}

std::vector<std::uint8_t> ReadFile(const std::string& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) throw std::runtime_error("cannot open " + path);
    std::vector<std::uint8_t> data(static_cast<std::size_t>(input.tellg()));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()))) throw std::runtime_error("cannot read " + path);
    return data;
}

void MapGuest(Image& image) {
    const auto file = ReadFile(image.path);
    ElfHeader header;
    if (file.size() < sizeof(header)) throw std::runtime_error(image.path + " is too short");
    std::memcpy(&header, file.data(), sizeof(header));
    if (std::memcmp(header.ident, "\x7f" "ELF\x02\x01", 6) != 0 || header.machine != 62 || header.type != 3) throw std::runtime_error(image.path + " is not a relinked x86_64 ELF file");
    if (header.programBytes != sizeof(Elf64_Phdr) || header.programOffset + std::uint64_t{header.programCount} * sizeof(Elf64_Phdr) > file.size()) throw std::runtime_error(image.path + " has no valid program headers");
    image.headers.resize(header.programCount);
    std::memcpy(image.headers.data(), file.data() + header.programOffset, header.programCount * sizeof(Elf64_Phdr));
    std::uint64_t end = 0;
    for (const auto& segment : image.headers) {
        if (segment.p_type != PT_LOAD) continue;
        if (segment.p_offset > file.size() || segment.p_filesz > file.size() - segment.p_offset || segment.p_filesz > segment.p_memsz) throw std::runtime_error(image.path + " has a segment outside the file");
        end = std::max<std::uint64_t>(end, segment.p_vaddr + segment.p_memsz);
    }
    if (end == 0) throw std::runtime_error(image.path + " has no loadable segment");
    image.bytes = AlignUp(end, PageBytes);
    void* memory = ::mmap(nullptr, image.bytes + PageBytes, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (memory == MAP_FAILED) throw std::runtime_error("cannot reserve memory for " + image.path);
    image.base = AlignUp(reinterpret_cast<std::uintptr_t>(memory), PageBytes);
    for (const auto& segment : image.headers) {
        if (segment.p_type != PT_LOAD || segment.p_memsz == 0) continue;
        const auto first = (image.base + segment.p_vaddr) & ~std::uintptr_t{0xfff};
        const auto last = AlignUp(image.base + segment.p_vaddr + segment.p_memsz, 0x1000);
        if (::mprotect(reinterpret_cast<void*>(first), last - first, PROT_READ | PROT_WRITE) != 0) throw std::runtime_error("cannot make " + image.path + " writable");
        std::memcpy(reinterpret_cast<void*>(image.base + segment.p_vaddr), file.data() + segment.p_offset, segment.p_filesz);
    }
    if (header.entry != 0) image.entry = image.base + header.entry;

    const Elf64_Phdr* dynamic = nullptr;
    for (const auto& segment : image.headers) {
        if (segment.p_type == SegmentDynamic) dynamic = &segment;
        if (segment.p_type == SegmentTls && segment.p_memsz != 0) {
            image.tlsTemplate = image.base + segment.p_vaddr;
            image.tlsFileBytes = segment.p_filesz;
            image.tlsBytes = segment.p_memsz;
            image.tlsAlignment = std::max<std::size_t>(segment.p_align, 1);
        }
    }
    if (dynamic == nullptr) throw std::runtime_error(image.path + " has no dynamic segment");
    // By file offset: the address of a module's dynamic segment can lie outside every loaded range.
    if (dynamic->p_offset > file.size() || dynamic->p_filesz > file.size() - dynamic->p_offset) throw std::runtime_error(image.path + " has a dynamic segment outside the file");
    std::uint64_t hash = 0;
    std::vector<std::uint64_t> neededOffsets;
    for (std::size_t at = 0; at + sizeof(ElfDynamic) <= dynamic->p_filesz; at += sizeof(ElfDynamic)) {
        ElfDynamic entry;
        std::memcpy(&entry, file.data() + dynamic->p_offset + at, sizeof(entry));
        if (entry.tag == 0) break;
        const auto address = image.base + entry.value;
        switch (entry.tag) {
        case Needed: neededOffsets.push_back(entry.value); break;
        case Hash: hash = address; break;
        case Strings: image.strings = reinterpret_cast<const char*>(address); break;
        case Symbols: image.symbols = reinterpret_cast<const ElfSymbol*>(address); break;
        case Rela: image.rela = reinterpret_cast<const ElfRela*>(address); break;
        case RelaBytes: image.relaCount = entry.value / sizeof(ElfRela); break;
        case PltRela: image.pltRela = reinterpret_cast<const ElfRela*>(address); break;
        case PltRelaBytes: image.pltRelaCount = entry.value / sizeof(ElfRela); break;
        case Init: image.init = address; break;
        case Fini: image.fini = address; break;
        case InitArray: image.initArray = address; break;
        case InitArrayBytes: image.initArrayCount = entry.value / 8; break;
        case FiniArray: image.finiArray = address; break;
        case FiniArrayBytes: image.finiArrayCount = entry.value / 8; break;
        default: break;
        }
    }
    if (image.strings == nullptr || image.symbols == nullptr) throw std::runtime_error(image.path + " has no symbol table");
    for (const auto offset : neededOffsets) image.needed.emplace_back(image.strings + offset);
    if (header.sectionOffset != 0 && header.sectionBytes == sizeof(ElfSection)) {
        for (std::uint16_t index = 0; index < header.sectionCount; ++index) {
            const auto offset = header.sectionOffset + std::uint64_t{index} * sizeof(ElfSection);
            if (offset + sizeof(ElfSection) > file.size()) break;
            ElfSection section;
            std::memcpy(&section, file.data() + offset, sizeof(section));
            if (section.type == SectionDynamicSymbols) image.symbolCount = section.bytes / sizeof(ElfSymbol);
        }
    }
    if (image.symbolCount == 0 && hash != 0) image.symbolCount = reinterpret_cast<const std::uint32_t*>(hash)[1];
    if (image.symbolCount == 0) throw std::runtime_error(image.path + " does not tell the size of its symbol table");
    for (std::size_t index = 1; index < image.symbolCount; ++index) {
        const auto& symbol = image.symbols[index];
        if (symbol.section == 0 || (symbol.info >> 4) == 0) continue;
        const char* name = image.strings + symbol.name;
        if (*name == '\0') continue;
        if ((symbol.info & 15) == 6) image.tlsExports.emplace(name, &symbol);
        else image.exports.emplace(name, reinterpret_cast<void*>(image.base + symbol.value));
    }
    if (image.tlsBytes != 0) {
        tlsImages.push_back(&image);
        image.tlsModule = tlsImages.size();
    }
}

void LoadHost(Image& image) {
    image.handle = ::dlopen(image.path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (image.handle == nullptr) throw std::runtime_error(::dlerror());
    // Any symbol of the library leads to its header; the export table is read from the image itself.
    const mach_header* header = nullptr;
    std::error_code ignored;
    for (std::uint32_t index = _dyld_image_count(); index-- > 0 && header == nullptr;) {
        const char* name = _dyld_get_image_name(index);
        if (name != nullptr && (image.path == name || std::filesystem::equivalent(image.path, name, ignored))) header = _dyld_get_image_header(index);
    }
    if (header == nullptr) throw std::runtime_error("cannot find the loaded image of " + image.path);
    const auto symbols = HostSymbols(header);
    const auto library = image.shortName.substr(0, image.shortName.find(".prx"));
    if (library == "libc") {
        for (const auto& [name, address] : symbols) libcExclusions.insert(Nid::NormalizeExportName(name));
        image.exports = GuestNames(symbols, library, {});
    } else {
        image.exports = GuestNames(symbols, library, libcExclusions);
    }
    image.needed = HostDependencies(header);
}

std::string LibraryDirectory() { return std::filesystem::path(guestExecutable).parent_path() / "libs"; }

bool IsElf(const std::string& path) {
    std::ifstream input(path, std::ios::binary);
    char magic[4] = {};
    return input.read(magic, 4) && std::memcmp(magic, "\x7f" "ELF", 4) == 0;
}

std::string LocateNeeded(const Image& from, const std::string& name) {
    static const std::string origin = "$ORIGIN/";
    std::filesystem::path path;
    if (name.starts_with(origin)) path = std::filesystem::path(from.path).parent_path() / name.substr(origin.size());
    else if (name.find('/') != std::string::npos) path = name;
    else path = std::filesystem::path(LibraryDirectory()) / name;
    std::error_code error;
    const auto resolved = std::filesystem::canonical(path, error);
    if (error) throw std::runtime_error(name + ", needed by " + from.shortName + ", was not found");
    return resolved.string();
}

Image& Create(const std::string& path) {
    auto created = std::make_unique<Image>();
    created->path = path;
    created->shortName = std::filesystem::path(path).filename().string();
    auto& image = *created;
    images.push_back(std::move(created));
    image.host = !IsElf(path);
    if (image.host) LoadHost(image);
    else MapGuest(image);
    if (Trace()) std::fprintf(stderr, "[mac] loaded %s at 0x%llx, %zu exports\n", image.shortName.c_str(), static_cast<unsigned long long>(image.base), image.exports.size());
    return image;
}

// Breadth first, each image once: the order in which names are looked up.
std::vector<Image*> LoadTree(Image& root) {
    std::vector<Image*> order{&root};
    for (std::size_t index = 0; index < order.size(); ++index) {
        Image& current = *order[index];
        if (current.dependencies.empty()) {
            for (const auto& name : current.needed) {
                if (name == "ld-linux-x86-64.so.2") continue;
                const auto path = LocateNeeded(current, name);
                Image* found = FindByPath(path);
                if (found == nullptr) found = &Create(path);
                if (std::find(current.dependencies.begin(), current.dependencies.end(), found) == current.dependencies.end()) current.dependencies.push_back(found);
            }
        }
        for (Image* dependency : current.dependencies) if (std::find(order.begin(), order.end(), dependency) == order.end()) order.push_back(dependency);
    }
    return order;
}

// --- relocation ---

struct Found { void* address = nullptr; Image* image = nullptr; const ElfSymbol* tls = nullptr; };

Found Lookup(const std::vector<Image*>& scope, const std::string& name) {
    for (Image* image : scope) {
        if (const auto found = image->exports.find(name); found != image->exports.end()) return {found->second, image, nullptr};
        if (const auto found = image->tlsExports.find(name); found != image->tlsExports.end()) return {nullptr, image, found->second};
    }
    return {};
}

void Relocate(Image& image, const std::vector<Image*>& localScope) {
    std::size_t missing = 0;
    const auto resolve = [&](std::uint32_t index) -> Found {
        const auto& symbol = image.symbols[index];
        const std::string name = image.strings + symbol.name;
        if ((symbol.info >> 4) == 0) return {reinterpret_cast<void*>(image.base + symbol.value), &image, (symbol.info & 15) == 6 ? &symbol : nullptr};
        if (name == "__tls_get_addr") return {reinterpret_cast<void*>(&GuestTlsAddress), &image, nullptr};
        if (auto found = Lookup(globalScope, name); found.image != nullptr) return found;
        if (auto found = Lookup(localScope, name); found.image != nullptr) return found;
        if ((symbol.info >> 4) == 2) return {nullptr, &image, nullptr};
        ++missing;
        if (Trace()) std::fprintf(stderr, "[mac] %s: nobody provides %s\n", image.shortName.c_str(), name.c_str());
        return {StubFor(name), &image, nullptr};
    };
    std::map<std::uint32_t, Found> cache;
    const auto symbolOf = [&](std::uint32_t index) -> const Found& {
        auto found = cache.find(index);
        if (found == cache.end()) found = cache.emplace(index, resolve(index)).first;
        return found->second;
    };
    const auto apply = [&](const ElfRela* table, std::size_t count) {
        for (std::size_t entry = 0; entry < count; ++entry) {
            const auto& rela = table[entry];
            const auto type = static_cast<std::uint32_t>(rela.info);
            const auto index = static_cast<std::uint32_t>(rela.info >> 32);
            if (type == None) continue;
            if (rela.offset > image.bytes - 8) throw std::runtime_error(image.shortName + ": relocation outside the image");
            auto* target = reinterpret_cast<std::uint8_t*>(image.base + rela.offset);
            std::uint64_t value = 0;
            switch (type) {
            case Relative: value = image.base + static_cast<std::uint64_t>(rela.addend); break;
            case Absolute64: value = reinterpret_cast<std::uint64_t>(symbolOf(index).address) + static_cast<std::uint64_t>(rela.addend); break;
            case GlobalData:
            case JumpSlot: value = reinterpret_cast<std::uint64_t>(symbolOf(index).address); break;
            case TlsModule: value = index == 0 ? image.tlsModule : symbolOf(index).image->tlsModule; break;
            case TlsOffset: value = (index == 0 || symbolOf(index).tls == nullptr ? 0 : symbolOf(index).tls->value) + static_cast<std::uint64_t>(rela.addend); break;
            case TlsPosition: {
                const Image* owner = index == 0 ? &image : symbolOf(index).image;
                if (owner->tlsOffset == 0) throw std::runtime_error(image.shortName + ": static thread data in a module loaded late");
                value = (index == 0 || symbolOf(index).tls == nullptr ? 0 : symbolOf(index).tls->value) + static_cast<std::uint64_t>(rela.addend) - owner->tlsOffset;
                break;
            }
            default: throw std::runtime_error(image.shortName + ": unsupported relocation type " + std::to_string(type));
            }
            std::memcpy(target, &value, sizeof(value));
        }
    };
    apply(image.rela, image.relaCount);
    apply(image.pltRela, image.pltRelaCount);
    if (missing != 0) std::fprintf(stderr, "[mac] %s: %zu imports nobody provides, they report and return 0\n", image.shortName.c_str(), missing);
    RewriteThreadPointerLoads(image);
}

void Protect(Image& image) {
    for (const auto& segment : image.headers) {
        if (segment.p_type != PT_LOAD || segment.p_memsz == 0) continue;
        const auto first = (image.base + segment.p_vaddr) & ~std::uintptr_t{0xfff};
        const auto last = AlignUp(image.base + segment.p_vaddr + segment.p_memsz, 0x1000);
        const int protection = ((segment.p_flags & PF_R) ? PROT_READ : 0) | ((segment.p_flags & PF_W) ? PROT_WRITE : 0) | ((segment.p_flags & PF_X) ? PROT_READ | PROT_EXEC : 0);
        if (::mprotect(reinterpret_cast<void*>(first), last - first, protection) != 0) throw std::runtime_error("cannot protect " + image.path + ": " + std::strerror(errno));
    }
}

// Dependencies first, as ld.so does.
void Initialise(Image& image, std::vector<Image*>& visiting) {
    if (image.initialised || std::find(visiting.begin(), visiting.end(), &image) != visiting.end()) return;
    visiting.push_back(&image);
    for (Image* dependency : image.dependencies) Initialise(*dependency, visiting);
    if (image.initialised) return;
    image.initialised = true;
    if (image.host || &image == mainImage) return;
    if (Trace()) std::fprintf(stderr, "[mac] init %s\n", image.shortName.c_str());
    if (image.init != 0) reinterpret_cast<void (*)(int, char**, char**)>(image.init)(guestArgumentCount, guestArguments.data(), nullptr);
    for (std::size_t index = 0; index < image.initArrayCount; ++index) {
        const auto function = reinterpret_cast<const std::uintptr_t*>(image.initArray)[index];
        if (function != 0) reinterpret_cast<void (*)(int, char**, char**)>(function)(guestArgumentCount, guestArguments.data(), nullptr);
    }
}

const Image* ImageOf(std::uintptr_t address) {
    // Read by the crash report as well, so without the lock; images are only ever added.
    for (const auto& image : images) if (!image->host && address >= image->base && address - image->base < image->bytes) return image.get();
    return nullptr;
}

void* SymbolIn(const std::vector<Image*>& scope, const char* name) { return Lookup(scope, name).address; }

std::vector<Image*> LocalScope(Image& root) {
    std::vector<Image*> order{&root};
    for (std::size_t index = 0; index < order.size(); ++index)
        for (Image* dependency : order[index]->dependencies) if (std::find(order.begin(), order.end(), dependency) == order.end()) order.push_back(dependency);
    return order;
}

}

namespace {

bool guestLoaded = false;
// Constructors of the libraries add to it, so it has to be there before theirs run.
std::vector<void (*)()>& WhenLoaded() {
    static std::vector<void (*)()> functions;
    return functions;
}

}

void LoadGuest(const std::string& path, int argumentCount, char** arguments) {
    std::lock_guard lock(loaderLock);
    images.reserve(1024);
    guestExecutable = std::filesystem::canonical(path).string();
    guestArgumentCount = argumentCount;
    guestArguments.assign(arguments, arguments + argumentCount);
    guestArguments.push_back(nullptr);
    if (const int error = pthread_key_create(&threadKey, &ReleaseThreadBlock); error != 0) throw std::runtime_error("cannot create the thread data key");
    // The exclusions of the other libraries come from libc, so it is always the first.
    Create(std::filesystem::canonical(std::filesystem::path(LibraryDirectory()) / "libc.prx").string());
    mainImage = &Create(guestExecutable);
    globalScope = LoadTree(*mainImage);
    for (Image* image : globalScope) image->global = true;
    std::size_t alignment = 64;
    for (Image* image : tlsImages) alignment = std::max(alignment, image->tlsAlignment);
    std::size_t offset = 0;
    // The executable is the first and sits right below the thread pointer, where its code expects it.
    std::vector<Image*> order = tlsImages;
    std::stable_partition(order.begin(), order.end(), [](const Image* image) { return image == mainImage; });
    for (Image* image : order) {
        offset = AlignUp(offset + image->tlsBytes, std::max<std::size_t>(image->tlsAlignment, 1));
        image->tlsOffset = offset;
    }
    staticTlsBytes = AlignUp(offset + ThreadSurplusBytes, std::max<std::size_t>(alignment, PageBytes));
    for (Image* image : globalScope) if (!image->host) Relocate(*image, globalScope);
    for (Image* image : globalScope) if (!image->host) Protect(*image);
    threadLayoutReady.store(true, std::memory_order_release);
    Aps5MacVulkanLibrary();  // sets the environment while there is one thread
    guestLoaded = true;
    for (auto* function : WhenLoaded()) function();
    std::fprintf(stderr, "[mac] loaded %zu images, main image at 0x%llx, thread key %lu\n", images.size(), static_cast<unsigned long long>(mainImage->base), static_cast<unsigned long>(threadKey));
}

void EnterGuest() {
    PrepareGuestThread();
    {
        std::vector<Image*> visiting;
        Initialise(*mainImage, visiting);
    }
    // The entry code was written for the state Linux starts a process in: the argument count on top of the stack, then
    // the arguments, the environment and the auxiliary vector.
    std::vector<std::uint64_t> stack;
    stack.push_back(static_cast<std::uint64_t>(guestArgumentCount));
    for (int index = 0; index < guestArgumentCount; ++index) stack.push_back(reinterpret_cast<std::uint64_t>(guestArguments[index]));
    stack.push_back(0);
    for (char** entry = *_NSGetEnviron(); *entry != nullptr; ++entry) stack.push_back(reinterpret_cast<std::uint64_t>(*entry));
    stack.push_back(0);
    stack.push_back(0);
    stack.push_back(0);
    if (stack.size() % 2 != 0) stack.push_back(0);
    const std::size_t bytes = stack.size() * 8;
    std::fprintf(stderr, "[mac] entering the guest at %s\n", DescribeAddress(mainImage->entry).c_str());
    asm volatile(
        "subq %[bytes], %%rsp\n"
        "andq $-16, %%rsp\n"
        "movq %%rsp, %%rdi\n"
        "movq %[bytes], %%rcx\n"
        "cld\n"
        "rep movsb\n"
        "xorl %%edx, %%edx\n"
        "xorl %%ebp, %%ebp\n"
        "jmpq *%[entry]\n"
        :
        : [bytes] "a"(bytes), "S"(stack.data()), [entry] "b"(mainImage->entry)
        : "memory", "rdi", "rcx", "rdx");
    __builtin_unreachable();
}

void PrepareGuestThread() {
    if (threadLayoutReady.load(std::memory_order_acquire) && CurrentControl() == nullptr) CreateThreadControl();
}

std::string DescribeAddress(std::uintptr_t address) {
    char text[512];
    if (const Image* image = ImageOf(address)) {
        std::snprintf(text, sizeof(text), "%s+0x%llx", image->shortName.c_str(), static_cast<unsigned long long>(address - image->base));
        return text;
    }
    Dl_info info{};
    if (::dladdr(reinterpret_cast<const void*>(address), &info) == 0 || info.dli_fname == nullptr) return "?";
    const char* slash = std::strrchr(info.dli_fname, '/');
    std::snprintf(text, sizeof(text), "%s+0x%llx %s+0x%llx", slash ? slash + 1 : info.dli_fname, static_cast<unsigned long long>(address - reinterpret_cast<std::uintptr_t>(info.dli_fbase)),
        info.dli_sname ? info.dli_sname : "?", static_cast<unsigned long long>(address - reinterpret_cast<std::uintptr_t>(info.dli_saddr)));
    return text;
}

extern "C" {

const char* Aps5MacGuestExecutable() { return guestExecutable.c_str(); }

const char* Aps5MacVulkanLibrary() {
    static const std::string library = [] {
        const auto directory = std::filesystem::path(guestExecutable).parent_path() / "vulkan";
        const auto driver = directory / "MoltenVK_icd.json";
        std::error_code error;
        if (std::filesystem::exists(driver, error)) ::setenv("VK_DRIVER_FILES", driver.c_str(), 0);
        // MoltenVK writes the Metal commands at the submit. On a thread of its own the queue worker, the busiest thread of
        // all, goes on with the next draws meanwhile.
        ::setenv("MVK_CONFIG_SYNCHRONOUS_QUEUE_SUBMITS", "0", 0);
        if (const char* chosen = std::getenv("SDL_VULKAN_LIBRARY")) return std::string(chosen);
        const auto own = directory / "libvulkan.1.dylib";
        const std::string found = std::filesystem::exists(own, error) ? own.string() : "libvulkan.1.dylib";
        ::setenv("SDL_VULKAN_LIBRARY", found.c_str(), 1);
        return found;
    }();
    return library.c_str();
}

void Aps5MacGuestArguments(int* count, char*** values) {
    *count = guestArgumentCount;
    *values = guestArguments.data();
}

const char* Aps5MacGuestError() { return lastError.c_str(); }

std::uintptr_t Aps5MacGuestModule(const char* name, std::size_t* bytes) {
    std::lock_guard lock(loaderLock);
    for (const auto& image : images) {
        if (image->host || image->shortName != name) continue;
        if (bytes != nullptr) *bytes = image->bytes;
        return image->base;
    }
    return 0;
}

void Aps5MacWhenGuestLoaded(void (*function)()) {
    if (guestLoaded) function();
    else WhenLoaded().push_back(function);
}

void* Aps5MacSharedBlock() {
    alignas(16) static unsigned char block[64];
    return block;
}

void* Aps5MacOpenGuest(const char* path, bool global) {
    std::lock_guard lock(loaderLock);
    try {
        std::error_code error;
        auto resolved = std::filesystem::canonical(path, error).string();
        if (error) throw std::runtime_error(std::string(path) + ": cannot open shared object file: No such file or directory");
        Image* image = FindByPath(resolved);
        if (image == nullptr) {
            const auto before = images.size();
            image = &Create(resolved);
            const auto scope = LoadTree(*image);
            for (std::size_t index = before; index < images.size(); ++index) if (!images[index]->host) Relocate(*images[index], scope);
            for (std::size_t index = before; index < images.size(); ++index) if (!images[index]->host) Protect(*images[index]);
        }
        ++image->references;
        if (global) for (Image* member : LocalScope(*image)) {
            if (!member->global) {
                member->global = true;
                globalScope.push_back(member);
            }
        }
        std::vector<Image*> visiting;
        Initialise(*image, visiting);
        return image;
    } catch (const std::exception& failure) {
        lastError = failure.what();
        return nullptr;
    }
}

void* Aps5MacGuestSymbol(void* image, const char* name) {
    std::lock_guard lock(loaderLock);
    return SymbolIn(LocalScope(*static_cast<Image*>(image)), name);
}

void* Aps5MacDefaultGuestSymbol(const char* name) {
    std::lock_guard lock(loaderLock);
    return SymbolIn(globalScope, name);
}

int Aps5MacCloseGuest(void* image) {
    // Images stay: the guest keeps pointers into modules it has closed, and the memory is needed again when it reopens
    // them. glibc keeps them as well once another module has bound to them.
    std::lock_guard lock(loaderLock);
    auto* closed = static_cast<Image*>(image);
    if (closed->references != 0) --closed->references;
    return 0;
}

const char* Aps5MacGuestImagePath(std::uintptr_t address) {
    const Image* image = ImageOf(address);
    return image != nullptr ? image->path.c_str() : nullptr;
}

int dl_iterate_phdr(int (*callback)(dl_phdr_info*, std::size_t, void*), void* data) {
    std::vector<const Image*> snapshot;
    {
        std::lock_guard lock(loaderLock);
        if (mainImage != nullptr) snapshot.push_back(mainImage);
        for (const auto& image : images) if (!image->host && image.get() != mainImage) snapshot.push_back(image.get());
    }
    int result = 0;
    for (const Image* image : snapshot) {
        dl_phdr_info info{};
        info.dlpi_addr = image->base;
        info.dlpi_name = image == mainImage ? "" : image->path.c_str();
        info.dlpi_phdr = image->headers.data();
        info.dlpi_phnum = static_cast<std::uint16_t>(image->headers.size());
        if ((result = callback(&info, sizeof(info), data)) != 0) break;
    }
    return result;
}

}

}
