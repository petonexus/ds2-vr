// Replace one link while the route answers. The old manager, root and page remain readable.
#include "ds2/menu_state.h"

#include <cstdio>
#include <cstdlib>
#include <string_view>

#include "decima/menu.h"
#include "decima/menus_left.h"

namespace {

enum class Replace { None, UI, Manager, Root, Lost, Unstable };
Replace change;
decima::MenuTransitions first{}, other{};
decima::MenuManager manager{{}, &first}, replacement{{}, &first};
decima::SplashUI ui{&manager}, second{&manager};
const decima::SplashUI* slot = &ui;
unsigned calls;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "route owner: %s\n", why);
    std::exit(1);
}

}  // namespace

namespace decima {

// The real page lookup and field checks are exercised by live_menu.
std::optional<GameStates> ReadGameStates() { return {}; }
int RouteQuestion(std::uintptr_t, std::uintptr_t) {
    ++calls;
    if (change == Replace::Unstable) slot = slot == &ui ? &second : &ui;
    if (calls != 1) return 0;
    if (change == Replace::UI) slot = &second;
    if (change == Replace::Manager) ui.menus = &replacement;
    if (change == Replace::Root) manager.controller = &other;
    if (change == Replace::Lost) slot = nullptr;
    return 1;
}

}  // namespace decima

int main() {
    first.mode = 1;
    first.count = 3;
    first.stack[0].id = 2;
    first.stack[1].id = 6;
    first.stack[2].id = 8;
    other = first;
    for (const auto edge : {Replace::None, Replace::UI, Replace::Manager, Replace::Root, Replace::Lost, Replace::Unstable}) {
        slot = &ui;
        ui.menus = &manager;
        manager.controller = &first;
        change = edge;
        calls = 0;
        char reply[512]{};
        Check(ds2::MenuStateCommand("menu", &slot, reply, sizeof reply), "menu replied");
        const std::string_view text(reply);
        if (edge == Replace::None) {
            Check(calls == 1 && text.find("\"directional_list\": true") != std::string_view::npos, "a stable answer takes the stick");
        } else if (edge == Replace::Unstable || edge == Replace::Lost) {
            Check(calls <= 3 && text.find("\"known\": false") != std::string_view::npos, "bounded retries on a lost or unstable route");
        } else {
            Check(calls == 2 && text.find("\"route_question\": 0") != std::string_view::npos && text.find("\"route_map\": true") != std::string_view::npos,
                  "a different owner must answer for itself, even with an identical stack");
        }
    }
}
