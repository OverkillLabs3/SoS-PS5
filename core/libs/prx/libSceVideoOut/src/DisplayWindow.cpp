#include "prx/libSceVideoOut/include/DisplayWindow.hpp"
#include "prx/libSceVideoOut/include/WindowThread.hpp"
#include "prx/libSceAgcDriver/Execution/include/AspectFit.hpp"
#include "prx/libkernel/AppMetadata/include/AppMetadata.hpp"
#include "prx/libkernel/HostExtension/include/HostExtension.hpp"
#include "prx/libkernel/Time/include/Time.hpp"
#include "SDL_vulkan.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>
#include "Decoder/Png.hpp"

static void applyTitleIcon(SDL_Window* target);
#include <stdexcept>
#include <string>

#ifdef _WIN32
#include "SDL_syswm.h"
#include <windows.h>
#include <commctrl.h>
#endif

namespace {

void require(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(std::string("DisplayWindow: ") + reason);
}

#ifdef _WIN32
constexpr UINT_PTR DisplayWindowSubclassId = 0x41505335u;
#endif

bool StartBorderless() {
    const char* value = std::getenv("SOS_START_BORDERLESS");
    return value != nullptr && std::strcmp(value, "1") == 0;
}

}

DisplayWindow::~DisplayWindow() {
    Destroy();
}

void DisplayWindow::Ensure(std::uint32_t sourceWidth, std::uint32_t sourceHeight) {
    require(sourceWidth != 0 && sourceHeight != 0, "source extent must be non-zero");
    if (window == nullptr) OnWindowThread([&] { create(sourceWidth, sourceHeight); });
    updateAspectRatio(sourceWidth, sourceHeight);
}

void DisplayWindow::create(std::uint32_t sourceWidth, std::uint32_t sourceHeight) {
    SDL_Rect usable{};
    require(SDL_GetDisplayUsableBounds(0, &usable) == 0, SDL_GetError());
    require(DisplayWindowInitialSizePercent > 0 && DisplayWindowInitialSizePercent <= 100, "initial window size percent must be between 1 and 100");
    require(usable.w > 0 && usable.h > 0, "usable display extent must be positive");
    const auto boundsWidth = static_cast<std::uint32_t>(static_cast<std::uint64_t>(usable.w) * DisplayWindowInitialSizePercent / 100);
    const auto boundsHeight = static_cast<std::uint32_t>(static_cast<std::uint64_t>(usable.h) * DisplayWindowInitialSizePercent / 100);
    const auto initialSize = AgcDriver::ComputeContainSize_nid_postfix(sourceWidth, sourceHeight, boundsWidth, boundsHeight, true);
    require(initialSize.width >= DisplayWindowMinimumWidth && initialSize.height >= DisplayWindowMinimumHeight, "initial window extent is smaller than the minimum");
    const auto title = GetAppTitle_nid_postfix();
    const auto fullscreen = StartBorderless() ? static_cast<Uint32>(SDL_WINDOW_FULLSCREEN_DESKTOP) : 0u;
    // SDL keeps the centered size as the windowed size even when starting fullscreen, so F11 still restores the usual window.
    window = SDL_CreateWindow(title.value, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, static_cast<int>(initialSize.width), static_cast<int>(initialSize.height), SDL_WINDOW_SHOWN | SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | fullscreen);
    require(window != nullptr, SDL_GetError());
    lastMouseMotion = SDL_GetTicks64();
    SDL_SetWindowMinimumSize(window, static_cast<int>(DisplayWindowMinimumWidth), static_cast<int>(DisplayWindowMinimumHeight));

    SDL_StopTextInput();
    applyTitleIcon(window);
    installSubclass();
}

static void applyTitleIcon(SDL_Window* target) {
    const char* base = SDL_GetBasePath();
    if (base == nullptr) return;
    for (const char* relative : {"sce_sys/icon0.png", "app0/sce_sys/icon0.png"}) {
        std::ifstream file(std::string(base) + relative, std::ios::binary);
        if (!file) continue;
        const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        const auto image = Decoder::Png::Decode(bytes);
        if (!image || image->width == 0 || image->height == 0) continue;
        SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormatFrom(const_cast<std::uint8_t*>(image->pixels.data()), static_cast<int>(image->width), static_cast<int>(image->height), 32, static_cast<int>(image->width * 4), SDL_PIXELFORMAT_RGBA32);
        if (surface == nullptr) continue;
        SDL_SetWindowIcon(target, surface);
        SDL_FreeSurface(surface);
        return;
    }
}

