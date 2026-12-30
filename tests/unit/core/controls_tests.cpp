// The table of controls that the panel shows, made from docs/LIVE.md.
#include "core/controls.h"

#include "core/art_shapes.h"
#include "core/control_pictures.h"
#include "core/gesture_art.h"

#include <cstdio>
#include <cstdlib>
#include <set>
#include <string_view>
#include <vector>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "controls: %s\n", what);
    std::exit(1);
}

bool Has(std::string_view text, std::string_view part) { return text.find(part) != std::string_view::npos; }

bool Plain(std::string_view cell) {
    return !cell.empty() && cell.front() != ' ' && cell.back() != ' ' && !Has(cell, "|") && !Has(cell, "\\") && !Has(cell, "`");
}

}  // namespace

int main() {
    const auto rows = core::VrControls();
    Check(rows.size() >= 8, "a row for each control of the hands");

    std::set<std::string_view> seen;
    for (const auto& row : rows) {
        Check(!row.control.empty() && !row.world.empty() && !row.menu.empty(), "every cell says something");
        Check(Plain(row.control) && Plain(row.world) && Plain(row.menu), "in plain words, with no stray space, bar or mark of the table");
        Check(row.control != "Control" && row.control.front() != '-', "the header and the line under it are not rows");
        Check(seen.insert(row.control).second, "each control once");
    }

    // A short sheet by situation, that a player reads with the headset on.
    std::vector<std::string_view> titles;
    std::size_t under = 0;
    for (const auto& row : rows) {
        if (row.world == core::kSituation) {
            Check(titles.empty() || under > 0, "a title has its rows under it");
            Check(row.menu == "Nothing", "and says nothing of a menu");
            titles.push_back(row.control);
            under = 0;
            continue;
        }
        ++under;
        Check(!titles.empty(), "every row stands under a situation");
        Check(row.world.size() <= 170 && row.menu.size() <= 80, "one short line each");
    }
    Check(titles == std::vector<std::string_view>{"On foot", "Gun", "Fight", "Cargo", "Vehicle", "Climbing", "Menus"} && under > 0,
          "the situations, the most used first");

    for (const auto& shown : rows) {
        const auto pictures = core::PicturesOf(shown.control);
        if (shown.world == core::kSituation) {
            Check(pictures.empty(), "a title needs no drawing");
            continue;
        }
        if (pictures.empty() || pictures.size() > 3) std::fprintf(stderr, "%.*s: %zu drawings\n", static_cast<int>(shown.control.size()), shown.control.data(), pictures.size());
        Check(!pictures.empty() && pictures.size() <= 3, "each control has a drawing or more, and no more than fit beside each other");
        for (const auto name : pictures) Check(!core::ReadArt(core::ArtNamed(name)).empty(), "each of them can be drawn");
    }

    const auto row = [&](std::string_view control) {
        for (const auto& found : rows) if (found.control == control) return found;
        std::fprintf(stderr, "controls: no row %.*s\n", static_cast<int>(control.size()), control.data());
        std::exit(1);
    };
    Check(Has(row("Menu button, short press").world, "panel") && Has(row("Menu button, short press").menu, "Start"),
          "a short press of the menu button opens the panel in the world, and closes the game's menu");
    Check(Has(row("Menu button, held about 1 s").world, "Start") && Has(row("Menu button, held about 1 s").menu, "panel"),
          "and a held one is the other of the two");
    Check(Has(row("Finger on the left wrist").world, "menu") && Has(row("Finger on the left wrist").menu, "View"), "the watch opens the game's menu, and is View in it");
    Check(Has(row("Left stick").world, "where you look") && Has(row("Left stick").world, "sprint") && Has(row("Left stick").world, "swing both arms"),
          "the left stick walks where the headset looks, and sprints");
    Check(Has(row("Right stick").world, "Turns") && Has(row("Right stick").world, "crouch") && Has(row("Right stick").world, "jump"),
          "the right one turns, crouches and jumps");
    Check(Has(row("Left ear").world, "hold its Grip") && Has(row("Left ear").world, "still walks") &&
          Has(row("Left ear").world, "right trigger") && core::PicturesOf("Left ear").size() == 2 && !Has(row("Left ear").world, "arrows"),
          "Grip at the left ear shows the markings while it lasts, and that stick walks");
    Check(Has(row("Right ear").world, "scanner") && Has(row("Right ear").world, "arrows"), "the arrows are at the right one, which scans as it comes");
    Check(Has(row("Left stick").menu, "ear") && Has(row("Left stick").menu, "D-pad") &&
          Has(row("Left ear").menu, "D-pad") && Has(row("Right ear").menu, "D-pad"),
          "a menu that needs the D-pad can use a centered stick by either ear");
    Check(Has(row("Grenade").world, "trigger") && Has(row("Grenade").world, "Immersive grenades"),
          "default throwing and optional motion throwing are distinct");
    Check(Has(row("Take a vehicle apart").world, "both sticks") && Has(row("Take a vehicle apart").world, "hold"), "both sticks held take a vehicle apart");
    Check(Has(row("Door, vehicle or terminal").world, "other hand open"), "a closing hand uses what is offered");
    Check(Has(row("Like a structure or cargo").world, "Grip") && Has(row("Like a structure or cargo").world, "thumb"), "a closed hand with its thumb up likes");
    const auto reload = row("Reload").world;
    const auto pickup = row("Cargo on the board").world;
    Check(Has(pickup, "vibrat") && Has(pickup, "Grip") && Has(pickup, "press A"), "board cargo can follow the pulse or the usual button");
    Check(Has(reload, "hip") && Has(reload, "open the hand") && Has(reload, "bolt on the rifle") && Has(reload, "pistol is ready"),
          "manual reload distinguishes rifle and pistol");
    Check(Has(row("Photo").world, "Actions") && Has(row("Photo").world, "counts down") && Has(row("Photo").world, "left wrist"), "the photo comes from the wheel after a count, and shows at the wrist");
    Check(Has(row("Look far").world, "Actions") && Has(row("Look far").world, "trigger marks") && Has(row("Look far").world, "other button closes"),
          "looking far, its mark and its end");
    Check(Has(row("Pedals").world, "accelerates") && Has(row("Pedals").world, "brakes"), "each pedal");
    Check(Has(row("Vehicle visor").world, "left ear") && Has(row("Vehicle visor").world, "tap X") &&
          Has(row("Vehicle visor").world, "Full vehicle visor"), "how to mark and switch back to the compact compass");
    Check(Has(row("Guard").world, "close together") && Has(row("Guard").world, "mouth"), "the guard is two fists before the mouth");
    Check(Has(row("Climbing rope").world, "pull it down") && Has(row("Edge of a rock or a wall").world, "pull it down"), "both climbs pull down");
}
