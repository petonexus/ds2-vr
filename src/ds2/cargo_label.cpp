#include "ds2/cargo_label.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <mutex>
#include <span>

#include "core/cargo_label.h"
#include "core/goal_arrow.h"
#include "core/ideas.h"
#include "core/json.h"
#include "core/pose.h"
#include "decima/hand_cargo.h"
#include "decima/hand_state.h"
#include "decima/piece_facts.h"
#include "decima/piece_goal.h"
#include "ds2/cargo_hold.h"
#include "ds2/find.h"
#include "ds2/hand_cargo_state.h"

namespace ds2 {

using namespace hand_cargo;

namespace {

constexpr std::uint64_t kFactsMs = 250;   // the values change slowly, and most of them never
constexpr std::uint64_t kPoseMs = 100;    // the game's thread poses the hands 25 to 40 times a second
constexpr float kWorthReading = .80f;     // metres from the eyes, past where the label is given up
constexpr std::size_t kMostOnHim = 128;   // more than he can carry

struct Known {
    std::uint64_t id = decima::kNoPiece, at = 0;
    std::optional<core::CargoFacts> facts;
    std::optional<core::CargoGoal> goal;
};
Known g_known;                 // under g_lock, as the next
std::optional<HeldBox> g_box;
struct Worst {
    struct Piece {
        std::uint64_t id;
        std::uint8_t kind;
        bool operator==(const Piece&) const = default;
    };
    std::uint64_t read = 0, sample = 0, cohort = 0;
    std::uintptr_t owner = 0;
    core::LoadWear load;
    std::array<Piece, kMostOnHim> worn{};
    std::size_t count = 0;
    std::optional<std::uint64_t> tracked;
    bool known = false;

