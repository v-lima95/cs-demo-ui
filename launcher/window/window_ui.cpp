#include "window_ui.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include "window_fonts_linux.h"
#endif

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <string>

#include "hud_draw.h"
#include "hud_fonts_resources.h"
#include "imgui.h"

static ImFont* g_semiBold = nullptr;
static ImFont* g_bold = nullptr;
static float g_scale = 1.f;
static std::string g_segoe;
static std::string g_yahei;
static std::string g_symbol;
static std::vector<UiItem>* g_drawn = nullptr;

static constexpr ImU32 kGround = IM_COL32(14, 16, 19, 255);
static constexpr ImU32 kInk = IM_COL32(242, 242, 242, 255);
static constexpr ImU32 kSoft = IM_COL32(186, 191, 198, 255);
static constexpr ImU32 kMuted = IM_COL32(124, 131, 141, 255);
static constexpr ImU32 kLine = IM_COL32(255, 255, 255, 34);
static constexpr ImU32 kGreen = IM_COL32(163, 227, 91, 255);
static constexpr ImU32 kAmber = IM_COL32(242, 179, 61, 255);
static constexpr ImU32 kRed = IM_COL32(239, 75, 63, 255);

static constexpr float kBody = 16.f;
static constexpr float kSmall = 13.5f;
static constexpr float kTitle = 22.f;
static constexpr float kLabel = 12.5f;
static constexpr float kScore = 48.f;
static constexpr float kRowIndent = 24.f;

static float Px(float dip) { return dip * g_scale; }

static void Drawn(const char* kind, const std::string& text) {
    if (g_drawn != nullptr) {
        ImVec2 min = ImGui::GetItemRectMin();
        ImVec2 max = ImGui::GetItemRectMax();
        g_drawn->push_back({kind, text, min.x, min.y, max.x, max.y});
    }
}

#ifdef _WIN32
static bool FindEmbeddedFont(int id, void** data, int* size) {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCWSTR)&SetUpWindowFonts, &module)) {
        return false;
    }
    HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(id), RT_RCDATA);
    HGLOBAL handle = resource != nullptr ? LoadResource(module, resource) : nullptr;
    *data = handle != nullptr ? LockResource(handle) : nullptr;
    *size = resource != nullptr ? (int)SizeofResource(module, resource) : 0;
    return *data != nullptr && *size > 0;
}

static void ReadWindowsFont(const wchar_t* name, std::string* bytes) {
    wchar_t folder[MAX_PATH] = {};
    UINT length = GetWindowsDirectoryW(folder, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) {
        return;
    }
    std::wstring path = std::wstring(folder) + L"\\Fonts\\" + name;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    LARGE_INTEGER size = {};
    if (GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart < (64LL << 20)) {
        bytes->resize((size_t)size.QuadPart);
        DWORD read = 0;
        if (!ReadFile(file, bytes->data(), (DWORD)bytes->size(), &read, nullptr) || read != bytes->size()) {
            bytes->clear();
        }
    }
    CloseHandle(file);
}
#endif

static ImFont* LoadFace(int id) {
    void* data = nullptr;
    int size = 0;
    if (!FindEmbeddedFont(id, &data, &size)) {
        return nullptr;
    }
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    ImFont* font = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(data, size, 0.f, &config);
    for (std::string* fallback : {&g_segoe, &g_yahei, &g_symbol}) {
        if (font != nullptr && !fallback->empty()) {
            ImFontConfig merge;
            merge.MergeMode = true;
            merge.FontDataOwnedByAtlas = false;
            ImGui::GetIO().Fonts->AddFontFromMemoryTTF(fallback->data(), (int)fallback->size(), 0.f, &merge);
        }
    }
    return font;
}

void SetUpWindowFonts() {
#ifdef _WIN32
    ReadWindowsFont(L"segoeui.ttf", &g_segoe);
    ReadWindowsFont(L"msyh.ttc", &g_yahei);
    ReadWindowsFont(L"seguisym.ttf", &g_symbol);
#else
    ReadSystemFont("sans-serif", &g_segoe);
    ReadSystemFont("sans-serif:lang=zh-cn", &g_yahei);
    ReadSystemFont("sans-serif:charset=2713", &g_symbol);
#endif
    g_semiBold = LoadFace(IDR_HUD_FONT_SEMIBOLD);
    g_bold = LoadFace(IDR_HUD_FONT_BOLD);
    if (g_semiBold == nullptr) {
        g_semiBold = ImGui::GetIO().Fonts->AddFontDefault();
    }
    if (g_bold == nullptr) {
        g_bold = g_semiBold;
    }
}

void SetUpWindowStyle(float dpiScale) {
    g_scale = dpiScale;
    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle();
    ImGui::StyleColorsDark(&style);
    style.WindowPadding = ImVec2(24.f, 18.f);
    style.ItemSpacing = ImVec2(8.f, 6.f);
    style.FramePadding = ImVec2(6.f, 3.f);
    style.WindowRounding = 0.f;
    style.ChildRounding = 0.f;
    style.PopupRounding = 0.f;
    style.FrameRounding = 0.f;
    style.ScrollbarRounding = 0.f;
    style.GrabRounding = 0.f;
    style.WindowBorderSize = 0.f;
    style.ChildBorderSize = 0.f;
    style.PopupBorderSize = 1.f;
    style.ScrollbarSize = 6.f;
    ImVec4* colors = style.Colors;
    colors[ImGuiCol_WindowBg] = ImGui::ColorConvertU32ToFloat4(kGround);
    colors[ImGuiCol_ChildBg] = ImVec4(0.f, 0.f, 0.f, 0.f);
    colors[ImGuiCol_PopupBg] = ImVec4(0.094f, 0.106f, 0.122f, 1.f);
    colors[ImGuiCol_Border] = ImGui::ColorConvertU32ToFloat4(kLine);
    colors[ImGuiCol_Text] = ImGui::ColorConvertU32ToFloat4(kInk);
    colors[ImGuiCol_FrameBg] = ImVec4(1.f, 1.f, 1.f, 0.06f);
    colors[ImGuiCol_FrameBgHovered] = ImVec4(1.f, 1.f, 1.f, 0.09f);
    colors[ImGuiCol_FrameBgActive] = ImVec4(1.f, 1.f, 1.f, 0.12f);
    colors[ImGuiCol_Header] = ImVec4(1.f, 1.f, 1.f, 0.06f);
    colors[ImGuiCol_HeaderHovered] = ImVec4(1.f, 1.f, 1.f, 0.09f);
    colors[ImGuiCol_HeaderActive] = ImVec4(1.f, 1.f, 1.f, 0.12f);
    colors[ImGuiCol_ScrollbarBg] = ImVec4(0.f, 0.f, 0.f, 0.f);
    colors[ImGuiCol_ScrollbarGrab] = ImVec4(1.f, 1.f, 1.f, 0.14f);
    colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(1.f, 1.f, 1.f, 0.22f);
    colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(1.f, 1.f, 1.f, 0.28f);
    colors[ImGuiCol_TextSelectedBg] = ImVec4(1.f, 1.f, 1.f, 0.18f);
    style.ScaleAllSizes(dpiScale);
    style.FontScaleDpi = dpiScale;
    style.FontSizeBase = kBody;
}

