#pragma once

#include "imgui.h"

// Call after LoadOverlayFont: ImGui's default font is the first one added.
void HudLoadFonts(const char* gameDirectory);

// Linux: the Vulkan layer's fonts, set before each frame is drawn (hud_fonts_linux.cpp).
void HudSetFonts(ImFont* bold, ImFont* semiBold);

ImFont* HudBoldFont();
ImFont* HudSemiBoldFont();
