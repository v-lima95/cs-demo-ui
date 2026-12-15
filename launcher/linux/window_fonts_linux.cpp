#include "window_fonts_linux.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>

#include "hud_fonts_resources.h"

// The files in fonts/saira-semi-condensed, found through the assembler's include path (linux/Makefile), as in the
// Vulkan layer.
__asm__(
    ".pushsection .rodata\n"
    ".balign 16\n"
    "window_font_bold_start: .incbin \"SairaSemiCondensed-Bold.ttf\"\n"
    "window_font_bold_end:\n"
    ".balign 16\n"
    "window_font_semibold_start: .incbin \"SairaSemiCondensed-SemiBold.ttf\"\n"
    "window_font_semibold_end:\n"
    ".popsection\n");

extern "C" {
__attribute__((visibility("hidden"))) extern const uint8_t window_font_bold_start[];
__attribute__((visibility("hidden"))) extern const uint8_t window_font_bold_end[];
__attribute__((visibility("hidden"))) extern const uint8_t window_font_semibold_start[];
__attribute__((visibility("hidden"))) extern const uint8_t window_font_semibold_end[];
}

bool FindEmbeddedFont(int id, void** data, int* size) {
    const uint8_t* start = id == IDR_HUD_FONT_BOLD ? window_font_bold_start : window_font_semibold_start;
    const uint8_t* end = id == IDR_HUD_FONT_BOLD ? window_font_bold_end : window_font_semibold_end;
    if (id != IDR_HUD_FONT_BOLD && id != IDR_HUD_FONT_SEMIBOLD) {
        return false;
    }
    *data = (void*)start;
    *size = (int)(end - start);
    return *size > 0;
}

static std::set<std::string> g_read;

void ReadSystemFont(const char* pattern, std::string* bytes) {
    bytes->clear();
    std::string command = std::string("fc-match -f '%{file}' '") + pattern + "' 2>/dev/null";
    FILE* pipe = popen(command.c_str(), "r");
    if (pipe == nullptr) {
        return;
    }
    std::string path;
    char buffer[512];
    size_t read;
    while ((read = fread(buffer, 1, sizeof(buffer), pipe)) > 0) {
        path.append(buffer, read);
    }
    pclose(pipe);
    if (path.empty() || !g_read.insert(path).second) {
        return;
    }
    FILE* file = fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return;
    }
    if (fseek(file, 0, SEEK_END) == 0) {
        long size = ftell(file);
        if (size > 4 && size < (64L << 20) && fseek(file, 0, SEEK_SET) == 0) {
            bytes->resize((size_t)size);
            if (fread(bytes->data(), 1, bytes->size(), file) != bytes->size()) {
                bytes->clear();
            }
        }
    }
    fclose(file);
    // ImGui reads TrueType, OpenType and collections of them, and asserts on anything else (PCF, Type 1).
    static const char* const kMagics[] = {"\x00\x01\x00\x00", "OTTO", "true", "ttcf"};
    bool isReadable = false;
    for (const char* magic : kMagics) {
        isReadable = isReadable || (bytes->size() > 4 && memcmp(bytes->data(), magic, 4) == 0);
    }
    if (!isReadable) {
        bytes->clear();
    }
}