static void PushText(ImFont* font, float size, ImU32 color) {
    ImGui::PushFont(font, size);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
}

static void PopText() {
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

static void Words(ImFont* font, float size, ImU32 color, const std::string& text) {
    PushText(font, size, color);
    ImGui::PushTextWrapPos(0.f);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopTextWrapPos();
    PopText();
    Drawn("text", text);
}

static float TextWidth(ImFont* font, float size, const char* text) {
    ImGui::PushFont(font, size);
    float width = ImGui::CalcTextSize(text).x;
    ImGui::PopFont();
    return width;
}

static bool Link(const char* label, bool isMain = false, float size = kBody, ImU32 rest = kSoft) {
    ImGui::PushFont(g_semiBold, size);
    ImVec2 textSize = ImGui::CalcTextSize(label);
    ImVec2 at = ImGui::GetCursorScreenPos();
    bool isClicked = ImGui::InvisibleButton(label, ImVec2(textSize.x, textSize.y + Px(3.f)));
    Drawn("link", label);
    bool isHovered = ImGui::IsItemHovered();
    if (isHovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    ImU32 color = isMain || isHovered ? kInk : rest;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddText(at, color, label);
    if (isMain || isHovered) {
        float y = at.y + textSize.y + Px(1.f);
        HudLine(draw, ImVec2(at.x, y), ImVec2(at.x + textSize.x, y), color, Px(1.f));
    }
    ImGui::PopFont();
    return isClicked;
}

static void NextLink(const char* label, float gap = 22.f) {
    float width = TextWidth(g_semiBold, kBody, label);
    ImGui::SameLine(0.f, Px(gap));
    if (ImGui::GetContentRegionAvail().x < width) {
        ImGui::NewLine();
    }
}

static void Rule() {
    ImVec2 at = ImGui::GetCursorScreenPos();
    float width = ImGui::GetContentRegionAvail().x;
    HudLine(ImGui::GetWindowDrawList(), at, ImVec2(at.x + width, at.y), kLine, Px(1.f));
    ImGui::Dummy(ImVec2(width, Px(1.f)));
}

static void DashedRule(float y, float x0, float x1) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    for (float x = x0; x < x1; x += Px(10.f)) {
        HudLine(draw, ImVec2(x, y), ImVec2(x + Px(5.f) < x1 ? x + Px(5.f) : x1, y), kLine, Px(1.f));
    }
}

static void Mark(ImVec2 at, float lineHeight, RowMark mark) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float size = lineHeight * 0.5f;
    ImVec2 c(at.x + size * 0.5f + Px(2.f), at.y + lineHeight * 0.5f);
    float h = size * 0.5f;
    float thickness = Px(2.f);
    switch (mark) {
        case RowMark::Done: {
            ImVec2 points[3] = {ImVec2(c.x - h, c.y), ImVec2(c.x - h * 0.25f, c.y + h * 0.75f),
                                ImVec2(c.x + h, c.y - h * 0.8f)};
            draw->AddPolyline(points, 3, kGreen, thickness, ImDrawFlags_None);
            break;
        }
        case RowMark::Problem:
            HudLine(draw, ImVec2(c.x - h * 0.8f, c.y - h * 0.8f), ImVec2(c.x + h * 0.8f, c.y + h * 0.8f), kRed,
                    thickness);
            HudLine(draw, ImVec2(c.x - h * 0.8f, c.y + h * 0.8f), ImVec2(c.x + h * 0.8f, c.y - h * 0.8f), kRed,
                    thickness);
            break;
        case RowMark::Warning:
            HudLine(draw, ImVec2(c.x, c.y - h), ImVec2(c.x, c.y + h * 0.35f), kAmber, thickness);
            draw->AddCircleFilled(ImVec2(c.x, c.y + h * 0.85f), thickness * 0.6f, kAmber);
            break;
        case RowMark::Busy:
            draw->AddCircle(c, h * 0.7f - 0.5f, kMuted, 0, Px(1.5f), ImDrawFlags_StrokeCenter);
            break;
    }
}

static void Row(RowMark mark, const std::string& text, float size = kBody) {
    ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushFont(g_semiBold, size);
    float lineHeight = ImGui::GetTextLineHeight();
    ImGui::PopFont();
    Mark(at, lineHeight, mark);
    ImGui::Indent(Px(kRowIndent));
    Words(g_semiBold, size, mark == RowMark::Busy ? kSoft : kInk, text);
    ImGui::Unindent(Px(kRowIndent));
    if (g_drawn != nullptr) {
        static const char* const kinds[] = {"row-done", "row-busy", "row-warning", "row-problem"};
        g_drawn->back().kind = kinds[(int)mark];
    }
}

static float LineRight() { return ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x; }

static bool Header(const std::string& label, const char* link) {
    float right = LineRight();
    PushText(g_bold, kLabel, kMuted);
    ImGui::TextUnformatted(label.c_str());
    PopText();
    Drawn("label", label);
    if (link == nullptr) {
        return false;
    }
    float width = TextWidth(g_semiBold, kSmall, link);
    ImGui::SameLine(right - width);
    return Link(link, false, kSmall);
}

