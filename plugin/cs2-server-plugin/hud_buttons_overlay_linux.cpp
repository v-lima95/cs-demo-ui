// Linux: buttons_overlay.h for the HUD, in place of buttons_overlay.cpp. The HUD's panels take the buttons panel's
// place and its mouse input, and the plugin draws them when the Vulkan layer asks (hud_layer_bridge.h).

#include "hud_buttons_overlay_linux.h"

#include <dlfcn.h>

#include <atomic>
#include <cstdint>

#include "buttons_overlay.h"
#include "hud_fonts.h"
#include "hud_layer_bridge.h"
#include "hud_overlay.h"
#include "log.h"
#include "maths.h"
#include "overlay.h"
#include "plugin.h"
#include "ui/playback_controls.h"

typedef void (*LayerSetVisibleFn)(int isVisible);

static LayerSetVisibleFn layerSetVisible = NULL;
static HudLayerSetDrawFn layerSetDraw = NULL;

static std::atomic<bool> isOverlayVisible{false};
// The main panel's right middle point as fractions of the display size.
static std::atomic<float> panelFractionX{buttonsOverlayDefaultFractionX};
static std::atomic<float> panelFractionY{buttonsOverlayDefaultFractionY};

static std::atomic<float> displayWidth{0.f};
static std::atomic<float> displayHeight{0.f};
// Display pixels per SDL window unit: not 1 when the game renders at another resolution than its window's.
static std::atomic<float> mouseScaleX{1.f};
static std::atomic<float> mouseScaleY{1.f};

// Written by the SDL event thread, read by the render thread.
static std::atomic<float> cursorX{0.f};
static std::atomic<float> cursorY{0.f};
static std::atomic<bool> isCursorUsable{false};

static bool TakesMouse() { return isOverlayVisible && isPlaybackActive; }

void HudTrackMouse(float x, float y, bool isUsable, int windowWidth, int windowHeight) {
    float width = displayWidth;
    float height = displayHeight;
    if (windowWidth > 0 && windowHeight > 0 && width > 0.f && height > 0.f) {
        mouseScaleX = width / (float)windowWidth;
        mouseScaleY = height / (float)windowHeight;
    }
    cursorX = x * mouseScaleX;
    cursorY = y * mouseScaleY;
    isCursorUsable = isUsable;
}

void HudTrackMouseLeave() { isCursorUsable = false; }

bool OverlayGetCursorPositionInWindow(float* x, float* y) {
    if (!isCursorUsable) {
        return false;
    }
    *x = cursorX;
    *y = cursorY;
    return true;
}

bool ButtonsOverlayHandleMouseDown(float x, float y) {
    return TakesMouse() && HudOverlayMouseDown(x * mouseScaleX, y * mouseScaleY);
}

bool ButtonsOverlayHandleMouseMove(float x, float y, bool isLeftButtonHeld) {
    return HudOverlayMouseMove(x * mouseScaleX, y * mouseScaleY, isLeftButtonHeld);
}

bool ButtonsOverlayHandleMouseUp(float x, float y) {
    return HudOverlayMouseUp(x * mouseScaleX, y * mouseScaleY);
}

bool ButtonsOverlayHandleMouseWheel(float x, float y, float notches) {
    return TakesMouse() && HudOverlayMouseWheel(x * mouseScaleX, y * mouseScaleY, notches);
}

void ButtonsOverlayCancelDrag() { HudOverlayCancelDrag(); }

// The HUD works out what is under the cursor as it draws.
void ButtonsOverlayUpdateHighlight(bool, float, float) {}

bool ButtonsOverlayIsMouseBusy(float, float) { return HudOverlayIsMouseBusy(TakesMouse()); }

static void DrawHud(const HudLayerFrame* frame) {
    static bool hasChecked = false;
    static bool isSameImGui = false;
    if (!hasChecked) {
        hasChecked = true;
        isSameImGui = HudIsSameImGui(*frame, IMGUI_VERSION);
        Log(isSameImGui ? "HUD: drawing through the Vulkan layer"
                        : "HUD: the Vulkan layer is from another build, nothing will be drawn");
    }
    if (!isSameImGui) {
        return;
    }
    displayWidth = frame->width;
    displayHeight = frame->height;
    ImGui::SetCurrentContext(frame->context);
    HudSetFonts(frame->boldFont, frame->semiBoldFont);
    HudOverlayDrawFrame(frame->width, frame->height, frame->isShown != 0);
}

// The layer only draws the HUD during a demo playback, which it learns from the playback panel state.
static void PushVisibilityToLayer() {
    if (layerSetVisible != NULL) {
        layerSetVisible(isOverlayVisible ? 1 : 0);
    }
}

bool ButtonsOverlayConnectLayer(void* layerLib) {
    layerSetVisible = (LayerSetVisibleFn)dlsym(layerLib, "CsdmOverlaySetVisible");
    layerSetDraw = (HudLayerSetDrawFn)dlsym(layerLib, HUD_LAYER_SET_DRAW);
    if (layerSetVisible == NULL || layerSetDraw == NULL) {
        return false;
    }
    layerSetDraw(&DrawHud);
    PushVisibilityToLayer();
    return true;
}

void ButtonsOverlayDisconnectLayer() {
    if (layerSetVisible != NULL) {
        layerSetVisible(0);
    }
    if (layerSetDraw != NULL) {
        layerSetDraw(NULL);
    }
    layerSetVisible = NULL;
    layerSetDraw = NULL;
}

void SetButtonsOverlayVisible(bool visible) {
    isOverlayVisible = visible;
    PushVisibilityToLayer();
}

bool IsButtonsOverlayVisible() { return isOverlayVisible; }

// Upstream's panel shows these two; the HUD reads its own (hud_keys.cpp, hud_velocity.cpp).
void SetButtonsOverlayPressedButtons(uint64_t) {}
void SetButtonsOverlaySpeed(float) {}

void SetButtonsOverlayPosition(float fractionX, float fractionY) {
    panelFractionX = ClampToRange(fractionX, 0.f, 1.f);
    panelFractionY = ClampToRange(fractionY, 0.f, 1.f);
}

void GetButtonsOverlayPosition(float* fractionX, float* fractionY) {
    *fractionX = panelFractionX;
    *fractionY = panelFractionY;
}
