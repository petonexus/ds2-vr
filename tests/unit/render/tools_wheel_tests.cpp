#include "core/sign_page.h"
#include "render/panel_ui.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <vector>

// Every corner that the wheel drew, with its place in the atlas: other words are other corners. `picture` changes with each new list.
std::vector<float> Drawn(const render::PanelUi& ui) {
    std::vector<float> corners;
    for (const auto* list : ui.draw_data()->CmdLists)
        for (const auto& v : list->VtxBuffer) corners.insert(corners.end(), {v.pos.x, v.pos.y, v.uv.x, v.uv.y});
    return corners;
}

// How far the words in the lit middle of the wheel come to its edge, 138 pixels from the centre: over 1 they lie on it. A letter is four
// corners in a row with a piece of the atlas between them. The items stand 246 pixels from the centre and are left out.
float Fills(const render::PanelUi& ui) {
    constexpr float kCentre = render::kWheelSize / 2.f, kMiddle = 138, kLines = 60;
    float most = 0;
    for (const auto* list : ui.draw_data()->CmdLists) {
        for (int i = 0; i + 3 < list->VtxBuffer.Size; ++i) {
            const auto *v = &list->VtxBuffer[i], *across = v + 2;
            const bool letter = v[0].pos.y == v[1].pos.y && v[1].pos.x == across->pos.x && v[3].pos.x == v[0].pos.x && v[3].pos.y == across->pos.y &&
                                v[0].uv.x < across->uv.x && v[0].uv.y < across->uv.y && v[1].uv.y == v[0].uv.y && v[3].uv.x == v[0].uv.x;
            if (!letter || std::abs(v[0].pos.y - kCentre) > kLines || std::abs(v[0].pos.x - kCentre) > 2 * kMiddle) continue;
            for (int k = 0; k < 4; ++k) most = std::max(most, std::hypot(v[k].pos.x - kCentre, v[k].pos.y - kCentre) / kMiddle);
        }
    }
    return most;
}

