#include "Threads.hpp"
#include "Aps5Mac.hpp"
#include "GuestImages.hpp"
#include "WriteWatch.hpp"
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <memory>
#include <mutex>

namespace Aps5Mac {
namespace {

constexpr std::size_t DefaultStackBytes = 8u << 20;
constexpr std::size_t GuestMainStackBytes = 64u << 20;

thread_local std::size_t nextStackBytes = 0;

struct ThreadStart {
    void* (*function)(void*);
    void* argument;
};

void* StartThread(void* opaque) {
    const std::unique_ptr<ThreadStart> owned(static_cast<ThreadStart*>(opaque));
    const ThreadStart start = *owned;
    PrepareGuestThread();
    PrepareSignalStack();
    return start.function(start.argument);
}

// Every thread of the process can end up in guest code, which needs its thread data in place, and the 512 KiB stack
// macOS gives a thread nobody asked anything for is too small for code written against 8 MiB.
int CreateThread(pthread_t* thread, const pthread_attr_t* attributes, void* (*function)(void*), void* argument) {
    auto* start = new (std::nothrow) ThreadStart{function, argument};
    if (start == nullptr) return EAGAIN;
    int result;
    if (attributes != nullptr) {
        result = ::pthread_create(thread, attributes, StartThread, start);
    } else {
        pthread_attr_t own;
        pthread_attr_init(&own);
        const std::size_t page = 0x4000;
        const std::size_t wanted = nextStackBytes != 0 ? nextStackBytes : DefaultStackBytes;
        pthread_attr_setstacksize(&own, (wanted + page - 1) / page * page);
        result = ::pthread_create(thread, &own, StartThread, start);
        pthread_attr_destroy(&own);
    }
    if (result != 0) delete start;
    return result;
}

struct Interpose {
    const void* replacement;
    const void* original;
};
__attribute__((used, section("__DATA,__interpose"))) const Interpose interposed[] = {
    {reinterpret_cast<const void*>(&CreateThread), reinterpret_cast<const void*>(&::pthread_create)},
};

struct Job {
    void (*function)(void*);
    void* argument;
    bool* done;
};
std::mutex jobLock;
std::condition_variable jobReady;
std::condition_variable jobDone;
std::deque<Job> jobs;

void Post(void (*function)(void*), void* argument, bool* done) {
    std::unique_lock lock(jobLock);
    jobs.push_back({function, argument, done});
    jobReady.notify_one();
    if (done != nullptr) jobDone.wait(lock, [done] { return *done; });
}

void* RunGuest(void* opaque) {
    pthread_setname_np("guest main");
    reinterpret_cast<void (*)()>(opaque)();
    std::exit(0);
}

}

void ServeMainThread(void (*guest)()) {
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstacksize(&attributes, GuestMainStackBytes);
    pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
    pthread_t thread;
    if (CreateThread(&thread, &attributes, RunGuest, reinterpret_cast<void*>(guest)) != 0) {
        std::fprintf(stderr, "[mac] cannot start the guest's main thread\n");
        std::exit(1);
    }
    pthread_attr_destroy(&attributes);
    for (;;) {
        Job job;
        {
            std::unique_lock lock(jobLock);
            jobReady.wait(lock, [] { return !jobs.empty(); });
            job = jobs.front();
            jobs.pop_front();
        }
        job.function(job.argument);
        if (job.done != nullptr) {
            std::lock_guard lock(jobLock);
            *job.done = true;
            jobDone.notify_all();
        }
    }
}

extern "C" {

void Aps5MacSetNextStackSize(std::size_t bytes) { nextStackBytes = bytes; }

void Aps5MacRunOnMain(void (*function)(void*), void* argument) {
    if (pthread_main_np() != 0) {
        function(argument);
        return;
    }
    bool done = false;
    Post(function, argument, &done);
}

void Aps5MacPostToMain(void (*function)(void*), void* argument) { Post(function, argument, nullptr); }

}

}
