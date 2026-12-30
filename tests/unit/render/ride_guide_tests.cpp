#include "render/panel_ui.h"
#include "core/art_shapes.h"
#include "core/gesture_art.h"
#include "core/subtitles.h"
#include "core/tips.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace {

constexpr float kFoot = render::kRideHeight - 7.f;  // below it is the line that closes the card

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "ride guide: %s\n", why);
    std::exit(1);
}

}  // namespace

int main() {
    render::PanelUi ui;
    for (int i = 0; i < 4; ++i) ui.Frame({}, {});
    auto previous = ui.picture();
    using enum render::Interaction;
    for (auto action : {Truck, Motorcycle, Terminal, TerminalTap, Construction, ConstructionTap, LadderTap, RopeRelease}) {
        ui.InteractionGuide(action);
        const auto displayed = ui.picture();
        Check(displayed && displayed != previous, "the action has its own image for each target and press type");
        bool left = false, right = false;
        unsigned verb = 0;
        float top = 1000, bottom = 0;
        for (const auto* list : ui.draw_data()->CmdLists) {
            for (const auto& v : list->VtxBuffer) {
                Check(v.pos.x >= 0 && v.pos.x <= render::kRideWidth && v.pos.y >= 0 && v.pos.y <= render::kRideHeight,
                      "the prompt fits the fifth layer's crop");
                left |= v.col == IM_COL32(206, 218, 226, 255) && v.pos.x < 73;
                if (v.col == IM_COL32(0x5a, 0xd2, 0xf0, 255) && v.pos.y < kFoot) ++verb;
                right |= v.col == IM_COL32(0xe8, 0xf0, 0xf4, 255) && v.pos.x > 74;
                if (v.col == IM_COL32(0xe8, 0xf0, 0xf4, 255)) {
                    if (v.pos.y < top) top = v.pos.y;
                    if (v.pos.y > bottom) bottom = v.pos.y;
                }
            }
        }
        Check(left && right, "the plate of the button and light lettering are both drawn");
        const float letter = (bottom - top) * render::kInteractionWidth / render::kRideWidth;
        const auto degrees = 2 * std::atan(letter / (2 * core::SubtitlePlace::kDistance)) * 57.29578f;
        std::printf("interaction %u: %.2f deg, %u instruction vertices\n", static_cast<unsigned>(action), degrees, verb);
        Check(degrees >= .95f, "the action name reaches the subtitle reading angle");
        Check(verb == (action == Terminal || action == Construction ? 4u : 3u) * 4,
              "the X badge distinguishes HOLD from TAP");
        ui.InteractionGuide(action);
        Check(ui.picture() == displayed, "a continuing offer reuses its texture");
        previous = displayed;
    }
    ui.ZiplineGuide(2, 128);
    const auto choice = ui.picture();
    Check(choice != previous && ui.draw_data()->Valid, "a native zipline choice has its own panel geometry");
    for (const auto* list : ui.draw_data()->CmdLists)
        for (const auto& v : list->VtxBuffer)
            Check(v.pos.x >= 0 && v.pos.x <= render::kRideWidth && v.pos.y >= 0 && v.pos.y <= render::kRideHeight,
                  "a three-digit destination count still fits the crop");
    ui.ZiplineGuide(2, 128);
    Check(ui.picture() == choice, "the same destination does not redraw");
    ui.ZiplineGuide(3, 128);
    Check(ui.picture() != choice, "the new chosen destination redraws the card");
    const auto letters = [&ui](ImU32 color) {
        unsigned vertices = 0;
        for (const auto* list : ui.draw_data()->CmdLists)
            for (const auto& v : list->VtxBuffer)
                if (v.col == color && v.pos.y < kFoot) ++vertices;
        return vertices / 4;
    };
    // Both languages draw the same total glyph count, split differently across the two rows.
    const auto title = IM_COL32(0xe8, 0xf0, 0xf4, 255), commands = IM_COL32(0x5a, 0xd2, 0xf0, 255);
    Check(letters(title) == 16 && letters(commands) == 15, "destination and button labels in English");
    ui.InteractionGuide(RopeRelease);
    Check(letters(title) == 14 && letters(commands) == 3, "TAP, and let go of the rope");
    ui.InteractionGuide(VehicleLoaded);
    Check(letters(title) == 20 && !letters(commands), "Take its cargo off first, whole and with no button");
    ui.InteractionGuide(SceneNoPause);
    Check(letters(title) == 18 && !letters(commands), "No pause in this scene, whole");
    const auto read_hint = [&](unsigned words, unsigned hint) {
        ui.InteractionGuide(SceneRead);
        Check(letters(title) == words && letters(commands) == hint, "a refused pause during a prompt also explains how to read it");
        for (const auto* list : ui.draw_data()->CmdLists)
            for (const auto& v : list->VtxBuffer)
                if (v.col == title || v.col == commands)
                    Check(v.pos.x >= 0 && v.pos.x <= render::kRideWidth && v.pos.y >= 0 && v.pos.y <= kFoot,
                          "both lines of the reading hint fit the visible card");
    };
    read_hint(18, 20);  // Hand by ear for full view
    const auto room = [&](render::Interaction action, unsigned count, unsigned lower = 0) {
        ui.InteractionGuide(action);
        Check(letters(title) == count + lower && !letters(commands), "the complete room action without a second control");
        float top = kFoot, bottom = 0;
        unsigned below = 0;
        for (const auto* list : ui.draw_data()->CmdLists)
            for (const auto& v : list->VtxBuffer) if (v.col == title) {
                Check(v.pos.x >= 4 && v.pos.x <= render::kRideWidth - 4 && v.pos.y >= 0 && v.pos.y < kFoot, "the room words fit");
                if (v.pos.y > kFoot * .5f) ++below;
                top = std::min(top, v.pos.y);
                bottom = std::max(bottom, v.pos.y);
            }
        if (lower) Check(below == lower * 4 && bottom - top >= 54, "two distinct lines in the same order as the native marks");
        Check(bottom - top >= 20, "the action stays large enough to read");
        const auto card = ui.picture();
        ui.InteractionGuide(action);
        Check(card && ui.picture() == card, "a steady room caption reuses the same texture");
    };
    room(RoomSleep, 5);
    room(RoomPack, 17);
    room(RoomMorning, 17);
    room(RoomNight, 15);
    room(RoomMorningNight, 17, 15);
    room(RoomNightMorning, 15, 17);
    ui.InteractionGuide(RingTerminal);
    Check(letters(title) == 14 && letters(commands) == 14, "TOUCH YOUR WRIST, and Access terminal");
    ui.SetLanguage(core::UiLanguage::Portuguese);
    room(RoomSleep, 6);
    room(RoomPack, 20);
    room(RoomMorning, 16);
    room(RoomNight, 16);
    room(RoomMorningNight, 16, 16);
    room(RoomNightMorning, 16, 16);
    ui.InteractionGuide(RingTerminal);
    Check(letters(title) == 15 && letters(commands) == 11, "TOQUE O PULSO, and Acessar terminal");
    for (const auto* list : ui.draw_data()->CmdLists)
        for (const auto& v : list->VtxBuffer) Check(v.pos.x >= 0 && v.pos.x <= render::kRideWidth, "the ring's words fit in Portuguese");
    ui.InteractionGuide(VehicleLoaded);
    Check(letters(title) == 19 && !letters(commands), "Tire a carga dele antes");
    ui.InteractionGuide(SceneNoPause);
    Check(letters(title) == 16 && !letters(commands), "Esta cena não pausa");
    read_hint(16, 22);  // Mão na orelha para ver tudo
    ui.InteractionGuide(RopeRelease);
    Check(letters(title) == 12 && letters(commands) == 5, "TOQUE, and soltar a corda");
    for (const auto* list : ui.draw_data()->CmdLists)
        for (const auto& v : list->VtxBuffer) Check(v.pos.x <= render::kRideWidth, "the rope's hint fits in Portuguese");
    ui.ZiplineGuide(3, 128);
    Check(letters(title) == 12 && letters(commands) == 19, "the same choice is rendered with localized text");
    for (const auto* list : ui.draw_data()->CmdLists)
        for (const auto& v : list->VtxBuffer)
            Check(v.pos.x >= 0 && v.pos.x <= render::kRideWidth && v.pos.y >= 0 && v.pos.y <= render::kRideHeight,
                  "Portuguese choices fit the original overlay");
    for (const auto language : {core::UiLanguage::English, core::UiLanguage::Portuguese}) {
        ui.SetLanguage(language);
        std::uint64_t before = 0;
        for (auto cue : {core::WheelCue::Look, core::WheelCue::Quick}) {
            Check(ui.WheelTip(cue), "the full invitation and shortcut fit in either language");
            Check(ui.picture() != before, "the shortcut replaces the invitation");
            before = ui.picture();
            ui.WheelTip(cue);
            Check(ui.picture() == before, "the wheel cards reuse a picture");
            for (const auto* list : ui.draw_data()->CmdLists)
                for (const auto& v : list->VtxBuffer)
                    Check(v.pos.x >= 0 && v.pos.x <= render::kTipWidth && v.pos.y >= 0 && v.pos.y <= render::kTipHeight, "wheel tip within the card");
        }
        for (auto cue : {core::WheelCue::Directions, core::WheelCue::DirectionsPage, core::WheelCue::Release, core::WheelCue::Hidden}) {
            ui.WristOrders("", {}, true, {}, cue);
            Check(ui.picture() != before, "the watch distinguishes a blocked stick from a fresh push");
            before = ui.picture();
            for (const auto* list : ui.draw_data()->CmdLists)
                for (const auto& v : list->VtxBuffer)
                    Check(v.pos.x >= 0 && v.pos.x <= render::kOrdersWidth && v.pos.y >= 0 && v.pos.y <= render::kOrdersHeight, "watch directions fit");
        }
        core::GearList rows;
        rows.tab = core::GearTab::Weapons;
        rows.count = 1;
        rows.rows[0].slot = 1;
        for (auto cue : {core::WheelCue::Center, core::WheelCue::Point, core::WheelCue::Confirm, core::WheelCue::Hidden}) {
            ui.GearWheel(rows, cue == core::WheelCue::Confirm ? 1 : 0, {}, cue);
            Check(ui.picture() != before, "wheel guidance follows the gesture");
            before = ui.picture();
            for (const auto* list : ui.draw_data()->CmdLists)
                for (const auto& v : list->VtxBuffer)
                    Check(v.pos.x >= 0 && v.pos.x <= render::kWheelSize && v.pos.y >= 0 && v.pos.y <= render::kWheelSize, "wheel lesson fits");
        }
        for (const auto& lesson : core::Lessons()) {
            const bool whole = ui.Tip(lesson);
            if (!whole) std::fprintf(stderr, "%s / %s\n", lesson.How(language), lesson.What(language));
            Check(whole, "the words of a tip fit its card");
            Check(ui.picture() && ui.picture() != before, "each tip has a picture of its own");
            before = ui.picture();
            ui.Tip(lesson);
            Check(ui.picture() == before, "which is drawn once");
            bool amber = false;
            for (const auto* list : ui.draw_data()->CmdLists)
                for (const auto& v : list->VtxBuffer) {
                    Check(v.pos.x >= 0 && v.pos.x <= render::kTipWidth && v.pos.y >= 0 && v.pos.y <= render::kTipHeight, "and stays inside it");
                    amber |= v.col == IM_COL32(255, 190, 60, 255) && v.pos.x < 112;
                }
            const auto shapes = core::ReadArt(core::ArtNamed(lesson.art));
            const bool marked = std::ranges::any_of(shapes, [](const core::ArtShape& shape) { return shape.ink == core::ArtShape::Ink::Amber; });
            Check(!shapes.empty() && (amber || !marked), "with its drawing at the left");
        }
    }
    ui.Sight();
    Check(ui.picture() != previous, "the sight can reclaim the same layer");
}