void DisplayWindow::updateAspectRatio(std::uint32_t sourceWidth, std::uint32_t sourceHeight) {
    aspectWidth = sourceWidth;
    aspectHeight = sourceHeight;
}

void DisplayWindow::Destroy() noexcept {
    if (window == nullptr) return;
    removeSubclass();
    OnWindowThread([this] { SDL_DestroyWindow(window); });
    window = nullptr;
}

SDL_Window* DisplayWindow::Handle() const {
    return window;
}

void DisplayWindow::ToggleFullscreen() {
    require(window != nullptr, "window must exist before toggling fullscreen");
    const auto flags = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0 ? 0u : static_cast<Uint32>(SDL_WINDOW_FULLSCREEN_DESKTOP);
    OnWindowThread([&] { require(SDL_SetWindowFullscreen(window, flags) == 0, SDL_GetError()); });
    lastMouseMotion = SDL_GetTicks64();
}

void DisplayWindow::HandleEvent(const SDL_Event& event) {
    if (window != nullptr && event.type == SDL_MOUSEMOTION && event.motion.windowID == SDL_GetWindowID(window)) lastMouseMotion = SDL_GetTicks64();
}

// Restarting the timer while windowed or unfocused gives entering or returning to fullscreen a fresh delay.
void DisplayWindow::UpdateCursor(bool keepVisible) {
    if (window == nullptr) return;
    const auto now = SDL_GetTicks64();
    const auto flags = SDL_GetWindowFlags(window);
    if (keepVisible || (flags & SDL_WINDOW_FULLSCREEN) == 0 || (flags & SDL_WINDOW_INPUT_FOCUS) == 0) lastMouseMotion = now;
    const bool hide = now - lastMouseMotion >= DisplayWindowCursorHideDelayMs;
    if (hide == cursorHidden) return;
    cursorHidden = hide;
    OnWindowThread([hide] { SDL_ShowCursor(hide ? SDL_DISABLE : SDL_ENABLE); });
}

void DisplayWindow::DrawableSize(std::uint32_t& width, std::uint32_t& height) const {
    if (window == nullptr) {
        width = 0;
        height = 0;
        return;
    }
    int drawableWidth = 0;
    int drawableHeight = 0;
    SDL_Vulkan_GetDrawableSize(window, &drawableWidth, &drawableHeight);
    width = drawableWidth > 0 ? static_cast<std::uint32_t>(drawableWidth) : 0;
    height = drawableHeight > 0 ? static_cast<std::uint32_t>(drawableHeight) : 0;
}

void DisplayWindow::UpdateTitle() {
    require(window != nullptr, "window must exist before updating title");
    static const AppTitle title = GetAppTitle_nid_postfix();
    static std::uint64_t fpsStart = sceKernelGetProcessTimeCounter();
    static std::uint64_t frameNum = 0;
    static std::uint64_t fpsFrames = 0;
    const auto now = sceKernelGetProcessTimeCounter();
    const auto frequency = sceKernelGetProcessTimeCounterFrequency();
    frameNum++;
    fpsFrames++;
    if (now - fpsStart >= frequency * 2) {
        framesPerSecond = static_cast<double>(fpsFrames) * static_cast<double>(frequency) / static_cast<double>(now - fpsStart);
        fpsStart = now;
        fpsFrames = 0;
    }
    HostFrameTick_nid_no_patch();
    char text[320];
    std::snprintf(text, sizeof(text), "%s | FPS: %.2f (%llu)", title.value, framesPerSecond, static_cast<unsigned long long>(frameNum));
#ifdef __APPLE__
    // The first thread sets the title: once per second value is enough, the picture must not wait for it.
    static double shown = -1.0;
    if (shown == framesPerSecond) return;
    shown = framesPerSecond;
#endif
    OnWindowThread([&] { SDL_SetWindowTitle(window, text); });
}

