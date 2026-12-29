// Which guide the preview of a held tool gets, from what the game reported in run S076.
#include "ds2/placement_aim.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "preview label: %s\n", why);
    std::exit(1);
}

decima::Placement Preview(std::uint16_t tool, std::uint16_t project, std::uint8_t category, std::uint32_t mask) {
    decima::Placement read{};
    read.tool = tool;
    read.project = project;
    read.state = 4;
    read.category = read.preview_category = category;
    read.preview_entity = read.visible = read.preview_requested = true;
    read.preview = 0x1000;
    read.restriction_mask = mask;
    read.checks_weapon_readiness = (mask & ~2u) != 0;
    read.position = read.entity_position = {753.556884765625, -542.2622680664062, 994.1654883027077};
    read.offers[0] = {project, category};
    read.count = 1;
    return read;
}

}  // namespace

int main() {
    const auto anchor = Preview(109, 363, 11, 1);  // trial 024
    const auto mark = ds2::LabelOf(anchor);
    Check(mark && mark->mark && !mark->refused && !mark->can_cycle, "an anchor's preview gets the mark");
    for (const auto tool : {std::uint16_t{110}, std::uint16_t{111}}) Check(ds2::LabelOf(Preview(tool, 363, 11, 1))->mark, "each model of the anchor does");
    Check(ds2::LabelOf(Preview(109, 363, 11, 2))->refused, "the game's refusal shows");
    for (const auto& [tool, project, category] : {std::array<int, 3>{107, 361, 10}, std::array<int, 3>{109, 363, 11}}) {
        const decima::Gun held{.id = static_cast<std::uint16_t>(tool)};
        const auto preview = [&](std::uint32_t mask) { return Preview(static_cast<std::uint16_t>(tool), static_cast<std::uint16_t>(project), static_cast<std::uint8_t>(category), mask); };
        auto read = preview(1);
        Check(ds2::WouldBuild(read, held), "the game would build it there");
        Check(!ds2::WouldBuild(preview(2), held) && !ds2::WouldBuild({}, held), "not where it refuses, nor unseen");
        Check(!ds2::WouldBuild(read, {.id = 108}), "nor for another tool");
        read.fire_queue = 1;
        Check(!ds2::WouldBuild(read, held), "nor while it builds already");
        read.fire_queue = 0;
        read.checks_weapon_readiness.reset();
        Check(!ds2::WouldBuild(read, held), "and an unread verdict accepts nothing");
    }
    const decima::Gun ladder{.id = 107};
    auto length = Preview(107, 361, 10, 1);
    Check(!ds2::LongLadder(length, ladder) && !ds2::LongLadder({}, ladder), "a preview that says no length has none");
    length.ladder_variant = std::uint8_t{0};
    Check(ds2::LongLadder(length, ladder) == false, "the first of the two is the short ladder");
    length.ladder_variant = std::uint8_t{1};
    Check(ds2::LongLadder(length, ladder) == true, "and the second the long one");
    Check(!ds2::LongLadder(length, {.id = 108}), "not for another tool");
    auto hidden = length, building = length, stale = length;
    hidden.visible = false, building.fire_queue = 1, stale.preview_category = 35;
    for (const auto& read : {hidden, building, stale}) Check(!ds2::LongLadder(read, ladder), "nor for a preview that is no longer the one he chooses");

    auto unknown = anchor;
    unknown.checks_weapon_readiness.reset();
    Check(ds2::LabelOf(unknown) && !ds2::LabelOf(unknown)->refused, "an unread verdict refuses nothing");

    auto post = Preview(104, 341, 3, 1);  // trial 001
    Check(ds2::LabelOf(post) && !ds2::LabelOf(post)->mark && !ds2::LabelOf(post)->can_cycle, "a structure keeps its name over it");
    post.offers[post.count++] = {348, 12};
    Check(ds2::LabelOf(post)->can_cycle, "and X for the next one when there is one");

    for (const auto tool : {std::uint16_t{103}, std::uint16_t{107}, std::uint16_t{108}, std::uint16_t{112}}) Check(!ds2::LabelOf(Preview(tool, 361, 10, 1)), "the other tools show only the game's");
    const auto without = [&](auto change) {
        auto read = anchor;
        change(read);
        return !ds2::LabelOf(read);
    };
    Check(without([](auto& r) { r.state = 2; }), "not before the aim, nor after it is let go");
    Check(without([](auto& r) { r.state = 6; }), "not while it is being built");
    Check(without([](auto& r) { r.visible = false; }), "not when the game hides its own");
    Check(without([](auto& r) { r.position.reset(); }), "not with no place");
    Check(without([](auto& r) { r.preview_category = 35; }), "not on the preview of what was held before");
    Check(without([](auto& r) { r.project = 341; }), "not for a project that the tool does not offer");

    // Sweep the view several times while looking for a place to put the tool.
    const auto after = [](float degrees, float metres) {
        const float half = degrees * 3.14159265f / 360;
        return core::Pose{{0, std::sin(half), 0, std::cos(half)}, {metres, 1.2f, -.3f}};
    };
    const auto used = after(0, 0);
    for (const unsigned late : {8u, 33u, 66u}) Check(ds2::SameSweep(used, after(.4f * late, .003f * late)), "a hand at 400 degrees and 3 m a second");
    Check(!ds2::SameSweep(used, after(45, 0)) && !ds2::SameSweep(used, after(-45, 0)), "a snap turn is not the hand's");
    Check(!ds2::SameSweep(used, after(0, .5f)) && !ds2::SameSweep(used, after(0, std::numeric_limits<float>::quiet_NaN())),
          "nor is a new centre, or no pose");
}
