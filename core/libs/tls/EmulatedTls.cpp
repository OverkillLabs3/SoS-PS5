// Faster thread_local for MinGW. GCC has no native thread_local on Windows and calls __emutls_get_address for every
// access. The one in libgcc goes through pthread_once and pthread_getspecific, about 14% of the draw thread's time in a
// fight. This one replaces it in the library it is linked into and finds the thread's table in a slot of the thread
// block. The control objects have the same layout. The values live longer: libgcc frees them before the C++ destructors
// of the thread run, which then work on freed memory; here they go when those are done.
// Variables of another library (std::call_once uses one of libstdc++) are left to libgcc, as that library does.
#if defined(__MINGW32__) && defined(__x86_64__)

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>

// The initialized data of this library, where its control objects are. From the linker, so valid in every constructor.
extern "C" char __data_start__[], __data_end__[];

namespace {

struct Control {  // libgcc's __emutls_object
    std::size_t size;
    std::size_t align;
    std::atomic<std::uintptr_t> index;  // from 1; 0 until the first use
    const void* initial;                // null: zeros
};

struct Table {
    std::uintptr_t size;
    void* values[];
};

constexpr DWORD DirectSlots = 64;  // those inside the thread block
constexpr unsigned long SlotsInThreadBlock = 0x1480;

SRWLOCK lock = SRWLOCK_INIT;
std::atomic<DWORD> slot{TLS_OUT_OF_INDEXES};
std::atomic<std::uintptr_t> controls{0};

Table* Current(DWORD index) {
    if (index < DirectSlots) return reinterpret_cast<Table*>(__readgsqword(SlotsInThreadBlock + index * 8));
    return index == TLS_OUT_OF_INDEXES ? nullptr : static_cast<Table*>(TlsGetValue(index));
}

void NTAPI ThreadEnds(void*, DWORD reason, void*) {
    if (reason != DLL_THREAD_DETACH) return;
    const DWORD index = slot.load(std::memory_order_relaxed);
    Table* table = Current(index);
    if (table == nullptr) return;
    TlsSetValue(index, nullptr);
    for (std::uintptr_t i = 0; i < table->size; ++i) {
        if (table->values[i] != nullptr) std::free(static_cast<void**>(table->values[i])[-1]);
    }
    std::free(table);
}

// The callbacks run in the order of the section names; the one that runs the C++ destructors is in .CRT$XLB.
__attribute__((section(".CRT$XLY"), used)) const PIMAGE_TLS_CALLBACK threadEnds = ThreadEnds;

__attribute__((noinline)) void* Foreign(void* control) {
    using Function = void* (*)(void*);
    static std::atomic<Function> original{nullptr};
    Function function = original.load(std::memory_order_relaxed);
    if (function == nullptr) {
        const DWORD error = GetLastError();
        const HMODULE library = GetModuleHandleW(L"libgcc_s_seh-1.dll");
        function = library == nullptr ? nullptr : reinterpret_cast<Function>(reinterpret_cast<void*>(GetProcAddress(library, "__emutls_get_address")));
        if (function == nullptr) std::abort();
        original.store(function, std::memory_order_relaxed);
        SetLastError(error);
    }
    return function(control);
}

__attribute__((noinline, cold)) void* Slow(Control* control) {
    const DWORD error = GetLastError();
    AcquireSRWLockExclusive(&lock);
    if (slot.load(std::memory_order_relaxed) == TLS_OUT_OF_INDEXES) {
        const DWORD index = TlsAlloc();
        if (index == TLS_OUT_OF_INDEXES) std::abort();
        slot.store(index, std::memory_order_release);
    }
    std::uintptr_t number = control->index.load(std::memory_order_relaxed);
    if (number == 0) {
        number = controls.load(std::memory_order_relaxed) + 1;
        controls.store(number, std::memory_order_relaxed);
        control->index.store(number, std::memory_order_release);
    }
    ReleaseSRWLockExclusive(&lock);

    const DWORD index = slot.load(std::memory_order_relaxed);
    Table* table = Current(index);
    if (table == nullptr || table->size < number) {
        const std::uintptr_t before = table == nullptr ? 0 : table->size, size = number + 32;
        auto* grown = static_cast<Table*>(std::realloc(table, sizeof(Table) + size * sizeof(void*)));
        if (grown == nullptr) std::abort();
        std::memset(grown->values + before, 0, (size - before) * sizeof(void*));
        grown->size = size;
        table = grown;
        if (!TlsSetValue(index, table)) std::abort();
    }
    void*& value = table->values[number - 1];
    if (value == nullptr) {
        const std::size_t align = control->align < alignof(void*) ? alignof(void*) : control->align;
        void* block = std::malloc(control->size + align + sizeof(void*));
        if (block == nullptr) std::abort();
        auto address = (reinterpret_cast<std::uintptr_t>(block) + sizeof(void*) + align - 1) & ~(align - 1);
        reinterpret_cast<void**>(address)[-1] = block;
        if (control->initial != nullptr) std::memcpy(reinterpret_cast<void*>(address), control->initial, control->size);
        else std::memset(reinterpret_cast<void*>(address), 0, control->size);
        value = reinterpret_cast<void*>(address);
    }
    SetLastError(error);
    return value;
}

}

extern "C" void* __emutls_get_address(void* object) {
    if (object < static_cast<void*>(__data_start__) || object >= static_cast<void*>(__data_end__)) [[unlikely]] return Foreign(object);
    auto* control = static_cast<Control*>(object);
    const std::uintptr_t number = control->index.load(std::memory_order_acquire);
    if (number != 0) [[likely]] {
        const Table* table = Current(slot.load(std::memory_order_relaxed));
        if (table != nullptr && number <= table->size) [[likely]] {
            void* value = table->values[number - 1];
            if (value != nullptr) [[likely]] return value;
        }
    }
    return Slow(control);
}

#endif
