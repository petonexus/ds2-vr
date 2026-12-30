// The rounds on the wrist of the gun's hand, and the player's battery under the three gauges of the other. No renderer.
#include "render/panel_ui.h"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <vector>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "wrist counter: %s\n", what);
    std::exit(1);
}

struct Letter {
    float left, top, right, bottom;
    ImU32 ink;
};

std::vector<Letter> Letters(const render::PanelUi& ui) {
    std::vector<Letter> out;
    for (const auto* list : ui.draw_data()->CmdLists) {
        for (int i = 0; i + 3 < list->VtxBuffer.Size; ++i) {
            const auto &a = list->VtxBuffer[i], &b = list->VtxBuffer[i + 1], &c = list->VtxBuffer[i + 2], &d = list->VtxBuffer[i + 3];
            if (!(a.pos.x < c.pos.x && a.pos.y < c.pos.y && a.uv.x < c.uv.x && a.uv.y < c.uv.y)) continue;
            if (a.pos.x != d.pos.x || b.pos.x != c.pos.x || a.pos.y != b.pos.y || c.pos.y != d.pos.y || a.uv.y != b.uv.y) continue;
            out.push_back({a.pos.x, a.pos.y, c.pos.x, c.pos.y, a.col});
            i += 3;
        }
    }
    return out;
}

constexpr ImU32 kWhite = IM_COL32(0xe8, 0xf0, 0xf4, 255), kSpent = IM_COL32(255, 74, 66, 255);

// `loaded` and `others`: how many characters each part has. A space draws none.
void Rounds(render::PanelUi& ui, const core::AmmoCount& ammo, std::size_t loaded, std::size_t others, ImU32 ink) {
    ui.WristAmmo(ammo);
    const auto letters = Letters(ui);
    Check(letters.size() == loaded + others, "every character is drawn, and no other");
    float small = 1000, large = 0;
    for (std::size_t i = 0; i < letters.size(); ++i) {
        const auto& letter = letters[i];
        Check(letter.left >= 4 && letter.right <= render::kAmmoWidth - 4 && letter.top >= 2 && letter.bottom <= render::kAmmoHeight - 2,
              "inside its own picture");
        const float height = letter.bottom - letter.top;
        if (i < loaded) {
            large = std::max(large, height);
            Check(letter.ink == ink, "the colour of the rounds in the gun");
        } else if (i > loaded) {
            small = std::min(small, height);  // past the stroke
        }
    }
    // The plate is 75 mm wide, 0.25 mm for a pixel: 11 mm of digit, 1.4 degrees at 45 cm.
    Check(large >= 44, "the rounds in the magazine are large");
    if (others) Check(small < large * .7f, "and those beside it are smaller");
}

// The seconds before a photo: one large digit in the middle of its ring.
void Count(render::PanelUi& ui) {
    std::uint64_t before = 0;
    for (const unsigned left : {3u, 2u, 1u}) {
        ui.PhotoCount(left);
        const auto letters = Letters(ui);
        Check(letters.size() == 1, "one digit");
        const auto& digit = letters[0];
        Check(digit.bottom - digit.top > render::kCountSize * .3f, "large enough to read from the side of the eye");
        Check(std::abs(digit.top + digit.bottom - render::kCountSize) < 24 && std::abs(digit.left + digit.right - render::kCountSize) < 24, "in the middle");
        Check(ui.picture() != before, "each second is another picture");
        before = ui.picture();
        ui.PhotoCount(left);
        Check(ui.picture() == before, "and only one");
    }
}

// The thumb over a hand whose like the game took: one picture, however often it is asked for.
void Like(render::PanelUi& ui) {
    ui.LikeSign();
    const auto picture = ui.picture();
    float left = render::kCountSize, right = 0;
    unsigned amber = 0;
    for (const auto* list : ui.draw_data()->CmdLists)
        for (const auto& v : list->VtxBuffer) left = std::min(left, v.pos.x), right = std::max(right, v.pos.x), amber += v.col == IM_COL32(255, 190, 60, 255);
    Check(amber && left >= 0 && left < 8 && right <= render::kCountSize && right > render::kCountSize - 8, "a disc that fills its picture, with the thumb on it");
    ui.LikeSign();
    Check(ui.picture() == picture, "and it is drawn once");
}

// How far the bar under the rounds reaches, in pixels, and how well the plate keeps a bright day out.
float Magazine(render::PanelUi& ui, const core::AmmoCount& ammo, ImU32 ink) {
    ui.WristAmmo(ammo);
    float end = 0;
    unsigned glass = 0;
    for (const auto* list : ui.draw_data()->CmdLists)
        for (const auto& v : list->VtxBuffer) {
            if (v.col == ink && v.pos.y >= 75 && v.pos.y <= 85) end = std::max(end, v.pos.x - 50);
            if (v.pos.x == 0 && v.pos.y == 0) glass = v.col >> IM_COL32_A_SHIFT;
        }
    Check(glass >= 250, "the glass lets next to nothing through: the headset blends in linear light, and a bright day would wash the type out");
    return end;
}