int main() {
    render::PanelUi ui;
    for (int i = 0; i < 4; ++i) ui.Frame({}, {});
    core::GearList tools;
    tools.tab = core::GearTab::Tools;
    tools.count = 3;
    tools.rows[0] = {2, core::Gear::Ladder, false, 107};
    tools.rows[1] = {3, core::Gear::ClimbingAnchor, false, 109};
    tools.rows[2] = {4, core::Gear::Cqp, false, 104};
    ui.GearWheel(tools, 3);
    const auto english = ui.picture();
    tools.rows[1].takes = true;
    ui.GearWheel(tools, 3);
    if (ui.picture() == english) {
        std::fputs("tools wheel: an item that X carries must say so\n", stderr);
        return 1;
    }
    tools.rows[1].takes = false;
    ui.GearWheel(tools, 0);
    const auto unlit = Drawn(ui);
    ui.GearWheel(tools, 3);
    const auto refused = Drawn(ui);
    tools.in_hand = true;
    ui.GearWheel(tools, 0);
    const bool quiet = Drawn(ui) == unlit;
    ui.GearWheel(tools, 3);
    if (!quiet || Drawn(ui) == refused) {
        std::fputs("tools wheel: a lit tool that cannot be carried says why, and that the hand has to be empty\n", stderr);
        return 1;
    }
    tools.in_hand = false;
    ui.SetLanguage(core::UiLanguage::Portuguese);
    ui.GearWheel(tools, 3);
    const auto portuguese = ui.picture();
    core::GearList empty;
    empty.tab = core::GearTab::Weapons;
    ui.GearWheel(empty, 0);
    const auto nothing = ui.picture();
    core::GearList grenades;
    grenades.tab = core::GearTab::Weapons;
    grenades.count = 2;
    grenades.rows[0] = {2, core::Gear::Grenade, false, 78};
    grenades.rows[1] = {3, core::Gear::Grenade, false, 80};
    ui.GearWheel(grenades, 3);
    const auto full = ui.picture();
    grenades.rows[0].empty = true;
    ui.GearWheel(grenades, 3);
    const auto empty_beside = ui.picture();
    if (empty_beside == full) {
        std::fputs("tools wheel: a grenade with none left must look empty\n", stderr);
        return 1;
    }
    // The canteen says how much water it has, and that it goes to the mouth. An empty one says that.
    ui.SetLanguage(core::UiLanguage::English);
    core::GearList drinks;
    drinks.tab = core::GearTab::Tools;
    drinks.count = 1;
    drinks.rows[0] = {2, core::Gear::Ladder, false, 107};
    const auto shows = [&](std::uint8_t percent, bool none, unsigned lit) {
        auto rows = drinks;
        core::AddCanteen(rows, percent, none);
        ui.GearWheel(rows, lit);
        return Drawn(ui);
    };
    const auto full_one = shows(100, false, core::kCanteenSlot), half = shows(50, false, core::kCanteenSlot), dry = shows(0, true, core::kCanteenSlot);
    if (full_one == half || half == dry || shows(50, false, 0) == shows(50, false, core::kCanteenSlot)) {
        std::fputs("tools wheel: the canteen shows its water, and an empty one that it has none\n", stderr);
        return 1;
    }
    // Every word that the middle can show over a lit item stays inside it, in both languages.
    for (const auto language : {core::UiLanguage::English, core::UiLanguage::Portuguese}) {
        ui.SetLanguage(language);
        for (const bool takes : {true, false}) {
            for (const bool in_hand : {true, false}) {
                auto rows = drinks;  // the ladder at the top, the canteen at the bottom: nothing but the middle on its lines
                rows.rows[0].takes = takes, rows.in_hand = in_hand;
                core::AddCanteen(rows, 50, false);
                for (const unsigned lit : {0u, 2u, unsigned{core::kCanteenSlot}}) {
                    ui.GearWheel(rows, lit);
                    const float fills = Fills(ui);
                    if (fills > .5f && fills < .97f) continue;
                    std::fprintf(stderr, "tools wheel: the words over item %u fill %.2f of the middle in language %d\n", lit, fills, static_cast<int>(language));
                    return 1;
                }
            }
        }
    }
    // Each action has a name of its own in both languages, and the tab says where A goes.
    const auto actions = core::ListActions(0, [](core::WheelAction) { return true; });
    std::set<std::vector<float>> names;
    std::set<std::size_t> lengths;  // a slot's number under one word for all would differ too, but be as long
    for (const auto language : {core::UiLanguage::English, core::UiLanguage::Portuguese}) {
        ui.SetLanguage(language);
        for (unsigned i = 0; i < actions.count; ++i) {
            auto one = actions;
            one.count = 1;
            one.rows[0] = actions.rows[i];
            ui.GearWheel(one, 0);
            names.insert(Drawn(ui));
            lengths.insert(Drawn(ui).size());
        }
    }
    auto unnamed = actions;
    unnamed.count = 1;
    unnamed.rows[0].slot = 250;
    ui.GearWheel(unnamed, 0);
    if (names.size() != 2 * actions.count || lengths.size() < 5 || names.contains(Drawn(ui))) {
        std::fputs("tools wheel: an action has no name of its own\n", stderr);
        return 1;
    }
    // The signs: the name that the game has for each, the kind below it, and why one stays dark, all inside the middle.
    core::GearList signs;
    signs.tab = core::GearTab::Signs;
    signs.count = 2, signs.more = true;
    for (unsigned i = 0; i < 2; ++i) signs.rows[i] = {core::SlotOfSign(static_cast<std::uint8_t>(11 + i)), core::Gear::Sign};
    for (const auto language : {core::UiLanguage::English, core::UiLanguage::Portuguese}) {
        ui.SetLanguage(language);
        std::set<std::vector<float>> texts;
        unsigned shown = 0;
        const auto show = [&](const core::GearList& rows, unsigned lit) {
            ui.GearWheel(rows, lit);
            const float fills = Fills(ui);
            if (lit && !(fills > .5f && fills < .97f)) {
                std::fprintf(stderr, "tools wheel: the words over a sign fill %.2f of the middle in language %d\n", fills, static_cast<int>(language));
                std::exit(1);
            }
            texts.insert(Drawn(ui));
            ++shown;
        };
        show(signs, 0);
        show(signs, core::SlotOfSign(11));
        for (unsigned i = 1; i <= static_cast<unsigned>(core::SignRefusal::NotNow); ++i) {
            auto forbidden = signs;
            forbidden.rows[0].empty = true, forbidden.rows[0].refusal = static_cast<core::SignRefusal>(i);
            show(forbidden, core::SlotOfSign(11));
        }
        for (unsigned i = 1; i < static_cast<unsigned>(core::SignGroup::Count); ++i) {
            auto next = signs;
            next.next_group = static_cast<core::SignGroup>(i);
            show(next, core::SlotOfSign(11));
        }
        auto named = signs;
        constexpr std::string_view kLong = "A name that takes a whole row of a sign";
        std::copy(kLong.begin(), kLong.end(), named.rows[0].text.begin());
        show(named, core::SlotOfSign(11));
        if (texts.size() == shown) continue;
        std::fputs("tools wheel: two states of the signs look the same\n", stderr);
        return 1;
    }
    if (english && portuguese != english && nothing != portuguese) return 0;
    std::fputs("tools wheel: show the translated offer and the empty weapons tab\n", stderr);
    return 1;
}