static void Triangle(ImVec2 at, float size, ImU32 color) {
    ImGui::GetWindowDrawList()->AddTriangleFilled(at, ImVec2(at.x + size, at.y),
                                                  ImVec2(at.x + size * 0.5f, at.y + size * 0.6f), color);
}

static void DrawMenu(UiResult* result, float right) {
    float dot = Px(2.f);
    float width = Px(22.f);
    ImGui::SetCursorPosX(right - width);
    ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushFont(g_bold, kLabel);
    float height = ImGui::GetTextLineHeight();
    ImGui::PopFont();
    if (ImGui::InvisibleButton("menu", ImVec2(width, height))) {
        ImGui::OpenPopup("menu-popup");
    }
    Drawn("menu", "\xE2\x8B\xAF");
    bool isHovered = ImGui::IsItemHovered();
    for (int i = 0; i < 3; i++) {
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(at.x + Px(4.f) + i * Px(7.f), at.y + height * 0.5f), dot,
                                                    isHovered ? kInk : kSoft);
    }
    ImGui::PushFont(g_semiBold, kBody);
    ImGui::SetNextWindowPos(ImVec2(at.x + width, at.y + height + Px(6.f)), ImGuiCond_Always, ImVec2(1.f, 0.f));
    if (ImGui::BeginPopup("menu-popup")) {
        struct MenuItem {
            const char* label;
            UiAction action;
        };
        static const MenuItem items[] = {{"Panel settings", UiAction::PanelSettings},
                                         {"Remove the HUD from CS2", UiAction::CleanUp},
                                         {"Open data folder", UiAction::OpenDataFolder},
                                         {"About", UiAction::About}};
        for (const MenuItem& item : items) {
            if (ImGui::Selectable(item.label)) {
                result->action = item.action;
            }
            Drawn("item", item.label);
        }
        ImGui::EndPopup();
    }
    ImGui::PopFont();
}

static const char* FollowWord(FollowMode mode) {
    switch (mode) {
        case FollowMode::Off:
            return "nobody";
        case FollowMode::Player:
            return "a player";
        default:
            return "you";
    }
}

[[maybe_unused]] static float DrawFollow(WindowUi* ui, UiResult* result) {
    float right = LineRight();
    PushText(g_semiBold, kSmall, kMuted);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Camera follows");
    PopText();
    ImGui::SameLine(0.f, Px(8.f));
    // On the label's baseline, which sits a frame's padding down for the SteamID64 field.
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ImGui::GetStyle().FramePadding.y);
    ImVec2 at = ImGui::GetCursorScreenPos();
    if (Link(FollowWord(ui->follow), false, kSmall)) {
        ImGui::OpenPopup("follow-popup");
    }
    ImVec2 end = ImGui::GetItemRectMax();
    Triangle(ImVec2(end.x + Px(4.f), at.y + Px(7.f)), Px(7.f), kSoft);
    if (ui->follow == FollowMode::Player) {
        ImGui::SameLine(0.f, Px(18.f));
        ImGui::PushFont(g_semiBold, kSmall);
        ImGui::SetNextItemWidth(Px(150.f));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.f, 0.f, 0.f, 0.f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.f, 0.f, 0.f, 0.f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.f, 0.f, 0.f, 0.f));
        if (ImGui::InputTextWithHint("##player", "SteamID64", ui->player, sizeof(ui->player),
                                     ImGuiInputTextFlags_CharsDecimal)) {
            result->action = UiAction::FollowChanged;
        }
        ImGui::PopStyleColor(3);
        Drawn("input", ui->player);
        ImVec2 min = ImGui::GetItemRectMin();
        ImVec2 max = ImGui::GetItemRectMax();
        bool isActive = ImGui::IsItemActive();
        HudLine(ImGui::GetWindowDrawList(), ImVec2(min.x, max.y), ImVec2(max.x, max.y),
                isActive || ImGui::IsItemHovered() ? kSoft : kLine, Px(1.f));
        ImGui::PopFont();
    }
    ImGui::PushFont(g_semiBold, kBody);
    ImGui::SetNextWindowPos(ImVec2(at.x, at.y - Px(6.f)), ImGuiCond_Always, ImVec2(0.f, 1.f));
    if (ImGui::BeginPopup("follow-popup")) {
        for (FollowMode mode : {FollowMode::Auto, FollowMode::Off, FollowMode::Player}) {
            if (ImGui::Selectable(FollowWord(mode), ui->follow == mode)) {
                ui->follow = mode;
                result->action = UiAction::FollowChanged;
            }
            Drawn("item", FollowWord(mode));
        }
        ImGui::EndPopup();
    }
    ImGui::PopFont();
    return right;
}

static void DrawChecks(const WindowUi& ui, float right) {
    if (!ui.checks.isKnown || (ui.checks.isSteamRunning && !ui.checks.isCs2Running)) {
        return;
    }
    RowMark mark = ui.checks.isSteamRunning ? RowMark::Warning : RowMark::Problem;
    const char* text = ui.checks.isSteamRunning ? "CS2 is open" : "Steam isn't running";
    float markWidth = Px(18.f);
    float total = markWidth + TextWidth(g_semiBold, kSmall, text);
    ImGui::SameLine(right - total);
    ImGui::PushFont(g_semiBold, kSmall);
    float lineHeight = ImGui::GetTextLineHeight();
    ImVec2 at = ImGui::GetCursorScreenPos();
    at.y += ImGui::GetStyle().FramePadding.y;
    Mark(at, lineHeight, mark);
    ImGui::GetWindowDrawList()->AddText(ImVec2(at.x + markWidth, at.y), kSoft, text);
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(total, lineHeight));
    Drawn("checks", text);
}

static void DrawCredits(UiResult* result) {
    if (Link("HOUNGOUNGAGNE on YouTube", false, kSmall, kMuted)) {
        result->action = UiAction::OpenYouTube;
    }
    ImGui::SameLine(0.f, Px(18.f));
    if (Link("kauffinger on X", false, kSmall, kMuted)) {
        result->action = UiAction::OpenX;
    }
    ImGui::SameLine();
}

