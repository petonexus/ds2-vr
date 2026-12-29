#include "ds2/menu_state.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "core/json.h"
#include "decima/menu.h"
#include "decima/menus_left.h"

namespace ds2 {
namespace {

template <class Value>
bool Copy(const void* from, Value& to) {
    return from && ReadProcessMemory(GetCurrentProcess(), from, &to, sizeof to, nullptr);
}

// The UI thread writes the controller while this runs on the command thread, so a copy counts only when a second one
// agrees. The bounds are those of the controller's own arrays.
bool Sample(const decima::SplashUI* const* slot, decima::MenuTransitions& state, int& question) {
    for (int attempt = 0; attempt < 3; ++attempt) {
        const decima::SplashUI* ui = nullptr;
        const decima::MenuManager* menus = nullptr;
        const decima::MenuTransitions* controller = nullptr;
        decima::MenuTransitions first{}, second{};
        if (!Copy(slot, ui) || !Copy(ui, menus) || !menus) return false;
        const auto* root = reinterpret_cast<const std::byte*>(menus) + offsetof(decima::MenuManager, controller);
        if (!Copy(root, controller) || !Copy(controller, first)) return false;
        const bool route = first.RouteMap();
        const int tag = route ? decima::RouteQuestion(reinterpret_cast<std::uintptr_t>(menus),
                                                       reinterpret_cast<std::uintptr_t>(controller)) : -1;
        if (!Copy(controller, second)) return false;
        if (std::memcmp(&first, &second, sizeof first) != 0) continue;
        if (route) {
            // A replaced page can remain readable under its old manager. Follow the links back to the UI slot.
            const decima::MenuTransitions* owner = nullptr;
            const decima::MenuManager* manager = nullptr;
            const decima::SplashUI* current = nullptr;
            if (!Copy(root, owner) || owner != controller || !Copy(ui, manager) || manager != menus ||
                !Copy(slot, current) || current != ui) continue;
        }
        if (first.count < 0 || first.count > 16 || first.opening < 0 || first.opening > 8 || first.closing < 0 ||
            first.closing > 8) return false;
        question = tag;
        state = first;
        return true;
    }
    return false;
}

// The stack of open pages, bottom first, as a JSON array. The count was bounded by Sample.
std::string Pages(const decima::MenuTransitions& state) {
    std::string text = "[";
    for (int i = 0; i < state.count; ++i) text += (i ? ", " : "") + std::to_string(state.stack[i].id);
    return text + "]";
}

}  // namespace

bool MenuStateCommand(std::string_view request, const decima::SplashUI* const* ui, char* answer, std::size_t size) {
    if (request != "menu") return false;
    decima::MenuTransitions state{};
    const auto states = decima::ReadGameStates();
    const char* photo = !states ? "null" : states->PhotoMode() ? "true" : "false";
    int question = -1;
    const bool known = Sample(ui, state, question);
    const bool choosing = question == 1 || question == 2;
    const auto reply = known
        ? core::Json().Add("ok", true).Add("known", true).Add("mode", static_cast<int>(state.mode))
              .Add("depth", state.count).Raw("pages", Pages(state)).Add("top", state.Top()).Add("opening", state.opening)
              .Add("next", state.Next()).Add("closing", state.closing).Add("out", state.Leaving())
              .Add("ready", state.Ready()).Add("terminal_map", state.TerminalMap()).Add("route_question", question)
              .Add("route_map", state.RouteMap() && !choosing).Add("directional_list", state.DirectionalList() || choosing)
              .Raw("photo_mode", photo).Text()
        : core::Json().Add("ok", true).Add("known", false).Add("why", "the root menu cannot be read now")
              .Raw("photo_mode", photo).Text();
    std::snprintf(answer, size, "%s", reply.c_str());
    return true;
}

}  // namespace ds2
