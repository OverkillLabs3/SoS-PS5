// A faster heap for the host's C++ code, as core/libs/hostheap is for Windows.
//
// The two render threads spent a quarter to a third of their time in the allocator of macOS. mimalloc keeps blocks per
// thread and needs a fraction of that. Replaced are the C++ operators of our own libraries; malloc and the guest's heap
// (libc.prx) stay.
//
// The C++ library of macOS keeps using its own operators, and blocks cross that line: a string that our code has made grow
// is freed inside libc++. So the heap is registered as a malloc zone. free() asks the zones whose block it has been given,
// finds this one and hands it over. The other way round a block that is not from here goes to free().
//
// APS5_SYSTEM_HEAP=1 turns it off.
#include <atomic>
#include <cstdlib>
#include <malloc/malloc.h>
#include <new>
#include <unistd.h>
#include "mimalloc.h"

namespace {

std::atomic<bool> ready{false};

std::size_t ZoneSize(malloc_zone_t*, const void* block) { return mi_is_in_heap_region(block) ? mi_usable_size(block) : 0; }
void* ZoneMalloc(malloc_zone_t*, std::size_t bytes) { return mi_malloc(bytes); }
void* ZoneCalloc(malloc_zone_t*, std::size_t count, std::size_t bytes) { return mi_calloc(count, bytes); }
void* ZoneValloc(malloc_zone_t*, std::size_t bytes) { return mi_malloc_aligned(bytes, static_cast<std::size_t>(::getpagesize())); }
void ZoneFree(malloc_zone_t*, void* block) { mi_free(block); }
void ZoneFreeSized(malloc_zone_t*, void* block, std::size_t) { mi_free(block); }
void* ZoneRealloc(malloc_zone_t*, void* block, std::size_t bytes) { return mi_realloc(block, bytes); }
void* ZoneMemalign(malloc_zone_t*, std::size_t alignment, std::size_t bytes) { return mi_malloc_aligned(bytes, alignment); }
void ZoneDestroy(malloc_zone_t*) {}

// For leaks, heap and the like, which see nothing of this zone.
kern_return_t NoBlocks(task_t, void*, unsigned, vm_address_t, memory_reader_t, vm_range_recorder_t) { return KERN_SUCCESS; }
std::size_t GoodSize(malloc_zone_t*, std::size_t bytes) { return mi_good_size(bytes); }
boolean_t Check(malloc_zone_t*) { return true; }
void Print(malloc_zone_t*, boolean_t) {}
void Log(malloc_zone_t*, void*) {}
void Lock(malloc_zone_t*) {}
void Statistics(malloc_zone_t*, malloc_statistics_t* statistics) { *statistics = {}; }
boolean_t Locked(malloc_zone_t*) { return false; }

__attribute__((constructor(101))) void Install() {
    if (const char* value = std::getenv("APS5_SYSTEM_HEAP"); value != nullptr && value[0] == '1') return;
    static malloc_introspection_t introspection{};
    introspection.enumerator = &NoBlocks;
    introspection.good_size = &GoodSize;
    introspection.check = &Check;
    introspection.print = &Print;
    introspection.log = &Log;
    introspection.force_lock = &Lock;
    introspection.force_unlock = &Lock;
    introspection.statistics = &Statistics;
    introspection.zone_locked = &Locked;
    introspection.reinit_lock = &Lock;
    static malloc_zone_t zone{};
    zone.size = &ZoneSize;
    zone.malloc = &ZoneMalloc;
    zone.calloc = &ZoneCalloc;
    zone.valloc = &ZoneValloc;
    zone.free = &ZoneFree;
    zone.realloc = &ZoneRealloc;
    zone.destroy = &ZoneDestroy;
    zone.zone_name = "aps5";
    zone.introspect = &introspection;
    zone.memalign = &ZoneMemalign;
    zone.free_definite_size = &ZoneFreeSized;
    zone.version = 9;
    malloc_zone_register(&zone);
    ready.store(true, std::memory_order_release);
}

void* TryAllocate(std::size_t bytes) noexcept {
    return ready.load(std::memory_order_relaxed) ? mi_malloc(bytes) : std::malloc(bytes != 0 ? bytes : 1);
}

void* TryAllocate(std::size_t bytes, std::align_val_t alignment) noexcept {
    const auto align = static_cast<std::size_t>(alignment);
    if (ready.load(std::memory_order_relaxed)) return mi_malloc_aligned(bytes, align);
    void* block = nullptr;
    return ::posix_memalign(&block, align < sizeof(void*) ? sizeof(void*) : align, bytes != 0 ? bytes : 1) == 0 ? block : nullptr;
}

template <class... TArguments>
void* Allocate(TArguments... arguments) {
    for (;;) {
        if (void* block = TryAllocate(arguments...)) return block;
        const auto handler = std::get_new_handler();
        if (handler == nullptr) throw std::bad_alloc();
        handler();
    }
}

void Free(void* block) noexcept {
    if (block == nullptr) return;
    if (mi_is_in_heap_region(block)) mi_free(block);
    else std::free(block);
}

}

#define APS5_EXPORT __attribute__((visibility("default")))

APS5_EXPORT void* operator new(std::size_t bytes) { return Allocate(bytes); }
APS5_EXPORT void* operator new[](std::size_t bytes) { return Allocate(bytes); }
APS5_EXPORT void* operator new(std::size_t bytes, const std::nothrow_t&) noexcept { return TryAllocate(bytes); }
APS5_EXPORT void* operator new[](std::size_t bytes, const std::nothrow_t&) noexcept { return TryAllocate(bytes); }
APS5_EXPORT void* operator new(std::size_t bytes, std::align_val_t alignment) { return Allocate(bytes, alignment); }
APS5_EXPORT void* operator new[](std::size_t bytes, std::align_val_t alignment) { return Allocate(bytes, alignment); }
APS5_EXPORT void* operator new(std::size_t bytes, std::align_val_t alignment, const std::nothrow_t&) noexcept { return TryAllocate(bytes, alignment); }
APS5_EXPORT void* operator new[](std::size_t bytes, std::align_val_t alignment, const std::nothrow_t&) noexcept { return TryAllocate(bytes, alignment); }

APS5_EXPORT void operator delete(void* block) noexcept { Free(block); }
APS5_EXPORT void operator delete[](void* block) noexcept { Free(block); }
APS5_EXPORT void operator delete(void* block, const std::nothrow_t&) noexcept { Free(block); }
APS5_EXPORT void operator delete[](void* block, const std::nothrow_t&) noexcept { Free(block); }
APS5_EXPORT void operator delete(void* block, std::size_t) noexcept { Free(block); }
APS5_EXPORT void operator delete[](void* block, std::size_t) noexcept { Free(block); }
APS5_EXPORT void operator delete(void* block, std::align_val_t) noexcept { Free(block); }
APS5_EXPORT void operator delete[](void* block, std::align_val_t) noexcept { Free(block); }
APS5_EXPORT void operator delete(void* block, std::align_val_t, const std::nothrow_t&) noexcept { Free(block); }
APS5_EXPORT void operator delete[](void* block, std::align_val_t, const std::nothrow_t&) noexcept { Free(block); }
APS5_EXPORT void operator delete(void* block, std::size_t, std::align_val_t) noexcept { Free(block); }
APS5_EXPORT void operator delete[](void* block, std::size_t, std::align_val_t) noexcept { Free(block); }
