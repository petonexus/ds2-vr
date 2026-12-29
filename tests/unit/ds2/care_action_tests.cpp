// The care action's command and its place in the choice of the camera, where nothing of the game is there to be found.
#include "ds2/care_action.h"

#include <cstdio>
#include <cstdlib>
#include <string_view>

#include "core/care_hold.h"
#include "core/live.h"
#include "decima/care.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "care action: %s\n", why);
    std::exit(1);
}

int g_said = 0, g_offered = 0;
void Offer(void*) { ++g_offered; }

}  // namespace

int main() {
    live::Host host{};
    host.find = [](const char* name, const char*) -> void* {
        return name == decima::kCareOffer.name ? reinterpret_cast<void*>(&Offer) : nullptr;
    };
    host.log = [](const char*) { ++g_said; };
    ds2::StartCare(host);
    Check(g_said == 1, "another build's function is not taken, and the log says so");
    char answer[512] = "";
    Check(!ds2::CareCommand("care", answer, sizeof answer) && !ds2::CareCommand("arms sample 1", answer, sizeof answer), "other requests are others'");
    Check(ds2::CareCommand("care ask", answer, sizeof answer) && std::string_view(answer).starts_with("{\"ok\": false"), "another build is refused");
    const auto word = core::ReadCareWord(answer);
    Check(!word.offered && !word.active, "and the hands hear neither an offer nor the action");
    ds2::AfterCareChoice(nullptr, true);
    ds2::BeforeCareChoice(nullptr, true);
    ds2::BeforeCareCamera(nullptr, nullptr);
    Check(!g_offered, "and nothing of it is called");
    std::puts("care action: ok");
}
