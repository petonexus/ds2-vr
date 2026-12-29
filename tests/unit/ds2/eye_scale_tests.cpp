#include "ds2/eyes.h"
#include "ds2/one_eye.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "eye scale: %s\n", why);
    std::exit(1);
}

void Chosen() {
    Check(ds2::EyeScale() == 0.6f, "the player gets 60% until they choose");
    ds2::SetEyeScale(0.8f);
    Check(ds2::EyeScale() == 0.8f, "the choice is kept");
    ds2::SetEyeScale(0.2f);
    Check(ds2::EyeScale() == 0.5f, "half is the least DLSS takes");
    ds2::SetEyeScale(7.f);
    Check(ds2::EyeScale() == 1.0f, "and the whole picture the most");
    ds2::SetEyeScale(0.75f);
    ds2::SetEyeScale(std::numeric_limits<float>::quiet_NaN());
    Check(ds2::EyeScale() == 0.75f, "something that is not a number changes nothing");
    ds2::SetEyeScale(std::numeric_limits<float>::infinity());
    Check(ds2::EyeScale() == 1.0f, "an end of the line is the end of the range");
    ds2::SetEyeScale(.8f);
    Check(ds2::FindEyeScale(.9f) && ds2::EyeScale() == .8f, "what is found for one eye says nothing of pairs with both");
    Check(ds2::FindEyeScale(1.2f) && !ds2::LoneEyeHasItsOwnSize() && ds2::EyeScale() == .8f, "nor does what is past all of it, and one eye is as large as each of both");
    static const std::atomic<double> grows = 1;
    live::Host host{};
    host.value = [](const char* name, double) -> const std::atomic<double>* { return !std::strcmp(name, "own.across") ? &grows : nullptr; };
    ds2::one_eye::Hear(&host);
    Check(ds2::LoneEyeHasItsOwnSize() && ds2::EyeScale() == .8f, "unless own.across lets it grow");
    ds2::one_eye::Hear(nullptr);
    ds2::HoldEyeScale(.85f);
    Check(ds2::EyeScale() == .85f && ds2::EyeScaleOfBoth() == .8f && !ds2::FindEyeScale(1), "a trial holds one over all others");
    ds2::HoldEyeScale({});
    Check(ds2::EyeScale() == .8f && !ds2::EyeScaleHeld(), "until it lets go");
}

}  // namespace

int main() {
    Chosen();
}