void Magazines(render::PanelUi& ui) {
    constexpr ImU32 blue = IM_COL32(0x5a, 0xd2, 0xf0, 255);
    Check(std::abs(Magazine(ui, {18, 30, 120}, blue) - 120) < 2, "18 of 30: six tenths of the bar");
    Check(std::abs(Magazine(ui, {30, 30, 0}, blue) - 200) < 2, "a full magazine fills it");
    Check(std::abs(Magazine(ui, {6, 30, 120}, kSpent) - 40) < 2 && Magazine(ui, {6, 30, 120}, blue) == 0, "near the end it is red");
    Check(Magazine(ui, {5, 0, {}}, blue) == 0, "a gun with no known magazine has no bar");
}

// What the spray mends, in the place of the rounds: the number, its bar, and green with an arrow while it rises.
void Case(render::PanelUi& ui) {
    constexpr ImU32 blue = IM_COL32(0x5a, 0xd2, 0xf0, 255), green = IM_COL32(116, 226, 138, 255);
    const auto shows = [&](const core::CaseLeft& left, std::size_t characters) {
        ui.WristCase(left);
        auto letters = Letters(ui);
        std::erase_if(letters, [](const Letter& l) { return l.right - l.left < 5 && l.bottom - l.top < 5; });  // a corner of the box's own line
        Check(letters.size() == characters, "the number and its sign, and no word");
        for (const auto& letter : letters)
            Check(letter.left >= 72 && letter.right <= 254 && letter.top >= 2 && letter.bottom <= render::kAmmoHeight - 2, "between the box and the arrow");
        std::array<float, 2> ends{};  // of the bar, and of all that is green
        for (const auto* list : ui.draw_data()->CmdLists)
            for (const auto& v : list->VtxBuffer) {
                if (v.pos.y >= 75 && v.pos.y <= 85 && (v.col == blue || v.col == green)) ends[0] = std::max(ends[0], v.pos.x - 50);
                if (v.col == green) ends[1] = std::max(ends[1], v.pos.x);
            }
        return ends;
    };
    Check(!shows({0, false, true, true}, 2)[1], "two dashes, no green, when a case has no reading");
    const auto rests = shows({62}, 3);
    Check(std::abs(rests[0] - 124) < 2 && !rests[1], "62 of 100, at rest");
    const auto picture = ui.picture();
    shows({62}, 3);
    Check(ui.picture() == picture, "drawn once");
    const auto rises = shows({63, true}, 3);
    Check(std::abs(rises[0] - 126) < 2 && rises[1] > 280, "one more is green, with an arrow at the right");
    shows({62, false, true}, 3);
    Check(ui.picture() != picture, "the load on him has a picture of its own");
    Check(std::abs(shows({100}, 4)[0] - 200) < 2, "a whole case fills the bar");
    Check(!shows({12}, 3)[0], "and one that is nearly gone is in another colour");
}

void Battery(render::PanelUi& ui) {
    using Light = core::SuitBattery::Light;
    const core::Vitals levels{100, 79, 100, 97, core::StaminaState::Normal};
    constexpr ImU32 red = IM_COL32(245, 126, 130, 255), blue = IM_COL32(0x5a, 0xd2, 0xf0, 255);
    const auto bar = [&](ImU32 ink, float line) {
        float end = 0;
        for (const auto* list : ui.draw_data()->CmdLists)
            for (const auto& v : list->VtxBuffer)
                if (v.col == ink && v.pos.y >= line + 43 && v.pos.y <= line + 57 && v.pos.x >= 58) end = std::max(end, v.pos.x - 58);
        return end;
    };
    const auto names = [&](float line) {
        return std::ranges::count_if(Letters(ui), [&](const Letter& v) {
            return v.left >= 58 && v.right <= 208 && v.top >= line && v.bottom <= line + 44;
        });
    };
    ui.WristMonitor(levels, false);
    Check(!names(76), "without that battery the monitor is as it was");
    ui.WristMonitor(levels, false, 4, {}, {12, Light::Red});
    const auto low = ui.picture();
    Check(bar(red, 212) > 22 && bar(red, 212) < 24 && bar(blue, 76) > 149, "12 per cent, red, under a stamina of 79");
    Check(names(76) >= 7 && names(212) >= 7, "both lines have their names, so one is not taken for the other");
    for (const auto& letter : Letters(ui))
        Check(letter.right <= render::kMonitorWidth - 8 && letter.bottom <= render::MonitorHeight(1), "inside the taller monitor");
    ui.WristMonitor(levels, false, 4, {}, {12, Light::Yellow});
    Check(ui.picture() != low && !bar(red, 212), "another light is another picture");
    ui.WristMonitor(levels, false, 4, {50}, {12, Light::Red});
    Check(bar(red, 212) > 22 && bar(blue, 280) > 94 && bar(blue, 280) < 96 && names(280) >= 7, "the vehicle's battery comes below it, with its name");
    for (const auto& letter : Letters(ui)) Check(letter.bottom <= render::MonitorHeight(2), "inside the tallest monitor");
}

