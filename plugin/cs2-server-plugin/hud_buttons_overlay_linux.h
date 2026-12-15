#pragma once

// Called by overlay_linux.cpp's SDL event filter. Positions are in window units; a window size of 0 is unknown.
void HudTrackMouse(float x, float y, bool isUsable, int windowWidth, int windowHeight);
void HudTrackMouseLeave();
