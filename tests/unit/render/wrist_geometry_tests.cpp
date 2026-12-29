// The wrist is a crop of a larger ImGui texture. Measure the actual glyphs that cross its boundary.
#include "render/panel_ui.h"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {
struct Box {
    float left, top, right, bottom;
    float u, v;
    float height() const { return bottom - top; }
};

// A glyph occupies one textured quad. Solid bars and antialiased rules do not.
std::vector<Box> Letters(const render::PanelUi& ui) {
    std::vector<Box> out;
    for (const auto* list : ui.draw_data()->CmdLists) {
        const auto& vertices = list->VtxBuffer;
        for (int i = 0; i + 3 < vertices.Size; ++i) {
            const auto& a = vertices[i];
            const auto& b = vertices[i + 1];
            const auto& c = vertices[i + 2];
            const auto& d = vertices[i + 3];
            if ((a.col & IM_COL32_A_MASK) != IM_COL32_A_MASK || a.col != b.col || a.col != c.col || a.col != d.col) continue;
            if (!(a.pos.x < c.pos.x && a.pos.y < c.pos.y && a.uv.x < c.uv.x && a.uv.y < c.uv.y)) continue;
            if (a.uv.x != d.uv.x || b.uv.x != c.uv.x || a.uv.y != b.uv.y || c.uv.y != d.uv.y) continue;
            if (a.pos.x != d.pos.x || b.pos.x != c.pos.x || a.pos.y != b.pos.y || c.pos.y != d.pos.y) continue;
            out.push_back({a.pos.x, a.pos.y, c.pos.x, c.pos.y, a.uv.x, a.uv.y});
            i += 3;
        }
    }
    return out;
}

// The current overlay is centered at CountBelow(head) in all three states. Compare positions
// relative to that fixed center, since the output rectangle can change with a mission lookup.
bool BearingStaysInPlace(render::PanelUi& ui) {
    for (const auto language : {core::UiLanguage::English, core::UiLanguage::Portuguese}) {
        ui.SetLanguage(language);
        float first = 0;
        bool have_first = false;
        for (const auto& goal : {core::GoalArrow{}, core::GoalArrow{true, false, 18, 2000}, core::GoalArrow{}}) {
            const auto width = ui.RideCompass(315, goal);
            const auto letters = Letters(ui);
            if (letters.size() < 6) return false;
            float left = static_cast<float>(width);
            for (const auto& box : letters) left = std::min(left, box.left);
            const float local = left - .5f * static_cast<float>(width);
            if (have_first && std::abs(first - local) > 1.f) {
                std::fprintf(stderr, "bearing changed from %.1f to %.1f px on a fixed plane\n", first, local);
                return false;
            }
            first = local;
            have_first = true;
        }
    }
    ui.SetLanguage(core::UiLanguage::English);
    return true;
}

bool Compass(render::PanelUi& ui) {
    for (const auto language : {core::UiLanguage::English, core::UiLanguage::Portuguese}) {
        ui.SetLanguage(language);
        for (const auto& goal : {core::GoalArrow{}, core::GoalArrow{true, true}, core::GoalArrow{true, false, 18, 2000},
                                 core::GoalArrow{true, false, 71, 100000}, core::GoalArrow{true, false, {}, 43}}) {
            for (unsigned heading = 0; heading < 360; heading += 45) {
                const auto width = ui.RideCompass(heading, goal);
                const auto letters = Letters(ui);
                if (width != 576u) return false;
                const auto image = ui.picture();
                ui.RideCompass(heading, goal);
                if (!image || image != ui.picture()) return false;
                unsigned bearing = 0, destination = 0;
                for (const auto& box : letters) {
                    if (box.left < 0 || box.right > static_cast<float>(width) || box.top < 0 ||
                        box.bottom > render::kCompassHeight || (box.left < 282 && box.right > 274)) return false;
                    if (box.right <= 274) ++bearing;
                    else ++destination;
                }
                // One or two direction letters, three digits and the degree symbol.
                if (bearing != 5 + (heading / 45) % 2 || (destination > 0) != goal.shown) return false;
                // No glass, text or symbol on the empty half of the cleared overlay.
                if (!goal.shown) for (const auto* list : ui.draw_data()->CmdLists)
                    for (const auto& v : list->VtxBuffer)
                        if ((v.col & IM_COL32_A_MASK) && v.pos.x > 288.f) return false;
                ui.RideCompass(25, goal);
                if (ui.picture() == image) return false;
            }
        }
    }
    ui.SetLanguage(core::UiLanguage::English);
    return true;
}

