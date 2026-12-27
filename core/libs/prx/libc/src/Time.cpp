#include <cstdint>
#include <cstddef>
#include <ctime>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#endif

#include "prx/libc/include/General.hpp"

#ifdef __APPLE__
// The guest's tm ends after tm_isdst. The two fields macOS has after that would be written over whatever the guest keeps
// behind it, and read from there.
namespace {
constexpr std::size_t GuestTmBytes = offsetof(std::tm, tm_isdst) + sizeof(int);

std::tm FromGuest(const std::tm* guest) {
    std::tm result{};
    std::memcpy(&result, guest, GuestTmBytes);
    return result;
}

// With the zone filled in, for %z and %Z.
std::tm FromGuestWithZone(const std::tm* guest) {
    auto result = FromGuest(guest);
    auto zone = result;
    if (std::mktime(&zone) != -1) {
        result.tm_gmtoff = zone.tm_gmtoff;
        result.tm_zone = zone.tm_zone;
    } else {
        result.tm_zone = const_cast<char*>("");
    }
    return result;
}

std::int64_t MakeTime(std::tm* guest) {
    auto local = FromGuest(guest);
    const auto result = std::mktime(&local);
    std::memcpy(guest, &local, GuestTmBytes);
    return static_cast<std::int64_t>(result);
}
}
#endif

extern "C" {

int64_t APS5_VABI libc_time_nid_postfix(int64_t* timer) {
    std::time_t t = std::time(nullptr);
    if (timer != nullptr) *timer = static_cast<int64_t>(t);
    return static_cast<int64_t>(t);
}

int64_t APS5_VABI time_nid_postfix(int64_t* timer) {
    return libc_time_nid_postfix(timer);
}

double APS5_VABI libc_difftime_nid_postfix(int64_t time1, int64_t time0) {
    return std::difftime(static_cast<std::time_t>(time1), static_cast<std::time_t>(time0));
}

double APS5_VABI difftime_nid_postfix(int64_t time1, int64_t time0) {
    return std::difftime(static_cast<std::time_t>(time1), static_cast<std::time_t>(time0));
}

std::tm* APS5_VABI libc_gmtime_nid_postfix(const int64_t* timer) {
    static thread_local std::tm result;
    const std::time_t t = static_cast<std::time_t>(*timer);
    const std::tm* converted = std::gmtime(&t);
    if (converted == nullptr) return nullptr;
    result = *converted;
    return &result;
}

std::tm* APS5_VABI libc_localtime_nid_postfix(const int64_t* timer) {
    static thread_local std::tm result;
    const std::time_t t = static_cast<std::time_t>(*timer);
    const std::tm* converted = std::localtime(&t);
    if (converted == nullptr) return nullptr;
    result = *converted;
    return &result;
}

std::tm* APS5_VABI localtime_nid_postfix(const int64_t* timer) {
    return libc_localtime_nid_postfix(timer);
}

std::tm* APS5_VABI localtime_s_nid_postfix(const int64_t* timer, std::tm* result) {
    if (timer == nullptr || result == nullptr) return nullptr;
    const std::time_t t = static_cast<std::time_t>(*timer);
#ifdef _WIN32
    if (localtime_s(result, &t) != 0) return nullptr;
#elif defined(__APPLE__)
    std::tm local;
    if (localtime_r(&t, &local) == nullptr) return nullptr;
    std::memcpy(result, &local, GuestTmBytes);
#else
    if (localtime_r(&t, result) == nullptr) return nullptr;
#endif
    return result;
}

std::tm* APS5_VABI gmtime_s_nid_postfix(const int64_t* timer, std::tm* result) {
    if (timer == nullptr || result == nullptr) return nullptr;
    const std::time_t t = static_cast<std::time_t>(*timer);
#ifdef _WIN32
    if (gmtime_s(result, &t) != 0) return nullptr;
#elif defined(__APPLE__)
    std::tm local;
    if (gmtime_r(&t, &local) == nullptr) return nullptr;
    std::memcpy(result, &local, GuestTmBytes);
#else
    if (gmtime_r(&t, result) == nullptr) return nullptr;
#endif
    return result;
}

std::tm* APS5_VABI gmtime_nid_postfix(const int64_t* timer) {
    return libc_gmtime_nid_postfix(timer);
}

int64_t APS5_VABI libc_mktime_nid_postfix(std::tm* timeptr) {
#ifdef __APPLE__
    return MakeTime(timeptr);
#else
    return static_cast<int64_t>(std::mktime(timeptr));
#endif
}

int64_t APS5_VABI mktime_nid_postfix(std::tm* timeptr) {
#ifdef __APPLE__
    return MakeTime(timeptr);
#else
    return static_cast<int64_t>(std::mktime(timeptr));
#endif
}

size_t APS5_VABI libc_strftime_nid_postfix(char* str, size_t count, const char* format, const std::tm* timeptr) {
#ifdef __APPLE__
    const auto local = FromGuestWithZone(timeptr);
    timeptr = &local;
#endif
    return std::strftime(str, count, format, timeptr);
}

char* APS5_VABI asctime_nid_postfix(const std::tm* timeptr) {
    return std::asctime(timeptr);
}

size_t APS5_VABI strftime_nid_postfix(char* str, size_t count, const char* format, const std::tm* timeptr) {
#ifdef __APPLE__
    const auto local = FromGuestWithZone(timeptr);
    timeptr = &local;
#endif
    return std::strftime(str, count, format, timeptr);
}

int64_t APS5_VABI clock_nid_postfix() {
#ifdef _WIN32
    FILETIME creation, exit, kernel, user;
    if (!GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user)) return -1;
    const auto toTicks = [](const FILETIME& time) { return (static_cast<uint64_t>(time.dwHighDateTime) << 32) | time.dwLowDateTime; };
    return static_cast<int64_t>((toTicks(kernel) + toTicks(user)) / 10);
#else
    return static_cast<int64_t>(static_cast<double>(std::clock()) * 1000000.0 / CLOCKS_PER_SEC);
#endif
}

}
