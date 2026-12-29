// What the tests of the panel in the headset share: the panel with a made-up view, the hands that work it, and what it drew.
#pragma once

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "render/panel_ui.h"

using render::PanelAction;
using render::PanelInput;
using render::PanelTab;
using Kind = PanelAction::Kind;
using Point = std::array<float, 2>;

inline int g_failures = 0;

inline void Check(bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++g_failures;
}

inline render::PanelView Sample(std::size_t checks = 4, std::size_t controls = 4) {
    render::PanelView view;
    for (const char* label : {"Camera height", "Snap angle", "Crouch depth", "Vibration", "Subtitle distance", "Subtitle angle", "Sharpness", "Render scale", "Smooth turn"})
        view.settings.push_back({label, std::string("What ") + label + " does, in a few words", "0.50", true, true});
    view.run_title = "The first opening";
    for (std::size_t i = 0; i < checks; ++i) view.checks.push_back({"Try the thing number " + std::to_string(i + 1) + " and say how it felt", 0});
    for (std::size_t i = 0; i < controls; ++i) view.controls.push_back({"Control " + std::to_string(i + 1), "What it does outside", "What it does in a menu"});
    return view;
}

inline bool Is(const std::vector<PanelAction>& actions, Kind kind, std::size_t index, int mark = 0) {
    return actions.size() == 1 && actions[0].kind == kind && actions[0].index == index && actions[0].mark == mark;
}

struct Bench {
    render::PanelUi ui;
    render::PanelView view = Sample();

    std::vector<PanelAction> Frame(PanelInput input = {}) { return ui.Frame(input, view); }
    void Settle(int frames = 3) {
        for (int i = 0; i < frames; ++i) Frame();
    }
    std::optional<Point> Centre(std::string_view name) const {
        const auto rect = ui.Rect(name);
        if (!rect) return std::nullopt;
        return Point{(*rect)[0] + (*rect)[2] / 2, (*rect)[1] + (*rect)[3] / 2};
    }
    // The laser on a named item, the trigger down for one frame and up for the next: every action of those frames.
    std::vector<PanelAction> Click(std::string_view name, bool hover_first = true) {
        const auto at = Centre(name);
        if (!at) return {};
        PanelInput input;
        input.pointer = *at;
        std::vector<PanelAction> all;
        const auto take = [&](const std::vector<PanelAction>& some) { all.insert(all.end(), some.begin(), some.end()); };
        if (hover_first) take(Frame(input));
        input.click = true;
        take(Frame(input));
        input.click = false;
        take(Frame(input));
        Settle();
        return all;
    }
    // The stick pushed for one frame and let go, then time for the move to land: every action of those frames.
    std::vector<PanelAction> Walk(float x, float y) {
        PanelInput input;
        input.stick_x = x;
        input.stick_y = y;
        auto all = Frame(input);
        for (int i = 0; i < 2; ++i) {
            const auto some = Frame();
            all.insert(all.end(), some.begin(), some.end());
        }
        return all;
    }
    // A pressed for one frame and let go, the laser staying where `held` puts it: every action of those frames.
    std::vector<PanelAction> Accept(PanelInput held = {}) {
        held.accept = true;
        auto all = Frame(held);
        held.accept = false;
        for (int i = 0; i < 3; ++i) {
            const auto some = Frame(held);
            all.insert(all.end(), some.begin(), some.end());
        }
        return all;
    }
};

// How far the list under the tabs is scrolled, or -1 when there is no context.
inline float ListScroll(const render::PanelUi& ui) {
    if (!ui.context()) return -1;
    for (const ImGuiWindow* window : ui.context()->Windows)
        if (window->Flags & ImGuiWindowFlags_ChildWindow) return window->Scroll.y;
    return -1;
}

// The vertices of one colour within `reach` pixels of a point (`reach_y` up and down, when given), in every list of the last
// frame, or only the last list.
inline int Seen(const render::PanelUi& ui, ImU32 color, Point at, float reach, bool last_only, float reach_y = -1) {
    const ImDrawData* data = ui.draw_data();
    if (!data) return 0;
    int found = 0;
    for (int n = last_only ? data->CmdLists.Size - 1 : 0; n < data->CmdLists.Size; ++n)
        for (const ImDrawVert& v : data->CmdLists[n]->VtxBuffer)
            if (v.col == color && std::abs(v.pos.x - at[0]) <= reach && std::abs(v.pos.y - at[1]) <= (reach_y < 0 ? reach : reach_y)) ++found;
    return found;
}

inline constexpr ImU32 kCyan = IM_COL32(0x5a, 0xd2, 0xf0, 255);
inline constexpr ImU32 kOrange = IM_COL32(0xe8, 0x78, 0x1c, 255);
inline constexpr ImU32 kText = IM_COL32(0xe8, 0xf0, 0xf4, 255);
inline constexpr ImU32 kTextDim = IM_COL32(0x8e, 0xa4, 0xae, 255);

using Box = std::array<float, 4>;  // left, top, right, bottom

// The boxes of the letters drawn in one colour inside a region, left to right: every run of six indices that makes a quad of
// four vertices of that colour.
inline std::vector<Box> Letters(const render::PanelUi& ui, ImU32 color, Box region) {
    std::vector<Box> boxes;
    const ImDrawData* data = ui.draw_data();
    for (int n = 0; data && n < data->CmdLists.Size; ++n) {
        const ImDrawList* list = data->CmdLists[n];
        for (int i = 0; i + 5 < list->IdxBuffer.Size; i += 6) {
            Box box{1e9f, 1e9f, -1e9f, -1e9f};
            bool all = true;
            for (int k = 0; k < 6; ++k) {
                const ImDrawVert& v = list->VtxBuffer[list->IdxBuffer[i + k]];
                all = all && v.col == color;
                box = {std::min(box[0], v.pos.x), std::min(box[1], v.pos.y), std::max(box[2], v.pos.x), std::max(box[3], v.pos.y)};
            }
            if (all && box[0] >= region[0] && box[1] >= region[1] && box[2] <= region[2] && box[3] <= region[3]) boxes.push_back(box);
        }
    }
    std::sort(boxes.begin(), boxes.end());
    return boxes;
}

// Whether a line of letters ends in three dots, small and on one baseline, short of `limit` and not far short of it.
inline bool EndsInDots(const std::vector<Box>& letters, float limit, float short_of = 60) {
    if (letters.size() < 6) return false;
    const Box& last = letters.back();
    for (std::size_t i = letters.size() - 3; i < letters.size(); ++i)
        if (letters[i][2] - letters[i][0] > 10 || letters[i][3] - letters[i][1] > 10 || std::abs(letters[i][3] - last[3]) > 2) return false;
    return last[2] <= limit && last[2] > limit - short_of;
}