// At most two lines, half as large as they were, and nothing of any other order.
void Objective(render::PanelUi& ui) {
    core::WristCargo cargo{};
    cargo.pieces = {6, 0, 2};
    cargo.weight = 48.f;
    const auto lines = [&](std::string_view text) {
        Check(ui.WristOrders(text, cargo), "the objective is written");
        float lowest = 0;
        for (const auto& letter : Letters(ui)) {
            Check(letter.left >= 12 && letter.right <= render::kOrdersWidth - 12 && letter.bottom <= render::kOrdersHeight, "inside the screen");
            if (letter.top >= 92) continue;
            Check(letter.bottom <= 88 && letter.bottom - letter.top <= 33, "small, and clear of the cargo");
            lowest = std::max(lowest, letter.bottom);
        }
        return lowest <= 14 + 33 + 6 ? 1 : 2;
    };
    Check(lines("Check the next stop.") == 1, "a short one takes one line");
    Check(lines("Recolha as caixas sinalizadas na saída e leve tudo para o ponto marcado no mapa, do outro lado do rio") == 2, "a longer one takes two");
    std::string longest;
    while (longest.size() < 350) longest += "Leve as caixas ao ponto marcado ";
    Check(lines(longest) == 2, "the longest is cut at two");
    Check(!ui.WristOrders("", cargo) && ui.wrist_detail_copy().actions == 0, "none is a dash, and is not reported as shown");
}

// #139: the way to the goal stands at the right under it. Returns a vector that points as the arrow does.
ImVec2 Way(render::PanelUi& ui, const core::GoalArrow& way, std::size_t others) {
    core::WristCargo cargo{};
    cargo.pieces = {6, 0, 2};
    cargo.weight = 48.f;
    ui.WristOrders("Check the next stop.", cargo, true, way);
    std::size_t written = 0;
    for (const auto& letter : Letters(ui)) {
        Check(letter.right <= render::kOrdersWidth - 12 && letter.bottom <= render::kOrdersHeight, "inside the screen");
        written += letter.left > 520 && letter.top > 95 && letter.bottom < 188;
    }
    Check(written == others, "only its own words stand there");
    constexpr ImU32 blue = IM_COL32(0x5a, 0xd2, 0xf0, 255);
    ImVec2 tip{};
    for (const auto* list : ui.draw_data()->CmdLists)
        for (const auto& v : list->VtxBuffer) {
            const ImVec2 off{v.pos.x - 746, v.pos.y - 139};
            const float reach = std::hypot(off.x, off.y);
            if (v.col != blue || reach > 40 || reach < 30) continue;
            // Both halves of the arrow have the tip, and each its own wing, so the tip outweighs them. The notch is nearer the middle.
            tip = {tip.x + off.x, tip.y + off.y};
        }
    return tip;
}

void Goal(render::PanelUi& ui) {
    Check(Way(ui, {}, 0).x == 0, "without a place nothing is drawn");
    const auto up = Way(ui, {true, false, 0, 850}, 4);
    Check(up.y < -5 && std::abs(up.x) < 1, "ahead is up");
    const auto picture = ui.picture();
    Check(Way(ui, {true, false, 0, 850}, 4).y == up.y && ui.picture() == picture, "the same way is drawn once");
    const auto right = Way(ui, {true, false, 18, 1200}, 5);
    Check(right.x > 5 && std::abs(right.y) < 1, "a quarter clockwise is to the right");
    Check(Way(ui, {true, false, 54, 1200}, 5).x < -5, "three quarters to the left");
    const auto above = Way(ui, {true, false, {}, 40}, 3);
    Check(above.x == 0 && above.y == 0, "over the goal there is only the distance");
    Way(ui, {true, true}, 4);  // Here, Aqui
}

