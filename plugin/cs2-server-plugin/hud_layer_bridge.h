#pragma once

#include <cstddef>

#include "imgui.h"

// Linux: the HUD's panels are drawn by the plugin's code, inside the frame the Vulkan layer builds. The two libraries
// each link their own ImGui, so the layer hands over its context and the plugin checks both were built alike.
struct HudLayerFrame {
    const char* imguiVersion;
    size_t ioSize;
    size_t styleSize;
    size_t fontSize;
    size_t wcharSize;
    ImGuiContext* context;
    // Owned by the layer, null until the game's folder is known.
    ImFont* boldFont;
    ImFont* semiBoldFont;
    float width;
    float height;
    int isShown;
};

// Runs on the render thread, between ImGui::NewFrame and ImGui::Render.
typedef void (*HudLayerDrawFn)(const HudLayerFrame* frame);
typedef void (*HudLayerSetDrawFn)(HudLayerDrawFn draw);

#define HUD_LAYER_SET_DRAW "CsDemoUiSetDraw"

inline bool HudIsSameImGui(const HudLayerFrame& frame, const char* version) {
    const char* a = frame.imguiVersion;
    const char* b = version;
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return *a == *b && frame.ioSize == sizeof(ImGuiIO) && frame.styleSize == sizeof(ImGuiStyle) &&
           frame.fontSize == sizeof(ImFont) && frame.wcharSize == sizeof(ImWchar);
}