// The monitor is 8 cm across on the back of the hand: three large numbers in fixed columns and no names.
bool WristNumbers(render::PanelUi& ui) {
    ui.WristMonitor({9, 10, 100, 90, core::StaminaState::Water}, false);
    auto letters = Letters(ui);
    auto* before = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(ui.context());
    const auto contains = [&](ImWchar letter, float left, float right, float top, float bottom) {
        for (const auto font : ImGui::GetIO().Fonts->Fonts) {
            // The CPU test prebuilds the atlas at each source font's size.
            const auto* glyph = font->GetFontBaked(font->LegacySize)->FindGlyphNoFallback(letter);
            if (glyph && std::any_of(letters.begin(), letters.end(), [&](const Box& v) {
                return v.u == glyph->U0 && v.v == glyph->V0 && v.left >= left && v.right <= right &&
                       v.top >= top && v.bottom <= bottom;
            })) return true;
        }
        return false;
    };
    const bool checks[]{contains('%', 250, 350, 8, 72), contains('%', 250, 350, 76, 140), contains('%', 250, 350, 144, 208)};
    // 30 pixels of 4500 to the metre are 6.7 mm: a degree of the eye at 0.4 m.
    const bool large = !letters.empty() && std::none_of(letters.begin(), letters.end(), [](const Box& v) { return v.height() < 30; });
    ui.WristMonitor({}, false);
    ImGui::SetCurrentContext(ui.context());
    letters = Letters(ui);
    const bool dash = contains(0x2014, 250, 350, 8, 72);
    ImGui::SetCurrentContext(before);
    const bool fit = std::all_of(std::begin(checks), std::end(checks), [](bool ok) { return ok; });
    if (!fit) {
        std::fprintf(stderr, "monitor glyph checks:");
        for (const bool ok : checks) std::fprintf(stderr, " %d", ok);
        std::fputc('\n', stderr);
    }
    return fit && dash && large;
}

bool CurrentGoal(render::PanelUi& ui) {
    const core::Vitals levels{100, 97, 100, 98, core::StaminaState::Cold};
    const std::string text = "Follow the marked route to the next crossing. Check the route again before departing.";
    const auto draw = [&](std::string_view current) { return ui.ReadGoal(current, levels); };
    if (!draw(text)) return false;
    const auto original = ui.picture();
    if (!draw(text) || ui.picture() != original) return false;
    unsigned count = 0;
    for (const auto letter : Letters(ui)) {
        if (letter.top < 125) continue;
        if (letter.left < 12 || letter.right > render::kGuideWidth - 12 || letter.bottom > render::kGoalHeight - 6)
            return false;
        ++count;
    }
    if (count != std::count_if(text.begin(), text.end(), [](char c) { return c != ' '; })) return false;
    const bool changed = draw("Check the next stop.") && ui.picture() != original;
    if (!changed) std::fprintf(stderr, "the empty upper HUD cannot show a changed map objective\n");
    const auto short_label = ui.picture();
    if (!ui.ReadGoal("Check the next stop.", {90, 10, 80}) || ui.picture() == short_label) return false;
    if (!draw("Confirme a direção do próximo ponto.")) return false;
    if (draw("") || draw(std::string(383, 'M')) || draw(std::string(480, 'X'))) return false;
    ui.ReadHud(26, false, false);
    return changed && ui.picture() != original;
}

// What wrist_counter_tests.cpp does not ask: the cargo and the way to the wheels stay under the objective.
bool CurrentOrders(render::PanelUi& ui) {
    core::WristCargo cargo{};
    cargo.pieces = {6, 0, std::nullopt};
    cargo.weight = 48.f;
    const char* objective = "Confirme a direção do próximo ponto.";
    if (!ui.WristOrders(objective, cargo)) return false;
    const auto first = ui.picture();
    if (!ui.WristOrders(objective, cargo) || ui.picture() != first) return false;
    unsigned load = 0, shortcuts = 0;
    for (const auto letter : Letters(ui)) {
        if (letter.top >= 190) ++shortcuts;
        else if (letter.top >= 92) ++load;
    }
    if (shortcuts < 15 || load < 15) {
        std::fprintf(stderr, "the wrist must show the cargo and both equipment shortcuts (%u %u)\n", load, shortcuts);
        return false;
    }
    cargo.weight = 50.f;
    ui.WristOrders(objective, cargo);
    const auto heavier = ui.picture();
    ui.WristOrders(objective, cargo, false);
    return heavier != first && ui.picture() != heavier;
}

