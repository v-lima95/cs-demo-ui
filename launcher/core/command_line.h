#pragma once

#include <string>
#include <vector>

// 2 forces TrueView on every demo (docs/validation.md, finding 55).
inline constexpr wchar_t kDemoPredict[] = L"+cl_demo_predict";

bool SetsConvar(const std::vector<std::wstring>& extra, const std::wstring& convar);

bool IsBasicLatin(const std::wstring& text);
