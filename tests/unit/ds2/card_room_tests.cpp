// The rule of the picture's form and that of the game's textures together, over what his card had free around the two stretches with 7 pairs a second.
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <span>
#include <string>

#include "ds2/one_eye.h"
#include "ds2/picture_form.h"
#include "ds2/texture_room.h"
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_load.h"
#else
// Time (s), picture form, available memory (MB), stereo visible.
struct RecordedLoad { int at, form, free; bool pair; };
constexpr RecordedLoad kRecordedLoad[]{
    {0, 3, 2100, true}, {5, 2, 2100, true}, {8, 2, 1330, true}, {20, 2, 1100, false}, {24, 2, 900, false},
    {25, 2, 850, false}, {30, 2, 1050, true}, {45, 2, 1400, true}};
constexpr RecordedLoad kRecordedChange[]{
    {0, 0, 1800, false}, {10, 2, 1800, true}, {13, 2, 1030, true}, {18, 2, 800, true},
    {32, 2, 1000, false}, {40, 2, 1200, true}};
#endif

namespace {

using namespace ds2;

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "card room: %s\n", why.c_str());
    std::exit(1);
}

// MB: what one eye took there in all once it was drawn at its full size, and the least that the game's textures gave back, 3 s after they were asked.
constexpr int kOneEyeTook = 770, kBack = 770, kBackAfter = 3;

void Replay(const char* what, std::span<const RecordedLoad> rows) {
    static std::uint64_t now = 1000;
    TextureReserve reserve;
    int held = 0, on = 0, asked = 0, least = 99999, least_flat = 99999, ends = 0;  // the first two: seconds in a row
    bool was = false;
    ChoosePictureForm(PictureForm::Today), HoldWholeEyes({true, true, false}), TellCardRoom(5000, false, now);
    std::size_t row = 0;
    for (int at = rows.front().at; at <= rows.back().at; ++at, now += 1000) {
        while (row + 1 < rows.size() && rows[row + 1].at <= at) ++row;
        const auto form = static_cast<PictureForm>(rows[row].form);
        const bool one = form == PictureForm::OneEye;
        if (one) ++asked;
        const bool taken = one && asked > 2;  // in the record its first two seconds are from before it took anything
        ChoosePictureForm(form);
        const bool there = LargerEyeFits() || WholeEyesFit();
        const int free = rows[row].free + (taken && !on ? kOneEyeTook : 0) + (held > kBackAfter ? kBack : 0);
        HoldWholeEyes({true, there, false, on > 0});
        TellCardRoom(free, false, now);
        on = one && one_eye::Asked() ? on + 1 : 0;
        ends += was && one && !on, was = on > 0;
        held = reserve.Holds({free, RoomToHave(), rows[row].pair, false}, now) ? held + 1 : 0;
        if (asked > 5) (rows[row].pair ? least : least_flat) = std::min(rows[row].pair ? least : least_flat, free);
        if (asked == 12) Check(on > 0, std::string(what) + ": one eye is there within 12 s of his choice");
    }
    const auto told = std::string(what) + ": at least " + std::to_string(least) + " MB free with pairs, " + std::to_string(least_flat) + " without";
    Check(least >= kWindowsPushes && least_flat >= kWindowsPushes, told + ", and Windows pushes memory off the card below " + std::to_string(kWindowsPushes));
    Check(!ends && on, told + ", but one eye did not stay");
    std::puts(told.c_str());
}

}  // namespace

int main() {
    static std::atomic<double> form = 0;
    live::Host host{};
    host.value = [](const char*, double) -> const std::atomic<double>* { return &form; };
    SetEnvironmentVariableW(L"DS2VR_OWN_FRAMES", L"1");
    HearPictureForm(&host);
    Replay("the load", kRecordedLoad);
    Replay("the change on a full card", kRecordedChange);
    std::puts("card room: ok");
}
