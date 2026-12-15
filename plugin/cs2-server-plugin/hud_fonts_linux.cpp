#include "hud_fonts.h"

// Linux: the Vulkan layer owns the fonts (vulkan-layer/hud_layer.cpp) and passes them with each frame.
static ImFont* boldFont = nullptr;
static ImFont* semiBoldFont = nullptr;

void HudSetFonts(ImFont* bold, ImFont* semiBold) {
    boldFont = bold;
    semiBoldFont = semiBold;
}

ImFont* HudBoldFont() { return boldFont != nullptr ? boldFont : ImGui::GetFont(); }
ImFont* HudSemiBoldFont() { return semiBoldFont != nullptr ? semiBoldFont : HudBoldFont(); }
