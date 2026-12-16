#include "command_line.h"

namespace {

bool IsSpace(wchar_t c) { return c == L' ' || c == L'\t'; }

wchar_t AsciiLower(wchar_t c) { return c >= L'A' && c <= L'Z' ? (wchar_t)(c - L'A' + L'a') : c; }

}  // namespace

bool SetsConvar(const std::vector<std::wstring>& extra, const std::wstring& convar) {
    for (const std::wstring& argument : extra) {
        if (argument.size() < convar.size() || (argument.size() > convar.size() && !IsSpace(argument[convar.size()]))) {
            continue;
        }
        bool same = true;
        for (size_t i = 0; i < convar.size() && same; i++) {
            same = AsciiLower(argument[i]) == AsciiLower(convar[i]);
        }
        if (same) {
            return true;
        }
    }
    return false;
}

bool IsBasicLatin(const std::wstring& text) {
    for (wchar_t c : text) {
        if (c > 0x7f) {
            return false;
        }
    }
    return true;
}