static void DrawReady(WindowUi* ui, UiResult* result) {
    float right = LineRight();
    DrawCredits(result);
    DrawMenu(result, right);
    ImGui::Dummy(ImVec2(0.f, Px(6.f)));

    ImVec2 at = ImGui::GetCursorScreenPos();
    float width = ImGui::GetContentRegionAvail().x;
    float height = Px(128.f);
    if (ImGui::InvisibleButton("drop", ImVec2(width, height))) {
        result->action = UiAction::OpenDemo;
    }
    Drawn("drop", "Drop a demo here");
    bool isHovered = ImGui::IsItemHovered();
    if (isHovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    DashedRule(at.y, at.x, at.x + width);
    DashedRule(at.y + height, at.x, at.x + width);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const char* title = "Drop a demo here";
    const char* open = "Open demo\xE2\x80\xA6";
    ImGui::PushFont(g_semiBold, kTitle);
    ImVec2 titleSize = ImGui::CalcTextSize(title);
    draw->AddText(ImVec2(at.x + (width - titleSize.x) * 0.5f, at.y + height * 0.5f - titleSize.y), kInk, title);
    ImGui::PopFont();
    ImGui::PushFont(g_semiBold, kBody);
    ImVec2 openSize = ImGui::CalcTextSize(open);
    ImVec2 openAt(at.x + (width - openSize.x) * 0.5f, at.y + height * 0.5f + Px(8.f));
    draw->AddText(openAt, isHovered ? kInk : kSoft, open);
    HudLine(draw, ImVec2(openAt.x, openAt.y + openSize.y + Px(1.f)),
            ImVec2(openAt.x + openSize.x, openAt.y + openSize.y + Px(1.f)), isHovered ? kInk : kSoft, Px(1.f));
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0.f, Px(8.f)));

    if (!ui->recent.empty()) {
        PushText(g_bold, kLabel, kMuted);
        ImGui::TextUnformatted("RECENT");
        PopText();
        ImGui::PushFont(g_semiBold, kBody);
        float rowHeight = ImGui::GetTextLineHeight() + Px(8.f);
        for (size_t i = 0; i < ui->recent.size(); i++) {
            const RecentItem& item = ui->recent[i];
            ImGui::PushID((int)i);
            ImVec2 rowAt = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("recent", ImVec2(width, rowHeight))) {
                result->action = UiAction::PlayRecent;
                result->index = (int)i;
            }
            Drawn("recent", item.name + "  " + item.detail);
            bool isRowHovered = ImGui::IsItemHovered();
            if (isRowHovered) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            }
            ImGui::PushFont(g_semiBold, kSmall);
            float detailWidth = ImGui::CalcTextSize(item.detail.c_str()).x;
            float textTop = rowAt.y + Px(4.f);
            draw->AddText(ImVec2(rowAt.x + width - detailWidth, textTop + Px(2.f)), kMuted, item.detail.c_str());
            ImGui::PopFont();
            float nameRight = rowAt.x + width - detailWidth - Px(16.f);
            draw->PushClipRect(ImVec2(rowAt.x, rowAt.y), ImVec2(nameRight, rowAt.y + rowHeight), true);
            draw->AddText(ImVec2(rowAt.x, textTop), isRowHovered ? kInk : kSoft, item.name.c_str());
            if (isRowHovered) {
                float nameWidth = ImGui::CalcTextSize(item.name.c_str()).x;
                float y = textTop + ImGui::GetTextLineHeight() + Px(1.f);
                HudLine(draw, ImVec2(rowAt.x, y), ImVec2(rowAt.x + nameWidth, y), kInk, Px(1.f));
            }
            draw->PopClipRect();
            if (i + 1 < ui->recent.size()) {
                HudLine(draw, ImVec2(rowAt.x, rowAt.y + rowHeight), ImVec2(rowAt.x + width, rowAt.y + rowHeight),
                        IM_COL32(255, 255, 255, 16), Px(1.f));
            }
            ImGui::PopID();
        }
        ImGui::PopFont();
    }
    if (!ui->note.empty()) {
        ImGui::Dummy(ImVec2(0.f, Px(4.f)));
        Words(g_semiBold, kSmall, kAmber, ui->note);
    }
}

static void DrawQuestion(const SessionView& session, UiResult* result) {
    if (session.question.empty()) {
        return;
    }
    ImGui::Dummy(ImVec2(0.f, Px(6.f)));
    Words(g_semiBold, kBody, kAmber, session.question);
    if (Link("Close it", true)) {
        result->action = UiAction::AnswerYes;
    }
    NextLink("Leave it open");
    if (Link("Leave it open")) {
        result->action = UiAction::AnswerNo;
    }
}

static void DrawScore(const SessionView& session) {
    const WindowScore& score = session.score;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImGui::Dummy(ImVec2(0.f, Px(14.f)));
    std::string percent = std::to_string(ScorePercent(score.accurate, score.firstShots)) + "%";
    PushText(g_bold, kScore, kInk);
    ImGui::TextUnformatted(percent.c_str());
    PopText();
    Drawn("score", percent);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - Px(8.f));
    std::string caption = std::to_string(score.accurate) + " of " + score.owner + " " +
                          std::to_string(score.firstShots) + " first shots accurate";
    if (score.tagged > 0) {
        caption += ", " + std::to_string(score.tagged) + " of them tagged";
    }
    Words(g_semiBold, kBody, kInk, caption);

    float width = ImGui::GetContentRegionAvail().x;
    ImVec2 at = ImGui::GetCursorScreenPos();
    float barTop = at.y + Px(12.f);
    float barBottom = barTop + Px(4.f);
    HudFillRect(draw, ImVec2(at.x, barTop), ImVec2(at.x + width, barBottom), kLine);
    HudFillRect(draw, ImVec2(at.x, barTop), ImVec2(at.x + width * score.accurate / score.firstShots, barBottom),
                kGreen);
    bool hasPooled = score.pooledDemos > 0 && score.pooledFirstShots > 0;
    auto tick = [&](float x, float top, float bottom) {
        HudFillRect(draw, ImVec2(x - Px(1.f), top), ImVec2(x + Px(1.f), bottom), kInk);
    };
    if (hasPooled) {
        tick(at.x + width * score.pooledAccurate / score.pooledFirstShots, barTop - Px(5.f), barBottom + Px(5.f));
    }
    ImGui::Dummy(ImVec2(width, Px(26.f)));
    if (hasPooled) {
        std::string which = score.pooledDemos == 1 ? "the other demo"
                                                   : "the last " + std::to_string(score.pooledDemos) + " other demos";
        std::string text = std::to_string(ScorePercent(score.pooledAccurate, score.pooledFirstShots)) + "% in " + which;
        ImVec2 line = ImGui::GetCursorScreenPos();
        ImGui::PushFont(g_semiBold, kSmall);
        float height = ImGui::GetTextLineHeight();
        ImGui::PopFont();
        tick(line.x + Px(1.f), line.y + height * 0.2f, line.y + height * 0.8f);
        ImGui::Indent(Px(10.f));
        Words(g_semiBold, kSmall, kSoft, text);
        ImGui::Unindent(Px(10.f));
    }
    if (!session.breakdown.empty()) {
        Words(g_semiBold, kSmall, kMuted, session.breakdown);
    }
    if (!session.practise.empty()) {
        ImGui::Dummy(ImVec2(0.f, Px(14.f)));
        Words(g_semiBold, kBody, kInk, session.practise);
    }
}

