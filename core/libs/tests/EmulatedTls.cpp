// tls/EmulatedTls.cpp under load: values per thread, alignment, initial values, destructors that use another
// thread_local. The version in libgcc corrupts the heap here.
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>
#define CHECK(x) ((x) ? void() : (std::printf("FAILED %s line %d\n", #x, __LINE__), std::abort()))
std::atomic<int> made{0}, gone{0};
thread_local int number = 42; thread_local long long zeros[300]; alignas(64) thread_local char wide[64] = "aligned";
thread_local std::string late = "late";
struct Uses { std::vector<int> v; Uses() : v(100, 7) { ++made; } ~Uses() { for (int x : v) CHECK(x == 7); CHECK(late.size() < 100); number += 1; ++gone; } };
thread_local Uses uses;
template <int N> struct Many { static thread_local int value; }; template <int N> thread_local int Many<N>::value = N;
template <int... N> void All(std::integer_sequence<int, N...>, int add) { ((CHECK(Many<N>::value == N), Many<N>::value += add, CHECK(Many<N>::value == N + add), Many<N>::value -= add), ...); }
void Work(int id) {
    CHECK(number == 42); number = id; CHECK(uses.v.size() == 100); for (auto z : zeros) CHECK(z == 0); zeros[5] = id;
    CHECK(reinterpret_cast<std::uintptr_t>(wide) % 64 == 0 && wide[0] == 'a'); late = std::string(50, 'x');
    for (int i = 0; i < 20; ++i) All(std::make_integer_sequence<int, 90>(), id);
    std::this_thread::yield();
    CHECK(number == id && zeros[5] == id);
}
int main() {
    for (int round = 0; round < 200; ++round) { std::vector<std::thread> t; for (int i = 0; i < 16; ++i) t.emplace_back(Work, round * 16 + i + 1); for (auto& x : t) x.join(); }
    for (int i = 0; i < 200; ++i) { HANDLE h = CreateThread(nullptr, 0, +[](void* p) -> DWORD { Work(int(reinterpret_cast<std::intptr_t>(p))); return 0; }, reinterpret_cast<void*>(std::intptr_t(i + 1)), 0, nullptr); WaitForSingleObject(h, INFINITE); CloseHandle(h); }
    std::printf("made %d gone %d\n", made.load(), gone.load()); CHECK(made == gone && made == 3400);
}