// Drive the HUD selection using independently changing thresholds and total weight.
void LoadWarning(render::PanelUi& ui) {
    constexpr ImU32 blue = IM_COL32(0x5a, 0xd2, 0xf0, 255), yellow = IM_COL32(250, 208, 70, 255);
    const bool pt = ui.language() == core::UiLanguage::Portuguese;
    core::WristCargo cargo{{}, 61.1f, 120.f};
    const auto draw = [&](ImU32 ink, unsigned count, bool shortcuts = true) {
        ui.WristOrders("Check the next stop.", cargo, shortcuts, {true, false, 18, 12300});
        unsigned glyphs = 0;
        for (const auto& letter : Letters(ui)) {
            if (letter.ink == yellow || letter.ink == kSpent)
                Check(letter.top >= 139 && letter.bottom < 188 && letter.right < 520, "the warning clears the objective, arrow and controls");
            if (letter.left >= 520 || letter.top < 139 || letter.bottom >= 188) continue;
            Check(letter.ink == ink, "the whole load line uses the same colour");
            ++glyphs;
        }
        Check(glyphs == count, "the full numbers, units and localized warning fit");
        return ui.picture();
    };
    draw(blue, 12);  // 61.1 / 120.0 kg, no state
    cargo.warning_at = 70.f;
    const auto neutral = draw(blue, 12);
    cargo.warning_at = 60.f;
    const auto caution = draw(yellow, 12 + 7);  // Caution / Atenção
    Check(caution != neutral && draw(yellow, 12 + 7) == caution, "only a change repaints the load");
    cargo.weight = 120.f;
    const unsigned critical = 13 + (pt ? 7u : 8u);  // Crítico / Critical
    Check(draw(kSpent, critical) != caution, "the upper limit turns the weight red");
    draw(kSpent, critical, false);
    cargo.capacity = 288.6f;
    cargo.weight = 290.9f;
    const auto excess = draw(kSpent, critical + 6);  // +2.3 kg, also with a decimal comma
    Check(draw(kSpent, critical + 6) == excess, "the same excess stays cached");
    cargo.weight = std::nextafter(*cargo.capacity, 300.f);
    draw(kSpent, critical);  // no misleading +0.0 kg
    cargo.weight = std::nextafter(*cargo.capacity, 0.f);
    draw(yellow, 13 + 7);  // the rounded numbers still look identical
    cargo.capacity = 120.f;
    cargo.weight = 59.9f;
    draw(blue, 12);
    cargo.weight = 60.f;
    draw(yellow, 12 + 7);
    cargo.warning_at.reset();
    draw(blue, 12);
    cargo.warning_at = std::numeric_limits<float>::infinity();
    draw(blue, 12);
    cargo.warning_at = 55.f;
    cargo.capacity.reset();
    draw(blue, 8);
    cargo.capacity = 0.f;
    draw(blue, 10);
    cargo.capacity = 120.f;
    cargo.weight = std::numeric_limits<float>::quiet_NaN();
    draw(blue, 9);
}

// #137: beside the flat screen, two lines that say what a finger does there.
void Touch(render::PanelUi& ui) {
    ui.WristTouch();
    const auto letters = Letters(ui);
    Check(letters.size() >= 18, "both lines are written");
    for (const auto& letter : letters)
        Check(letter.left >= 6 && letter.right <= render::kTouchWidth - 6 && letter.top >= 2 && letter.bottom <= render::kTouchHeight - 2,
              "inside its own picture");
    const auto picture = ui.picture();
    ui.WristTouch();
    Check(ui.picture() == picture, "and it is drawn once");
}

}  // namespace

int main() {
    render::PanelUi ui;
    for (int i = 0; i < 4; ++i) ui.Frame({}, {});
    Count(ui);
    Like(ui);
    Rounds(ui, {18, 30, 120}, 2, 4, kWhite);
    const auto before = ui.picture();
    Rounds(ui, {18, 30, 120}, 2, 4, kWhite);
    Check(ui.picture() == before, "the same count reuses the texture");
    Rounds(ui, {7, 30, 120}, 1, 4, kSpent);
    Check(ui.picture() != before, "a shot changes it");
    Rounds(ui, {8, 30, 0}, 1, 2, kWhite);
    Rounds(ui, {0, 30, 0}, 1, 2, kSpent);
    Rounds(ui, {1, 1, 4}, 1, 2, kWhite);
    Rounds(ui, {30, 30, std::nullopt}, 2, 0, kWhite);
    Rounds(ui, {250, 300, 1500}, 3, 5, kWhite);
    Magazines(ui);
    Case(ui);
    for (const auto language : {core::UiLanguage::English, core::UiLanguage::Portuguese}) {
        ui.SetLanguage(language);
        Battery(ui);
        Objective(ui);
        Touch(ui);
        Goal(ui);
        LoadWarning(ui);
    }
    return 0;
}
