#pragma once

#include <algorithm>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>

namespace player {

void OpenPlayerPage(const std::wstring& url);

// Serve constructs one IPv4 loopback address with a 24-byte token. Do not pass
// arbitrary text, other hosts or extra switches to either browser entry point.
inline bool PlayerPageUrl(std::wstring_view url) {
    constexpr std::wstring_view prefix = L"http://127.0.0.1:";
    if (!url.starts_with(prefix)) return false;
    url.remove_prefix(prefix.size());
    const auto end = url.find(L'/');
    if (!end || end > 5 || url.front() == L'0') return false;
    unsigned port = 0;
    for (const auto digit : url.substr(0, end)) {
        if (digit < L'0' || digit > L'9') return false;
        port = port * 10 + static_cast<unsigned>(digit - L'0');
    }
    url.remove_prefix(end + 1);
    return port <= 65535 && url.size() == 49 && url.back() == L'/' &&
           url.substr(0, 48).find_first_not_of(L"0123456789abcdef") == url.npos;
}

// Keep the same origin in the app window and the default browser. Dependencies
// are explicit so a test cannot accidentally open a browser or inspect a profile.
inline bool ShowPlayerPage(const std::wstring& url, long width, long height, const auto& program_files,
                           const auto& installed, const auto& start, const auto& fallback) {
    if (!PlayerPageUrl(url)) return false;
    std::wstring arguments = L" --app=" + url;
    if (width > 0 && height > 0) {
        arguments += L" --window-size=" + std::to_wstring(std::min(width, 1200L)) + L"," +
                     std::to_wstring(std::min(height, 880L));
    }
    for (const bool x86 : {true, false}) {
        const std::filesystem::path root = program_files(x86);
        if (!root.is_absolute() || root.root_name().native().size() != 2 || root.lexically_normal() != root ||
            root.native().find_first_of(L"\"\r\n") != std::wstring::npos || root.native().find(L'\0') != std::wstring::npos) continue;
        const auto exe = root / L"Microsoft" / L"Edge" / L"Application" / L"msedge.exe";
        if (installed(exe) && start(exe, L"\"" + exe.native() + L"\"" + arguments)) return true;
    }
    return fallback(url);
}

}  // namespace player
