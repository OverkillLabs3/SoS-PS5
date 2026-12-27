#ifndef LIBSCEVIDEOOUT_WINDOWTHREAD_HPP
#define LIBSCEVIDEOOUT_WINDOWTHREAD_HPP

#include "SDL.h"
#ifdef __APPLE__
#include "Aps5Mac.hpp"
#include <atomic>
#include <exception>
#endif

// macOS wants windows and their events on the first thread of the process. Everywhere else the presentation thread does
// both, and these are plain calls.
template <class TFunction>
void OnWindowThread(TFunction&& function) {
#ifdef __APPLE__
    struct Call {
        TFunction& function;
        std::exception_ptr error;
    } call{function, nullptr};
    Aps5Mac::Aps5MacRunOnMain([](void* opaque) {
        auto& call = *static_cast<Call*>(opaque);
        try {
            call.function();
        } catch (...) {
            call.error = std::current_exception();
        }
    }, &call);
    if (call.error) std::rethrow_exception(call.error);
#else
    function();
#endif
}

// Asks for new events. On macOS they arrive a moment later, so that a window that is being moved cannot hold up a picture.
inline void PumpWindowEvents() {
#ifdef __APPLE__
    static std::atomic<bool> pending{false};
    if (pending.exchange(true)) return;
    Aps5Mac::Aps5MacPostToMain([](void*) {
        pending = false;
        SDL_PumpEvents();
    }, nullptr);
#endif
}

inline bool PollWindowEvent(SDL_Event* event) {
#ifdef __APPLE__
    return SDL_PeepEvents(event, 1, SDL_GETEVENT, SDL_FIRSTEVENT, SDL_LASTEVENT) > 0;
#else
    return SDL_PollEvent(event) != 0;
#endif
}

#endif