static void DrawSummary(const SessionView& session) {
    if (session.hasScore) {
        DrawScore(session);
        return;
    }
    std::vector<std::string> lines = SummaryRows(session);
    if (lines.empty()) {
        return;
    }
    ImGui::Dummy(ImVec2(0.f, Px(10.f)));
    for (size_t i = 0; i < lines.size(); i++) {
        if (i == 0) {
            Words(g_semiBold, kSmall, kMuted, lines[i]);
        } else {
            Words(g_semiBold, kBody, kInk, lines[i]);
        }
    }
}

static void DrawSessionTop(WindowUi* ui) {
    float right = LineRight();
    const char* details = ui->isDetailsOpen ? "Hide details" : "Details";
    float wrap = right - TextWidth(g_semiBold, kSmall, details) - Px(24.f);
    std::string title = ui->isCleanup ? "Remove the HUD from " + ui->game : ui->demoName;
    ImVec2 start = ImGui::GetCursorPos();
    PushText(g_semiBold, kTitle, kInk);
    float titleHeight = ImGui::GetTextLineHeight();
    float titleWidth = ImGui::CalcTextSize(title.c_str()).x;
    ImGui::PushTextWrapPos(wrap);
    ImGui::TextUnformatted(title.c_str());
    ImGui::PopTextWrapPos();
    PopText();
    Drawn("title", title);
    float below = ImGui::GetCursorPosY();
    if (!ui->isCleanup && !ui->mapName.empty()) {
        ImGui::PushFont(g_semiBold, kBody);
        float mapX = start.x + titleWidth + Px(12.f);
        if (mapX + ImGui::CalcTextSize(ui->mapName.c_str()).x < wrap) {
            ImGui::SetCursorPos(ImVec2(mapX, start.y + (titleHeight - ImGui::GetTextLineHeight()) * 0.7f));
            PushText(g_semiBold, kBody, kMuted);
            ImGui::TextUnformatted(ui->mapName.c_str());
            PopText();
            Drawn("text", ui->mapName);
        }
        ImGui::PopFont();
    }
    ImGui::PushFont(g_semiBold, kSmall);
    float smallHeight = ImGui::GetTextLineHeight();
    ImGui::PopFont();
    ImGui::SetCursorPos(
        ImVec2(right - TextWidth(g_semiBold, kSmall, details), start.y + (titleHeight - smallHeight) * 0.5f));
    if (Link(details, false, kSmall)) {
        ui->isDetailsOpen = !ui->isDetailsOpen;
    }
    ImGui::SetCursorPosY(below);
    ImGui::Dummy(ImVec2(0.f, Px(6.f)));
}

static void DrawDetails(const SessionView& session) {
    ImGui::PushFont(g_semiBold, kSmall);
    ImGui::PushStyleColor(ImGuiCol_Text, kSoft);
    ImGui::PushTextWrapPos(0.f);
    for (const std::string& line : session.log) {
        ImGui::TextUnformatted(line.empty() ? " " : line.c_str());
        Drawn("log", line);
    }
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - Px(4.f)) {
        ImGui::SetScrollHereY(1.f);
    }
}

static void DrawAbout(WindowUi* ui) {
    if (Header("ABOUT", "Close")) {
        ui->about.clear();
        return;
    }
    ImGui::Dummy(ImVec2(0.f, Px(6.f)));
    Words(g_semiBold, kSmall, kSoft, ui->about);
}

// --- Preview: the demo's players before it plays ---

static const char* TeamLabel(int team) {
    return team == kHudTeamCt ? "STARTED CT" : team == kHudTeamT ? "STARTED T" : "PLAYERS";
}

static std::string PreviewName(const SessionView& session, const PreviewPlayer& player) {
    std::string name = player.name.empty() ? "?" : player.name;
    if (player.steamId != 0 && player.steamId == session.previewYou) {
        name += " (you)";
    }
    return name;
}

