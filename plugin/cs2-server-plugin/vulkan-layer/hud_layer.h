#pragma once

// cs-demo-ui's part of the Vulkan layer: it loads the HUD's fonts and calls the plugin to draw (hud_layer_bridge.h).

void HudLayerLoadFonts(const char* gameDirectory);

void HudLayerDrawFrame(float width, float height, bool isShown);

// True for one frame after the panels were hidden, so the plugin stops taking clicks where they were.
bool HudLayerNeedsFrame();
