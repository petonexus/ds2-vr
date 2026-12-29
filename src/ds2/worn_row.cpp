#include "ds2/worn_row.h"

#include <windows.h>

#include <atomic>

#include "core/json.h"
#include "decima/worn_row.h"
#include "ds2/find.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

decima::WornRow g_row{};
std::atomic<std::uint64_t> g_until = 0, g_passes = 0;
std::atomic<decima::RowPieces> g_pieces{};

void OnWornPass(live::Original<decima::WornPass>& original, void* equipment, float seconds) {
    original(equipment, seconds);
    const auto pieces = decima::FollowWornRow(equipment, PlayerEntity(), g_row, GetTickCount64() < g_until.load() && !AnotherCamera());
    if (!pieces.on_him) return;  // somebody else's
    g_pieces = pieces;
    ++g_passes;
}

}  // namespace

void StartWornRow(const live::Host& host) {
    auto* pass = Find(host, decima::kWornPass);
    g_row = decima::WornRowAt(pass, Find(host, decima::kShowMesh));
    if (!g_row || !live::Hook<OnWornPass>::Set(host, pass))
        host.log("worn: the pod and the canteen stay in sight while only the hands are drawn");
}

void StopWornRow() { g_until = 0; }

void HideWornRow(std::uint64_t until) { g_until = until; }

std::string DescribeWornRow() {
    const auto pieces = g_pieces.load();
    return core::Json().Add("passes", g_passes.load()).Add("on_him", pieces.on_him).Add("hidden", pieces.hidden).Text();
}

}  // namespace ds2
