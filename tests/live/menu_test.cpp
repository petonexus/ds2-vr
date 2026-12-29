// The mod's `menu` command against a stand-in root controller: what it reports, that it writes nothing, and that it
// declines to guess when the structure cannot be read. No game files or desktop input.
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <string_view>

#include "decima/splash.h"
#include "ds2/mod.h"

namespace {

using Controller = decima::MenuTransitions;
std::atomic<std::int32_t> inside = 0;
Controller state{};
decima::MenuManager manager{{}, &state};
decima::SplashUI ui{&manager};
// RIP-relative load with a one-byte gap before the slot, as the game's title load has it.
struct TitleLoad {
    std::uint8_t instruction[7]{0x48, 0x8b, 0x0d, 1};
    const decima::SplashUI* slot = &ui;
} title;
static_assert(offsetof(TitleLoad, slot) == 8);

void Check(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

void* Place(const char* name) {
    return std::string_view(name) == "DSUISplashScreenMenuFunction title UI load" ? title.instruction : nullptr;
}

std::string Ask(const live::Mod& mod, const char* request) {
    char answer[512]{};
    Check(mod.command(request, answer, sizeof answer), request);
    return answer;
}

bool Has(const std::string& answer, const char* text) { return answer.find(text) != std::string::npos; }

// Isolate the owner of page 8 from the stack it shares with both questions.
// S073/004-routedialog. Deliberately put the slot somewhere else.
void RouteQuestions(const live::Mod& mod) {
    const auto image = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const auto root_table = image + 0x32C0D30;
    const auto route_table = image + 0x3307838;
    state = {};
    std::memcpy(state.before_mode, &root_table, sizeof root_table);
    state.mode = 1;
    state.count = 3;
    state.stack[0] = {2, 1};
    state.stack[1] = {6, 0};
    state.stack[2] = {8, 1};
    std::uint8_t route[0x80]{};
    std::memcpy(route, &route_table, sizeof route_table);
    struct Slot {
        const void* owner;
        std::uint8_t id;
        std::uint8_t unused[7];
        std::uint32_t hash;
    } slots[5]{};
    static_assert(sizeof(Slot) == 24 && offsetof(Slot, hash) == 0x10);
    slots[0] = {route, 8, {}, 0};  // a stale ID in a free place
    slots[1] = {route, 6, {}, 7};  // another page
    slots[4] = {route, 8, {}, 1};
    struct Table {
        decima::MenuManager root;
        Slot* slots;
        std::int32_t unused, count;
    } table{{{}, &state}, slots, 0, 5};
    static_assert(offsetof(Table, slots) == 0x19C0 && offsetof(Table, count) == 0x19CC);
    ui.menus = &table.root;
    const auto expect = [&](int tag, const char* why) {
        const Controller before = state;
        std::uint8_t saved[sizeof route];
        std::memcpy(saved, route, sizeof saved);
        const auto text = Ask(mod, "menu");
        const bool choice = tag == 1 || tag == 2;
        Check(Has(text, choice ? "\"directional_list\": true" : "\"directional_list\": false") &&
              Has(text, choice ? "\"route_map\": false" : "\"route_map\": true") && Has(text, "\"terminal_map\": false") &&
              text.find("\"route_question\": " + std::to_string(tag) + ",") != std::string::npos, why);
        Check(!std::memcmp(saved, route, sizeof route) && !std::memcmp(&before, &state, sizeof state),
              "menu leaves both controllers untouched");
    };
    route[0x41] = 1;
    expect(1, "advance or cancel is a list inside the unchanged route stack");
    route[0x41] = 0;
    expect(0, "cancelling gives both axes back to the route cursor");
    route[0x41] = 2;
    expect(2, "the alternative to return to the list also needs directions");
    state.entering = 1;
    const auto busy = Ask(mod, "menu");
    Check(Has(busy, "\"directional_list\": false") && Has(busy, "\"route_map\": false") &&
          Has(busy, "\"route_question\": -1"), "a changing menu gets no arrows or pan");
    state.entering = 0;
    state.count = 2;
    const auto preview = Ask(mod, "menu");
    Check(Has(preview, "\"directional_list\": true") && Has(preview, "\"route_map\": false") &&
          Has(preview, "\"route_question\": -1"), "a stale route page never owns the preview");
    state.count = 3;
    route[0x41] = 3;
    expect(-1, "a third value has no established meaning");
    route[0x41] = 2;
    slots[4].hash = 0;
    expect(-1, "neither page 6 nor a free slot signals a question");
    slots[4].hash = 1;
    slots[4].owner = nullptr;
    expect(-1, "no page owner");
    slots[4].owner = route;
    table.count = 1025;
    expect(-1, "an unbounded table is ignored");
    table.count = 5;
    std::memcpy(route, &root_table, sizeof root_table);
    expect(-1, "another page class cannot claim the stick");
    std::memcpy(route, &route_table, sizeof route_table);
    std::memcpy(state.before_mode, &route_table, sizeof route_table);
    expect(-1, "another root class cannot claim the stick");
    ui.menus = &manager;
    state = {};
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    Check(argc == 2 && LoadLibraryW(argv[1]), "the stand-in Steam library loads");
    live::Host host{};
    host.inside = &inside;
    host.value = [](const char*, double initial) -> const std::atomic<double>* {  // the real host always has one
        static std::deque<std::atomic<double>> kept;
        return &kept.emplace_back(initial);
    };
    host.frame = [] {};
    host.log = [](const char*) {};
    host.place = Place;
    host.find = [](const char*, const char*) -> void* { return nullptr; };
    host.hook = [](void* target, void*, void** original) { *original = target; return true; };
    host.guard = [](void (*body)(void*), void* data) { body(data); return true; };
    const auto& mod = ds2::TheMod();
    char why[256]{};
    Check(mod.start(host, why, sizeof why), "start");
    char answer[64]{};
    Check(!mod.command("menus", answer, sizeof answer) && !mod.command("menu now", answer, sizeof answer),
          "only the exact word is this command");

    RouteQuestions(mod);
    state.mode = 0;
    auto text = Ask(mod, "menu");
    Check(Has(text, "\"known\": true") && Has(text, "\"mode\": 0") && Has(text, "\"depth\": 0") &&
              Has(text, "\"top\": -1") && Has(text, "\"pages\": []") && Has(text, "\"ready\": true"),
          "exploration: no page and nothing moving");

    state.mode = 1;
    state.count = 1;
    state.stack[0].id = Controller::kTitle;
    Controller before = state;
    text = Ask(mod, "menu");
    Check(Has(text, "\"mode\": 1") && Has(text, "\"depth\": 1") && Has(text, "\"top\": 37") &&
              Has(text, "\"pages\": [37]") && Has(text, "\"opening\": 0") && Has(text, "\"next\": -1") &&
              Has(text, "\"ready\": true"), "the title is the top page");
    Check(Has(text, "\"directional_list\": false") && Has(text, "\"terminal_map\": false") && Has(text, "\"route_map\": false"),
          "the main menu passes through the analog stick");
    Check(std::memcmp(&before, &state, sizeof state) == 0, "asking changes nothing in the controller");

    state.opening = 1;
    state.pages[0] = 77;
    state.closing = 1;
    state.closing_pages[0] = Controller::kTitle;
    state.entering = 1;
    text = Ask(mod, "menu");
    Check(Has(text, "\"opening\": 1") && Has(text, "\"next\": 77") && Has(text, "\"closing\": 1") &&
              Has(text, "\"out\": 37") && Has(text, "\"ready\": false"), "a page coming and a page going");

    state = {};
    state.mode = 1;
    state.count = 5;
    const std::uint8_t terminal[] = {2, 16, 28, 19, 18};
    for (int i = 0; i < 5; ++i) state.stack[i].id = terminal[i];
    text = Ask(mod, "menu");
    Check(Has(text, "\"pages\": [2, 16, 28, 19, 18]") && Has(text, "\"top\": 18") && Has(text, "\"depth\": 5"),
          "the whole stack, bottom first");
    Check(Has(text, "\"terminal_map\": false"), "a deeper page has its own stick");
    state.count = 3;
    Check(Has(Ask(mod, "menu"), "\"terminal_map\": true"), "the settled terminal map can open the wheel");
    state.closing = 1;
    Check(Has(Ask(mod, "menu"), "\"terminal_map\": false"), "the map cannot take the stick while closing");
    state.closing = 0;
    state.stack[0].id = 9;
    Check(Has(Ask(mod, "menu"), "\"terminal_map\": false"), "a matching top alone is not a map");

    state.stack[0].id = 2;
    state.stack[1].id = 6;
    state.stack[2].id = 8;
    state.count = 2;
    text = Ask(mod, "menu");
    Check(Has(text, "\"directional_list\": true") && Has(text, "\"terminal_map\": false"),
          "order previews keep the left stick on the list");
    state.count = 3;
    text = Ask(mod, "menu");
    Check(Has(text, "\"directional_list\": false") && Has(text, "\"route_map\": true") && Has(text, "\"terminal_map\": false"),
          "the route map has a cursor and no ring");
    state.entering = 1;
    text = Ask(mod, "menu");
    Check(Has(text, "\"directional_list\": false") && Has(text, "\"route_map\": false"), "wait for the route map");

    state = {};
    state.count = 18;
    Check(Has(Ask(mod, "menu"), "\"known\": false"), "a depth no controller has is not reported");
    state = {};
    state.opening = 9;
    Check(Has(Ask(mod, "menu"), "\"known\": false"), "nor are nine pages opening");

    state = {};
    manager.controller = nullptr;
    Check(Has(Ask(mod, "menu"), "\"known\": false"), "no controller yet");
    manager.controller = &state;
    ui.menus = nullptr;
    Check(Has(Ask(mod, "menu"), "\"known\": false"), "no menu manager yet");
    ui.menus = &manager;
    title.slot = nullptr;
    Check(Has(Ask(mod, "menu"), "\"known\": false"), "no UI yet");
    title.slot = &ui;
    Check(Has(Ask(mod, "menu"), "\"known\": true"), "readable again");
    mod.stop();

    Check(mod.start(host, why, sizeof why) && Has(Ask(mod, "menu"), "\"known\": true"), "it survives a reload");
    mod.stop();
    return 0;
}
