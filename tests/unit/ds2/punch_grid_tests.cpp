// Blows at every part of an enemy, straight, from the side and from below, with either hand. Each counts, and lands where the
// fist meets him: at the belly, the hip or the flank as at the head and the chest.
#include "practice_punch.h"

namespace {

// Somebody who faces the player, from his place on the ground: right, ahead and up as the player sees them. The chest is the
// first part of the game's answer, as bad as it can be.
const std::vector<Game::Part> kBody{
    {"chest", {0, 0, 1.24f}, {0, 0, 1.40f}, .17f},      {"head", {0, 0, 1.62f}, {0, 0, 1.68f}, .11f},
    {"belly", {0, 0, 1.03f}, {0, 0, 1.08f}, .16f},      {"hip", {-.05f, 0, .90f}, {.05f, 0, .90f}, .15f},
    {"arm", {-.25f, 0, 1.40f}, {-.33f, .04f, 1.14f}, .05f}, {"arm", {.25f, 0, 1.40f}, {.33f, .04f, 1.14f}, .05f},
    {"arm", {-.33f, .04f, 1.14f}, {-.30f, -.06f, .90f}, .04f}, {"arm", {.33f, .04f, 1.14f}, {.30f, -.06f, .90f}, .04f},
    {"leg", {-.10f, 0, .80f}, {-.10f, 0, .10f}, .09f},  {"leg", {.10f, 0, .80f}, {.10f, 0, .10f}, .09f}};

struct Target {
    const char* name;
    core::Vec3 at;  // from his place
};
constexpr std::array<Target, 8> kTargets{{{"head", {0, 0, 1.65f}}, {"chest", {0, 0, 1.33f}}, {"belly", {0, 0, 1.06f}}, {"hip", {0, 0, .90f}},
                                          {"left ribs", {-.12f, 0, 1.22f}}, {"right ribs", {.12f, 0, 1.22f}},
                                          {"left flank", {-.12f, 0, 1.02f}}, {"right flank", {.12f, 0, 1.02f}}}};
constexpr std::array kForms{"straight", "hook", "uppercut"};
constexpr float kFist = .05f;  // half of a fist

core::Vec3 InRoom(core::Vec3 model) { return {model.x, model.z - kEyes, -model.y}; }

// Where on its way out the fist itself first is at him, and at which part.
struct Meeting {
    const char* part = nullptr;
    core::Vec3 at{};
};
Meeting Meets(const RecordedPunch& punch, core::Vec3 foe) {
    for (float ms = static_cast<float>(punch.start); ms < 1500; ms += 1) {
        const auto at = InModel(At(punch, ms).hands[punch.side]) - foe;
        const Game::Part* nearest = nullptr;
        for (const auto& part : kBody) if (!nearest || part.Away(at) < nearest->Away(at)) nearest = &part;
        if (nearest->Away(at) <= kFist) return {nearest->name, at};
    }
    return {};
}

struct Row {
    int all = 0, counted = 0, hit = 0, right = 0;
    float off = 0;  // the most metres from where it met him
};

Row Grid(const Target& target, int form, bool strict) {
    Row row;
    for (const std::size_t side : {0u, 1u})
        for (const auto& foe : {core::Vec3{0, .50f, 0}, core::Vec3{0, .65f, 0}, core::Vec3{0, .80f, 0}, core::Vec3{-.25f, .60f, 0}, core::Vec3{.25f, .60f, 0}})
            for (const int took : {150, 200, 260})
                for (const auto& [rate, updates, phase] : {std::array{36, 36, 3}, std::array{72, 36, 11}, std::array{72, 60, 0}, std::array{90, 45, 7}, std::array{120, 60, 5}}) {
                    const auto punch = Blow(side, form, InRoom(foe + target.at), took);
                    const auto meets = Meets(punch, foe);
                    const float whole = core::Length(InRoom(foe + target.at) - At(punch, 700).hands[side]);
                    if (!meets.part || whole < .0015f * static_cast<float>(took)) continue;  // too slow for a blow
                    const auto o = Throw(punch, {.rate = rate, .updates = updates, .phase = phase, .body = &kBody, .foe = foe});
                    ++row.all;
                    row.counted += o.punches == 1;
                    row.hit += o.hits == 1;
                    const float off = o.landed ? core::Length(o.landed->at - meets.at) : 0;
                    const bool right = o.hits == 1 && (o.landed->part == meets.part || off <= .08f);
                    row.right += right;
                    row.off = std::max(row.off, off);
                    if (strict && !(o.punches == 1 && right))
                        std::fprintf(stderr, "%s, %s, hand %zu, he at %.2f %.2f, %d ms, %d poses: %zu punches, %zu hits at the %s, met the %s, %.0f cm off, after %d ms, %s\n",
                                     target.name, kForms[form], side, foe.x, foe.y, took, rate, o.punches, o.hits, o.landed ? o.landed->part : "-",
                                     meets.part, off * 100, o.hit.value_or(-1), o.line.c_str());
                }
    return row;
}

// The game's list says nothing before it has shown the first enemy, and it leaves out some whom a blow can hit. A blow of the
// whole arm counts then too, also one at the belly.
void NobodyKnown() {
    for (const std::size_t side : {0u, 1u})
        for (const auto& target : kTargets)
            for (const int rate : {36, 72, 90, 120}) {
                const core::Vec3 foe{0, .70f, 0};
                if (std::string_view(target.name) == "hip") continue;
                const auto o = Throw(Blow(side, 0, InRoom(foe + target.at), 110), {.rate = rate, .gaps = false, .listed = false, .body = &kBody, .foe = foe});
                if (o.hits != 1) std::fprintf(stderr, "%s, hand %zu, %d poses: %zu punches, %zu hits\n", target.name, side, rate, o.punches, o.hits);
                Check(o.punches == 1 && o.hits == 1, "a blow of the whole arm counts with nobody known to be near");
            }
}

}  // namespace

int main(int count, char**) {
    const bool table = count > 1;
    bool ok = true;
    if (!table) NobodyKnown();
    for (int form = 0; form < 3; ++form)
        for (const auto& target : kTargets) {
            const auto row = Grid(target, form, !table);
            if (table) std::printf("%-9s %-12s of %3d: counted %3d, hit %3d, where it met him %3d, at most %2.0f cm off\n", kForms[form],
                                   target.name, row.all, row.counted, row.hit, row.right, row.off * 100);
            ok &= row.counted == row.all && row.right == row.all;
        }
    Check(ok || table, "every blow counts, and lands where the fist meets him");
}
