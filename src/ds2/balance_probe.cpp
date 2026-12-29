#include "ds2/balance_probe.h"

#include <windows.h>

#include <atomic>
#include <cstdio>

#include "core/json.h"
#include "ds2/steering.h"
#include "ds2/vital_watch.h"

namespace ds2 {
namespace {
const std::atomic<double>* g_lean = nullptr;
}

void StartBalance(const live::Host& host) { g_lean = host.value("balance.lean", 0); }

std::optional<float> TrialLean() {
    const double lean = g_lean ? g_lean->load() : 0;
    return lean ? std::optional(static_cast<float>(lean)) : std::nullopt;
}

std::string BalanceJson(const std::optional<decima::BalanceState>& state) {
    if (!state) return core::Json().Add("ok", false).Add("why", "no player on foot with a lean to read").Text();
    return core::Json()
        .Add("ok", true)
        .Add("active", state->active)
        .Add("lean", state->lean)
        .Add("raw", state->raw)
        .Add("push", state->push)
        .Add("gain", state->gain)
        .Add("unstable", state->unstable)
        .Add("load_skips", state->load_skips)
        .Add("locked", state->locked)
        .Add("intensity", state->intensity)
        .Add("right_strap", state->right_strap)
        .Add("left_strap", state->left_strap)
        .Add("right_held", state->right_held)
        .Add("left_held", state->left_held)
        .Add("first_person", state->first_person)
        .Text();
}

bool BalanceCommand(std::string_view request, char* answer, std::size_t size) {
    if (request == "vitals") {
        std::snprintf(answer, size, "%s", VitalsJson(PlayerVitals(RestPlayer(GetTickCount64()))).c_str());
        return true;
    }
    if (request != "balance") return false;
    std::snprintf(answer, size, "%s", BalanceJson(decima::ReadBalance(PlayerEntity())).c_str());
    return true;
}

}  // namespace ds2
