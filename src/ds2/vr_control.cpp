#include "ds2/vr_control.h"

#include <type_traits>
#include <utility>

#include "core/json.h"
#include "core/pair_pace.h"

namespace ds2 {
namespace {

constexpr char kOn[] = "vr on", kOnSoon[] = "vr on soon";  // the note for the next version
constexpr std::uint64_t kRestMs = 3000;

}  // namespace

VrControl::VrControl(const live::Host& host, VrPorts ports) : host_(host), session_(std::move(ports)) {
    const std::string_view note = host.kept();
    if (note == kOn || note == kOnSoon) session_.Start(note == kOnSoon);
}

VrControl::~VrControl() {
    if (session_.on()) host_.keep(session_.drew_pairs() ? kOnSoon : kOn);
}

std::string VrControl::Command(std::string_view request) {
    if (request == "vr triple72" || request == "vr triple72 0" || request == "vr triple72 1") {
        if (request != "vr triple72") core::TripleAt72(request.back() == '1');
        return core::Json().Add("ok", true).Add("triple72", core::triple_at_72.load()).Text();
    }
    std::string why;
    if (request == "vr on") {
        session_.Start(false);
    } else if (request == "vr off") {
        host_.keep("");
        if (!session_.Stop(kRestMs)) why = "the session is still letting go of the game";
    } else if (request == "vr rest") {
        // Still inside this version, so the render thread can give the game its own view back.
        resting_ = session_.on();
        if (resting_) {
            host_.keep(session_.drew_pairs() ? kOnSoon : kOn);
            if (!session_.Stop(kRestMs)) why = "the session is still letting go of the game";
        }
    } else if (request == "vr wake") {
        if (resting_.exchange(false)) session_.Start(session_.drew_pairs());
    } else if (request != "vr" && request != "vr status") {
        why = "vr on, off or status";
    }
    return why.empty() ? session_.Report() : core::Json().Add("ok", false).Add("why", why).Text();
}

static_assert(std::is_trivially_destructible_v<VrControlSlot>);

void VrControlSlot::Start(const live::Host& host, VrPorts ports) {
    delete std::exchange(control_, new VrControl(host, std::move(ports)));
}

void VrControlSlot::Stop() {
    delete std::exchange(control_, nullptr);
}

}  // namespace ds2
