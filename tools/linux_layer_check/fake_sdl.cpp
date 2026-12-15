// A stand-in for the game's libSDL3.so.0: the plugin installs its event filter here, the check pushes events into it.
#include "sdl.h"

#define EXPORT extern "C" __attribute__((visibility("default")))

static SdlEventFilter filter = nullptr;
static void* filterData = nullptr;
static bool isRelative = false;
static int windowWidth = 0;
static int windowHeight = 0;
static int window;

EXPORT void SDL_SetEventFilter(SdlEventFilter newFilter, void* data) {
    filter = newFilter;
    filterData = data;
}
EXPORT bool SDL_GetEventFilter(SdlEventFilter* current, void** data) {
    *current = filter;
    *data = filterData;
    return filter != nullptr;
}
EXPORT void* SDL_GetWindowFromID(SdlWindowId) { return &window; }
EXPORT bool SDL_GetWindowRelativeMouseMode(void*) { return isRelative; }
EXPORT bool SDL_GetWindowSize(void*, int* width, int* height) {
    *width = windowWidth;
    *height = windowHeight;
    return true;
}
EXPORT void FakeSetup(bool relative, int width, int height) {
    isRelative = relative;
    windowWidth = width;
    windowHeight = height;
}
// True when the game gets the event.
EXPORT bool FakePush(SdlEvent* event) { return filter == nullptr || filter(filterData, event); }