    void Forget() {
        load.Forget();
        known = false;
        tracked.reset();
        read = 0;
    }
};
Worst g_worst;  // game thread only
std::mutex g_spray_lock;  // publish after the slow reads, separately from the cargo hands
SprayLoad g_sample;
std::uint64_t g_sampled = 0;
std::optional<decima::PieceGoalCalls> g_goal_calls;       // set once, before the hands are ready
const std::atomic<double>* g_goal_told = nullptr;         // label.goal

bool TellsGoal() { return g_goal_calls && g_goal_told && g_goal_told->load() == 1; }

std::optional<core::CargoGoal> GoalOf(std::uintptr_t piece, std::uint64_t id, const std::array<double, 3>& from, std::uintptr_t text) {
    const auto read = TellsGoal() ? decima::ReadPieceGoal(piece, id, *g_goal_calls, text) : std::nullopt;
    if (!read) return {};
    core::CargoGoal goal{read->name, {}};
    if (read->at) goal.metres = core::GoalRounded(static_cast<float>(std::hypot((*read->at)[0] - from[0], (*read->at)[1] - from[1], (*read->at)[2] - from[2])));
    return goal;
}

core::CargoBox InRoom(const core::Pose& room, const core::CargoBox& box) {
    const auto back = core::Conjugate(room.orientation);
    return {core::Rotate(back, box.at - room.position), core::Rotate(back, box.right), core::Rotate(back, box.forward),
            core::Rotate(back, box.up), box.low, box.high};
}

}  // namespace

void NoteSprayLoad(std::uint64_t now, std::uintptr_t player, const decima::HandTables& tables, std::optional<bool> left) {
    if (!player || !left || !core::Ideas::On(core::Idea::CaseWrist)) {
        if (g_worst.read) {
            g_worst.Forget();
            const std::lock_guard lock(g_spray_lock);
            g_sampled = 0;
            g_sample = {};
        }
        return;
    }
    if (g_worst.owner != player || now < g_worst.read || now - g_worst.read > 2 * kFactsMs) {
        g_worst.Forget();
        g_worst.owner = player;
    }
    if (g_worst.read && now - g_worst.read < kFactsMs) return;
    static const auto text = decima::ResolvePieceText();
    std::array<decima::WornPiece, kMostOnHim> found{};
    SprayLoad sample;
    const auto inventory = decima::ReadCarriedPieces(player, tables, found);
    sample.native_pieces = inventory.total;
    const auto worn = std::span(found).first(inventory.complete ? *inventory.total : 0);
    std::ranges::sort(worn, {}, &decima::WornPiece::id);
    sample.complete = inventory.complete;
    sample.pieces = worn.size();
    g_worst.read = now;
    sample.sample = ++g_worst.sample;
    std::array<core::LoadWear::Case, kMostOnHim> cases{};
    std::array<Worst::Piece, kMostOnHim> identities{};
    std::size_t known = 0;
    for (std::size_t i = 0; i < sample.pieces; ++i) {
        const auto& piece = worn[i];
        identities[i] = {piece.id, piece.kind};
        const auto facts = decima::ReadPieceFacts(piece.piece, piece.id, text);
        if (!facts) continue;
        ++sample.read;
        if (!facts->cased) continue;
        if (facts->box) cases[known++] = {piece.id, *facts->box};
        else ++sample.unmeasured;
    }
    sample.cased = known;
    const auto measured = std::span(cases).first(known);
    g_worst.load.Read(measured);
    if (g_worst.load.percent()) sample.worst = core::SeenCase{g_worst.load.id(), g_worst.load.percent(), true};
    const bool known_load = sample.complete && sample.read == sample.pieces && !sample.unmeasured;
    if (known_load) {
        const auto current = std::span(identities).first(sample.pieces);
        if (!g_worst.known || !std::ranges::equal(current, std::span(g_worst.worn).first(g_worst.count))) {
            ++g_worst.cohort;
            g_worst.count = sample.pieces;
            std::ranges::copy(current, g_worst.worn.begin());
            const auto worst = std::ranges::min_element(measured, {}, &core::LoadWear::Case::percent);
            g_worst.tracked = worst == measured.end() ? std::nullopt : std::optional(worst->id);
        }
        sample.cohort = g_worst.cohort;
        if (g_worst.tracked) {
            const auto tracked = std::ranges::find(measured, *g_worst.tracked, &core::LoadWear::Case::id);
            if (tracked != measured.end()) sample.tracked = tracked->percent;
        }
    }
    g_worst.known = known_load;
    if (*left) {
        const auto slot = decima::HandSlot(player, 0, tables);
        const auto held = decima::ReadSlotPieces(slot);
        if (held && held->count) {
            const auto facts = decima::ReadPieceFacts(decima::FirstPiece(slot), held->ids[0], text);
            if (facts && facts->cased && facts->box) sample.left = core::SeenCase{held->ids[0], facts->box};
        }
    }
    const std::lock_guard lock(g_spray_lock);
    g_sampled = now;
    g_sample = sample;
}

SprayLoad SprayLoadNow(std::uint64_t now) {
    const std::lock_guard lock(g_spray_lock);
    return g_sampled && now <= g_sampled + 2 * kFactsMs && g_sampled <= now + kPoseMs ? g_sample : SprayLoad{};
}

std::string SprayLoadJson(const SprayLoad& sample) {
    return core::Json().Add("fresh", sample.sample != 0).Add("sample", sample.sample).Add("complete", sample.complete)
        .Raw("native_pieces", sample.native_pieces ? std::to_string(*sample.native_pieces) : "null")
        .Add("cased_without_percent", sample.unmeasured).Add("cohort", sample.cohort)
        .Raw("tracked_percent", sample.tracked ? std::to_string(*sample.tracked) : "null").Text();
}

void StartCargoLabel(const live::Host& host) {
    g_goal_calls = decima::ResolvePieceGoal(Find(host, decima::kPlaceOfPiece), Find(host, decima::kWordsOfPlace), Find(host, decima::kStructureByNumber));
    g_goal_told = host.value ? host.value("label.goal", 0) : nullptr;
}

void NoteHeldBoxLocked(std::uint64_t now, const HandsNow& hands) {
    g_box.reset();
    if (!hands.room || !hands.head) return;
    const auto eyes = hands.head->position;
    std::optional<core::CargoBox> nearest;
    std::uintptr_t piece = 0;
    std::size_t holder = 0;
    float least = kWorthReading;
    for (std::size_t side = 0; side < g_hands.size(); ++side) {
        const auto& hand = g_hands[side];
        if (!g_holding[side] || !hand.palm || hand.held_id == decima::kNoPiece) continue;
        const auto at = decima::FirstPiece(decima::HandSlot(hands.player, static_cast<int>(side), *g_hand_tables));
        const auto box = CargoBoxIn({at, hand.held_id, {}}, hands.body);
        const auto face = box ? core::FaceToward(*box, eyes) : std::nullopt;
        if (!face || !(core::Length(*face - eyes) < least)) continue;
        least = core::Length(*face - eyes);
        nearest = box;
        piece = at;
        holder = side;
    }
    if (!nearest) return;
    const auto& hand = g_hands[holder];
    if (g_known.id != hand.held_id || now < g_known.at || now - g_known.at >= kFactsMs) {
        static const auto text = decima::ResolvePieceText();
        g_known = {hand.held_id, now, decima::ReadPieceFacts(piece, hand.held_id, text), GoalOf(piece, hand.held_id, hands.body.position, text)};
    }
    if (!g_known.facts) return;
    const auto& shoulder = hands.shoulders[holder];
    const bool back = shoulder && core::BehindTheShoulder(*hand.palm, *shoulder, hands.forward, hands.up);
    const bool calm = !back && hand.letting == Letting::No && !hand.toss && !hand.stow && !hand.rest.touched();
    g_box = HeldBox{now, hand.held_id, InRoom(*hands.room, *nearest), *g_known.facts, g_known.goal, least, calm};
}

std::optional<HeldBox> HeldBoxNow(std::uint64_t now) {
    const std::lock_guard lock(g_lock);
    if (!g_ready || !g_box || now > g_box->at + kPoseMs) return {};  // the other thread's clock can be a tick ahead
    return g_box;
}

std::string DescribeFacts(const core::CargoFacts& facts) {
    const auto percent = [](const std::optional<std::uint8_t>& value) { return value ? std::to_string(*value) : std::string("null"); };
    core::Json json;
    if (facts.kilos) json.Add("kilos", *facts.kilos);
    else json.Raw("kilos", "null");
    return json.Add("cased", facts.cased).Raw("case", percent(facts.box)).Raw("contents", percent(facts.contents))
        .Raw("care", facts.care ? std::to_string(static_cast<unsigned>(*facts.care)) : "null").Add("name_bytes", facts.Name().size()).Text();
}

std::string HeldBoxReportLocked(std::uint64_t now) {
    if (!g_box || now > g_box->at + kPoseMs) return "null";
    std::string goal = "null";  // never its words: they are the game's story
    if (const auto& to = g_box->goal) goal = core::Json().Add("name_bytes", to->Name().size()).Raw("metres", to->metres ? std::to_string(*to->metres) : "null").Text();
    return core::Json().Add("id", std::to_string(g_known.id)).Add("calm", g_box->calm).Add("away", g_box->away).Raw("facts", DescribeFacts(g_box->facts))
        .Add("goal_on", TellsGoal()).Raw("goal", goal).Text();
}

}  // namespace ds2