bool DistinctEquipment(render::PanelUi& ui) {
    core::GearList rows;
    rows.count = 8;
    rows.more = true;
    for (std::uint8_t i = 0; i < rows.count; ++i) {
        rows.rows[i] = {static_cast<std::uint8_t>(i + 1), core::Gear::LongGun, false, 37};
    }
    ui.GearWheel(rows, 2);
    const auto first = ui.picture();
    rows.rows[1].weapon = 47;
    ui.GearWheel(rows, 2);
    if (first == ui.picture()) return false;
    const auto second = ui.picture();
    rows.page = 10;
    ui.GearWheel(rows, 2);
    if (second == ui.picture()) return false;
    // Tiles that are not highlighted tell guns apart too, and a PCC tile names the structure chosen in it.
    const auto before_other = ui.picture();
    rows.rows[5].weapon = 91;
    ui.GearWheel(rows, 2);
    if (ui.picture() == before_other) return false;
    const auto generic_gun = ui.picture();
    rows.rows[5].firearm_detail = 2;
    ui.GearWheel(rows, 2);
    if (ui.picture() == generic_gun) return false;
    rows.rows[5].firearm_detail = 255;
    ui.GearWheel(rows, 2);
    const auto fallback = ui.picture();
    rows.rows[5].firearm_detail = 0;
    ui.GearWheel(rows, 2);
    if (ui.picture() != fallback) return false;
    rows.rows[3] = {4, core::Gear::Cqp, false, 12, 0};
    ui.GearWheel(rows, 2);
    const auto unnamed = ui.picture();
    rows.rows[3].project_category = 12;
    ui.GearWheel(rows, 2);
    if (ui.picture() == unnamed) return false;
    if (!ui.ProjectGuide(12)) return false;
    const auto bridge = ui.picture();
    const auto label = Letters(ui);
    if (std::count_if(label.begin(), label.end(), [](const Box& letter) { return letter.top >= 50; }) < 12) {
        std::fprintf(stderr, "the PCC preview must show the X shortcut below its project name\n");
        return false;
    }
    if (!ui.ProjectGuide(3) || ui.picture() == bridge || ui.ProjectGuide(255)) return false;
    rows.rows[3] = {4, core::Gear::LongGun, false, 37};
    rows.rows[1].weapon = 65535;
    for (const bool more : {true, false}) {
        rows.more = more;
        ui.GearWheel(rows, 2);
        const float centre = render::kWheelSize * .5f;
        unsigned title = 0, navigation = 0;
        for (const auto letter : Letters(ui)) {
            if (std::abs(letter.left - centre) > 124 || std::abs(letter.top - centre) > 110) continue;
            if (letter.right > centre + 124 || letter.top < centre - 110 || letter.bottom > centre + 110) return false;
            if (letter.top < centre - 20) ++title;
            if (letter.top > centre + 55) ++navigation;
        }
        if (title < 6 || navigation < 5) return false;
    }
    return true;
}