static void DrawPreview(WindowUi* ui, UiResult* result) {
    const SessionView& session = *ui->session;
    if (!session.isPreviewReady) {
        for (const std::string& refusal : session.refusals) {
            Row(RowMark::Problem, refusal);
        }
        if (!session.isFinished) {
            Row(RowMark::Busy, "Reading the demo's players");
            Words(g_semiBold, kSmall, kMuted, "About 10 s for a whole match. CS2 reuses what's read.");
        } else if (session.refusals.empty()) {
            Row(RowMark::Warning, "The players couldn't be read. Play follows you when you're in the demo.");
        }
        return;
    }
    if (session.previewPlayers.empty()) {
        Row(RowMark::Warning, "No players in this demo's match.");
        return;
    }
    std::vector<int> teams;
    for (const PreviewPlayer& player : session.previewPlayers) {
        if (std::find(teams.begin(), teams.end(), player.team) == teams.end()) {
            teams.push_back(player.team);
        }
    }
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImVec2 origin = ImGui::GetCursorScreenPos();
    float width = ImGui::GetContentRegionAvail().x;
    float gap = Px(24.f);
    int columns = teams.size() >= 2 ? 2 : 1;
    float columnWidth = (width - gap * (float)(columns - 1)) / (float)columns;
    ImGui::PushFont(g_bold, kLabel);
    float labelHeight = ImGui::GetTextLineHeight() + Px(8.f);
    ImGui::PopFont();
    ImGui::PushFont(g_semiBold, kBody);
    float rowHeight = ImGui::GetTextLineHeight() + Px(10.f);
    ImGui::PopFont();
    float bottom = origin.y;
    for (size_t t = 0; t < teams.size(); t++) {
        // A third group (team unknown) goes under the first column.
        int column = columns == 2 ? (int)(t % 2) : 0;
        float x = origin.x + (float)column * (columnWidth + gap);
        float y = origin.y;
        if (t >= 2) {
            y = bottom + Px(10.f);
        }
        ImGui::PushFont(g_bold, kLabel);
        draw->AddText(ImVec2(x, y), kMuted, TeamLabel(teams[t]));
        const char* kd = "K \xE2\x80\x93 D \xC2\xB7 A";
        draw->AddText(ImVec2(x + columnWidth - ImGui::CalcTextSize(kd).x, y), kMuted, kd);
        ImGui::PopFont();
        Drawn("label", TeamLabel(teams[t]));
        y += labelHeight;
        HudLine(draw, ImVec2(x, y - Px(3.f)), ImVec2(x + columnWidth, y - Px(3.f)), kLine, Px(1.f));
        for (size_t i = 0; i < session.previewPlayers.size(); i++) {
            const PreviewPlayer& player = session.previewPlayers[i];
            if (player.team != teams[t]) {
                continue;
            }
            ImGui::PushID((int)i);
            ImGui::SetCursorScreenPos(ImVec2(x, y));
            bool canPick = player.steamId != 0;
            bool isClicked = ImGui::InvisibleButton("player", ImVec2(columnWidth, rowHeight));
            bool isHovered = canPick && ImGui::IsItemHovered();
            bool isSelected = canPick && player.steamId == ui->selected;
            std::string name = PreviewName(session, player);
            Drawn(isSelected ? "player-selected" : "player", name);
            if (isClicked && canPick) {
                result->action = UiAction::PreviewPick;
                result->index = (int)i;
            }
            if (isHovered) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            }
            ImGui::PushFont(g_semiBold, kBody);
            float textTop = y + Px(5.f);
            std::string score = std::to_string(player.kills) + " \xE2\x80\x93 " + std::to_string(player.deaths) +
                                " \xC2\xB7 " + std::to_string(player.assists);
            float scoreWidth = ImGui::CalcTextSize(score.c_str()).x;
            ImU32 color = !canPick ? kMuted : isSelected || isHovered ? kInk : kSoft;
            float nameLeft = x + Px(10.f);
            draw->PushClipRect(ImVec2(nameLeft, y), ImVec2(x + columnWidth - scoreWidth - Px(10.f), y + rowHeight),
                               true);
            draw->AddText(ImVec2(nameLeft, textTop), color, name.c_str());
            draw->PopClipRect();
            draw->AddText(ImVec2(x + columnWidth - scoreWidth, textTop), isSelected ? kInk : kMuted, score.c_str());
            ImGui::PopFont();
            if (isSelected) {
                HudFillRect(draw, ImVec2(x, y + Px(5.f)), ImVec2(x + Px(2.f), y + rowHeight - Px(5.f)), kGreen);
            }
            ImGui::PopID();
            y += rowHeight;
        }
        bottom = std::max(bottom, y);
    }
    ImGui::SetCursorScreenPos(ImVec2(origin.x, bottom + Px(6.f)));
    ImGui::Dummy(ImVec2(width, Px(1.f)));
    bool hasBots = std::any_of(session.previewPlayers.begin(), session.previewPlayers.end(),
                               [](const PreviewPlayer& player) { return player.steamId == 0; });
    Words(g_semiBold, kSmall, kMuted,
          hasBots ? "Pick who the camera follows. Bots can't be picked." : "Pick who the camera follows.");
}

static void DrawPreviewFooter(WindowUi* ui, UiResult* result) {
    const SessionView& session = *ui->session;
    bool canPlay = session.isPreviewReady || session.isFinished;
    if (canPlay) {
        if (Link("Play", true)) {
            result->action = UiAction::PreviewPlay;
        }
        NextLink("Back");
    }
    if (Link("Back")) {
        result->action = UiAction::Back;
    }
    if (!canPlay) {
        return;
    }
    std::string who = "nobody";
    if (ui->selected == 0 && !session.isPreviewReady) {
        who = "you, when you're in the demo";
    }
    for (const PreviewPlayer& player : session.previewPlayers) {
        if (player.steamId != 0 && player.steamId == ui->selected) {
            who = PreviewName(session, player);
        }
    }
    std::string text = "Camera follows " + who;
    float right = LineRight();
    float textWidth = TextWidth(g_semiBold, kSmall, text.c_str());
    ImGui::SameLine(std::max(ImGui::GetCursorPosX(), right - textWidth));
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + Px(2.f));
    PushText(g_semiBold, kSmall, kMuted);
    ImGui::TextUnformatted(text.c_str());
    PopText();
    Drawn("text", text);
}

// --- The followed player's match, after CS2 closes ---

static std::string Ratio(int part, int whole) {
    if (whole <= 0) {
        return std::to_string(part) + ".00";
    }
    char text[16];
    snprintf(text, sizeof(text), "%.2f", (double)part / whole);
    return text;
}

static void Section(const char* label) {
    ImGui::Dummy(ImVec2(0.f, Px(12.f)));
    PushText(g_bold, kLabel, kMuted);
    ImGui::TextUnformatted(label);
    PopText();
    Drawn("label", label);
    Rule();
    ImGui::Dummy(ImVec2(0.f, Px(2.f)));
}

static std::string Joined(const std::vector<std::string>& parts) {
    std::string text;
    for (const std::string& part : parts) {
        text += (text.empty() ? "" : "  \xC2\xB7  ") + part;
    }
    return text;
}

