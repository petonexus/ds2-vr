#include "ds2/load_settle.h"

#include <windows.h>

#include <atomic>
#include <utility>

#include "core/json.h"
#include "core/live.h"
#include "decima/hand_cargo.h"
#include "decima/hand_state.h"
#include "decima/load_order.h"
#include "ds2/find.h"
#include "ds2/hand_cargo_state.h"

namespace ds2 {

using namespace hand_cargo;

namespace {

constexpr std::uint64_t kWaitMs = 500;

decima::SortSlot* g_sort = nullptr;
const std::atomic<double>* g_switch = nullptr;
std::atomic<bool> g_spoiled = false;  // a piece was not where it had been: never again in this run

struct Wish {
    std::uint64_t since;
    std::uintptr_t player;
};
// Under g_lock.
std::optional<Wish> g_wish;
std::optional<core::CargoNote> g_settled;
std::uint64_t g_asked = 0, g_done = 0, g_in_order = 0, g_refused = 0;
const char* g_why = nullptr;

void EndLocked(core::CargoNote end, const char* why) {
    g_wish.reset();
    g_settled = end;
    g_why = why;
}

enum class Result { Done, InOrder, Unread, Spoiled };

Result Settle(std::uintptr_t player) {
    const auto pack = decima::PlayerSlot(player, decima::kBackSlot, *g_hand_tables);
    const auto before = pack ? decima::ReadCarriedLoad(player, *g_hand_tables) : std::nullopt;
    if (!before) return Result::Unread;
    if (!g_sort(pack, true, false)) return Result::InOrder;
    g_sort(pack, false, false);
    const auto after = decima::ReadCarriedLoad(player, *g_hand_tables);
    return after && after->SamePieces(*before) ? Result::Done : Result::Spoiled;
}

}  // namespace

void StartLoadSettle(const live::Host& host) {
    g_sort = reinterpret_cast<decima::SortSlot*>(Find(host, decima::kSortSlot));
    g_switch = host.value("cargo.settle", 1);  // 0 leaves the load as it lies
    g_spoiled = false;
}

bool MaySettleLoad() { return g_ready && g_sort && g_switch && g_switch->load() == 1 && !g_spoiled; }

void AskToSettleLoad(std::uint64_t now, std::uintptr_t player) {
    if (!MaySettleLoad()) return;
    const std::lock_guard lock(g_lock);
    g_wish = Wish{now, player};
    ++g_asked;
}

std::optional<core::CargoNote> TakeLoadSettled() {
    const std::lock_guard lock(g_lock);
    return std::exchange(g_settled, std::nullopt);
}

void SettleLoad(const void* plugin, std::uint64_t now) {
    if (!g_ready) return;
    std::uintptr_t player = 0;
    {
        const std::lock_guard lock(g_lock);
        if (!g_wish) return;
        const auto part = decima::PlayersPickup(plugin, g_player);
        if (!part || part->side != 1) return;
        if (!MaySettleLoad() || g_wish->player != g_player || (now > g_wish->since && now - g_wish->since > kWaitMs)) {
            ++g_refused;
            EndLocked(core::CargoNote::NotSettled, "his hands were not free for it");
            if (g_log) g_log("load: not put in order, for his hands were not free for it");
            return;
        }
        if (StowingLocked() || !CurrentLocked(now)) return;
        player = g_player;
    }
    // As for a piece out of the pack: on his feet, no weapon out, nothing on its way.
    const auto state = decima::ReadHandState(player, *g_hand_tables);
    if (!state || !decima::CanGrabFromBack(*state, 1)) return;
    const auto result = Settle(player);
    const char* line = result == Result::Done      ? "load: the pieces on his back are in the game's order, and none is missing"
                       : result == Result::InOrder ? "load: in order already"
                       : result == Result::Unread  ? "load: not put in order, for it cannot be read whole"
                                                   : "load: a piece is not where it was after the game put them in order, so it is not asked again";
    if (result == Result::Spoiled) g_spoiled = true;
    if (g_log) g_log(line);
    const std::lock_guard lock(g_lock);
    ++(result == Result::Done ? g_done : result == Result::InOrder ? g_in_order : g_refused);
    EndLocked(result == Result::Done ? core::CargoNote::Settled : result == Result::InOrder ? core::CargoNote::InOrder : core::CargoNote::NotSettled, line);
}

bool SettleLoadForTrial() {
    std::uintptr_t player = 0;
    const auto now = GetTickCount64();
    {
        const std::lock_guard lock(g_lock);
        if (!CurrentLocked(now)) return false;
        player = g_player;
    }
    if (!MaySettleLoad()) return false;
    AskToSettleLoad(now, player);
    return true;
}

std::string LoadSettleReportLocked() {
    return core::Json().Add("on", MaySettleLoad()).Add("found", g_sort != nullptr).Add("spoiled", g_spoiled.load()).Add("waits", g_wish.has_value())
        .Add("asked", g_asked).Add("done", g_done).Add("in_order", g_in_order).Add("refused", g_refused)
        .Raw("last", g_why ? core::JsonText(g_why) : "null").Text();
}

}  // namespace ds2
