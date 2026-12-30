// What the tests of the mod's panel share: a bench that plays the panel as the session does, with no GPU, in a folder of its own.
#pragma once

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "core/json_read.h"
#include "ds2/panel.h"
#include "ds2/player_fit.h"
#include "xr/menu_button.h"

namespace panel_test {

namespace fs = std::filesystem;

inline void Check(bool ok, const std::string& what) {
    if (ok) return;
    std::fprintf(stderr, "panel: %s\n", what.c_str());
    std::exit(1);
}

inline std::string Read(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

inline void Write(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

inline core::JsonValue Parse(const std::string& text) {
    std::string error;
    auto value = core::ReadJson(text, error);
    Check(value.has_value(), "the answer is JSON: " + text + " " + error);
    return *value;
}

// The head at the middle of a room, looking along -Z.
inline core::EyePair Eyes() { return {{{}, {0.97f, 1.6f, 2}}, {{}, {1.03f, 1.6f, 2}}}; }

// A hand at `from` whose -Z points at `to`.
inline core::Pose Aim(core::Vec3 from, core::Vec3 to) {
    const auto back = to - from, z = back * (-1 / core::Length(back));
    const auto side = core::Cross({0, 1, 0}, z), x = side * (1 / core::Length(side));
    return {core::FromAxes(x, core::Cross(z, x), z), from};
}

inline constexpr const char* kList = R"({"title": "Try it", "items": [{"id": "walk", "text": "Walk", "mark": null}, {"id": "turn", "text": "Turn", "mark": null}]})";

struct Bench {
    fs::path folder;
    std::vector<std::string> said;
    std::unique_ptr<ds2::Panel> panel;
    xr::ControllerFrame hands;  // what the player does
    xr::ControllerFrame game;   // what the game saw in the last frame
    std::optional<core::EyePair> eyes = Eyes();
    bool world = true, touched = false;  // in the game's world, and a finger on the watch
    std::uint64_t now = 100000;
    bool open = false;
    std::function<void()> each;  // after every frame, with what the game saw in it

    explicit Bench(bool start = true) {
        static int count = 0;
        folder = fs::temp_directory_path() / ("ds2vr_panel_test_" + std::to_string(GetCurrentProcessId()) + "_" + std::to_string(++count));
        fs::remove_all(folder);
        fs::create_directories(folder);
        hands.focused = hands.input.left.active = hands.input.right.active = true;
        for (auto* pose : {&hands.pose.left.grip, &hands.pose.right.grip, &hands.pose.left.aim, &hands.pose.right.aim}) {
            pose->valid = pose->tracked = true;
            pose->pose = {{}, {0.2f, 1.2f, 1.7f}};
        }
        hands.pose.left.grip.pose.position.x = -0.2f;
        if (start) Start();
    }
    ~Bench() {
        panel.reset();
        fs::remove_all(folder);
    }
    void Start(const fs::path& where = {}, ds2::FileSaver::Write write = {}) {
        panel = std::make_unique<ds2::Panel>(where.empty() ? folder : where, [this](const std::string& line) { said.push_back(line); },
                                             std::move(write));
    }
    // Deny replacement regardless of which temporary name the writer chooses.
    auto HoldFit() const {
        const auto file = CreateFileW((folder / "fit.json").c_str(), GENERIC_READ, FILE_SHARE_READ,
                                      nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        Check(file != INVALID_HANDLE_VALUE, "the fit is held against replacement");
        return std::unique_ptr<void, decltype(&CloseHandle)>(file, CloseHandle);
    }
    // A file as it is once the panel's writer has caught up with every change so far.
    std::string Kept(const fs::path& path) {
        panel->Flush();
        return Read(path);
    }

    void Frame() {
        now += 11;
        game = hands;
        xr::BindControls(game, ds2::PlayerControls());
        open = panel->Follow(game, eyes, "", now, world, touched);
        if (each) each();
    }
    void Frames(int count) {
        for (int i = 0; i < count; ++i) Frame();
    }
    // The menu button held for `ms`, then let go. True if the game saw it down in any frame.
    bool Menu(int ms) {
        bool seen = false;
        hands.input.left.menu = true;
        for (const auto until = now + ms; now < until;) {
            Frame();
            seen |= game.input.left.menu;
        }
        hands.input.left.menu = false;
        for (int i = 0; i < 30; ++i) {
            Frame();
            seen |= game.input.left.menu;
        }
        return seen;
    }
    void OpenIt() {
        Menu(100);
        Check(open, "a short press of the menu button opens the panel");
    }

    core::JsonValue Ask(const std::string& request) { return Parse(panel->Command(request, ds2::Panel::ReadList(request))); }
    float Fit(const char* key) { return static_cast<float>(Ask("panel").Find("fit")->Find(key)->number); }
    std::string Hovered() { return Ask("panel").Find("hovered")->text; }

    // The right hand points at a named item, from where it is. A setting of another group is looked for as a player does it.
    void Point(const std::string& name) {
        if (name.starts_with("setting.") || name.starts_with("language.") || name.starts_with("size.") || name.starts_with("follow.") || name.starts_with("beside."))
            for (int group = 0; group < 4 && !Ask("panel where " + name).Find("ok")->yes; ++group) Click("group." + std::to_string(group));
        const auto where = Ask("panel where " + name);
        Check(where.Find("ok")->yes, name + " is on view: " + panel->Command("panel where " + name));
        const auto& at = where.Find("at")->items;
        const core::Pose pose = Aim(hands.pose.right.aim.pose.position, {static_cast<float>(at[0].number), static_cast<float>(at[1].number), static_cast<float>(at[2].number)});
        hands.pose.right.aim.pose = pose;
        Frames(3);
    }
    // The trigger is pulled to `amount`, and the frames go by.
    void Pull(float amount, int frames = 3) {
        hands.input.right.trigger = amount;
        Frames(frames);
    }
    // Aim, pull and let go over a named item.
    void Click(const std::string& name) {
        Point(name);
        Pull(0.9f);
        Pull(0.0f);
    }
};

}  // namespace panel_test