// Every shot of the bad-shot guns by speed band: the accurate ones by their share of max speed, then the rest.
static void DrawShotBands(const WindowStats& st, int core, int accurate) {
    static constexpr ImU32 kGreenSoft = IM_COL32(163, 227, 91, 170);
    const struct {
        const char* name;
        const char* range;
        int count;
        ImU32 color;
    } rows[] = {{"PERFECT",
                 "30\xE2\x80\x93"
                 "34% speed",
                 st.Get("core_accurate_perfect"), kGreen},
                {"ACCURATE MOVING",
                 "3\xE2\x80\x93"
                 "30%",
                 st.Get("core_accurate_moving"), kGreenSoft},
                {"STATIC",
                 "0\xE2\x80\x93"
                 "3%",
                 st.Get("core_accurate_static"), kInk},
                {"INACCURATE", "moving, in air or recovering", core - accurate, kRed}};
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float width = ImGui::GetContentRegionAvail().x;
    ImGui::PushFont(g_semiBold, kBody);
    float rowHeight = ImGui::GetTextLineHeight() + Px(10.f);
    float percentColumn = ImGui::CalcTextSize("100%").x;
    float countColumn = ImGui::CalcTextSize("0000").x;
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0.f, Px(4.f)));
    for (size_t i = 0; i < std::size(rows); i++) {
        ImVec2 at = ImGui::GetCursorScreenPos();
        float top = at.y + Px(5.f);
        ImGui::PushFont(g_bold, kBody);
        draw->AddText(ImVec2(at.x, top), rows[i].color, rows[i].name);
        float nameWidth = ImGui::CalcTextSize(rows[i].name).x;
        float nameHeight = ImGui::GetTextLineHeight();
        std::string count = std::to_string(rows[i].count);
        float countWidth = ImGui::CalcTextSize(count.c_str()).x;
        float countRight = at.x + width - percentColumn - Px(24.f);
        draw->AddText(ImVec2(countRight - countWidth, top), kInk, count.c_str());
        ImGui::PopFont();
        ImGui::PushFont(g_semiBold, kSmall);
        float rangeHeight = ImGui::GetTextLineHeight();
        draw->PushClipRect(at, ImVec2(countRight - countColumn, at.y + rowHeight), true);
        draw->AddText(ImVec2(at.x + nameWidth + Px(10.f), top + (nameHeight - rangeHeight) * 0.7f), kMuted,
                      rows[i].range);
        draw->PopClipRect();
        ImGui::PopFont();
        ImGui::PushFont(g_semiBold, kBody);
        std::string percent = std::to_string(ScorePercent(rows[i].count, core)) + "%";
        draw->AddText(ImVec2(at.x + width - ImGui::CalcTextSize(percent.c_str()).x, top), kSoft, percent.c_str());
        ImGui::PopFont();
        if (i + 1 < std::size(rows)) {
            HudLine(draw, ImVec2(at.x, at.y + rowHeight), ImVec2(at.x + width, at.y + rowHeight),
                    IM_COL32(255, 255, 255, 16), Px(1.f));
        }
        ImGui::Dummy(ImVec2(width, rowHeight));
        Drawn("band", std::string(rows[i].name) + " " + count + " " + percent);
    }
}

static void DrawStats(const SessionView& session) {
    const WindowStats& st = session.stats;
    if (!st.isKnown) {
        return;
    }
    int kills = st.Get("kills"), deaths = st.Get("deaths");

    Section("MATCH");
    Words(g_semiBold, kBody, kInk,
          Joined({std::to_string(kills) + " kills", std::to_string(deaths) + " deaths",
                  std::to_string(st.Get("assists")) + " assists", "K/D " + Ratio(kills, deaths)}));
    std::vector<std::string> line;
    if (kills > 0) {
        line.push_back(std::to_string(ScorePercent(st.Get("headshots"), kills)) + "% headshots");
    }
    line.push_back("opening duels " + std::to_string(st.Get("opening_kills")) + " won, " +
                   std::to_string(st.Get("opening_deaths")) + " lost");
    if (st.Get("rounds") > 0) {
        line.push_back(std::to_string(st.Get("rounds")) + " rounds");
    }
    Words(g_semiBold, kSmall, kSoft, Joined(line));
    line.clear();
    for (int n = 2; n <= 5; n++) {
        int rounds = st.Get(("rounds_" + std::to_string(n) + "k").c_str());
        if (rounds > 0) {
            line.push_back(std::to_string(rounds) + "\xC3\x97 " + std::to_string(n) + "K");
        }
    }
    if (st.Get("kill_distance_m", -1) >= 0) {
        line.push_back("kills at a median " + std::to_string(st.Get("kill_distance_m")) + " m");
    }
    static const struct {
        const char* key;
        const char* name;
    } kNotes[] = {{"wallbangs", "wallbang"},      {"through_smoke", "through smoke"}, {"no_scope", "no scope"},
                  {"blind_kills", "while blind"}, {"flash_assists", "flash assist"},  {"team_kills", "team kill"}};
    for (const auto& note : kNotes) {
        if (st.Get(note.key) > 0) {
            line.push_back(std::to_string(st.Get(note.key)) + " " + note.name);
        }
    }
    if (!line.empty()) {
        Words(g_semiBold, kSmall, kMuted, Joined(line));
    }

    Section("SHOOTING");
    int shots = st.Get("shots");
    line.clear();
    line.push_back(std::to_string(shots) + " shots");
    int hit = st.Get("shots_hit_enemy", -1);
    if (hit >= 0) {
        line.push_back(std::to_string(hit) + " hit an enemy (" + std::to_string(ScorePercent(hit, shots)) + "%)");
    }
    line.push_back("took " + std::to_string(st.Get("hits_taken")) + " hits");
    Words(g_semiBold, kBody, kInk, Joined(line));
    int core = st.Get("core_shots");
    if (core > 0) {
        int accurate = st.Get("core_shots_accurate");
        ImGui::Dummy(ImVec2(0.f, Px(4.f)));
        Words(g_semiBold, kBody, kInk,
              std::to_string(ScorePercent(accurate, core)) + "% accurate \xC2\xB7 " + std::to_string(accurate) +
                  " of " + std::to_string(core) + " shots");
        Words(g_semiBold, kSmall, kMuted,
              "Every shot of the rifles and the Desert Eagle, the guns of \xE2\x97\x81 BAD SHOT \xE2\x96\xB7");
        DrawShotBands(st, core, accurate);
        ImGui::Dummy(ImVec2(0.f, Px(6.f)));
    }
    int bad = st.Get("bad_duel_shots");
    Words(g_semiBold, kSmall, kSoft,
          std::to_string(bad) + " bad first shot" + (bad == 1 ? "" : "s") +
              " before a kill or death, rifles and Deagle (\xE2\x97\x81 BAD SHOT \xE2\x96\xB7 in game)");

    if (!st.weapons.empty()) {
        Section("FIRST SHOTS BY WEAPON");
        ImDrawList* draw = ImGui::GetWindowDrawList();
        float width = ImGui::GetContentRegionAvail().x;
        size_t shown = 0;
        for (const WindowWeapon& weapon : st.weapons) {
            if (shown++ == 6) {
                break;
            }
            ImVec2 at = ImGui::GetCursorScreenPos();
            ImGui::PushFont(g_semiBold, kBody);
            float lineHeight = ImGui::GetTextLineHeight();
            std::string right = std::to_string(ScorePercent(weapon.accurate, weapon.firstShots)) + "%  of " +
                                std::to_string(weapon.firstShots);
            float rightWidth = ImGui::CalcTextSize(right.c_str()).x;
            draw->AddText(at, kSoft, weapon.name.c_str());
            draw->AddText(ImVec2(at.x + width - rightWidth, at.y), kInk, right.c_str());
            ImGui::PopFont();
            float barTop = at.y + lineHeight + Px(3.f);
            float fill = weapon.firstShots > 0 ? (float)weapon.accurate / (float)weapon.firstShots : 0.f;
            HudFillRect(draw, ImVec2(at.x, barTop), ImVec2(at.x + width, barTop + Px(2.f)), kLine);
            HudFillRect(draw, ImVec2(at.x, barTop), ImVec2(at.x + width * fill, barTop + Px(2.f)), kGreen);
            ImGui::Dummy(ImVec2(width, lineHeight + Px(10.f)));
            Drawn("weapon", weapon.name + " " + right);
        }
    }
}