bool Readable(const render::PanelUi& ui, core::Vitals levels, bool warning, bool compact, bool describe) {
    std::array<std::vector<Box>, 3> cells;
    unsigned caption = 0, button = 0, details = 0;
    float first_end = 0, second_begin = render::kGuideHeight;
    const bool gauges = levels.Visible() && !warning;
    for (const auto letter : Letters(ui)) {
        const auto limit = static_cast<float>(compact ? render::kGuideBar : render::kGuideHeight);
        if (letter.left < 10 || letter.right > render::kGuideWidth - 10 || letter.top < 2 || letter.bottom > limit - 2) {
            std::fprintf(stderr, "watch crop cuts a glyph at %.1f %.1f %.1f %.1f\n",
                         letter.left, letter.top, letter.right, letter.bottom);
            return false;
        }
        if (letter.top >= render::kGuideBar) {
            if (letter.top < 90) return false;
            if (letter.top < 129) first_end = std::max(first_end, letter.bottom);
            else second_begin = std::min(second_begin, letter.top);
            ++details;
            continue;
        }
        if (letter.left >= 506) {
            if (!gauges || letter.top >= 42) ++button;
            else {
                if (letter.bottom > 42) return false;
                ++caption;
            }
            continue;
        }
        if (!gauges) {
            if (letter.right > 498) return false;
            continue;
        }
        const int cell = static_cast<int>((letter.left - 18) / 161);
        if (cell < 0 || cell > 2 || letter.left < 18 + 161 * cell || letter.right > 177 + 161 * cell ||
            letter.bottom > 48) return false;
        cells[cell].push_back(letter);
    }
    if (compact == !!details) return false;
    if (!compact && (first_end == 0 || second_begin == render::kGuideHeight || second_begin - first_end < 3)) {
        std::fprintf(stderr, "watch text rows %.1f and %.1f\n", first_end, second_begin);
        return false;
    }
    const std::array<unsigned, 3> names{5, 7, 6};
    const std::array<unsigned, 3> values{levels.blood, levels.stamina, levels.breath};
    bool ok = true;
    for (std::size_t i = 0; gauges && i < values.size(); ++i) {
        const auto& glyphs = cells[i];
        const auto n = names[i];
        const auto value = values[i];
        if (value > 100) {
            if (!glyphs.empty()) return false;
            continue;
        }
        if (glyphs.size() != n + 2 + (value >= 10) + (value >= 100)) return false;
        const auto gap = glyphs[n].left - glyphs[n - 1].right;
        const auto label_height = glyphs.front().height();
        const auto digit_height = glyphs[n].height();
        if (describe) std::fprintf(stderr, "gauge %zu / %u label %.1f digit %.1f gap %.1f span %.1f..%.1f\n",
                                   i, value, label_height, digit_height, gap, glyphs.front().left, glyphs.back().right);
        // At 0.7 mm/px and 1.2 m, 19 px subtends about 0.64 degrees.
        ok &= gap >= 4 && label_height >= 19 && digit_height >= 19;
    }
    const auto expected = !gauges ? 0u : levels.condition == core::StaminaState::Water ? 5u :
                          levels.condition == core::StaminaState::Cold || levels.condition == core::StaminaState::Heat ? 4u : 3u;
    if (describe) std::fprintf(stderr, "condition/map %u of %u, menu %u of 4\n", caption, expected, button);
    return ok && caption == expected && button == 4;
}
}  // namespace

int main() {
    render::PanelUi ui;
    for (int i = 0; i < 4; ++i) ui.Frame({}, {});
    if (!CurrentGoal(ui)) return 1;
    if (!BearingStaysInPlace(ui)) return 1;
    if (!Compass(ui)) {
        std::fprintf(stderr, "compass heading and optional goal must fit separate columns and refresh on turns\n");
        return 1;
    }
    if (!WristNumbers(ui)) {
        std::fprintf(stderr, "the monitor's 9%%, 10%%, 100%% must be large and fit their actual columns\n");
        return 1;
    }
    if (!CurrentOrders(ui)) {
        std::fprintf(stderr, "the actual order view must fit and distinguish a missing list from an empty one\n");
        return 1;
    }
    if (!DistinctEquipment(ui)) {
        std::fprintf(stderr, "show model and page on the equipment wheel\n");
        return 1;
    }
    const auto show = [&](int page, core::Vitals v, bool warning, bool describe = false) {
        if (page < 2) ui.WristGuide(page == 1, warning, v);
        else ui.ReadHud(page < 4 ? 0 : page < 7 ? 13 : 26, page % 3 == 1, page == 3, page % 3 == 0, warning, v);
        return Readable(ui, v, warning, page == 0, describe);
    };
    using State = core::StaminaState;
    bool ok = show(0, {100, 100, 100, 100}, false, true);
    ok &= show(0, {0, 12, 99, 50, State::Water}, false, true);
    for (std::uint8_t value = 0; value <= 100; ++value)
        if (!show(0, {value, value, value, 100, State::Normal}, false)) return 1;
    for (int page = 0; page < 10; ++page) {
        if (!show(page, {}, false) || !show(page, {100, 100, 100}, true)) {
            std::fprintf(stderr, "plain or balance page %d\n", page);
            return 1;
        }
        for (const auto state : {State::Unknown, State::Normal, State::Cold, State::Water, State::Heat}) {
            for (const auto value : std::array<std::uint8_t, 8>{0, 1, 9, 10, 11, 88, 99, 100}) {
                if (!show(page, {value, value, value, value, state}, false)) {
                    std::fprintf(stderr, "page %d value %u state %u\n", page, unsigned(value), unsigned(state));
                    return 1;
                }
            }
            if (!show(page, {0, 255, 100, 255, state}, false)) return 1;
        }
    }
    return ok ? 0 : 1;
}
