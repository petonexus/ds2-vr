// Without the option of one eye nothing of it reaches the game, DLSS or the pictures, in the mode that he plays in.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ds2/one_eye.h"
#include "ds2/own_frames.h"
#include "ds2/picture_form.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "one eye, off: %s\n", why);
    std::exit(1);
}

}  // namespace

int main() {
    using namespace ds2::one_eye;
    SetEnvironmentVariableW(L"DS2VR_OWN_FRAMES", L"1");
    SetEnvironmentVariableW(L"DS2VR_ONE_EYE", nullptr);
    SetEnvironmentVariableW(L"DS2VR_OWN_MIDDLE", nullptr);
    SetEnvironmentVariableW(L"DS2VR_PICTURE", L"1");
    Check(ds2::CurrentPictureForm() == ds2::PictureForm::Whole, "the launcher chose Quality, with two full eyes");
    Check(!Asked(), "nobody asked for it");
    Check(ds2::OwnFrames::Asked() && ds2::OwnFrames::MiddleAsked(), "the mode keeps its denser middle");

    decima::ViewFrustum eye{};
    eye.axis_forward = {0, 1, 0}, eye.axis_right = {1, 0, 0}, eye.axis_up = {0, 0, 1};
    constexpr std::array<core::Frustum, 2> kFields{{{-1.2f, 1, -1, 1}, {-1, 1.2f, -1, 1}}};
    const auto kept = SameField({kFields, .06f}).fields;
    Check(!std::memcmp(&kept, &kFields, sizeof kFields), "each eye keeps its own field");
    Ready(true);
    decima::EyeRecords pair{};
    for (std::uint32_t frame = 1; frame <= 12; ++frame) {
        // Even asked by mistake it draws both, and the pair goes to the game as it was built.
        Check(Choose({eye, eye}, kFields, true) == Way::Both, "both eyes are drawn");
        const auto before = pair;
        const auto plain = pair.SourceSet(), sent = Sent(pair);
        Check(!std::memcmp(&plain, &sent, sizeof sent) && sent.records == &pair.records[0], "the game gets the pair as it always did");
        Check(!std::memcmp(&before.records, &pair.records, sizeof pair.records), "and nothing in its records changes");
        const std::array<float, 2> game{.125f * static_cast<float>(frame % 4), -.25f};
        Check(ShiftOf(game) == game, "the game's own shift within a pixel stays");
        Number(frame);
        Check(!TurnOf(frame), "DLSS is told what it always was: no frame has a turn");
        Drew(1000 + frame);
        Check(!Single(1000 + frame), "no picture counts as that of one eye");
    }

    // A look round: the last heads were sent with a wider field than the headset's own. Then its thread stops, and a pair names no head.
    constexpr std::array<core::Frustum, 2> kWider{{{-1.4f, 1.2f, -1, 1}, {-1.2f, 1.4f, -1, 1}}};
    const auto drawn = [](std::uint64_t serial, const std::array<core::Frustum, 2>& fields) {
        const auto got = ds2::LensOfPair(serial);
        return got && !std::memcmp(&got->fields, &fields, sizeof fields);
    };
    ds2::SetEyeLens(ds2::EyeLens{kFields, .06f});
    ds2::RecordEyeLens(35, {kWider, .06f});
    ds2::RecordEyeLens(36, {kWider, .06f});
    struct { std::uint64_t serial; } sent[]{{0}, {35}, {36}};
    std::span heads(sent);
    Check(drawn(36, kWider), "a pair has the lens of its head");
    Check(!ds2::PairLens() && !ds2::DrawnThrough(heads, ds2::PairLens()), "and its picture names no lens");
    for (const std::uint64_t serial : {0ull, 99ull}) {
        Check(drawn(serial, kFields), "after a stop a pair has the headset's own field, not the last one");
        Check(!ds2::PairLens() && !ds2::DrawnThrough(heads, ds2::PairLens()), "and is shown with the field of the head that is guessed, not of another");
    }
    return 0;
}