UiResult DrawWindowUi(WindowUi* ui) {
    UiResult result;
    g_drawn = ui->drawn;
    if (g_drawn != nullptr) {
        g_drawn->clear();
    }
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0.f, 0.f));
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::PushFont(g_semiBold, kBody);
    ImGui::Begin("cs-demo-ui", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);

    bool isReady = ui->phase == WindowPhase::Ready;
    float footerHeight = Px(44.f);
    ImGui::BeginChild("body", ImVec2(0.f, -footerHeight), ImGuiChildFlags_None);
    const SessionView* session = ui->session;
    if (!ui->about.empty()) {
        DrawAbout(ui);
    } else if (isReady || session == nullptr) {
        DrawReady(ui, &result);
    } else if (ui->phase == WindowPhase::Preview) {
        DrawSessionTop(ui);
        if (ui->isDetailsOpen) {
            ImGui::BeginChild("log", ImVec2(0.f, 0.f), ImGuiChildFlags_None);
            DrawDetails(*session);
            ImGui::EndChild();
        } else {
            DrawPreview(ui, &result);
        }
    } else {
        bool isDone = ui->phase == WindowPhase::Done;
        DrawSessionTop(ui);
        if (ui->isDetailsOpen) {
            ImGui::BeginChild("log", ImVec2(0.f, 0.f), ImGuiChildFlags_None);
            DrawDetails(*session);
            ImGui::EndChild();
        } else if (isDone) {
            for (const WindowRow& row : OutcomeRows(*session, ui->game, ui->isCleanup)) {
                Row(row.mark, row.text);
            }
            DrawSummary(*session);
            DrawStats(*session);
        } else {
            for (const WindowRow& row : ProgressRows(*session, ui->game)) {
                Row(row.mark, row.text);
            }
            DrawQuestion(*session, &result);
        }
        if (!ui->note.empty() && !ui->isDetailsOpen) {
            ImGui::Dummy(ImVec2(0.f, Px(6.f)));
            Words(g_semiBold, kSmall, kSoft, ui->note);
        }
    }
    ImGui::EndChild();

    Rule();
    ImGui::Dummy(ImVec2(0.f, Px(4.f)));
    if (isReady || session == nullptr) {
        float right = LineRight();
        PushText(g_semiBold, kSmall, kMuted);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Drop a demo to see its players");
        PopText();
        DrawChecks(*ui, right);
    } else if (ui->phase == WindowPhase::Preview) {
        DrawPreviewFooter(ui, &result);
    } else if (ui->phase == WindowPhase::Busy) {
        if (ui->isDetailsOpen) {
            if (Link("Copy log")) {
                result.action = UiAction::CopyLog;
            }
        } else if (session->isRunning && !session->isClosed) {
            Words(g_semiBold, kBody, kSoft, "Close " + ui->game + " to finish.");
        } else if (!session->isClosed && !ui->isCleanup) {
            if (Link("Cancel")) {
                result.action = UiAction::Cancel;
            }
        }
    } else {
        bool hasAny = false;
        auto next = [&](const char* label) {
            if (hasAny) {
                NextLink(label);
            }
            hasAny = true;
        };
        if (!ui->isCleanup && !ui->demoName.empty()) {
            const char* again = session->isRunning ? "Watch again" : "Try again";
            next(again);
            if (Link(again, true)) {
                result.action = UiAction::PlayAgain;
            }
        }
        if (!ui->isCleanup && !ui->demoName.empty() && session->isRunning) {
            next("Watch other player");
            if (Link("Watch other player")) {
                result.action = UiAction::WatchOtherPlayer;
            }
        }
        next("Watch other demo");
        if (Link("Watch other demo", ui->isCleanup)) {
            result.action = UiAction::Back;
        }
        if (NeedsCleanup(*session)) {
            next("Try removing again");
            if (Link("Try removing again")) {
                result.action = UiAction::RetryCleanup;
            }
        }
        if (session->hasRecordings) {
            next("Recordings");
            if (Link("Recordings")) {
                result.action = UiAction::OpenRecordings;
            }
        }
        if (ui->isDetailsOpen) {
            next("Copy log");
            if (Link("Copy log")) {
                result.action = UiAction::CopyLog;
            }
        }
    }

    if (ui->phase != WindowPhase::Busy && ui->about.empty() && result.action == UiAction::None &&
        ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_O) && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup)) {
        result.action = UiAction::OpenDemo;
    }

    ImGui::End();
    ImGui::PopFont();
    g_drawn = nullptr;
    return result;
}
