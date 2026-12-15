#include "hud_layer.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <mutex>

#include "../hud_layer_bridge.h"
#include "log.h"
#include "vulkan_layer.h"

// The files in fonts/saira-semi-condensed, found through the assembler's include path (hud.mk).
__asm__(
    ".pushsection .rodata\n"
    ".balign 16\n"
    "hud_font_bold_start: .incbin \"SairaSemiCondensed-Bold.ttf\"\n"
    "hud_font_bold_end:\n"
    ".balign 16\n"
    "hud_font_semibold_start: .incbin \"SairaSemiCondensed-SemiBold.ttf\"\n"
    "hud_font_semibold_end:\n"
    ".popsection\n");

extern "C" {
__attribute__((visibility("hidden"))) extern const uint8_t hud_font_bold_start[];
__attribute__((visibility("hidden"))) extern const uint8_t hud_font_bold_end[];
__attribute__((visibility("hidden"))) extern const uint8_t hud_font_semibold_start[];
__attribute__((visibility("hidden"))) extern const uint8_t hud_font_semibold_end[];
}

static ImFont* boldFont = nullptr;
static ImFont* semiBoldFont = nullptr;

// Held while the plugin draws: once CsDemoUiSetDraw(NULL) returns, the plugin can be unloaded.
static std::mutex drawMutex;
static HudLayerDrawFn drawHud = nullptr;
static std::atomic<bool> wasShown{false};

static void MergeGameFallback(const char* gameDirectory) {
    char path[1024];
    if (snprintf(path, sizeof(path), "%s/csgo/panorama/fonts/notosans-bold.ttf", gameDirectory) >= (int)sizeof(path)) {
        return;
    }
    // ImGui asserts on a font file it can't read.
    FILE* file = fopen(path, "rb");
    if (file == nullptr) {
        return;
    }
    fclose(file);
    ImFontConfig config;
    config.MergeMode = true;
    ImGui::GetIO().Fonts->AddFontFromFileTTF(path, 0.f, &config);
}

static ImFont* LoadFace(const uint8_t* start, const uint8_t* end, const char* gameDirectory) {
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    ImFont* font = ImGui::GetIO().Fonts->AddFontFromMemoryTTF((void*)start, (int)(end - start), 0.f, &config);
    if (font == nullptr) {
        LayerLog("HUD: an embedded font can't be loaded");
        return nullptr;
    }
    MergeGameFallback(gameDirectory);
    return font;
}

void HudLayerLoadFonts(const char* gameDirectory) {
    boldFont = LoadFace(hud_font_bold_start, hud_font_bold_end, gameDirectory);
    semiBoldFont = LoadFace(hud_font_semibold_start, hud_font_semibold_end, gameDirectory);
}

void HudLayerDrawFrame(float width, float height, bool isShown) {
    std::lock_guard<std::mutex> lock(drawMutex);
    wasShown = isShown && drawHud != nullptr;
    if (drawHud == nullptr) {
        return;
    }
    HudLayerFrame frame = {};
    frame.imguiVersion = IMGUI_VERSION;
    frame.ioSize = sizeof(ImGuiIO);
    frame.styleSize = sizeof(ImGuiStyle);
    frame.fontSize = sizeof(ImFont);
    frame.wcharSize = sizeof(ImWchar);
    frame.context = ImGui::GetCurrentContext();
    frame.boldFont = boldFont;
    frame.semiBoldFont = semiBoldFont;
    frame.width = width;
    frame.height = height;
    frame.isShown = isShown ? 1 : 0;
    drawHud(&frame);
}

bool HudLayerNeedsFrame() { return wasShown; }

extern "C" CSDM_LAYER_EXPORT void CsDemoUiSetDraw(HudLayerDrawFn draw) {
    std::lock_guard<std::mutex> lock(drawMutex);
    drawHud = draw;
}
