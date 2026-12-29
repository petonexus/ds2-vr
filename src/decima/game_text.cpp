#include "decima/game_text.h"

#include <windows.h>

#include <algorithm>

namespace decima {

bool PlainText(std::string_view text) noexcept {
    if (text.empty() || text.find_first_not_of(' ') == text.npos || text.find_first_of("<>{}") != text.npos ||
        text.find("%s") != text.npos || text.find("%d") != text.npos) return false;
    for (const unsigned char c : text) if (c < 32 || c == 127) return false;
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0) > 0;
}

// The menu lays out line breaks and style tags itself. The wrist wraps its own lines in one style, so only the words are kept.
std::size_t Words(char* text, std::size_t count) noexcept {
    std::size_t kept = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const char c = text[i];
        if (c == '<') {
            const auto close = std::string_view(text + i, count - i).find('>');
            const auto inside = std::string_view(text + i + 1, close == std::string_view::npos ? 0 : close - 1);
            if (!inside.empty() && inside.size() <= 64 && inside.front() != ' ' && inside.find('<') == inside.npos) {
                i += close;
                continue;
            }
        }
        const bool space = c == ' ' || c == '\n' || c == '\r' || c == '\t';
        if (space && (!kept || text[kept - 1] == ' ')) continue;
        text[kept++] = space ? ' ' : c;
    }
    while (kept && text[kept - 1] == ' ') --kept;
    std::fill(text + kept, text + count, '\0');
    return kept;
}

}  // namespace decima
