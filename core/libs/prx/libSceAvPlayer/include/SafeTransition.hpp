#pragma once

#include <mutex>
#include <string>

#ifdef _WIN32
#include <windows.h>
#else
#include <atomic>
#include "prx/common/ProcessFlags.hpp"
#endif

// Serializes AvPlayer source opening while Movement Speed 2x or Jump Height is on. libSceSystemService sets the state through a
// process-local named event, so neither library links to the other.
namespace SafeTransition {

#ifdef _WIN32

inline HANDLE Event() {
    static const HANDLE event =
        CreateEventW(nullptr, TRUE, FALSE, (L"Local\\SoS-SafeAvPlayerTransition-" + std::to_wstring(GetCurrentProcessId())).c_str());
    return event;
}

inline bool Enabled() {
    const HANDLE event = Event();
    return event != nullptr && WaitForSingleObject(event, 0) == WAIT_OBJECT_0;
}

inline void Set(bool on) {
    if (const HANDLE event = Event()) on ? SetEvent(event) : ResetEvent(event);
}

#else

inline bool Enabled() { return std::atomic_ref(ProcessFlagWord(ProcessFlag::SafeAvPlayerTransition)).load() != 0; }

inline void Set(bool on) { std::atomic_ref(ProcessFlagWord(ProcessFlag::SafeAvPlayerTransition)).store(on ? 1 : 0); }

#endif

inline std::mutex& AddSourceMutex() {
    static std::mutex mutex;
    return mutex;
}

template <typename Open> int AddSource(Open&& open) {
    if (!Enabled()) return open();
    std::lock_guard lock(AddSourceMutex());
    return open();
}

}