double DisplayWindow::FramesPerSecond() const {
    return framesPerSecond;
}

void DisplayWindow::installSubclass() {
#ifdef _WIN32
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    require(SDL_GetWindowWMInfo(window, &info) == SDL_TRUE, SDL_GetError());
    require(info.subsystem == SDL_SYSWM_WINDOWS, "unsupported window subsystem");
    const auto attached = SetWindowSubclass(info.info.win.window, reinterpret_cast<SUBCLASSPROC>(&DisplayWindow::windowProc), DisplayWindowSubclassId, reinterpret_cast<DWORD_PTR>(this));
    require(attached != FALSE, "SetWindowSubclass failed");
#endif
}

void DisplayWindow::removeSubclass() noexcept {
#ifdef _WIN32
    if (window == nullptr) return;
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (SDL_GetWindowWMInfo(window, &info) != SDL_TRUE) return;
    if (info.subsystem != SDL_SYSWM_WINDOWS) return;
    RemoveWindowSubclass(info.info.win.window, reinterpret_cast<SUBCLASSPROC>(&DisplayWindow::windowProc), DisplayWindowSubclassId);
#endif
}

void DisplayWindow::applyAspectRatio(void* hwnd, std::uintptr_t edge, void* rect) const {
#ifdef _WIN32
    require(aspectWidth != 0 && aspectHeight != 0, "source extent must be non-zero during resize");
    RECT windowBounds{};
    RECT clientBounds{};
    require(GetWindowRect(static_cast<HWND>(hwnd), &windowBounds) != FALSE, "GetWindowRect failed");
    require(GetClientRect(static_cast<HWND>(hwnd), &clientBounds) != FALSE, "GetClientRect failed");
    const auto frameWidth = (windowBounds.right - windowBounds.left) - (clientBounds.right - clientBounds.left);
    const auto frameHeight = (windowBounds.bottom - windowBounds.top) - (clientBounds.bottom - clientBounds.top);
    require(frameWidth >= 0 && frameHeight >= 0, "invalid window frame extent");
    auto* bounds = static_cast<RECT*>(rect);
    const auto clientWidth = bounds->right - bounds->left - frameWidth;
    const auto clientHeight = bounds->bottom - bounds->top - frameHeight;
    require(clientWidth > 0 && clientHeight > 0, "resized client extent must be positive");
    if (edge == WMSZ_TOP || edge == WMSZ_BOTTOM) {
        const auto width = AgcDriver::ComputeWidthForHeight_nid_postfix(aspectWidth, aspectHeight, static_cast<std::uint32_t>(clientHeight));
        bounds->right = bounds->left + static_cast<LONG>(width) + frameWidth;
        return;
    }
    const auto height = AgcDriver::ComputeHeightForWidth_nid_postfix(aspectWidth, aspectHeight, static_cast<std::uint32_t>(clientWidth));
    if (edge == WMSZ_TOPLEFT || edge == WMSZ_TOPRIGHT) bounds->top = bounds->bottom - static_cast<LONG>(height) - frameHeight;
    else bounds->bottom = bounds->top + static_cast<LONG>(height) + frameHeight;
#else
    static_cast<void>(hwnd);
    static_cast<void>(edge);
    static_cast<void>(rect);
#endif
}

std::intptr_t DisplayWindow::windowProc(void* hwnd, unsigned int message, std::uintptr_t wParam, std::intptr_t lParam, std::uintptr_t subclassId, std::uintptr_t referenceData) {
#ifdef _WIN32
    static_cast<void>(subclassId);
    if (message == WM_SIZING) {
        reinterpret_cast<const DisplayWindow*>(referenceData)->applyAspectRatio(hwnd, wParam, reinterpret_cast<void*>(lParam));
        return TRUE;
    }
    return DefSubclassProc(static_cast<HWND>(hwnd), message, static_cast<WPARAM>(wParam), static_cast<LPARAM>(lParam));
#else
    static_cast<void>(hwnd);
    static_cast<void>(message);
    static_cast<void>(wParam);
    static_cast<void>(lParam);
    static_cast<void>(subclassId);
    static_cast<void>(referenceData);
    return 0;
#endif
}
