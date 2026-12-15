#pragma once

#include <string>

// The window's fonts on Linux: launcher/window/window_ui.cpp's Windows resources and Windows fonts.

// The HUD's fonts, built into the program, by their hud_fonts_resources.h id.
bool FindEmbeddedFont(int id, void** data, int* size);

// The bytes of fontconfig's file for a pattern, e.g. "sans-serif:lang=zh-cn". Left empty when ImGui can't read the
// file, or when an earlier call already returned it.
void ReadSystemFont(const char* pattern, std::string* bytes);
