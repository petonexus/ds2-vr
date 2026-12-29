// Conservative DXGI name check shared by the launcher and the private OFXR route.
// A matching product name is a prerequisite for the option, not a driver capability test.
#pragma once

#include <string_view>

namespace core {

constexpr bool DlssgCardName(std::wstring_view name) {
    if (name.starts_with(L"NVIDIA ")) name.remove_prefix(7);
    constexpr std::wstring_view family = L"GeForce RTX ";
    if (!name.starts_with(family)) return false;
    name.remove_prefix(family.size());
    const auto digit = [](wchar_t ch) { return ch >= L'0' && ch <= L'9'; };
    return name.size() >= 4 && name[0] >= L'4' && name[0] <= L'9' && digit(name[1]) && digit(name[2]) && digit(name[3]) &&
           (name.size() == 4 || !digit(name[4]));
}

}  // namespace core
