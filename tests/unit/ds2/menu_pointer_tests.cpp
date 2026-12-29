// `menu point` against made-up menus of the game (issue 159). The file under test is taken in whole.
#include "ds2/menu_pointer.cpp"

#include "../decima/menu_game.h"

namespace {

MenuGame* g_game = nullptr;
decima::MenuMouseTest* g_detour = nullptr;
std::atomic<std::int32_t> g_inside = 0;
std::array<int, 2> g_seen{};
int g_runs = 0;

bool Game(void*, void*, int) {
    ++g_runs;
    g_seen = g_game->Pointer();
    return true;
}

std::string Ask(const live::Host& host, const char* request) {
    char answer[512] = "";
    Check(ds2::MenuPointerCommand(host, request, answer, sizeof answer), "a request of its own");
    return answer;
}

bool Has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

}  // namespace

int main() {
    MenuGame game;
    g_game = &game;
    HWND window = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 1000, 500, nullptr, nullptr, nullptr, nullptr);  // never shown
    Check(window != nullptr, "a window to measure");
    game.Set(0xB00 + 0x10, window);
    live::Host host{};
    host.log = [](const char*) {};
    host.inside = &g_inside;
    host.guard = [](void (*body)(void*), void* context) { return body(context), true; };
    host.find = [](const char* name, const char*) -> void* {
        if (name == decima::kMenuMouseTest.name) return g_game->bytes.data();
        return name == decima::kMenuHover.name ? g_game->bytes.data() + MenuGame::kHover : nullptr;
    };
    host.hook = [](void*, void* detour, void** original) {
        g_detour = reinterpret_cast<decima::MenuMouseTest*>(detour);
        *original = reinterpret_cast<void*>(&Game);
        return true;
    };

    char other[64] = "";
    Check(!ds2::MenuPointerCommand(host, "menu", other, sizeof other) && !ds2::MenuPointerCommand(host, "menu pointer", other, sizeof other),
          "the page stack has its own command");
    Check(Has(Ask(host, "menu mouse"), R"("ok": true)") && !g_detour, "asking hooks nothing");
    for (const auto* wrong : {"menu point ", "menu point 0.5", "menu point 0.5 2", "menu point a b", "menu point 0.5 0.5 0.5", "menu point -1 0"})
        Check(Has(Ask(host, wrong), R"("ok": false)") && !g_detour, wrong);

    Check(Has(Ask(host, "menu point 0.5 0.25"), R"("ok": true)") && g_detour, "the first place sets the hook");
    Check(g_detour(nullptr, nullptr, decima::kMouseOver) && g_seen == std::array{500, 125}, "the menus are asked at that place");
    Check(game.Untouched(), "and the game's mouse is back");
    g_detour(nullptr, nullptr, 16);
    Check(g_seen == std::array{5, 6} && g_runs == 2, "a click is never made");
    Check(Has(Ask(host, "menu mouse"), R"("tests": 1, "pointed": 1)"), "both are counted");
    Ask(host, "menu point off");
    g_detour(nullptr, nullptr, decima::kMouseOver);
    Check(g_seen == std::array{5, 6}, "off is off");
    DestroyWindow(window);
}
